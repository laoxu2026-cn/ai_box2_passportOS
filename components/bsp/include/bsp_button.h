// components/bsp/include/bsp_button.h
// 四键：右=GPIO0 直连，左/中/返=XL9555 扩展器。引脚与极性见 bsp_pins.h。
// 无 ADC 分压：底层直接返回按钮编号，不再伪装成电压值。
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// 按键索引。数量用 bsp_pins.h 的 BSP_BTN_COUNT(硬件属性,归引脚表管),
// 这里不再定义尾项计数,避免出现 BSP_BTN_COUNT / BSP_BTN_COUNT_ 两个近似名字。
typedef enum {
    BSP_BTN_UP = 0,      // KEY_L（XL9555 IO1_5）低有效
    BSP_BTN_DOWN,        // KEY_R（GPIO0）低有效
    BSP_BTN_OK,          // KEY_M（XL9555 IO1_7）高有效
    BSP_BTN_BACK,        // KEY_Q（XL9555 IO1_6）低有效
} bsp_btn_t;

typedef enum {
    BSP_BTN_PRESS = 0,   // 按下瞬间(低延迟,适合游戏类即时响应)
    BSP_BTN_RELEASE,     // 抬起瞬间(Push-to-Talk 的"松开结束"依赖它)
    BSP_BTN_CLICK,       // 单击(按下并抬起)
    BSP_BTN_DOUBLE,      // 双击
    BSP_BTN_LONG,        // 长按(达到阈值瞬间;UP 键 0.5s 判定 = 说话开始)
    BSP_BTN_LONG_UP,     // 长按超时后松开(长按态不再报 RELEASE;UP 键"说话结束")
} bsp_btn_ev_t;

// 按键事件回调。运行于 button 组件的定时器任务,勿在其中阻塞或做重活。
typedef void (*bsp_btn_cb_t)(bsp_btn_t btn, bsp_btn_ev_t ev, void *user);

// 初始化按键硬件。手势识别由 main.cc 的 button_task 轮询完成，
// 因此 cb/user 目前不使用，保留参数是为了不改上层调用点。
esp_err_t bsp_button_init(bsp_btn_cb_t cb, void *user);

// 读当前按键，直接返回 bsp_btn_t 枚举值（0..BSP_BTN_COUNT-1）：
//   0=UP/左, 1=DOWN/右, 2=OK/中, 3=BACK/返回。
// 松开返回 bsp_pins.h 中定义的 BSP_BTN_IDLE（哨兵值 255）。
// 函数名保留 _mv 后缀只是为了不改上层调用点（历史名），
// 实际上已不再返回毫伏读数。
int bsp_button_read_mv(void);

// 面板上下电瞬态抑制：窗口内一律返回"松开"，避免面板活动被误判成按压。
void bsp_button_suppress_panel_glitch(void);

#ifdef __cplusplus
}
#endif
