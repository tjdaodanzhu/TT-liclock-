# LiClock PC监视版（HW3.0 深度改版）

> ESP32 + 墨水屏多功能桌面时钟。基于开源项目
> [diylxy/LiClock](https://github.com/diylxy/LiClock)（GPLv3）深度改版：
> 重新打了板（HW3.0，EC11 旋钮版），大幅扩展了屏型兼容矩阵（2.13/2.9/4.2 寸，黑白/三色），
> 新增课表、PC 状态监视、B站粉丝、月历专用固件等能力，并做了大量驱动层调优。

<img width="1702" height="1276" alt="微信图片_20261116133838_352_82" src="https://github.com/user-attachments/assets/afeadd6f-6d2f-4307-9f38-8497d27ca4c5" />
<img width="1702" height="1276" alt="微信图片_20261116133849_353_82" src="https://github.com/user-attachments/assets/f2cae24b-0e0b-402e-a22b-d7525ceb3b7a" />

<img width="1702" height="1276" alt="微信图片_20261116133850_354_82" src="https://github.com/user-attachments/assets/38ee79eb-633e-46bf-acab-b593ae175e27" />
<img width="1702" height="1276" alt="微信图片_20261116133852_356_82" src="https://github.com/user-attachments/assets/1e0c4cc1-d95c-43e9-a241-ebaa5cd78e5b" />

## 它是什么

- **硬件**：ESP32-WROOM-32D（可用拆机 solo1）+ 2.9/4.2 寸墨水屏 + EC11 旋钮 + DS3231 掉电走时钟/RX8025T + AHT20/BMP280 温湿度气压（可选）+ SD 卡 + 蜂鸣器。本仓库 `hardware/` 内含3D 模型）。
- **固件**：PlatformIO 工程，一套代码通过编译矩阵适配 更多屏（见 [docs/屏幕环境矩阵.md](docs/屏幕环境矩阵.md)）。

## 主要功能

| 功能 | 说明 |
|---|---|
| 时钟/天气 | 彩云天气，预警、24h/5 日预报、降水曲线；深睡定时唤醒 |
| 课表页 | JSON 定义，支持单双周/连堂/学期周数，2.9 与 4.2 通用一份文件（`docs/配网与数据.md`） |
| PC 监视 | 电脑跑一个 `pc_agent/pc_monitor.py`，UDP 推送 CPU/内存/网络等到时钟（本改版招牌功能） |
| B站助手 | 扫码登录，粉丝数/未读消息（凭据存设备本地） |
| 4.2 寸月历固件 | 独立编译目标：农历/节气/节日/今日圈，深睡到次日零点自刷 |
| Lua 图形化编程 | 继承自上游的 Blockly 玩法 |
| 配网 | 热点+网页配网（热点密码=MAC 派生定值，配过一次永久记住）、WiFi 双槽自动切换 |
| 上传模式 | 长按按键开热点，浏览器直接传课表/照片，不用拆卡不用重烧镜像 |
| 稳定性 | App 守护看门狗（异常自动复位结算，连续 2 次异常自动停用该 App）、天气 JSON 解析全防御 |

## 快速上手

### 我有板子，直接烧固件
`firmware/` 目录 4 个预编译整片镜像，按屏选一个，一条命令烧录 + 烧一次数据镜像：
→ [firmware/README.md](firmware/README.md)

### 我要自己编译
```bash
# 装 PlatformIO CLI 后，在工程根目录：
pio run -e hw30_290 -t upload      # 编译并烧录（环境选择见屏幕矩阵文档）
pio run -e hw30_290 -t uploadfs    # 首次还需烧 LittleFS 数据镜像（会覆盖设备文件！）
```

### 第一次开机
不联网时会进配网模式：屏幕出二维码，手机扫码（或手动连热点 `WeatherClock`，密码屏上有）
→ 浏览器自动弹配置页 → 填家里 WiFi。之后开机自动联网校时拉天气。

## 目录导航

```
src/ include/ lib/     固件源码（lib 内是配套的第三方库与魔改 GxEPD2，直接参与编译）
data/                  LittleFS 镜像内容：config.json / timetable.json / photos/
web/                   设备内置配网/上传网页
pc_agent/              PC 端监视推送脚本（Windows/Linux 均可）
tools/                 照片转 1bit BMP、课表样例等工具脚本
hardware/              原理图PDF、Gerber、PCB 3D 模型、参数化外壳脚本+STL 成品
firmware/              预编译整片固件 + 数据镜像 + 烧录说明
docs/                  屏幕矩阵 / 配网与数据 / 调屏笔记 / PC监视 / 已知问题
```

## 与上游的差异、调屏经验、已知坑

- 完整差异清单：[CHANGELOG.md](CHANGELOG.md)
- 威峰 T5 屏"背景发灰"的 LUT 末相位调优记录：[docs/调屏笔记.md](docs/调屏笔记.md)
- 公司内网 Portal 认证、24pin 新脚位 Z94 等坑：[docs/已知问题.md](docs/已知问题.md)

## 授权与致谢

- 本项目基于 **diylxy/LiClock**（GPLv3）衍生，依 GPL 以 **GPLv3** 开源（见 `LICENSE`），
  感谢 up 主的原始设计与参赛资料；上游现已停更，本仓库为其延续改版之一。
- GxEPD2（zingg-jm）GPLv3，本仓库内为针对威峰/国产库存屏的**魔改版**（新增 T5 末相位推色、
  WF29T1 驱动、BUSY 自愈、三色缓冲裁剪等，均有注释）。
- WF0290T1PBZ03 驱动参考社区验证例（muzhiyun/a_noob_code）。
- 天气使用彩云天气 API，代码内 token 为上游示例共享 token（有免费额度限流，
  **复现者请注册自己的 token** 替换 `src/weather.cpp` 中 URL 里的字段）。

## 复刻提醒

ESP32 建议用**拆机 solo1**（便宜，且本工程单核环境针对 USB 供电场景调过电流峰值）；
屏的兼容性先看屏幕矩阵再下单，三色屏没有真局刷、体验与黑白差距很大。
