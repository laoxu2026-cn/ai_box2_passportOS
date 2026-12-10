// Power off, low battery and wake from power off.
//
// 本板没有电源开关：开机是 KEY_M 长按经 XL9555 的 SYS_POW 锁存上电，
// 关机由固件把 SYS_POW 拉低切断整机电源（USB 供电时退化为深度睡眠）。
// 按键不共用一路 ADC：右=GPIO0，左/中/返=XL9555 IO1_5/IO1_7/IO1_6。
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// First call in app_main. 上电后立刻接管 SYS_POW 供电保持（KEY_M 松开前必须完成），
// 否则松手即断电。
void power_boot_check(void);

// Show message (NULL: none), stop Wi-Fi and the panel, wait for UP to be released and
// enter deep sleep. Never returns.
void power_off(const char *message) __attribute__((noreturn));

// After each battery poll: warns once at 10 % (wakes the screen, dims it to
// 60 %). Returns true when the battery is empty; the caller then powers off
// from a task with a large enough stack (power_hold(3)).
bool power_battery_tick(void);

// Long OK hold from the button task: 0 released, 1 keep holding, 2 power off;
// 3 is the empty-battery power off.
void power_hold(uint8_t stage);

#ifdef __cplusplus
}
#endif
