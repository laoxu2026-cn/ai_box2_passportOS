// components/bsp/src/bsp_audio.c
// 音频链路：ES8389 + I2S 全双工。
// codec 参数对齐正点原子 ATK-DNESP32S3-BOX2 原厂例程（xiaozhi-esp32 audio/codecs/es8389_audio_codec.cc）。
#include "bsp_audio.h"
#include "bsp_audio_volume.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8389_codec.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdatomic.h>

static const char *TAG = "bsp_audio";

static esp_codec_dev_handle_t s_dev_in;   // 录音：按 BOX2 原厂配置读单声道
static esp_codec_dev_handle_t s_dev_out;  // 播放：单声道写左（原厂同款 channel=1）
static i2s_chan_handle_t      s_tx, s_rx;
static const audio_codec_ctrl_if_t *s_ctrl;
static const audio_codec_data_if_t *s_data;
static const audio_codec_if_t *s_codec;
static const audio_codec_gpio_if_t *s_gpio;
static bool s_tx_primed, s_rx_primed;
// 记录当前已打开的格式,用于判断"要不要 close 重开"(见头文件里的坑说明)。
static uint32_t s_hz;
static uint8_t  s_bits, s_ch;
static bool     s_opened;
typedef enum { AUDIO_DUPLEX, AUDIO_CAPTURE, AUDIO_PLAYBACK, AUDIO_FEEDBACK } audio_profile_t;
static audio_profile_t s_profile;
static uint8_t  s_requested_volume = 100;
static bool s_feedback_owner;
static uint8_t s_before_feedback_volume;
// Timer/reminder alerts use a fixed level, even when master volume is 0.
static bool s_alert_volume;
static atomic_uchar s_master_volume = 80;

// Settings can change volume while short feedback opens/closes the codec.
// Serialize control operations; capture and playback remain full duplex.
static StaticSemaphore_t s_control_storage;
static SemaphoreHandle_t s_control_mutex;
static portMUX_TYPE s_control_init_lock = portMUX_INITIALIZER_UNLOCKED;
static void control_lock(void) {
    taskENTER_CRITICAL(&s_control_init_lock);
    if (!s_control_mutex) s_control_mutex = xSemaphoreCreateRecursiveMutexStatic(&s_control_storage);
    taskEXIT_CRITICAL(&s_control_init_lock);
    xSemaphoreTakeRecursive(s_control_mutex, portMAX_DELAY);
}
static void control_unlock(void) { xSemaphoreGiveRecursive(s_control_mutex); }

static esp_err_t i2s_profile_init(audio_profile_t profile) {
    const bool tx = profile != AUDIO_CAPTURE;
    const bool rx = profile == AUDIO_CAPTURE || profile == AUDIO_DUPLEX;
    const bool compact = profile == AUDIO_CAPTURE || profile == AUDIO_FEEDBACK;
    i2s_chan_config_t chan = {
        .id = BSP_I2S_PORT,
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = compact ? 4 : 6,
        .dma_frame_num = compact ? 160 : 240,
        // Capture: 40 ms at 16 kHz. Playback retains the existing 6*240 ring.
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    esp_err_t e = i2s_new_channel(&chan, tx ? &s_tx : NULL, rx ? &s_rx : NULL);
    if (e != ESP_OK) { ESP_LOGE(TAG, "i2s_new_channel 失败: %s", esp_err_to_name(e)); return e; }

    // 初始速率对齐 xiaozhi-esp32 原厂 CreateDuplexChannels（output_sample_rate_=24k）；
    // 实际速率仍由 esp_codec_dev_open() 按需重配。
    i2s_std_config_t std = {
        .clk_cfg = {
            .sample_rate_hz = 24000,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_STEREO,
            .slot_mask = I2S_STD_SLOT_BOTH,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false,
        },
        .gpio_cfg = {
            .mclk = BSP_I2S_MCLK, .bclk = BSP_I2S_BCLK, .ws = BSP_I2S_WS,
            .dout = tx ? BSP_I2S_DOUT : I2S_GPIO_UNUSED,
            .din = rx ? BSP_I2S_DIN : I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    if (s_tx && (e = i2s_channel_init_std_mode(s_tx, &std)) != ESP_OK) {
        ESP_LOGE(TAG, "i2s tx 初始化失败: %s", esp_err_to_name(e)); return e;
    }
    if (s_rx && (e = i2s_channel_init_std_mode(s_rx, &std)) != ESP_OK) {
        ESP_LOGE(TAG, "i2s rx 初始化失败: %s", esp_err_to_name(e)); return e;
    }
    // esp_codec_dev_open 内部重配前会先 i2s_channel_disable,而 disable 要求通道处于
    // RUNNING;刚 init 的通道是 READY,会打一条 "channel has not been enabled yet" 错误日志。
    // 这里先 enable 一次让那次 disable 合法(此时 codec 未配,不出声)。
    if (s_tx) {
        e = i2s_channel_enable(s_tx);
        if (e != ESP_OK) return e;
        s_tx_primed = true;
    }
    if (s_rx) {
        e = i2s_channel_enable(s_rx);
        if (e != ESP_OK) return e;
        s_rx_primed = true;
    }
    return ESP_OK;
}

static bool codec_responds(uint8_t addr) {
    if (i2c_master_probe(bsp_i2c_bus(), addr, 50) != ESP_OK) return false;
    // Verify a standalone write, like the codec driver uses, not a combined
    // register read. Sending only the register pointer leaves its value intact.
    i2c_master_dev_handle_t dev;
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(bsp_i2c_bus(), &cfg, &dev) != ESP_OK) return false;
    const uint8_t reg = 0x00;
    bool ok = i2c_master_transmit(dev, &reg, sizeof(reg), 50) == ESP_OK;
    i2c_master_bus_rm_device(dev);
    return ok;
}

static esp_err_t audio_init(audio_profile_t profile) {
    if (s_dev_in || s_dev_out) return s_profile == profile ? ESP_OK : ESP_ERR_INVALID_STATE;
    s_profile = profile;

    esp_err_t e = bsp_i2c_init();
    if (e != ESP_OK) return e;

    if ((e = i2s_profile_init(profile)) != ESP_OK) {
        bsp_audio_deinit();
        return e;
    }

    s_data = audio_codec_new_i2s_data(&(audio_codec_i2s_cfg_t){
        .port = BSP_I2S_PORT, .tx_handle = s_tx, .rx_handle = s_rx,
    });
    if (!s_data) { ESP_LOGE(TAG, "I2S 数据口创建失败"); bsp_audio_deinit(); return ESP_FAIL; }

    s_gpio = audio_codec_new_gpio();
    if (!s_gpio) { bsp_audio_deinit(); return ESP_ERR_NO_MEM; }

    es8389_codec_cfg_t codec_cfg = {
        .gpio_if     = s_gpio,
        .codec_mode  = s_tx && s_rx ? ESP_CODEC_DEV_WORK_MODE_BOTH :
                       s_tx ? ESP_CODEC_DEV_WORK_MODE_DAC : ESP_CODEC_DEV_WORK_MODE_ADC,
        .pa_pin      = BSP_I2S_PA_CTRL,   // -1：功放使能在 XL9555 上，不走 GPIO
        .pa_reverted = false,
        .master_mode = false,             // MCU I2S 为 master，codec 为 slave
        .use_mclk    = true,
        .digital_mic = false,             // 模拟差分麦克风（非数字麦）
        .invert_mclk = false,
        .invert_sclk = false,
        .hw_gain     = { .pa_voltage = 5.0f, .codec_dac_voltage = 3.3f },
        // BOX2 原厂 xiaozhi-esp32 用默认 no_dac_ref=false（开启 ADC 内部参考）。
        // C3 passport 遗留的 no_dac_ref=true 会关掉 0xF0 bit3 内部参考，在 BOX2
        // 上会让 ADC 采到纯静音。
        .no_dac_ref  = false,
        .mclk_div    = 256,
    };
    static const uint8_t addrs[] = {BSP_I2C_ES8389_ADDR, 0x12};
    for (int attempt = 0; attempt < 10 && !s_codec; ++attempt) {
        for (size_t i = 0; i < sizeof(addrs) && !s_codec; ++i) {
            const uint8_t addr = addrs[i];
            if (!codec_responds(addr)) continue;
            s_ctrl = audio_codec_new_i2c_ctrl(&(audio_codec_i2c_cfg_t){
                .port = BSP_I2C_PORT,
                .addr = addr << 1,  // 8-bit address expected by esp_codec_dev
                .bus_handle = bsp_i2c_bus(),
            });
            if (!s_ctrl) {
                bsp_audio_deinit();
                return ESP_FAIL;
            }
            codec_cfg.ctrl_if = s_ctrl;
            s_codec = es8389_codec_new(&codec_cfg);
            if (s_codec) {
                ESP_LOGI(TAG, "ES8389 I2C address 0x%02X", addr);
            } else {
                audio_codec_delete_ctrl_if(s_ctrl);
                s_ctrl = NULL;
            }
        }
        if (!s_codec) vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (!s_codec) {
        ESP_LOGE(TAG, "es8389_codec_new 失败 —— 总线扫描结果：");
        bsp_i2c_scan();
        bsp_audio_deinit();
        return ESP_FAIL;
    }

    // 录音/播放拆成两个 esp_codec_dev（共享同一 codec 与 I2S data 接口）：
    // 与 xiaozhi-esp32 原厂 es8389_audio_codec.cc 完全一致——原厂同样是
    // input_dev_/output_dev_ 两个设备共享 codec_if/data_if，且两侧都
    // esp_codec_set_disable_when_closed(false)。
    if (s_rx) {
        s_dev_in = esp_codec_dev_new(&(esp_codec_dev_cfg_t){
            .dev_type = ESP_CODEC_DEV_TYPE_IN,
            .codec_if = s_codec,
            .data_if  = s_data,
        });
        if (!s_dev_in) { ESP_LOGE(TAG, "esp_codec_dev_new(IN) 失败"); bsp_audio_deinit(); return ESP_FAIL; }
    }
    if (s_tx) {
        s_dev_out = esp_codec_dev_new(&(esp_codec_dev_cfg_t){
            .dev_type = ESP_CODEC_DEV_TYPE_OUT,
            .codec_if = s_codec,
            .data_if  = s_data,
        });
        if (!s_dev_out) { ESP_LOGE(TAG, "esp_codec_dev_new(OUT) 失败"); bsp_audio_deinit(); return ESP_FAIL; }
    }

    // 对齐 xiaozhi-esp32 原厂：close 时不 disable 共享的 ES8389 codec，
    // 否则一侧 close 会把另一侧正在用的 ADC/DAC 一起断电。
    if (s_dev_in) esp_codec_set_disable_when_closed(s_dev_in, false);
    if (s_dev_out) esp_codec_set_disable_when_closed(s_dev_out, false);

    if (s_tx && bsp_audio_volume_configure(s_dev_out) != 0) {
        ESP_LOGE(TAG, "输出音量曲线配置失败");
        bsp_audio_deinit();
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "ES8389 就绪(80%% 以下保留低噪声曲线, 最高 +6dB)");
    return ESP_OK;
}

esp_err_t bsp_audio_init(void) {
    control_lock();
    esp_err_t result = audio_init(AUDIO_DUPLEX);
    control_unlock();
    return result;
}
esp_err_t bsp_audio_init_capture(void) {
    control_lock();
    esp_err_t result = audio_init(AUDIO_CAPTURE);
    control_unlock();
    return result;
}
esp_err_t bsp_audio_init_playback(void) {
    control_lock();
    esp_err_t result = audio_init(AUDIO_PLAYBACK);
    control_unlock();
    return result;
}
esp_err_t bsp_audio_init_feedback(void) {
    control_lock();
    esp_err_t result = (s_dev_in || s_dev_out) ? ESP_ERR_INVALID_STATE : audio_init(AUDIO_FEEDBACK);
    if (result == ESP_OK) {
        s_before_feedback_volume = s_requested_volume;
        s_feedback_owner = true;
    }
    control_unlock();
    return result;
}

static uint8_t output_volume(void) {
    if (s_alert_volume) return s_requested_volume;
    return bsp_audio_volume_effective(s_requested_volume, s_master_volume);
}

static int apply_volume(void) {
    return bsp_audio_volume_apply(s_dev_out, output_volume(), 100);
}

void bsp_audio_deinit(void) {
    control_lock();
    if (s_dev_in) {
        esp_codec_dev_delete(s_dev_in);
        s_dev_in = NULL;
    }
    if (s_dev_out) {
        esp_codec_dev_delete(s_dev_out);
        s_dev_out = NULL;
    }
    s_opened = false;
    if (s_codec) { audio_codec_delete_codec_if(s_codec); s_codec = NULL; }
    if (s_data) { audio_codec_delete_data_if(s_data); s_data = NULL; }
    if (s_ctrl) { audio_codec_delete_ctrl_if(s_ctrl); s_ctrl = NULL; }
    if (s_gpio) { audio_codec_delete_gpio_if(s_gpio); s_gpio = NULL; }
    // Before the first open, channels are primed by this file, not the data
    // interface. Account for init failures as well as normal recording stops.
    if (s_tx_primed) i2s_channel_disable(s_tx);
    if (s_rx_primed) i2s_channel_disable(s_rx);
    s_tx_primed = s_rx_primed = false;
    if (s_tx) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
    }
    if (s_rx) {
        i2s_del_channel(s_rx);
        s_rx = NULL;
    }
    s_hz = 0; s_bits = 0; s_ch = 0;
    if (s_feedback_owner) {
        s_requested_volume = s_before_feedback_volume;
        s_feedback_owner = false;
        s_alert_volume = false;
    }
    ESP_LOGI(TAG, "audio deinit, heap returned");
    control_unlock();
}

void bsp_audio_prepare_sleep(void) {
    // Do not free objects that an audio worker may still reference. Closing
    // powers down ES8389; keeping the lock prevents a late worker reopening it.
    // The caller immediately enters deep sleep and never returns to normal use.
    control_lock();
    if (s_dev_in) esp_codec_dev_close(s_dev_in);
    if (s_dev_out) esp_codec_dev_close(s_dev_out);
    s_opened = false;
}

static esp_err_t set_format(uint32_t hz, uint8_t bits, uint8_t ch) {
    if (!s_dev_in && !s_dev_out) return ESP_ERR_INVALID_STATE;
    if (s_opened && s_hz == hz && s_bits == bits && s_ch == ch) return ESP_OK;   // 同格式复用

    if (s_opened) {
        if (s_dev_in) esp_codec_dev_close(s_dev_in);
        if (s_dev_out) esp_codec_dev_close(s_dev_out);
        s_opened = false;
        // close 把 I2S 通道退回 READY,而接下来的 open 内部又会 disable 一次 →
        // 会打 "channel has not been enabled yet"。补一次 enable 让它合法。
        if (s_tx) s_tx_primed = i2s_channel_enable(s_tx) == ESP_OK;
        if (s_rx) s_rx_primed = i2s_channel_enable(s_rx) == ESP_OK;
    }

    // 播放（OUT）必须先开：ESP32-S3 的 RX 通道用配对的 TX 通道作时钟源，
    // 先开 RX 再开 TX 会让 RX 时钟失步，录音全静音（xiaozhi-esp32 原厂
    // es8389_audio_codec 的 EnableOutput 注释同款问题）。
    if (s_dev_out) {
        esp_codec_dev_sample_info_t out_fs = {
            .bits_per_sample = bits,
            .channel = ch,
            .channel_mask = 0,
            .sample_rate = hz,
            .mclk_multiple = 0,
        };
        int r = esp_codec_dev_open(s_dev_out, &out_fs);
        if (r != 0) {
            ESP_LOGE(TAG, "esp_codec_dev_open(OUT) 失败: %d", r);
            esp_codec_dev_close(s_dev_out);
            return ESP_FAIL;
        }
    }

    // 对齐已验证的 BOX2 原厂录音格式。codec_dev 将 channel=1 映射到 I2S
    // slot 0，并直接交付单声道 PCM；模拟麦克风输入编号不等于 I2S 槽编号。
    if (s_dev_in) {
        esp_codec_dev_sample_info_t in_fs = {
            .bits_per_sample = bits,
            .channel = 1,
            .channel_mask = 0,
            .sample_rate = hz,
            .mclk_multiple = 0,
        };
        int r = esp_codec_dev_open(s_dev_in, &in_fs);
        if (r != 0) {
            ESP_LOGE(TAG, "esp_codec_dev_open(IN) 失败: %d", r);
            esp_codec_dev_close(s_dev_in);
            return ESP_FAIL;
        }
        esp_codec_dev_set_in_gain(s_dev_in, 40.0f);
    }
    s_tx_primed = s_rx_primed = false; // codec/data interfaces now own channel state

    // ⚠ open 之后【不要】手动覆写 ES8389 的时钟分频寄存器:
    //   驱动已按采样率与 MCLK 精确算好,覆写会导致 ADC/DAC 时序错乱、录音回放全是杂音。
    const uint8_t actual_volume = output_volume();
    if (s_tx && apply_volume() != 0) {
        ESP_LOGE(TAG, "恢复输出音量失败: %u%%", actual_volume);
        if (s_dev_out) esp_codec_dev_close(s_dev_out);
        return ESP_FAIL;
    }

    s_opened = true; s_hz = hz; s_bits = bits; s_ch = ch;
    ESP_LOGI(TAG, "codec 打开 %luHz/%ubit/%uch, 输出音量 %u%%",
             (unsigned long)hz, bits, ch, actual_volume);
    return ESP_OK;
}

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch) {
    control_lock();
    esp_err_t result = set_format(hz, bits, ch);
    control_unlock();
    return result;
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes) {
    if (!s_dev_out || !s_opened || !s_tx) return ESP_ERR_INVALID_STATE;
    return esp_codec_dev_write(s_dev_out, (void *)pcm, bytes) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t bsp_audio_read(void *pcm, size_t bytes) {
    if (!s_dev_in || !s_opened || !s_rx) return ESP_ERR_INVALID_STATE;
    return esp_codec_dev_read(s_dev_in, pcm, bytes) == 0 ? ESP_OK : ESP_FAIL;
}

void bsp_audio_set_volume(uint8_t percent) {
    control_lock();
    if (percent > 100) percent = 100;
    s_requested_volume = percent;
    s_alert_volume = false;
    if (s_opened && s_tx && apply_volume() != 0) {
        ESP_LOGW(TAG, "应用音量设置失败");
    }
    control_unlock();
}

void bsp_audio_set_alert_volume(uint8_t percent) {
    control_lock();
    if (percent > 100) percent = 100;
    // Only short feedback owns alert level; deinit restores normal scaling.
    if (s_feedback_owner) {
        s_requested_volume = percent;
        s_alert_volume = true;
        if (s_opened && s_tx && apply_volume() != 0) {
            ESP_LOGW(TAG, "提醒音量设置失败");
        }
    }
    control_unlock();
}

void bsp_audio_set_master_volume(uint8_t percent) {
    control_lock();
    if (percent > 100) percent = 100;
    s_master_volume = percent;
    if (s_opened && s_tx && apply_volume() != 0) {
        ESP_LOGW(TAG, "系统音量设置失败");
    }
    ESP_LOGI(TAG, "主音量=%u%%, 应用=%u%%, 输出=%u%%", s_master_volume,
             s_requested_volume, output_volume());
    control_unlock();
}

uint8_t bsp_audio_get_master_volume(void) {
    return s_master_volume;
}
