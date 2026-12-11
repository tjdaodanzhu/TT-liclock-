#pragma once
// ============================================================================
//  board_profile.h —— 板级硬件差异集中管理
//
//  说明：本文件只放宏定义，不依赖任何库，可在 A_Config.h 最前面 include。
//
//  选择方式（二选一，在 platformio.ini 的 build_flags 里定义）：
//      -D BOARD_YUTOO   YuToo ESP32 墨水屏时钟板（当前在用的那台）
//      -D BOARD_HW30    LiClock 原版 HW3.0（2026-09 打样的那批板）
//  两者都未定义时，默认按 BOARD_YUTOO 编译，保持改造前的行为完全不变。
//
//  两块板的根本差异：
//    YuToo  ：墨水屏与 SD 卡共用 VSPI(18/19/23)，电池电压单独走 GPIO36，
//             USB 插入靠 GPIO39 模拟量判断，无充电状态引脚
//    HW30   ：墨水屏独占 GPIO4/16/17/18/19，SD 卡走 HSPI(12/13/14/15)，
//             电量测的是 VCC 系统轨（R2/R3 各 100k 二分压）→ GPIO33，
//             USB 插入靠 VCC > 4400mV 判断，充电状态走 GPIO26(CHRG)
// ============================================================================

#if !defined(BOARD_YUTOO) && !defined(BOARD_HW30)
#define BOARD_YUTOO 1
#endif

#if defined(BOARD_HW30)

// ---------------------------------------------------------------------------
// LiClock 原版 HW3.0（原理图 SCH_schematic1 2025-03-14 / Gerber 2026-09-07）
// 主控 ESP32-WROOM-32D-N16，板框 75 x 35 mm，双层板
// ---------------------------------------------------------------------------
#define BOARD_NAME "HW3.0"

// 按键：均为仅输入脚(GPIO34~39)。实测空闲读低、按下读高（深睡 ANY_HIGH
// 唤醒与按键行为在 HW30 上长期正常即为佐证；原注释"外部上拉到3V3"有误，
// 若真上拉空闲必然读高，固件会把 HW30 判成全键常按）。
#define PIN_BUTTONL 35
#define PIN_BUTTONC 34
#define PIN_BUTTONR 39

// 按键极性抽象（2026-11-13）：全工程按键判断一律走 BTN_READ()，返回 1=按下。
// HW30 高电平有效 → 直读；输入模式维持裸 INPUT（板上已有外部电阻）。
#define BTN_READ(pin) digitalRead(pin)
#define BTN_INPUT_MODE(pin) INPUT

// 电源与电量
#define PIN_ADC 33                   // VCC 系统轨经 R2+R3(100k+100k) 2:1 分压
#define PIN_USBADC -1                // 本板无独立 USB 检测 ADC
#define PIN_CHARGING 26              // U4(LTH7R) CHRG 开漏，低=充电中
#define PIN_SDVDD_CTRL 27            // 外设电源总开关（低=供电）

// 电量换算：原版固件 adc = analogRead(33) * 7230 / 4096
// 满量程 7.23V 对应 ADC 满码 4096，即分压比约 2.19:1
#define BOARD_VCC_FULL_SCALE_MV 7230
#define BOARD_ADC_FULL_CODE 4096
// 电池满电 4.2V 永远到不了 4400mV，只有 USB 供电(VCC≈5V)才会超过
#define BOARD_USB_DETECT_MV 4400

// RTC 中断（DS3231MZ INT#，R17 10k 上拉到 3V3）
#define PIN_RTC_IRQ 25

// SD 卡：HSPI 独立总线，与墨水屏不共用
#define PIN_SD_CS 14
#define PIN_SD_MOSI 12
#define PIN_SD_SCLK 13
#define PIN_SD_MISO 15
#define PIN_SD_CARDDETECT 2          // 卡座检测脚，INPUT_PULLUP

// 其他外设
#define PIN_BUZZER 21                // Q6(SS8050) 直推，无基极电阻
#define PIN_SDA 23
#define PIN_SCL 22

#else  // ---------------------------- BOARD_YUTOO ----------------------------

// ---------------------------------------------------------------------------
// YuToo ESP32 墨水屏时钟板
// 墨水屏与 SD 卡共用 VSPI：SCK=18 MISO=19 MOSI=23
// ---------------------------------------------------------------------------
#define BOARD_NAME "YuToo"

#define PIN_BUTTONL 32               // 左键
#define PIN_BUTTONC 0                // 中键（BOOT 键）
#define PIN_BUTTONR 34               // 右键

// 按键极性（2026-11-13 定案）：低电平有效——空闲被板上上拉读高，按下接地。
// 证据：GPIO32 空闲电平连内部 ~45k 下拉都拉不动（外部上拉阻值远小于 45k）；
// 原厂固件按键正常 = 原厂代码即低有效读法。本固件源自 HW30 的"高=按下"约定，
// 在 YuToo 上会把空闲读成"全键常按"，即用户所见"按键乱飘"的根因。
// BTN_READ 归一化为 1=按下，与 HW30 行为对齐，上层代码不再区分板型。
#define BTN_READ(pin) (!digitalRead(pin))
// GPIO32/0 顺带使能内部上拉兜底；GPIO34 无内部上下拉，只能依赖板上外部上拉
#define BTN_INPUT_MODE(pin) ((pin) == 34 ? INPUT : INPUT_PULLUP)

// 电源与电量
#define PIN_ADC 36                   // 电池正极经分压电阻（实测约 1:9）
#define PIN_USBADC 39                // USB 插入检测（模拟量，>200 认为已插入）
#define PIN_CHARGING -1              // 本板无充电状态引脚
#define PIN_SDVDD_CTRL 27            // 外设电源总开关（低=供电）

// 电量换算：引脚电压 mV 乘 (100/11) 还原为电池电压，约 9.09 倍
#define BOARD_VCC_NUM 100
#define BOARD_VCC_DEN 11

// RTC 中断：本板无
#define PIN_RTC_IRQ -1

// SD 卡：与墨水屏共用 VSPI
#define PIN_SD_CS 15
#define PIN_SD_MOSI 23
#define PIN_SD_SCLK 18
#define PIN_SD_MISO 19
#define PIN_SD_CARDDETECT -1         // 无卡检测脚

// 其他外设
#define PIN_BUZZER 25
#define PIN_SDA 21
#define PIN_SCL 22

#endif
