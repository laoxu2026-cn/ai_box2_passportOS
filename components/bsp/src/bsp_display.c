// components/bsp/src/bsp_display.c
// 8 位 8080 并口（i80）ST7789，240x320。
// 引脚与初始化序列来自正点原子 ATK-DNESP32S3-BOX2 原厂例程（xiaozhi-esp32 boards/alientek）。
#include "bsp_display.h"
#include "bsp_button.h"
#include "bsp_pins.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "bsp_disp";

static esp_lcd_panel_handle_t    s_panel;
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_i80_bus_handle_t  s_i80_bus;
static SemaphoreHandle_t         s_trans_done;
static bool                      s_bl_ready;
static uint8_t                   s_requested_brightness = 100;
static uint8_t                   s_master_brightness = 80;

// ---------------------------------------------------------------------------
// 面板厂（原厂例程）给出的 ST7789 初始化序列。
// 这不是 ST7789 通用默认值 —— 换面板必须找对应厂商要新的一份。
//
// 以下几条由 esp_lcd 内置驱动完成，故此处不重复：
//   0x11 SLPOUT / 0x3A COLMOD → esp_lcd_panel_init()
//   0x21 INVON                → esp_lcd_panel_invert_color()
//   0x29 DISPON               → esp_lcd_panel_disp_on_off()
//   0x36 MADCTL               → esp_lcd_panel_mirror() / swap_xy()
// ---------------------------------------------------------------------------
typedef struct {
    uint8_t  cmd;
    uint8_t  data[16];
    uint8_t  len;
    uint16_t delay_ms;
} st_init_cmd_t;

static const st_init_cmd_t ST7789_VENDOR_CMDS[] = {
    {0xCF, {0x00, 0x83, 0x30}, 3, 0},                            // PWCTRL2
    {0xED, {0x64, 0x03, 0x12, 0x81}, 4, 0},                      // PWRONCTRL
    {0xE8, {0x85, 0x01, 0x79}, 3, 0},                            // PWCTRL1/EQ
    {0xCB, {0x39, 0x2C, 0x00, 0x34, 0x02}, 5, 0},                // PWCTRL3
    {0xF7, {0x20}, 1, 0},                                        // PUMP ratio
    {0xEA, {0x00, 0x00}, 2, 0},                                  // TIMING_CTRL
    {0xBB, {0x20}, 1, 0},                                        // VCOMS
    {0xC3, {0x00}, 1, 0},                                        // VRHS
    {0xC4, {0x20}, 1, 0},                                        // VDVSET
    {0xC5, {0x20}, 1, 0},                                        // VCMOFSET
    {0xC6, {0x10}, 1, 0},                                        // FRCTRL2
    {0xC7, {0xB0}, 1, 0},                                        // PWCTRL4
    {0xB1, {0x00, 0x1B}, 2, 0},                                  // PORCTRL
    {0xF2, {0x08}, 1, 0},                                        // ENABLE3G
    {0x26, {0x01}, 1, 0},                                        // GAMMASET
    {0xE0, {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44,
            0x42, 0x06, 0x0E, 0x12, 0x14, 0x17}, 14, 0},         // PVGAMCTRL
    {0xE1, {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54,
            0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E}, 14, 10},        // NVGAMCTRL
    {0xB7, {0x07}, 1, 0},                                        // GCTRL
};

// 每次 i80 颜色传输完成时释放信号量；bsp_display_fill 用它确认 DMA 已读完缓冲。
static bool lcd_color_trans_done(esp_lcd_panel_io_handle_t io,
                                 esp_lcd_panel_io_event_data_t *edata, void *ctx) {
    (void)io; (void)edata; (void)ctx;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_trans_done, &woken);
    return woken == pdTRUE;
}

static void backlight_init(void) {
    if (BSP_LCD_BL < 0) { ESP_LOGW(TAG, "背光引脚未接 MCU,亮度不可调"); return; }
    ledc_timer_config_t t = {
        .speed_mode      = BSP_BL_LEDC_MODE,
        .timer_num       = BSP_BL_LEDC_TIMER,
        .duty_resolution = BSP_BL_LEDC_RES,
        .freq_hz         = BSP_BL_LEDC_FREQ_HZ,
        .clk_cfg         = LEDC_USE_XTAL_CLK,
    };
    esp_err_t e = ledc_timer_config(&t);
    if (e != ESP_OK) { ESP_LOGE(TAG, "ledc_timer_config 失败: %s", esp_err_to_name(e)); return; }

    ledc_channel_config_t ch = {
        .gpio_num   = BSP_LCD_BL,
        .speed_mode = BSP_BL_LEDC_MODE,
        .channel    = BSP_BL_LEDC_CHANNEL,
        .timer_sel  = BSP_BL_LEDC_TIMER,
        .duty       = 0,
        .hpoint     = 0,
    };
    e = ledc_channel_config(&ch);
    if (e != ESP_OK) { ESP_LOGE(TAG, "ledc_channel_config 失败: %s", esp_err_to_name(e)); return; }

    s_bl_ready = true;
    ESP_LOGI(TAG, "背光 LEDC 就绪 gpio=%d", BSP_LCD_BL);
}

esp_err_t bsp_display_init(void) {
    if (s_panel) return ESP_OK;

    // LCD_RD 不由 i80 外设接管，手动拉高保持"只写不读"，避免总线悬空。
    if (BSP_LCD_I80_RD >= 0) {
        gpio_config_t rd = {
            .pin_bit_mask = 1ULL << BSP_LCD_I80_RD,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&rd);
        gpio_set_level((gpio_num_t)BSP_LCD_I80_RD, 1);
    }

    esp_lcd_i80_bus_config_t bus = {
        .dc_gpio_num = BSP_LCD_I80_DC,
        .wr_gpio_num = BSP_LCD_I80_WR,
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .data_gpio_nums = {
            BSP_LCD_D0, BSP_LCD_D1, BSP_LCD_D2, BSP_LCD_D3,
            BSP_LCD_D4, BSP_LCD_D5, BSP_LCD_D6, BSP_LCD_D7,
        },
        .bus_width = 8,
        .max_transfer_bytes = BSP_LCD_W * BSP_LCD_H * sizeof(uint16_t),
        .dma_burst_size = BSP_LCD_DMA_BURST,
    };
    esp_err_t e = esp_lcd_new_i80_bus(&bus, &s_i80_bus);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i80 总线初始化失败 (%s) —— 检查 D0-D7/WR/DC 是否与原理图一致",
                 esp_err_to_name(e));
        return e;
    }

    esp_lcd_panel_io_i80_config_t io_cfg = {
        .cs_gpio_num = BSP_LCD_I80_CS,
        .pclk_hz = BSP_LCD_PCLK_HZ,
        .trans_queue_depth = BSP_LCD_QUEUE_DEPTH,
        .on_color_trans_done = lcd_color_trans_done,
        .user_ctx = NULL,
        .lcd_cmd_bits = BSP_LCD_CMD_BITS,
        .lcd_param_bits = BSP_LCD_PARAM_BITS,
        .dc_levels = {
            .dc_idle_level = 1,
            .dc_cmd_level = 0,
            .dc_dummy_level = 0,
            .dc_data_level = 1,
        },
        .flags = {
            .cs_active_high = 0,
            .pclk_active_neg = 0,
            .pclk_idle_low = 0,
        },
    };
    e = esp_lcd_new_panel_io_i80(s_i80_bus, &io_cfg, &s_io);
    if (e != ESP_OK) { ESP_LOGE(TAG, "panel_io 创建失败: %s", esp_err_to_name(e)); return e; }
    if (!s_trans_done) s_trans_done = xSemaphoreCreateBinary();

    esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = BSP_LCD_RST,          // -1 → SWRESET 软复位
        .rgb_ele_order  = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    e = esp_lcd_new_panel_st7789(s_io, &dev, &s_panel);
    if (e != ESP_OK) { ESP_LOGE(TAG, "面板创建失败: %s", esp_err_to_name(e)); return e; }

    esp_lcd_panel_reset(s_panel);   // rst=-1 时走 SWRESET
    esp_lcd_panel_init(s_panel);    // SLPOUT / COLMOD / RAMCTRL

    for (size_t i = 0; i < sizeof(ST7789_VENDOR_CMDS) / sizeof(ST7789_VENDOR_CMDS[0]); i++) {
        const st_init_cmd_t *c = &ST7789_VENDOR_CMDS[i];
        esp_err_t r = esp_lcd_panel_io_tx_param(s_io, c->cmd, c->data, c->len);
        if (r != ESP_OK) ESP_LOGE(TAG, "厂商初始化命令 0x%02X 失败: %s", c->cmd, esp_err_to_name(r));
        if (c->delay_ms) vTaskDelay(pdMS_TO_TICKS(c->delay_ms));
    }

    esp_lcd_panel_invert_color(s_panel, BSP_LCD_INVERT_COLOR);   // 0x21 / 0x20
    esp_lcd_panel_swap_xy(s_panel, false);                       // 240x320 竖屏
    esp_lcd_panel_mirror(s_panel, false, false);                 // 0x36 MADCTL
    esp_lcd_panel_set_gap(s_panel, 0, 0);
    esp_lcd_panel_disp_on_off(s_panel, true);                    // 0x29 DISPON

    // DISPON 之后、点背光之前，先把整屏 GRAM 铺成黑，避免上电白闪。
    {
        esp_err_t fr = bsp_display_fill(0x0000);
        if (fr != ESP_OK) ESP_LOGW(TAG, "清屏失败: %s", esp_err_to_name(fr));
    }

    backlight_init();
    ESP_LOGI(TAG, "显示就绪 %dx%d (i80 8bit @ %dMHz)",
             BSP_LCD_W, BSP_LCD_H, BSP_LCD_PCLK_HZ / 1000000);
    return ESP_OK;
}

esp_lcd_panel_handle_t bsp_display_panel(void) { return s_panel; }

esp_lcd_panel_io_handle_t bsp_display_io(void) { return s_io; }

// 不经 LVGL，直接把整屏 GRAM 同步铺成一个纯色。
// 原因：LVGL 是 12 行单缓冲，整屏要分块推且 flush 异步，无法保证点亮背光时首帧已落地。
//
// color 用 LVGL 的 RGB565 表示；面板方向是 swap_bytes，这里自己交换高低字节，
// 效果与 esp_lvgl_port 的 .swap_bytes = true 一致。
esp_err_t bsp_display_fill(uint16_t color) {
    if (!s_panel) return ESP_ERR_INVALID_STATE;

    const int    chunk = 16;                       // 16 行/块:16*240*2 = 7.5KB
    const size_t n     = (size_t)BSP_LCD_W * chunk;
    uint16_t    *buf   = (uint16_t *)heap_caps_malloc(n * sizeof(uint16_t),
                                                      MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!buf) return ESP_ERR_NO_MEM;

    const uint16_t be = (uint16_t)((color >> 8) | (color << 8));   // → 大端
    for (size_t i = 0; i < n; ++i) buf[i] = be;

    esp_err_t ret = ESP_OK;
    for (int y = 0; y < BSP_LCD_H; y += chunk) {
        const int h = (y + chunk <= BSP_LCD_H) ? chunk : (BSP_LCD_H - y);
        esp_err_t r = esp_lcd_panel_draw_bitmap(s_panel, 0, y, BSP_LCD_W, y + h, buf);
        if (r != ESP_OK) { ret = r; break; }
        // i80 是异步 DMA 队列;逐块等待完成后再复用缓冲,否则 DMA 会读到下一块内容。
        if (xSemaphoreTake(s_trans_done, pdMS_TO_TICKS(500)) != pdTRUE) {
            ESP_LOGE(TAG, "等待 i80 传输完成超时 (y=%d)", y);
            ret = ESP_ERR_TIMEOUT;
            break;
        }
    }
    heap_caps_free(buf);
    return ret;
}

void bsp_display_backlight(uint8_t percent) {
    if (percent > 100) percent = 100;
    s_requested_brightness = percent;
    percent = (uint8_t)(((uint16_t)percent * s_master_brightness) / 100U);
    if (!s_bl_ready) return;
    uint32_t max_duty = (1u << BSP_BL_LEDC_RES) - 1u;
    uint32_t duty = (max_duty * percent) / 100u;
    ledc_set_duty(BSP_BL_LEDC_MODE, BSP_BL_LEDC_CHANNEL, duty);
    ledc_update_duty(BSP_BL_LEDC_MODE, BSP_BL_LEDC_CHANNEL);
}

void bsp_display_set_master_brightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    s_master_brightness = percent;
    bsp_display_backlight(s_requested_brightness);
}

uint8_t bsp_display_get_master_brightness(void) {
    return s_master_brightness;
}

void bsp_display_power(bool on) {
    if (!s_panel || !s_io) return;      // 未初始化 no-op(初始化序列已 DISPON)
    if (on) {
        // 面板上电活动与采样电路耦合，会腐蚀按键读数；窗口内按键判定返回"未按下"。
        bsp_button_suppress_panel_glitch();
        esp_lcd_panel_io_tx_param(s_io, 0x11, NULL, 0);    // SLPOUT 唤醒
        vTaskDelay(pdMS_TO_TICKS(120));                     // 等内部时钟稳定
        esp_lcd_panel_disp_on_off(s_panel, true);           // DISPON 恢复显示
    } else {
        // 先 DISPOFF(0x28) 停像素驱动，再 SLPIN(0x10) 停内部振荡器。
        esp_lcd_panel_disp_on_off(s_panel, false);          // DISPOFF 像素全灭
        esp_lcd_panel_io_tx_param(s_io, 0x10, NULL, 0);     // SLPIN 睡眠
    }
}
