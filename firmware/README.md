# 预编译固件烧录说明

版本：v2026.12.11（与源码仓库当次提交一致）

## 固件清单（按你的屏选一个）

| 目录 | 适用 | 说明 |
|---|---|---|
| `hw30_290/` | HW3.0 板 + **E029A01 / GDEH029A1**（2.9 寸黑白，原版标配屏，IL3820） | 日常主力固件 |
| `hw30_t5_solo/` | HW3.0 板 + **GDEW029T5 / 威峰 WF0290T5PCZ10**（UC8151） | 标准波形，单核编译 |
| `hw30_t5_solo_bg/` | 同上 | ★推荐：含末相位推色调优（背景更净、局刷残影更小） |
| `hw30_t5d_solo/` | HW3.0 板 + **GDEW029T5D**（UC8151D） | 带 BUSY 卡死自愈，单核编译 |
| `hw30_290c/` | HW3.0 板 + 2.9 寸**黑白红三色**（SSD1680 系） | 三色屏无真局刷，仅作上机验证 |
| `hw30_420_t91_cal/` | HW3.0 板 + **4.2 寸 400×300**（GDEY042T91 同款 SSD1683） | 月历专用固件（联网校时，深睡到次日刷新） |

每个目录内是一个 **整片镜像**（`*_full4MB_v2026.12.11.bin`，3.2MB），已按标准 4MB 分区布局合并好：
bootloader@0x1000 / partitions@0x8000 / otadata@0xE000 / 固件@0x10000。

## 方法一：esptool 命令行（推荐）

```bash
pip install esptool
# COM 口换成你设备的串口号；镜像换成上表中你选的那份
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash 0x0 hw30_290/LiClock_hw30_290_full4MB_v2026.12.11.bin
```

Windows 也可以双击运行 `烧录.bat`（用记事本打开，把 COM 口和目录名改成你的）。

## 方法二：Flash Download Tool（图形界面）

嘉立创/乐鑫官网下载 `flash_download_tool 3.9.x`：
1. 芯片选 **Espersif32**，WorkMode 选 **Develop**，SPI Mode **DIO**，加载 **4MB**，晶振 40MHz
2. 地址栏填 `00000000`，勾选并选中对应环境的 `*_full4MB_*.bin`
3. START，等 FINISH。**不需要擦除**（镜像自带全部分区表）。

## 第二步：烧录数据分区（首次必做一次）

固件从 LittleFS 读取 `config.json`（WiFi/坐标）与 `timetable.json`（课表）。
本包附带打好样例数据的镜像 `filesystem_v2026.12.11.bin`（960KB）：

```bash
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash 0x310000 filesystem_v2026.12.11.bin
```

> ⚠ 该镜像里 WiFi 是空的。烧完后开机走"配网模式"（见 `docs/配网与数据.md`），
> 或先在仓库 `data/config.json` 里填好 p6(SSID)/p7(密码) 再自己打包镜像。
> 以后**重烧固件不需要**重烧数据分区，数据不会被覆盖。

## 烧完怎么验

上电后串口 115200：正常应看到配网/联网日志；屏幕出现二维码配网页或时钟界面。
若满屏 `Busy Timeout!` = 屏型号和固件不匹配，按上表换一份重烧（不会伤屏）。
