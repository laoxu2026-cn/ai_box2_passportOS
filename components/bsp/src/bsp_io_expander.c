// components/bsp/src/bsp_io_expander.c
#include "bsp_io_expander.h"

#include <string.h>

#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_io_expander.h"
#include "esp_io_expander_tca95xx_16bit.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "bsp_xio";

static esp_io_expander_handle_t s_io;
static SemaphoreHandle_t s_lock;

// 上电安全态：先保住整机供电，再打开模拟电源和功放。
// VBUS_EN 保持 0，避免在没有 4G 模组/外设时向 VBUS 倒灌。
// 注意：mask 字段是位图（1<<pin），不是引脚序号。
static const struct {
    uint16_t mask;
    int level;
} kInitialLevels[] = {
    {1u << BSP_XIO_SYS_POW, 1},
    {1u << BSP_XIO_3V3A_EN, 1},
    {1u << BSP_XIO_EN_4G, 1},
    {1u << BSP_XIO_SPK_EN, 1},
    {1u << BSP_XIO_USB_SEL, 1},
    {1u << BSP_XIO_VBUS_EN, 0},
};

esp_err_t bsp_io_expander_init(void) {
    if (s_io) return ESP_OK;

    if (bsp_i2c_init() != ESP_OK) return ESP_ERR_INVALID_STATE;

    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    esp_err_t err = esp_io_expander_new_i2c_tca95xx_16bit(
        bsp_i2c_bus(), ESP_IO_EXPANDER_I2C_TCA9555_ADDRESS_000, &s_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "XL9555 初始化失败 @0x%02X (%s) —— 检查供电与 I2C 接线",
                 BSP_I2C_XL9555_ADDR, esp_err_to_name(err));
        s_io = NULL;
        return err;
    }

    err = esp_io_expander_set_dir(s_io, BSP_XIO_INPUT_MASK, IO_EXPANDER_INPUT);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "设置输入方向失败 (%s)", esp_err_to_name(err));
        return err;
    }
    err = esp_io_expander_set_dir(s_io, BSP_XIO_OUTPUT_MASK, IO_EXPANDER_OUTPUT);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "设置输出方向失败 (%s)", esp_err_to_name(err));
        return err;
    }

    // SYS_POW 必须最先拉高：其他输出脚设置期间的任何抖动都不能导致掉电。
    for (size_t i = 0; i < sizeof(kInitialLevels) / sizeof(kInitialLevels[0]); ++i) {
        esp_err_t e = esp_io_expander_set_level(s_io, kInitialLevels[i].mask,
                                                (uint8_t)kInitialLevels[i].level);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "初始电平写入失败 mask=0x%04X (%s)",
                     kInitialLevels[i].mask, esp_err_to_name(e));
        }
    }

    ESP_LOGI(TAG, "XL9555 就绪：SYS_POW 保持，3V3A/功放已使能");
    return ESP_OK;
}

bool bsp_io_expander_ready(void) { return s_io != NULL; }

esp_err_t bsp_io_expander_set_output(uint16_t mask, uint16_t level) {
    if (!s_io) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) return ESP_ERR_TIMEOUT;

    esp_err_t err = esp_io_expander_set_dir(s_io, mask, IO_EXPANDER_OUTPUT);
    if (err == ESP_OK) {
        // esp_io_expander 的 set_level 只接受单一电平，逐位按位图写入。
        for (uint16_t bit = 0; bit < 16; ++bit) {
            if (!(mask & (1u << bit))) continue;
            err = esp_io_expander_set_level(s_io, 1u << bit, (level >> bit) & 1u);
            if (err != ESP_OK) break;
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t bsp_io_expander_set_input(uint16_t mask) {
    if (!s_io) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) return ESP_ERR_TIMEOUT;
    esp_err_t err = esp_io_expander_set_dir(s_io, mask, IO_EXPANDER_INPUT);
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t bsp_io_expander_read(uint16_t mask, uint16_t *level) {
    if (!s_io) return ESP_ERR_INVALID_STATE;
    if (!level) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(100)) != pdTRUE) return ESP_ERR_TIMEOUT;

    // 方向在 init 中已设为输入；电池采样临时改过 CHG_CTRL 后也会恢复，
    // 因此这里只读输入寄存器，避免每次按键轮询都多写一次配置。
    uint32_t value = 0;
    esp_err_t err = esp_io_expander_get_level(s_io, mask, &value);
    xSemaphoreGive(s_lock);

    if (err == ESP_OK) *level = (uint16_t)value;
    return err;
}

int bsp_io_expander_get(uint16_t pin) {
    if (pin >= 16) return -1;
    uint16_t level = 0;
    if (bsp_io_expander_read((uint16_t)(1u << pin), &level) != ESP_OK) return -1;
    return (level & (1u << pin)) ? 1 : 0;
}

esp_err_t bsp_io_expander_set(uint16_t pin, int level) {
    if (pin >= 16) return ESP_ERR_INVALID_ARG;
    const uint16_t mask = (uint16_t)(1u << pin);
    return bsp_io_expander_set_output(mask, level ? mask : 0);
}

bool bsp_io_expander_charging(void) {
    int level = bsp_io_expander_get(BSP_XIO_CHRG);
    return level == 0;   // CHRG 低有效；读失败时按"未充电"处理
}
