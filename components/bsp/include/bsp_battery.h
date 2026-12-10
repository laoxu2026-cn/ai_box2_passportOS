// components/bsp/include/bsp_battery.h
// 无电量计：BAT_VSEN 分压 → ADC1_CH0(GPIO1)，充电状态来自 XL9555 的 CHRG。
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 初始化 ADC 采样链（内部会调 bsp_io_expander_init()，幂等）。
// 扩展器不可用时返回 ESP_ERR_NOT_FOUND —— 上层可据此在 UI 上标记该项不可用。
esp_err_t bsp_battery_init(void);

// Cached readings, refreshed every 10s by the system monitor. Invalid readings
// return -1; voltage is never converted into a fake SOC when no sample exists.
int bsp_battery_soc(void);
void bsp_battery_poll(void);
void bsp_battery_log_status(void);

// 电池电压 mV;读失败返回 -1。
int bsp_battery_mv(void);

#ifdef __cplusplus
}
#endif
