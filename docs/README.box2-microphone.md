# BOX2 麦克风与小智对话故障归档

2026-12-04 · ATK-DNESP32S3-BOX2（ESP32-S3 + ES8389）

## 麦克风录到全零

**小智开始录音前会静音扬声器，ES8389 驱动的输出静音回调却写入了 ADC `0x20` 的静音位。** 因此即使已进入 `Listening`、录音帧数持续增长，采样峰值仍为 `0`。BSP 把扬声器静音改为只操作 DAC `0x40` 的静音位，保留 ADC 采集。[bsp_audio_volume.c](../components/bsp/src/bsp_audio_volume.c)

录音读取也对齐了 BOX2 的单声道格式。旧逻辑按双声道读取两倍字节后隔点取样，修正后按实际长度直接读取单声道 PCM。单独修正读取格式时，实机仍连续多批 `peak=0`。改用 DAC 静音后，首批录音峰值恢复到 `12935`，离线「声音跳一跳」也被两次测试声触发。[bsp_audio.c](../components/bsp/src/bsp_audio.c)

## Codec 偶发创建失败

进入小智时，旧探测曾判定 `0x12` 可用，随后初始化写寄存器却报 `Fail to write to dev 24`（`0x24` 是 `0x12` 左移一位的地址形式）。故障后总线扫描发现 `0x10`，小智重试才成功。开机提示音也实测通过 `0x12` 成功打开过 codec，因此保留这两个候选地址。

现在先启动 I2S，再探测地址并检查独立的寄存器指针写入。若 codec 创建失败，BSP 释放该候选的控制接口，在同一次初始化中限次重探。新固件的一次开机仍出现候选 `Open fail`，随即切到 `0x12` 恢复。随后进入小智时用 `0x10` 一次初始化成功。[bsp_audio.c](../components/bsp/src/bsp_audio.c)

## 有录音但识别迟迟不结束

小智把 24 kHz PCM 原地降到 16 kHz 时，旧代码倒序写回。例如写输出 `buf[2]` 会覆盖原始输入 `buf[2]`，而随后计算输出 `buf[1]` 仍需要这个输入值。覆盖会让上传的语音失真。改为从前向后写，已写入的位置不会被后续读取。主机用例用 9 个已知输入采样校验 6 个输出值。[xiaozhi_audio.cc](../main/apps/xiaozhi/xiaozhi_audio.cc) · [test_xiaozhi_audio.cc](../tests/test_xiaozhi_audio.cc)

## 实机验收

用串口模拟双击进入小智，由电脑扬声器依次播放“请问一加一等于几？”和“请问中国的首都是哪里？”。两轮均由服务端自动断句，日志记录了 `Listening → Thinking → Speaking → Idle`、回复 Opus 解码成 PCM 写入 I2S，以及 `Playback stopped (drained=1)`。回复文本、真人语音、实体按键和扬声器听感尚未验收。

小智和 BSP 专项主机测试、ESP-IDF 构建、固件布局和 SRAM 检查通过。完整主机回归在 macOS 上受链接器 `--gc-sections` 兼容性阻塞。

本机日志保存在 Git 忽略的输出目录中。[静音时](../output/box2-mic.F8EePy/xiaozhi-post.log) · [DAC 修复后](../output/box2-mic.F8EePy/xiaozhi-dac.log) · [codec 失败复现](../output/box2-mic.F8EePy/xiaozhi-codec-baseline.log) · [修复后的两轮对话](../output/box2-mic.F8EePy/xiaozhi-dialogue-v4.log)
