"""Compile the entire production BSP driver; inject failure at each init step."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = re.sub(r'^#include .*$', '', (ROOT / 'components/bsp/src/bsp_audio.c').read_text(), flags=re.M)
prelude = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM -2
#define ESP_ERR_INVALID_STATE -3
#define ESP_ERR_INVALID_SIZE -4
#define ESP_CODEC_DEV_MAKE_CHANNEL_MASK(x) (1u << (x))
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
static void vTaskDelay(int x){(void)x;}
#define portMUX_INITIALIZER_UNLOCKED 0
#define taskENTER_CRITICAL(x) ((void)(x))
#define taskEXIT_CRITICAL(x) ((void)(x))
#define BSP_I2S_PORT 0
#define BSP_I2C_PORT 0
#define BSP_I2C_ES8389_ADDR 16
#define BSP_I2S_PA_CTRL -1
#define BSP_I2S_MCLK 1
#define BSP_I2S_BCLK 2
#define BSP_I2S_WS 3
#define BSP_I2S_DOUT 4
#define BSP_I2S_DIN 5
#define I2S_GPIO_UNUSED -1
#define I2S_ROLE_MASTER 1
#define I2S_CLK_SRC_DEFAULT 1
#define I2S_MCLK_MULTIPLE_256 256
#define I2S_DATA_BIT_WIDTH_16BIT 16
#define I2S_SLOT_BIT_WIDTH_AUTO 0
#define I2S_SLOT_MODE_STEREO 2
#define I2S_STD_SLOT_BOTH 3
#define ESP_CODEC_DEV_WORK_MODE_BOTH 3
#define ESP_CODEC_DEV_WORK_MODE_ADC 1
#define ESP_CODEC_DEV_WORK_MODE_DAC 2
#define ESP_CODEC_DEV_TYPE_IN_OUT 3
#define ESP_CODEC_DEV_TYPE_IN 1
#define ESP_CODEC_DEV_TYPE_OUT 2
typedef int esp_err_t,portMUX_TYPE,StaticSemaphore_t,SemaphoreHandle_t;
typedef int i2s_chan_handle_t;
typedef void *esp_codec_dev_handle_t;
static int xSemaphoreCreateRecursiveMutexStatic(void *s){(void)s;return 1;}
static void xSemaphoreTakeRecursive(int a,int b){(void)a;(void)b;}
static void xSemaphoreGiveRecursive(int a){(void)a;}
static int steps,fail_at,live,channels,mode,curve,gain,volume,reads,writes;
static int in_devices,out_devices,probe_ack,scan_calls;
static int fail_step(void){return ++steps==fail_at;}
static int bsp_i2c_init(void){return fail_step()?ESP_FAIL:ESP_OK;}
static void *bsp_i2c_bus(void){return NULL;}
static void bsp_i2c_scan(void){scan_calls++;}
static void esp_codec_set_disable_when_closed(void *p,bool b){(void)p;(void)b;}
static int probe_pending,alt_acks,alt_write_ok,alt_open_ok,ctrl_addr;
static int i2c_master_probe(void *bus,uint16_t addr,int timeout){
 (void)bus;(void)timeout;
 assert(channels);
 if(addr==0x12)return alt_acks?ESP_OK:ESP_FAIL;
 assert(addr==BSP_I2C_ES8389_ADDR);
 if(probe_pending>0){--probe_pending;return ESP_FAIL;}
 return probe_ack;
}
typedef int i2c_master_dev_handle_t;
typedef struct {int dev_addr_length,device_address,scl_speed_hz;} i2c_device_config_t;
#define I2C_ADDR_BIT_LEN_7 0
static int i2c_master_bus_add_device(void *b,const i2c_device_config_t*c,int*d){(void)b;*d=c->device_address;return ESP_OK;}
static int i2c_master_transmit(int d,const uint8_t*r,size_t n,int t){(void)t;assert(n==1 && *r==0);return d==0x12&&!alt_write_ok?ESP_FAIL:ESP_OK;}
static int i2c_master_bus_rm_device(int d){(void)d;return ESP_OK;}
typedef struct audio_codec_ctrl_if_t {int (*write_reg)(const struct audio_codec_ctrl_if_t*,int,int,const void*,int);} audio_codec_ctrl_if_t;
static int reset_reg(const audio_codec_ctrl_if_t *a,int b,int c,const void*d,int e){(void)a;(void)b;(void)c;(void)d;(void)e;return 0;}
typedef int audio_codec_data_if_t,audio_codec_if_t,audio_codec_gpio_if_t;
typedef struct {int port,addr;void *bus_handle;} audio_codec_i2c_cfg_t;
typedef struct {int port;i2s_chan_handle_t tx_handle,rx_handle;} audio_codec_i2s_cfg_t;
typedef struct {const void *ctrl_if,*gpio_if;int codec_mode,pa_pin;bool pa_reverted,master_mode,use_mclk,digital_mic,invert_mclk,invert_sclk;struct {float pa_voltage,codec_dac_voltage;}hw_gain;bool no_dac_ref;int mclk_div;} es8389_codec_cfg_t;
typedef struct {int dev_type;const void *codec_if,*data_if;}esp_codec_dev_cfg_t;
typedef struct {uint8_t bits_per_sample,channel;int channel_mask;uint32_t sample_rate;int mclk_multiple;}esp_codec_dev_sample_info_t;
typedef struct {int id,role,dma_desc_num,dma_frame_num;bool auto_clear_after_cb,auto_clear_before_cb;int intr_priority;}i2s_chan_config_t;
typedef struct {
 struct {int sample_rate_hz,clk_src,ext_clk_freq_hz,mclk_multiple;}clk_cfg;
 struct {int data_bit_width,slot_bit_width,slot_mode,slot_mask,ws_width;bool ws_pol,bit_shift,left_align,big_endian,bit_order_lsb;}slot_cfg;
 struct {int mclk,bclk,ws,dout,din;struct {bool mclk_inv,bclk_inv,ws_inv;}invert_flags;}gpio_cfg;
}i2s_std_config_t;
static audio_codec_ctrl_if_t ctrl={reset_reg};static int data,gpio,codec,in_dev,out_dev;
static const audio_codec_ctrl_if_t *audio_codec_new_i2c_ctrl(const audio_codec_i2c_cfg_t*c){ctrl_addr=c->addr>>1;if(fail_step())return NULL;live++;return &ctrl;}
static int i2s_new_channel(const i2s_chan_config_t*c,i2s_chan_handle_t *tx,i2s_chan_handle_t *rx){
 assert(c->dma_desc_num==4 || c->dma_desc_num==6);if(fail_step())return ESP_FAIL;
 if(tx){*tx=1;channels|=1;}if(rx){*rx=2;channels|=2;}return 0;
}
static int i2s_channel_init_std_mode(int h,const i2s_std_config_t*c){assert(channels&h);assert((c->gpio_cfg.dout!=I2S_GPIO_UNUSED)==!!(channels&1));assert((c->gpio_cfg.din!=I2S_GPIO_UNUSED)==!!(channels&2));return fail_step()?ESP_FAIL:0;}
static int i2s_channel_enable(int h){assert(channels&h);return fail_step()?ESP_FAIL:0;}
static int i2s_channel_disable(int h){assert(channels&h);return 0;}
static int i2s_del_channel(int h){assert(channels&h);channels&=~h;return 0;}
static const audio_codec_data_if_t *audio_codec_new_i2s_data(const audio_codec_i2s_cfg_t*c){assert(c->tx_handle || c->rx_handle);if(fail_step())return NULL;live++;return &data;}
static const audio_codec_gpio_if_t *audio_codec_new_gpio(void){if(fail_step())return NULL;live++;return &gpio;}
static const audio_codec_if_t *es8389_codec_new(const es8389_codec_cfg_t*c){
 mode=c->codec_mode;
 assert(!c->no_dac_ref && c->pa_pin==BSP_I2S_PA_CTRL && !c->pa_reverted);
 assert(!c->master_mode && c->use_mclk && !c->digital_mic);
 assert(!c->invert_mclk && !c->invert_sclk && c->mclk_div==256);
 assert(c->hw_gain.pa_voltage==5.0f && c->hw_gain.codec_dac_voltage==3.3f);
 ++steps;if(steps>=fail_at && fail_at && ctrl_addr==BSP_I2C_ES8389_ADDR)return NULL;
 if(ctrl_addr==0x12 && !alt_open_ok){probe_ack=ESP_OK;return NULL;}
 live++;return &codec;
}
static void *esp_codec_dev_new(const esp_codec_dev_cfg_t*c){
 if(c->dev_type==ESP_CODEC_DEV_TYPE_IN)in_devices++;
 else if(c->dev_type==ESP_CODEC_DEV_TYPE_OUT)out_devices++;
 if(fail_step())return NULL;live++;return c->dev_type==ESP_CODEC_DEV_TYPE_IN?&in_dev:&out_dev;
}
static void audio_codec_delete_ctrl_if(const void*p){assert(p&&live>0);live--;}
static void audio_codec_delete_data_if(const void*p){assert(p&&live>0);live--;}
static void audio_codec_delete_gpio_if(const void*p){assert(p&&live>0);live--;}
static void audio_codec_delete_codec_if(const void*p){assert(p&&live>0);live--;}
static void esp_codec_dev_delete(void*p){assert(p&&live>0);live--;}
static int esp_codec_dev_close(void*p){assert(p);return 0;}
static int esp_codec_dev_open(void*p,const esp_codec_dev_sample_info_t*f){
 assert(p&&f->sample_rate);
 if(p==&in_dev)assert(f->channel==1 && f->channel_mask==0);
 return fail_step()?ESP_FAIL:0;
}
static int esp_codec_dev_set_in_gain(void*p,float g){assert(p&&g==40);gain++;return 0;}
static int bsp_audio_volume_configure(void*p){assert(p);curve++;return fail_step()?ESP_FAIL:0;}
static uint8_t bsp_audio_volume_effective(uint8_t a,uint8_t b){return a*b/100;}
static int bsp_audio_volume_apply(void*p,uint8_t a,uint8_t b){assert(p);(void)a;(void)b;volume++;return fail_step()?ESP_FAIL:0;}
static int esp_codec_dev_write(void*p,void*d,size_t n){assert(p);(void)d;(void)n;writes++;return 0;}
static int esp_codec_dev_read(void*p,void*d,size_t n){
 assert(p==&in_dev && n==3*sizeof(int16_t));
 int16_t *samples=d;
 samples[0]=-123;samples[1]=456;samples[2]=-789;
 reads++;return 0;
}
void bsp_audio_deinit(void);
'''
checks = r'''
int main(void){
 int (*init[])(void)={bsp_audio_init,bsp_audio_init_capture,bsp_audio_init_playback,bsp_audio_init_feedback};
 const int directions[]={3,2,1,1};const int modes[]={3,1,2,2};
 const int expect_in[]={1,1,0,0},expect_out[]={1,0,1,1};
 for(int p=0;p<4;p++){
  steps=fail_at=0;curve=gain=volume=0;in_devices=out_devices=0;scan_calls=0;probe_ack=0;
  assert(init[p]()==ESP_OK);int init_steps=steps;
  assert(channels==directions[p] && mode==modes[p]);
  assert(in_devices==expect_in[p] && out_devices==expect_out[p]);
  int before=steps;assert(init[(p+1)%4]()==ESP_ERR_INVALID_STATE && steps==before);
  assert(bsp_audio_set_format(16000,16,1)==ESP_OK);before=steps;
  assert(bsp_audio_set_format(16000,16,1)==ESP_OK && steps==before);
  assert(gain==!!(channels&2) && curve==!!(channels&1));
  int16_t pcm[3]={0};
  assert((bsp_audio_read(pcm,sizeof(pcm))==ESP_OK)==!!(channels&2));
  if(channels&2)assert(pcm[0]==-123 && pcm[1]==456 && pcm[2]==-789);
  assert((bsp_audio_write(NULL,0)==ESP_OK)==!!(channels&1));
  assert(bsp_audio_set_format(24000,16,1)==ESP_OK);
  const int live_before_sleep=live;
  bsp_audio_prepare_sleep();assert(!s_opened&&live==live_before_sleep);
  control_unlock(); /* host fixture resumes only to exercise cleanup */
  bsp_audio_deinit();bsp_audio_deinit();assert(!live && !channels);
  for(int failure=1;failure<=init_steps;failure++){
   steps=0;fail_at=failure;assert(init[p]()!=ESP_OK);
   assert(!live && !channels && !s_dev_in && !s_dev_out && !s_ctrl && !s_data && !s_codec && !s_gpio);
   bsp_audio_deinit();steps=fail_at=0;assert(init[p]()==ESP_OK);bsp_audio_deinit();
  }
  steps=fail_at=0;assert(init[p]()==ESP_OK);fail_at=steps+1;
  assert(bsp_audio_set_format(16000,16,1)!=ESP_OK);bsp_audio_deinit();assert(!live&&!channels);
 }
 assert(bsp_audio_read(NULL,0)==ESP_ERR_INVALID_STATE && bsp_audio_write(NULL,0)==ESP_ERR_INVALID_STATE);
 /* Alerts ignore master level (even 0) and end with feedback. */
 steps=fail_at=0;bsp_audio_set_volume(60);bsp_audio_set_alert_volume(90);assert(output_volume()==60*80/100);
 bsp_audio_set_master_volume(20);assert(bsp_audio_init_feedback()==ESP_OK);
 bsp_audio_set_alert_volume(90);assert(output_volume()==90);
 bsp_audio_set_master_volume(0);assert(output_volume()==90);bsp_audio_set_master_volume(20);
 bsp_audio_deinit();assert(!s_alert_volume && output_volume()==60*20/100);bsp_audio_set_master_volume(80);
 /* 地址探测全 NACK：打总线扫描并完整回滚，随后可重试成功。 */
 steps=fail_at=0;probe_ack=ESP_FAIL;scan_calls=0;
 assert(bsp_audio_init()!=ESP_OK);assert(scan_calls==1);
 assert(!live && !channels && !s_dev_in && !s_dev_out && !s_ctrl && !s_data && !s_codec && !s_gpio);
 probe_ack=0;probe_pending=3;alt_acks=1;
 assert(bsp_audio_init()==ESP_OK && !probe_pending && ctrl_addr==BSP_I2C_ES8389_ADDR && scan_calls==1);
 bsp_audio_deinit();assert(!live&&!channels);
 /* Cold boot can use 0x12; a later open failure must re-probe 0x10. */
 probe_ack=ESP_FAIL;alt_write_ok=alt_open_ok=1;
 assert(bsp_audio_init_playback()==ESP_OK && ctrl_addr==0x12);
 bsp_audio_deinit();assert(!live&&!channels);
 alt_open_ok=0;
 assert(bsp_audio_init()==ESP_OK && ctrl_addr==BSP_I2C_ES8389_ADDR && scan_calls==1);
 bsp_audio_deinit();assert(!live&&!channels);
 puts("BSP capture/playback/duplex/feedback directions, profile conflict, init failure rollback and retry, alert volume: PASS");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / 'audio.c'
    path.write_text(prelude + source + checks)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-variable',
                    '-Wno-int-conversion', '-Wno-misleading-indentation',
                    '-fsanitize=address,undefined', str(path), '-o', str(path.with_suffix(''))], check=True)
    subprocess.run([str(path.with_suffix(''))], check=True)
