// components/bsp/include/bsp_io_expander.h
// XL9555（TCA9555 兼容）16 位 IO 扩展器的薄封装。
//
// 这块板把按键、功放使能、电源保持、充电控制都挂在扩展器上，所以它必须
// 在显示和音频初始化之前就绪：一旦 SYS_POW 掉低，整机断电。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 初始化 I2C 扩展器并写入安全的上电状态：
// SYS_POW=1, 3V3A_EN=1, EN_4G=1, SPK_EN=1, USB_SEL=1, VBUS_EN=0。
// 幂等：重复调用返回 ESP_OK。
esp_err_t bsp_io_expander_init(void);

// 是否已就绪。未就绪时所有读写返回 ESP_ERR_INVALID_STATE。
bool bsp_io_expander_ready(void);

// 把 mask 内的引脚设为输出并写入 level（mask 为引脚号位图）。
esp_err_t bsp_io_expander_set_output(uint16_t mask, uint16_t level);

// 把 mask 内的引脚切回输入（高阻），用于 CHG_CTRL 这类"采样时占用、平时放开"的脚。
esp_err_t bsp_io_expander_set_input(uint16_t mask);

// 读取引脚电平，结果写入 *level（0/1 位图）。
esp_err_t bsp_io_expander_read(uint16_t mask, uint16_t *level);

// 单独读一个引脚（pin 为 0..15 的引脚序号）：返回 0/1，失败返回 -1。
int bsp_io_expander_get(uint16_t pin);

// 单独写一个引脚（pin 为 0..15 的引脚序号）。
esp_err_t bsp_io_expander_set(uint16_t pin, int level);

// 充电状态：true=正在充电（CHRG 低有效）。
bool bsp_io_expander_charging(void);

#ifdef __cplusplus
}
#endif
