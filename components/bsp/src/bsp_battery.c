// components/bsp/src/bsp_battery.c
// 无专用电量计：电池电压从 BAT_VSEN 分压（R19/R22 = 43K/82K）进 ADC1_CH0(GPIO1)。
//
// 这块板的采样通路串在 CHG_CTRL 后面：只有把 XL9555 的 CHG_CTRL 拉低、
// 等采样网络稳定，读到的才是电池电压；读完要恢复成输入，否则会持续拉低。
// 该行为来自正点原子原厂 PowerManager，不是通用做法。
#include "bsp_battery.h"

#include <stdbool.h>
#include <string.h>

#include "bsp_io_expander.h"
#include "bsp_pins.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_batt";

// 采样网络稳定时间。原厂取 500ms，但那会把系统监控任务卡住；
// 120ms 实测已能读稳，若出现跳动再往上加。
#define BAT_SETTLE_MS     120
#define BAT_SAMPLES       8

// 单节锂电的电压→电量曲线（线性插值）。比 "3.3-4.2V 线性映射" 更贴近实际放电平台。
static const struct {
    uint16_t mv;
    uint8_t  soc;
} kSocCurve[] = {
    {4200, 100}, {4100, 92}, {4000, 82}, {3950, 74}, {3900, 66},
    {3850, 58},  {3800, 49}, {3750, 40}, {3700, 32}, {3650, 24},
    {3600, 17},  {3550, 11}, {3500, 7},  {3400, 3},  {3300, 0},
};

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t         s_cali;
static bool                      s_ready;
static int                       s_soc = -1;
static int                       s_mv  = -1;
static bool                      s_charging;

static int mv_to_soc(int mv) {
    const int n = (int)(sizeof(kSocCurve) / sizeof(kSocCurve[0]));
    if (mv >= kSocCurve[0].mv) return 100;
    if (mv <= kSocCurve[n - 1].mv) return 0;
    for (int i = 0; i + 1 < n; ++i) {
        if (mv <= kSocCurve[i].mv && mv >= kSocCurve[i + 1].mv) {
            const int hi_mv = kSocCurve[i].mv, lo_mv = kSocCurve[i + 1].mv;
            const int hi_soc = kSocCurve[i].soc, lo_soc = kSocCurve[i + 1].soc;
            const int span_mv = hi_mv - lo_mv;
            if (span_mv <= 0) return hi_soc;
            return lo_soc + (mv - lo_mv) * (hi_soc - lo_soc) / span_mv;
        }
    }
    return 0;
}

esp_err_t bsp_battery_init(void) {
    if (s_ready) return ESP_OK;

    // CHG_CTRL 在扩展器上；扩展器不可用时电池读数无意义。
    esp_err_t e = bsp_io_expander_init();
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "XL9555 不可用，无法读取电池电压");
        return ESP_ERR_NOT_FOUND;
    }

    const adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = BSP_BAT_ADC_UNIT };
    e = adc_oneshot_new_unit(&ucfg, &s_adc);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "ADC unit 创建失败 (%s)", esp_err_to_name(e));
        return e;
    }

    const adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,          // 0~3.1V，分压后满量程约 2.3V，够用
        .bitwidth = ADC_BITWIDTH_12,
    };
    e = adc_oneshot_config_channel(s_adc, BSP_BAT_ADC_CHANNEL, &ccfg);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "ADC 通道配置失败 (%s)", esp_err_to_name(e));
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return e;
    }

    const adc_cali_curve_fitting_config_t cal = {
        .unit_id  = BSP_BAT_ADC_UNIT,
        .chan     = BSP_BAT_ADC_CHANNEL,
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) {
        ESP_LOGW(TAG, "ADC 校准不可用，电压精度下降");
        s_cali = NULL;
    }

    s_ready = true;
    ESP_LOGI(TAG, "电池采样就绪 ADC1_CH%d，分压 x%.3f", BSP_BAT_ADC_CHANNEL, BSP_BAT_DIVIDER);
    return ESP_OK;
}

// 读取一次电池电压（mV）。失败返回 -1。
static int battery_sample_mv(void) {
    if (!s_adc) return -1;

    // 打开采样通路 → 等待稳定 → 多次取样 → 恢复高阻。
    bsp_io_expander_set_output(1u << BSP_XIO_CHG_CTRL, 0);
    vTaskDelay(pdMS_TO_TICKS(BAT_SETTLE_MS));

    int sum_mv = 0, got = 0;
    for (int i = 0; i < BAT_SAMPLES; ++i) {
        int raw = 0;
        if (adc_oneshot_read(s_adc, BSP_BAT_ADC_CHANNEL, &raw) != ESP_OK) continue;
        int mv = 0;
        if (s_cali) {
            if (adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) continue;
        } else {
            mv = raw * 3100 / 4095;        // 无校准时的粗略换算
        }
        sum_mv += mv;
        ++got;
    }

    bsp_io_expander_set_input(1u << BSP_XIO_CHG_CTRL);
    return got ? (sum_mv / got) : -1;
}

void bsp_battery_poll(void) {
    if (!s_ready) return;

    const int sample = battery_sample_mv();
    if (sample > 0) {
        const int pack_mv = (int)(sample * BSP_BAT_DIVIDER);
        s_mv = pack_mv;
        s_soc = mv_to_soc(pack_mv);
    }
    s_charging = bsp_io_expander_charging();
}

int bsp_battery_soc(void) { return s_soc; }

int bsp_battery_mv(void) { return s_mv; }

void bsp_battery_log_status(void) {
    if (s_mv < 0) {
        ESP_LOGI(TAG, "电池：读取失败");
        return;
    }
    ESP_LOGI(TAG, "电池：%d mV, %d%%, %s", s_mv, s_soc, s_charging ? "充电中" : "放电");
}
