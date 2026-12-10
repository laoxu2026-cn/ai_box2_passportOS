// components/bsp/src/bsp_button.c
// 本板按键全部走 GPIO 直连或 XL9555 IO 扩展，**无 ADC 分压**：
//   KEY_R(右/DOWN) → GPIO0，低有效
//   KEY_L(左/UP)   → XL9555 IO1_5，低有效
//   KEY_M(中/OK)   → XL9555 IO1_7，高有效（硬件上拉/下拉与 L/Q 相反）
//   KEY_Q(返回)    → XL9555 IO1_6，低有效
//
// 本层只做"读取当前按键"，手势状态机在 main.cc 的 button_task 里。
// 返回值：BSP_BTN_UP/DOWN/OK/BACK（0..3）或 BSP_BTN_IDLE（255）。
// 多键同按时按 UP → BACK → OK → DOWN 优先级返回第一个。
#include "bsp_button.h"

#include <stdbool.h>

#include "bsp_io_expander.h"
#include "bsp_pins.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "bsp_btn";

// 面板上下电时按键读数不可信的窗口（与旧方案一致，仅作保护）。
#define BSP_BTN_PANEL_GLITCH_US (600 * 1000)

static volatile int64_t s_ignore_until_us = 0;
static bool             s_gpio_ready = false;
static bool             s_xio_ready = false;

esp_err_t bsp_button_init(bsp_btn_cb_t cb, void *user) {
    (void)cb;
    (void)user;

    // KEY_R 直连 GPIO0，低电平有效（外部已有上拉，这里再开内部上拉兜底）。
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BSP_BTN_GPIO_DOWN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t e = gpio_config(&io);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "KEY_R(GPIO%d) 配置失败 (%s)", BSP_BTN_GPIO_DOWN, esp_err_to_name(e));
        return e;
    }
    s_gpio_ready = true;

    // KEY_L / KEY_M / KEY_Q 挂在扩展器上；扩展器同时负责 SYS_POW，失败即整机不可用。
    e = bsp_io_expander_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "XL9555 不可用，左/中/返回键将无响应");
        s_xio_ready = false;
        return e;
    }
    s_xio_ready = true;

    ESP_LOGI(TAG, "按键就绪：右=GPIO%d，左/中/返=XL9555 IO1_5/IO1_7/IO1_6", BSP_BTN_GPIO_DOWN);
    return ESP_OK;
}

void bsp_button_suppress_panel_glitch(void) {
    s_ignore_until_us = esp_timer_get_time() + BSP_BTN_PANEL_GLITCH_US;
}

// 返回按钮编号 BSP_BTN_UP/BACK/OK/DOWN（0..3），松开返回 BSP_BTN_IDLE。
// 优先级：UP > BACK > OK > DOWN（多键同按时先返回优先级高的）。
int bsp_button_read_mv(void) {
    if (esp_timer_get_time() < s_ignore_until_us) return BSP_BTN_IDLE;

    // 先读扩展器上的三个键（一次 I2C 读 3 bit）。
    bool left = false, mid = false, back = false;
    uint16_t xio_level = 0;          // 原始 XL9555 电平（仅调试打印）
    static int s_last_return = -2;   // -2 = 未初始化，用于只在变化时打一行
    if (s_xio_ready) {
        const uint16_t mask = (1u << BSP_XIO_KEY_L) | (1u << BSP_XIO_KEY_Q) | (1u << BSP_XIO_KEY_M);
        if (bsp_io_expander_read(mask, &xio_level) == ESP_OK) {
            // KEY_L/KEY_Q 低有效，KEY_M 高有效（硬件上下拉不同）。
            left = ((xio_level >> BSP_XIO_KEY_L) & 1u) == 0;
            back = ((xio_level >> BSP_XIO_KEY_Q) & 1u) == 0;
            mid  = ((xio_level >> BSP_XIO_KEY_M) & 1u) != 0;
        }
    }

    // 再读 GPIO0 直连的 KEY_R（低有效）。
    const bool right = s_gpio_ready && gpio_get_level((gpio_num_t)BSP_BTN_GPIO_DOWN) == 0;

    // 按优先级返回。
    int result = BSP_BTN_IDLE;
    if (left)       result = BSP_BTN_UP;
    else if (back)  result = BSP_BTN_BACK;
    else if (mid)   result = BSP_BTN_OK;
    else if (right) result = BSP_BTN_DOWN;

    if (result != s_last_return) {
        ESP_LOGI(TAG, "btn read: xio=0x%04X L=%d Q=%d M=%d gpio0=%d -> %s",
                 xio_level,
                 left, back, mid, right,
                 result == BSP_BTN_IDLE ? "IDLE" :
                 result == BSP_BTN_UP   ? "UP" :
                 result == BSP_BTN_BACK ? "BACK" :
                 result == BSP_BTN_OK   ? "OK" : "DOWN");
        s_last_return = result;
    }

    return result;
}
