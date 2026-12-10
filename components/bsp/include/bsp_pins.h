// components/bsp/include/bsp_pins.h
// 板级引脚与参数的【单一事实来源】。换板/改硬件只需改这一个文件。
// 当前目标板：正点原子 ATK-DNESP32S3-BOX2（ESP32-S3R8 + ES8389 + 8 位并口屏）。
// 原理图：ESP32_B2_SCH.PDF（Rev V1.0）。
#pragma once

#include "driver/gpio.h"
#include "driver/i2c_types.h"
#include "driver/i2s_types.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "hal/adc_types.h"

// ============================================================================
// 主控与存储
// ============================================================================
// ESP32-S3R8：封装内 8 MB Octal PSRAM（GPIO33-37 专用）；外挂 U5 = BY25Q128ESSIG（16 MB Flash）。
// PSRAM 已在 sdkconfig.defaults 启用（Octal / 80MHz / USE_MALLOC），大块申请落到 PSRAM，
// 小于 16 KiB 的仍优先内部 SRAM，并给 DMA/任务栈保留 32 KiB 内部池。
#define BSP_FLASH_SIZE_MB    16

// ============================================================================
// 显示：ST7789，240x320，8 位 8080 并口（i80）
//
// 与旧版 SPI 屏的差别：数据脚 D0-D7 独立，WR/RD 作写读选通，DC(RS) 区分命令/数据。
// 引脚来自原理图 LCD_D0..D7 / LCD_WR / LCD_RD / LCD_RS / LCD_CS / LCD_BL。
// ============================================================================
#define BSP_LCD_W            240
#define BSP_LCD_H            320

#define BSP_LCD_I80_DC       12          // LCD_RS：0=命令 1=数据
#define BSP_LCD_I80_WR       11          // LCD_WR：写选通
#define BSP_LCD_I80_RD       10          // LCD_RD：读选通（本工程只写不读）
#define BSP_LCD_I80_CS       14          // LCD_CS
// -1 = 复位脚未接 MCU，由 esp_lcd_panel_reset() 走 SWRESET 软复位。
#define BSP_LCD_RST          (-1)
#define BSP_LCD_BL           21          // 背光，LEDC PWM 调光（与 bootloader 早期拉低一致）

// D0..D7，顺序必须与原理图一致，否则颜色位序错乱。
#define BSP_LCD_D0           13
#define BSP_LCD_D1           9
#define BSP_LCD_D2           8
#define BSP_LCD_D3           7
#define BSP_LCD_D4           6
#define BSP_LCD_D5           5
#define BSP_LCD_D6           4
#define BSP_LCD_D7           3

// 20MHz 是这块 8 位并口屏的原厂例程速率；再高会出现雪花/撕裂。
#define BSP_LCD_PCLK_HZ      (20 * 1000 * 1000)
#define BSP_LCD_CMD_BITS     8
#define BSP_LCD_PARAM_BITS   8
// i80 DMA 突发与传输队列：64 字节突发 + 7 层队列是原厂验证过的组合。
#define BSP_LCD_DMA_BURST    64
#define BSP_LCD_QUEUE_DEPTH  7
// 原厂例程无条件发送 0x21 INVON，若换屏后画面呈负片改成 0。
#define BSP_LCD_INVERT_COLOR 1

// 背光 LEDC 参数
#define BSP_BL_LEDC_TIMER    LEDC_TIMER_0
#define BSP_BL_LEDC_MODE     LEDC_LOW_SPEED_MODE
#define BSP_BL_LEDC_CHANNEL  LEDC_CHANNEL_0
#define BSP_BL_LEDC_RES      LEDC_TIMER_10_BIT
#define BSP_BL_LEDC_FREQ_HZ  20000       // 20kHz：移出人耳可听范围

// ============================================================================
// 按键：4 个实体键，全部接在 XL9555 或 GPIO 直连，**无 ADC 分压**。
//
//   KEY_R(右)  直连 GPIO0，低电平有效
//   KEY_L(左)  XL9555 IO1_5，低电平有效
//   KEY_M(中)  XL9555 IO1_7，高电平有效（硬件上拉/下拉与 L 相反）
//   KEY_Q(返回) XL9555 IO1_6，低电平有效
//
// 底层 bsp_button_read_mv() 直接返回按钮编号（0=UP/左, 1=DOWN/右, 2=OK/中, 3=BACK/Q），
// 松开时返回 BSP_BTN_IDLE（哨兵值 255，不落在任何有效编号范围内）。
// 历史上用 ADC 分压伪装成电压分档的方案已经移除。
// ============================================================================
#define BSP_BTN_GPIO_DOWN    0           // KEY_R
#define BSP_BTN_COUNT        4
#define BSP_BTN_UP           0           // KEY_L
#define BSP_BTN_DOWN         1           // KEY_R
#define BSP_BTN_OK           2           // KEY_M
#define BSP_BTN_BACK         3           // KEY_Q
#define BSP_BTN_IDLE         255         // 哨兵值：无按键按下

// ============================================================================
// I2C：ES8389(音频 codec)、XL9555(IO 扩展)、AHT20/SC7A20H 共用一条总线
// ============================================================================
#define BSP_I2C_PORT         I2C_NUM_0
#define BSP_I2C_SDA          48
#define BSP_I2C_SCL          47
#define BSP_I2C_SPEED_HZ     (400 * 1000)

#define BSP_I2C_ES8389_ADDR  0x10        // 原理图标注的 7 位地址（8 位形式 0x20）
#define BSP_I2C_XL9555_ADDR  0x20        // 7 位地址（A0/A1/A2 全接地）
#define BSP_I2C_AHT20_ADDR   0x38
#define BSP_I2C_SC7A20H_ADDR 0x19

// ============================================================================
// XL9555 IO 扩展器：按键、功放使能、电源保持、充电控制都在这里
//
// 上电后必须立刻把 SYS_POW 拉高，否则松开 KEY_M 后整机断电。
// ============================================================================
#define BSP_XIO_SYS_POW      10          // 输出，1=保持整机供电
#define BSP_XIO_3V3A_EN      13          // 输出，1=模拟 3.3V（codec/功放）
#define BSP_XIO_EN_4G        12          // 输出，1=使能 4G 供电（本板用于电池采样通路）
#define BSP_XIO_SPK_EN       9           // 输出，1=功放使能
#define BSP_XIO_USB_SEL      8           // 输出，1=USB 走 S3
#define BSP_XIO_VBUS_EN      11          // 输出，0=关闭 VBUS 输出
#define BSP_XIO_CHG_CTRL     14          // 输出，充电电流/采样控制
#define BSP_XIO_CHRG         15          // 输入，低=充电中
#define BSP_XIO_KEY_L        5           // 输入，低有效
#define BSP_XIO_KEY_Q        6           // 输入，低有效（返回键）
#define BSP_XIO_KEY_M        7           // 输入，高有效
#define BSP_XIO_IO_SBU1      4
#define BSP_XIO_IO_SBU2      3

// 方向掩码：1=输入，0=输出（与 esp_io_expander 的 IO_EXPANDER_PIN_DIR 语义一致）。
// 输出 = {3,4,8..13}；输入 = {0,1,2,5,6,7,14,15}。
#define BSP_XIO_OUTPUT_MASK  0x3F18
#define BSP_XIO_INPUT_MASK   0xC0E7

// ============================================================================
// 音频：ES8389，I2S 全双工（同端口一 tx 一 rx，共用 MCLK/BCLK/WS）
// ============================================================================
#define BSP_I2S_PORT         I2S_NUM_0
#define BSP_I2S_MCLK         38
#define BSP_I2S_BCLK         40
#define BSP_I2S_WS           42
#define BSP_I2S_DOUT         41          // 播放：MCU → codec
#define BSP_I2S_DIN          39          // 录音：codec → MCU
// 功放使能在 XL9555 上，不走 GPIO；由 bsp_io_expander 统一置高。
#define BSP_I2S_PA_CTRL      (-1)

// ============================================================================
// 电池：BAT_VSEN 分压 → ADC1_CH0(GPIO1)
//
// 注意：该板要读到电池电压，必须先使能 4G 供电（BSP_XIO_EN_4G=1）。
// R19=43K / R22=82K 分压，采样点 = VBAT × 82/(43+82)。
// ============================================================================
#define BSP_BAT_ADC_UNIT     ADC_UNIT_1
#define BSP_BAT_ADC_CHANNEL  ADC_CHANNEL_0    // GPIO1
#define BSP_BAT_DIVIDER      1.5244f          // (43+82)/82
