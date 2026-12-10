// Host test for the BOX2 battery path: BAT_VSEN divider on ADC1_CH0 sampled
// through XL9555 CHG_CTRL, with no fuel gauge. Exercises the SOC curve,
// settling window, sampling average, channel restore and fault handling.
#include "bsp_battery.h"
#include "bsp_io_expander.h"
#include "bsp_pins.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static bool     xio_fail;
static unsigned xio_init_calls, xio_out_calls, xio_in_calls;
static uint16_t xio_out_mask, xio_out_level, xio_in_mask;
static bool     charging;

static unsigned adc_new_calls, adc_config_calls, adc_del_calls, cal_calls, adc_read_calls;
static int      adc_raw = 2048, adc_mv = 2500;
static bool     adc_read_fail;
static unsigned delay_ms;

esp_err_t bsp_io_expander_init(void) { ++xio_init_calls; return xio_fail ? ESP_ERR_NOT_FOUND : ESP_OK; }
bool bsp_io_expander_ready(void) { return !xio_fail; }
esp_err_t bsp_io_expander_set_output(uint16_t mask, uint16_t level) {
    ++xio_out_calls; xio_out_mask = mask; xio_out_level = level; return ESP_OK;
}
esp_err_t bsp_io_expander_set_input(uint16_t mask) { ++xio_in_calls; xio_in_mask = mask; return ESP_OK; }
esp_err_t bsp_io_expander_read(uint16_t mask, uint16_t *level) { (void)mask; *level = 0xffff; return ESP_OK; }
int bsp_io_expander_get(uint16_t pin) { (void)pin; return 1; }
esp_err_t bsp_io_expander_set(uint16_t pin, int level) { (void)pin; (void)level; return ESP_OK; }
bool bsp_io_expander_charging(void) { return charging; }

void vTaskDelay(unsigned ticks) { delay_ms += ticks; }

esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *cfg, adc_oneshot_unit_handle_t *out) {
    ++adc_new_calls; assert(cfg->unit_id == BSP_BAT_ADC_UNIT); *out = (void *)1; return ESP_OK;
}
esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t adc, adc_channel_t channel,
                                     const adc_oneshot_chan_cfg_t *cfg) {
    assert(adc == (void *)1); ++adc_config_calls;
    assert(channel == BSP_BAT_ADC_CHANNEL);
    assert(cfg->atten == ADC_ATTEN_DB_12 && cfg->bitwidth == ADC_BITWIDTH_12);
    return ESP_OK;
}
esp_err_t adc_oneshot_del_unit(adc_oneshot_unit_handle_t adc) { assert(adc == (void *)1); ++adc_del_calls; return ESP_OK; }
esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t adc, adc_channel_t channel, int *raw) {
    assert(adc == (void *)1 && channel == BSP_BAT_ADC_CHANNEL);
    ++adc_read_calls; if (adc_read_fail) return ESP_FAIL; *raw = adc_raw; return ESP_OK;
}
esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *cfg,
                                               adc_cali_handle_t *out) {
    ++cal_calls;
    assert(cfg->unit_id == BSP_BAT_ADC_UNIT && cfg->chan == BSP_BAT_ADC_CHANNEL);
    assert(cfg->atten == ADC_ATTEN_DB_12 && cfg->bitwidth == ADC_BITWIDTH_12);
    *out = (void *)1; return ESP_OK;
}
esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t handle, int raw, int *voltage_mv) {
    (void)raw; assert(handle == (void *)1); *voltage_mv = adc_mv; return ESP_OK;
}

static void poll_with(int mv) {
    adc_mv = mv;
    const unsigned reads = adc_read_calls, outs = xio_out_calls, ins = xio_in_calls;
    delay_ms = 0;
    bsp_battery_poll();
    assert(adc_read_calls == reads + 8);          // BAT_SAMPLES
    assert(xio_out_calls == outs + 1);            // CHG_CTRL driven low first
    assert(xio_out_mask == (1u << BSP_XIO_CHG_CTRL) && xio_out_level == 0);
    assert(xio_in_calls == ins + 1);              // and released afterwards
    assert(xio_in_mask == (1u << BSP_XIO_CHG_CTRL));
    assert(delay_ms >= 120);                      // settling window
}

int main(void) {
    // Polling before a successful init must not touch the hardware.
    bsp_battery_poll();
    assert(!adc_read_calls && bsp_battery_soc() == -1 && bsp_battery_mv() == -1);

    // Expander is the sampling gate; without it the battery is unreadable.
    xio_fail = true;
    assert(bsp_battery_init() == ESP_ERR_NOT_FOUND);
    assert(!adc_new_calls);

    xio_fail = false;
    assert(bsp_battery_init() == ESP_OK);
    assert(xio_init_calls == 2 && adc_new_calls == 1 && adc_config_calls == 1 && cal_calls == 1);
    assert(bsp_battery_init() == ESP_OK);         // idempotent

    // 2.500 V at the tap * 1.5244 = 3811 mV -> interpolated 50 %.
    poll_with(2500);
    assert(bsp_battery_mv() == 3811 && bsp_battery_soc() == 50);

    // Full pack clamps at 100 %.
    poll_with(2800);
    assert(bsp_battery_mv() == 4268 && bsp_battery_soc() == 100);

    // Empty pack clamps at 0 %.
    poll_with(2100);
    assert(bsp_battery_mv() == 3201 && bsp_battery_soc() == 0);

    // A failed conversion keeps the last good sample instead of faking 0 %.
    poll_with(2500);
    adc_read_fail = true;
    const unsigned outs = xio_out_calls;
    bsp_battery_poll();
    assert(adc_read_calls > 0 && xio_out_calls == outs + 1);  // gate still restored
    assert(bsp_battery_soc() == 50 && bsp_battery_mv() == 3811);
    adc_read_fail = false;

    charging = true;
    bsp_battery_poll();
    charging = false;

    puts("Battery driver: divider, SOC curve, settling, average, gate restore, fault retention PASS");
    return 0;
}
