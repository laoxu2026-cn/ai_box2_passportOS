#include "launcher/power.h"

#include "launcher/app_registry.h"
#include "launcher/battery_guard.h"
#include "launcher/system_overlay.h"
#include "apps/reminders/reminder_service.h"
#include "ui_sfx.h"
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_io_expander.h"
#include "bsp_pins.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>

namespace {

constexpr char kTag[] = "power";
bool s_hold_hint;
// Battery warning beep; retried each 10 s gauge poll while an audio app or
// switch blocks it, then dropped so it cannot hold the shared alarm slot.
uint8_t s_beep_polls;

// 这块板没有"按键唤醒深度睡眠"的设计：开机是 KEY_M 长按经硬件锁存 SYS_POW 上电，
// 关机由固件把 SYS_POW 拉低切断整机电源。因此休眠路径改为硬断电。
[[noreturn]] void hardware_power_off() {
    if (bsp_io_expander_ready()) {
        // 原厂关机时序(电池供电)：先把 CHG_CTRL 拉低断开充电/电池通路，
        // 再切 SYS_POW；只切 SYS_POW 在电池供电下可能掉不干净。
        // USB 充电中不做这一步，保证退化为深度睡眠时仍可继续充电。
        if (!bsp_io_expander_charging()) {
            bsp_io_expander_set_output((uint16_t)(1u << BSP_XIO_CHG_CTRL), 0);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        bsp_io_expander_set(BSP_XIO_SYS_POW, 0);
        // 电池供电时此刻已经断电，不会执行到这里；下面只是兜底。
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    // 经由 USB 供电时 SYS_POW 切不断主电源，退化为深度睡眠。
    esp_deep_sleep_start();
}

void show_notice(const char *text, uint32_t ms) {
    if (bsp_lvgl_lock(500)) {
        app_registry_wake_for_notice();
        bsp_lvgl_unlock();
    }
    system_overlay_show(text, ms);
}

}  // namespace

void power_boot_check(void) {
    // 尽早拉起 SYS_POW：从按下 KEY_M 到固件接管之间由硬件锁存供电，
    // 一旦这里失败，松开按键整机就会断电。
    if (bsp_io_expander_init() != ESP_OK) {
        ESP_LOGE(kTag, "上电保持失败：XL9555 未就绪，松开按键可能直接断电");
    }
}

void power_off(const char *message) {
    ESP_LOGW(kTag, "Power off: %s", message ? message : "(silent)");
    bsp_audio_set_master_volume(0);
    // Alarms ignore master volume; stop any ringing before shutting down.
    reminders::dismiss_for_navigation();
    ui_sfx_cancel_alarm();
    if (message) {
        show_notice(message, 0);
        vTaskDelay(pdMS_TO_TICKS(1800));
    }
    esp_wifi_stop();
    // Keep the LVGL lock: nothing may flush to the panel after SLPIN.
    bsp_lvgl_lock(1000);
    bsp_display_backlight(0);
    bsp_display_power(false);
    bsp_audio_prepare_sleep();
    hardware_power_off();
}

bool power_battery_tick(void) {
    static battery_guard_t guard;
    if (s_beep_polls) {
        // Done (or refused) on a later poll after the request; give up after 3.
        if (app_registry_sound_notice()) s_beep_polls = 0;
        else if (!--s_beep_polls && !reminders::alarm_active()) ui_sfx_cancel_alarm();
    }
    const int soc = bsp_battery_soc();
    switch (battery_guard_step(&guard, soc, bsp_battery_mv())) {
        case BATTERY_WARN:
        case BATTERY_CRITICAL: {
            const bool critical = soc <= BATTERY_CRITICAL_SOC;
            ESP_LOGW(kTag, "Low battery: %d%%", soc);
            // Session-only dimming; the saved brightness returns after a charge and reboot.
            bsp_display_set_master_brightness(battery_brightness(soc, bsp_display_get_master_brightness()));
            show_notice(critical ? "电量低于 5%\n即将自动关机，请立即充电"
                                 : "电量低于 10%\n已调暗屏幕，请尽快充电", 4000);
            // Request now; later polls collect completion (or retry a stale one).
            s_beep_polls = 3;
            app_registry_sound_notice();
            return false;
        }
        case BATTERY_SHUTDOWN:
            ESP_LOGW(kTag, "Battery empty: %d%% %dmV", soc, bsp_battery_mv());
            return true;
        default:
            return false;
    }
}

void power_hold(uint8_t stage) {
    switch (stage) {
        case 0:
            if (s_hold_hint) system_overlay_hide();
            s_hold_hint = false;
            break;
        case 1:
            s_hold_hint = true;
            show_notice("继续按住关机\n松开取消", 0);
            break;
        case 2:
            power_off("已关机\n长按中键开机");
        default:
            power_off("电量耗尽，已关机\n充电后长按中键开机");
    }
}
