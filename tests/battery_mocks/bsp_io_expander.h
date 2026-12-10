#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
esp_err_t bsp_io_expander_init(void);
bool bsp_io_expander_ready(void);
esp_err_t bsp_io_expander_set_output(uint16_t mask, uint16_t level);
esp_err_t bsp_io_expander_set_input(uint16_t mask);
esp_err_t bsp_io_expander_read(uint16_t mask, uint16_t *level);
int bsp_io_expander_get(uint16_t pin);
esp_err_t bsp_io_expander_set(uint16_t pin, int level);
bool bsp_io_expander_charging(void);
