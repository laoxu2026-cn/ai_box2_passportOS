"""Exercise the production BSP button reader: KEY_R on GPIO0, KEY_L/KEY_M on XL9555."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = re.sub(r'^#include .*$', '', (ROOT / 'components/bsp/src/bsp_button.c').read_text(), flags=re.M)
pins = (ROOT / 'components/bsp/include/bsp_pins.h').read_text()
pin_defines = '\n'.join(re.search(r'^#define[ \t]+' + name + r'[ \t]+[^\n]+', pins, flags=re.M).group(0)
                        for name in ('BSP_BTN_COUNT', 'BSP_BTN_IDLE', 'BSP_BTN_GPIO_DOWN',
                                     'BSP_XIO_KEY_L', 'BSP_XIO_KEY_Q', 'BSP_XIO_KEY_M')) + '\n'
prelude = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
typedef int bsp_btn_t;
typedef int bsp_btn_ev_t;
enum { BSP_BTN_UP = 0, BSP_BTN_DOWN = 1, BSP_BTN_OK = 2, BSP_BTN_BACK = 3 };
typedef void (*bsp_btn_cb_t)(bsp_btn_t, bsp_btn_ev_t, void *);
typedef int gpio_num_t;
typedef enum { GPIO_MODE_INPUT = 1 } gpio_mode_t;
typedef enum { GPIO_PULLUP_DISABLE = 0, GPIO_PULLUP_ENABLE = 1 } gpio_pullup_t;
typedef enum { GPIO_PULLDOWN_DISABLE = 0, GPIO_PULLDOWN_ENABLE = 1 } gpio_pulldown_t;
typedef enum { GPIO_INTR_DISABLE = 0 } gpio_int_type_t;
typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
} gpio_config_t;
static int gpio_level = 1;
static int gpio_config_calls, xio_init_calls, xio_read_calls;
static esp_err_t xio_init_error, xio_read_error;
static uint16_t xio_level = 0xFFFF, xio_read_mask;
static int64_t now_us = 1000000;
static esp_err_t gpio_config(const gpio_config_t *cfg) {
    ++gpio_config_calls;
    assert(cfg->pin_bit_mask == (1ULL << BSP_BTN_GPIO_DOWN));
    assert(cfg->mode == GPIO_MODE_INPUT && cfg->pull_up_en == GPIO_PULLUP_ENABLE);
    assert(cfg->pull_down_en == GPIO_PULLDOWN_DISABLE && cfg->intr_type == GPIO_INTR_DISABLE);
    return ESP_OK;
}
static int gpio_get_level(gpio_num_t pin) { assert(pin == BSP_BTN_GPIO_DOWN); return gpio_level; }
static int64_t esp_timer_get_time(void) { return now_us; }
static esp_err_t bsp_io_expander_init(void) { ++xio_init_calls; return xio_init_error; }
static esp_err_t bsp_io_expander_read(uint16_t mask, uint16_t *level) {
    ++xio_read_calls; xio_read_mask = mask;
    if (xio_read_error) return xio_read_error;
    *level = xio_level; return ESP_OK;
}
'''
checks = r'''
static const uint16_t XIO_IDLE = (1u << BSP_XIO_KEY_L) | (1u << BSP_XIO_KEY_Q);  // M 高有效，松开时为 0
static void reset_io(void) {
    gpio_level = 1; xio_level = XIO_IDLE;
    xio_init_error = ESP_OK; xio_read_error = ESP_OK;
    gpio_config_calls = xio_init_calls = xio_read_calls = 0;
    now_us += 10000000;   // keep time monotonic across the glitch window
}
int main(void) {
    reset_io();
    assert(bsp_button_init(NULL, NULL) == ESP_OK);
    assert(gpio_config_calls == 1 && xio_init_calls == 1);

    // KEY_R (GPIO0) 低有效 -> DOWN
    gpio_level = 0; xio_level = XIO_IDLE;
    assert(bsp_button_read_mv() == BSP_BTN_DOWN);
    // KEY_L 低有效 -> UP
    gpio_level = 1; xio_level = (uint16_t)(XIO_IDLE & ~(1u << BSP_XIO_KEY_L));
    assert(bsp_button_read_mv() == BSP_BTN_UP);
    // KEY_Q 低有效 -> BACK
    xio_level = (uint16_t)(XIO_IDLE & ~(1u << BSP_XIO_KEY_Q));
    assert(bsp_button_read_mv() == BSP_BTN_BACK);
    // KEY_M 高有效 -> OK（极性与 KEY_L/KEY_Q 相反）
    xio_level = (uint16_t)(XIO_IDLE | (1u << BSP_XIO_KEY_M));
    assert(bsp_button_read_mv() == BSP_BTN_OK);
    // 全松开 -> IDLE
    xio_level = XIO_IDLE;
    assert(bsp_button_read_mv() == BSP_BTN_IDLE);
    // 多键同按：UP 优先；一次读涵盖 L/Q/M 三位
    xio_level = (uint16_t)((1u << BSP_XIO_KEY_Q) | (1u << BSP_XIO_KEY_M));
    assert(bsp_button_read_mv() == BSP_BTN_UP);
    assert(xio_read_mask == (uint16_t)((1u << BSP_XIO_KEY_L) | (1u << BSP_XIO_KEY_Q) | (1u << BSP_XIO_KEY_M)));

    // 面板上下电屏蔽窗口内不误报，窗口结束后恢复
    gpio_level = 0; xio_level = XIO_IDLE;
    bsp_button_suppress_panel_glitch();
    assert(bsp_button_read_mv() == BSP_BTN_IDLE);
    now_us += BSP_BTN_PANEL_GLITCH_US - 1;
    assert(bsp_button_read_mv() == BSP_BTN_IDLE);
    now_us += 2;
    assert(bsp_button_read_mv() == BSP_BTN_DOWN);

    // 扩展器读失败不得产生幻按
    gpio_level = 1; xio_read_error = ESP_FAIL;
    assert(bsp_button_read_mv() == BSP_BTN_IDLE);
    xio_read_error = ESP_OK;

    // 扩展器初始化失败会暴露错误，但 KEY_R 仍可用
    reset_io(); xio_init_error = ESP_FAIL;
    assert(bsp_button_init(NULL, NULL) == ESP_FAIL);
    assert(gpio_config_calls == 1 && xio_init_calls == 1);
    gpio_level = 0;
    assert(bsp_button_read_mv() == BSP_BTN_DOWN);
    gpio_level = 1;
    assert(bsp_button_read_mv() == BSP_BTN_IDLE);

    puts("BSP button: GPIO0 + XL9555 polarity, Q/BACK, priority, glitch window, faults PASS");
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='passport-bsp-button-') as directory:
    directory = Path(directory)
    test = directory / 'test.c'
    test.write_text(pin_defines + prelude + source + checks)
    exe = directory / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-variable',
                    '-fsanitize=address,undefined', '-g', str(test), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
