<div align="center">

<img src="companion/ui/assets/logo.png" width="88" alt="Passport OS Logo" />

# Passport OS

**把 FoloToy AI Passport 打造成顺手好用的随身智能终端与桌面伴侣**

<p>
  <a href="docs/release-rc63.md"><img src="https://img.shields.io/badge/Version-v0.2.0--rc.63-16a34a?style=flat-square" alt="Version v0.2.0-rc.63" /></a>
  <img src="https://img.shields.io/badge/Hardware-ESP32--S3%20%7C%2016%20MB%20Flash%20%2B%208%20MB%20PSRAM-2563eb?style=flat-square" alt="ESP32-S3 16 MB Flash + 8 MB PSRAM" />
  <img src="https://img.shields.io/badge/Companion-Windows%2010%2F11-0891b2?style=flat-square" alt="Windows 10/11 Companion" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-6b7280?style=flat-square" alt="License MIT" /></a>
</p>

**FoloToy AI Passport 社区固件 · ESP32-S3 BOX2 · 和小智说句话，调音量、点歌听电台、设提醒。**

**简体中文** · [English](docs/README.en.md)

[核心功能](#核心功能) · [语音控制](#你说一句小智来操作) · [电脑伴侣](#电脑伴侣-ai-passport-studio) · [刷入固件](#刷入固件) · [源码构建](#源码构建) · [支持项目](#支持项目)

</div>

---

Passport OS 是专为 **正点原子 ATK-DNESP32S3-BOX2**（ESP32-S3、16 MB Flash + 8 MB Octal PSRAM，本仓库 BOX2 适配版）打造的固件，将 **首页底座 + 15 款日常应用 + 5 套主题 + 26 项小智语音工具** 集成于一体，并配套开源了 Windows 电脑伴侣 **AI Passport Studio**。

> 当前版本：**`v0.2.0-rc.63`** · [获取预编译固件](https://ai-passport.folotoy.cn/plays/438/?v=5579-4) · [更新说明](docs/release-rc63.md)

## 核心功能

| 类别 | 功能与内容 |
| --- | --- |
| **首页与个性化** | 时钟、当地天气与 PM2.5、真彩原图人像、最多 6 张随身名片/二维码；内置 **经典绿 / 旅行仪器 / 像素白 / 霓虹黑 / 曜石工坊** 5 套主题，手机热点离线配网与定制，不常用应用可随时隐藏 |
| **AI 与语音** | **小智**（全局控制与对话）、**AI 随身语音**（电脑无线麦/语音输入）、**Muse**（轻量流式对话，自动同步电脑代理） |
| **音频娱乐** | **城市收音机**（全国省市与央广/蜻蜓直播，HLS 防卡顿快切）、**网易云音乐**（扫码登录/歌单/搜歌）、**播客**（按日更新）、**听书**（5 本书架断点续播） |
| **效率与小游戏** | **番茄时钟**、**秒表**、**备忘提醒**（周期响铃）、**文字清单**（与电脑双向同步）、**俄罗斯方块**、**你在狗叫什么**、**声音跳一跳**、**设置** |

## 十三款应用，装进口袋

| 应用 | 可以做什么 | 使用条件 |
| --- | --- | --- |
| 首页 | 时钟、个人资料、头像与名片、天气和空气质量 | 天气与空气质量需要联网 |
| 收音机 | 选择城市和电台，听广播，设置睡眠计时 | Wi-Fi 与可用的网络电台 |
| AI 随身语音 | 把设备当成电脑的语音输入工具，联动快捷键 | Windows 配套程序 |
| 小智 AI | 语音对话，控制音量与亮度、打开应用、点歌选台、管理计时/提醒/清单 | 网络与小智服务配置；媒体另需对应服务 |
| 网易云音乐 | 搜索歌曲、播放歌单与每日推荐 | Wi-Fi、自己的网易云账号及可用接口 |
| 备忘提醒 | 创建提醒、重复提醒、到时响铃与延后 | 可离线使用；按设备当前时间触发 |
| 清单 | 查看、勾选和管理待办事项 | 可离线使用 |
| Muse | 语音发送给 Muse，在屏幕上阅读回复 | 手机配对、自己的账号与可用网络 |
| 你在狗叫什么 | 用声音参与一局小游戏 | 可离线使用 |
| 声音跳一跳 | 长声跳远、短声跳近，停声就跳 | 可离线使用 |
| 俄罗斯方块 | 熟悉的堆叠、消行，再来一局 | 可离线使用 |
| 秒表 | 计时、分段、暂停与继续 | 可离线使用 |
| 番茄钟 | 专注、休息和到时提醒 | 可离线使用 |

应用之外，还包含主题、音量、亮度、自动熄屏、短按唤醒、Wi-Fi 配网、电池显示与功耗管理等整机功能。

## 两个老朋友

此前单独开源的 Muse 和 AI 随身语音，也有各自的源码、教程和配套内容：

| 项目 | 地址 | 内容 |
| --- | --- | --- |
| Muse | [ai-passport-muse](https://github.com/manchunx7-bit/ai-passport-muse) | Muse 应用模块源码与使用教程 |
| AI 随身语音 | [folo-ai-passport-voice](https://github.com/manchunx7-bit/folo-ai-passport-voice) | 随身语音源码、Windows 电脑端程序与使用教程 |

## 先用起来

**当前暂无公开固件，请按下方源码构建流程自行编译烧录。** 想修改功能，也在构建后随改随试。

适用硬件：**正点原子 ATK-DNESP32S3-BOX2（ESP32-S3、16 MB Flash + 8 MB Octal PSRAM）**。外观相似的其他开发板不能直接套用。

| 你的情况 | 选择镜像 | 烧录地址 |
| --- | --- | --- |
| 首次安装，或重新体验完整配网流程 | `*-full.bin` 完整镜像 | `0x0` |
| 已安装 Passport OS，且确认分区布局一致 | `*-app.bin` 应用镜像 | `0x10000` |

> **先分清完整安装和普通升级。** 完整镜像会覆盖写入范围内的配置；彻底重置还需要擦除 Flash。想保留配网、资料和图片时，先备份并确认分区布局一致，再使用应用镜像，不能先擦除整片 Flash。

详细的文件选择、Windows 烧录命令与常见问题，见 [社区安装说明](docs/open-source-guide-draft-20261025.md)。

<details>
<summary><strong>实体按键速查</strong></summary>

- **全局双击确定键**：任意界面（含息屏）直接唤醒小智；对话中短按打断/结束。
- **首页**：短按确定进入应用抽屉；短按上键翻看 6 张名片/二维码；短按下键看首页详情；长按下键进手机设置。
- **应用内**：上/下键切换与翻页，短按确定确认/播放，短按返回键逐级返回（长按确定仅用于电源手势：2 s 提示、4 s 关机）。

</details>

## 你说一句，小智来操作

任意界面（含息屏待机）**双击确定键**即可唤醒小智，通过内置 **26 项设备工具**用自然口语直接操控设备：

| 你可以这样说 | 设备会做什么 |
| --- | --- |
| **听内容** | “播放中国之声，半小时后停止” / “播一期科技播客” / “看看我的听书书架” / “播放我喜欢的音乐” |
| **查资讯** | “今天有什么 AI 热点？” / “播报今天的 AI 日报” / “现在电量多少？天气怎么样？” |
| **记日程** | “10 分钟后提醒我喝水” / “每周一早九点提醒开周会” / “建一个购物清单：牛奶、鸡蛋” |
| **抓专注** | “开始一个番茄钟” / “还剩多久？” / “暂停番茄钟” |
| **调设备** | “切换到曜石工坊主题” / “音量调到 30%” / “隐藏声音跳一跳” / “把签名改成保持好奇” |

## 电脑伴侣 AI Passport Studio

配套的 **Windows 10/11** 桌面应用（位于 [`companion/`](companion/)），与设备同一 Wi-Fi 下通过 **6 位屏幕配对码** 安全连接：

- **设备遥控与同步**：查看电量/信号趋势（6 h / 24 h / 7 d）、设备画面镜像、显隐应用、一键发起单轮小智对话，并与设备双向同步清单、提醒、番茄钟和名片头像。
- **无线虚拟麦克风**：配合 VB-CABLE 虚拟声卡，按住热键即可把设备当作低延迟电脑无线麦使用（设备端收音时会亮起隐私角标）。
- **3D 桌面宠物**：透明置顶伴侣，内置 **猫咪（三花 / 暖橘 / 蓝白 / 布偶）、柴犬、奶蛙、小智**，支持说话对口型、敲键盘同步、攒按键喂零食、输密码自动捂眼与全屏游戏自动隐藏（快捷键 `Ctrl+Alt+P` 开关）。

```bat
:: Windows 安装与启动（需 Python 3.11+，无线麦另需安装 VB-CABLE）
python -m venv companion\.venv
companion\.venv\Scripts\pip install -r companion\requirements.txt
companion\Start_Passport_Studio.bat
```

## 刷入固件

当前暂无公开固件，请按下方源码构建流程自行编译烧录。

> [!WARNING]
> - **硬件匹配**：仅适用于 **正点原子 ATK-DNESP32S3-BOX2（ESP32-S3、16 MB Flash + 8 MB Octal PSRAM）**，请勿刷入其他硬件。
> - **区分烧录方式（刷前请先整片备份）**：首次安装或重置，将 `*-full.bin` 写入 `0x0`；保留 Wi-Fi、名片与配对记录升级，仅将 `*-app.bin` 写入 `0x10000`。**切勿把 `*-app.bin` 写到 `0x0`**，否则会无法启动！

详细命令与救砖流程见 [**安全刷机指南**](docs/safe-flashing.zh_CN.md) 与 [社区安装说明](docs/open-source-guide-draft-20261025.md)。首次开机连接热点 `Passport-WiFi-XXXX` 并访问 `http://192.168.4.1` 即可配网。

## 源码构建

需要 **Git** 与 **ESP-IDF 5.5.4**（及其配套工具链，见 `README.box2-*`）：


```bash
git clone https://github.com/laoxu2026-cn/ai_box2_passportOS.git
cd ai_box2_passportOS
bash build.sh release
```

构建产物位于 `build-public/FoloToy-AI-Passport-full.bin`（`0x0`）与 `build-public/passport-os.bin`（`0x10000`）。修改源码后可运行 `bash tools/validate.sh --static` 执行静态检查与主机回归测试。

- **相关独立项目**：[Muse 模块 (`ai-passport-muse`)](https://github.com/manchunx7-bit/ai-passport-muse) · [AI 随身语音 (`folo-ai-passport-voice`)](https://github.com/manchunx7-bit/folo-ai-passport-voice)

## 支持项目

如果 Passport OS 对你有帮助，欢迎点亮右上角 **Star** ⭐，也欢迎请作者喝杯咖啡，支持项目持续维护与更新：

<div align="center">
<table>
  <tr>
    <td align="center">
      <img src="docs/assets/sponsor-wechat.png" width="220" alt="微信支持" /><br />
      <strong>微信支持</strong>
    </td>
    <td align="center">
      <img src="docs/assets/sponsor-alipay.jpg" width="220" alt="支付宝支持" /><br />
      <strong>支付宝支持</strong>
    </td>
  </tr>
</table>
</div>

## 开源许可与致谢

- 本项目主体采用 [MIT 许可证](LICENSE)，第三方组件保留各自声明（[Muse 声明](main/apps/muse/JOLLYBOT-NOTICE.md) · [Three.js 许可](companion/ui/assets/vendor/THREE-LICENSE.txt)）。
- 感谢 FoloToy 提供的硬件平台，感谢 Leo 的 LEO RADIO 与 AIHOT 开放资讯，感谢社区每一位反馈和帮忙测试的朋友！
