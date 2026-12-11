#pragma once

#include <Arduino.h>
#include <GxEPD2.h>
#include <GxEPD2_BW.h>
#include <GxEPD2_3C.h> // 三色屏（GDEW029Z10 等）用 GxEPD2_3C 包装；黑白环境仅多含一个纯模板头，零开销
#include <Fonts/Picopixel.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "qrcode.h"
#include <esp_sntp.h>
#include <Fonts/FreeSans18pt7b.h>
#include <Fonts/FreeSans9pt7b.h>
#include "esp_task_wdt.h"
#include <driver/rtc_io.h>
#include <esp_netif.h>
#include <LittleFS.h>
#define SCREEN_WIDTH 296
#define SCREEN_HEIGHT 128

// 板级引脚定义：由 board_profile.h 按 BOARD_YUTOO / BOARD_HW30 选择
// 默认（两者均未定义）为 YuToo 板，与改造前行为完全一致
#include "board_profile.h"

// 下面这些尽量不要修改，因为改了不完全有效
#define GRAPH_HEIGHT 37
#define SAMPLE_COUNT 10
#define SAMPLE_STEP 1
#define PX_PER_SAMPLE (SCREEN_WIDTH / SAMPLE_STEP / (SAMPLE_COUNT - 2))
// p1=彩云天气GPS坐标，默认深圳市民中心(114.0579,22.5431)；原值116.3975,39.9091为北京
// birthdays=生日提醒数组（网页配置页维护，最多5人）：
//   [{"n":"姓名","l":0公历/1农历,"m":月,"d":日}, ...]，月历页右栏与节气行交替显示
#define DEFAULT_CONFIG "{\"p1\":\"114.0579,22.5431\",\"p2\":\"15\",\"p3\":\"1\",\"p4\":\"23:30\",\"p5\":\"05:00\",\"p6\":\"\",\"p7\":\"\",\"p8\":\"0\",\"birthdays\":[]}"
typedef struct
{
    const uint8_t *data;
    uint16_t width;
    uint16_t height;
} ico_desc;

extern float rain_data_raw[];
extern int ydata[];
extern const ico_desc weather_icons_day[];
extern const ico_desc weather_frames[4];
extern const ico_desc weather_icons_night[];

extern esp_ip6_addr_t ipv6global;
extern esp_ip6_addr_t ipv6local;
extern const char *ipv6_to_str(const esp_ip6_addr_t *addr);
extern void enableIPv6();
void refreshIPV6Addr();

extern DynamicJsonDocument config;
// ============================================================================
//  2.9 寸墨水屏面板选择（编译期）
//  在 platformio.ini 的 build_flags 里定义 EPD_PANEL_xxx 选择面板驱动类：
//      EPD_PANEL_T5     GDEW029T5 类（UC8151D，BUSY 低=忙）—— 当前机器实测
//      EPD_PANEL_T5D    GDEW029T5D
//      EPD_PANEL_WF29T1 威峰 WF0290T1PBZ03 黑白价签屏（UC8151 族但 BUSY 高=忙、
//                       2bpp 单平面 0x10 数据格式，T5/T5D 类实测带不动——毫无显示；
//                       驱动类 GxEPD2_290_WF29T1 移植自社区已验证 demo，仅全屏刷新）
//      EPD_PANEL_T94    GDEW029T94 类
//      EPD_PANEL_I6FD   GDEW029I6FD
//      EPD_PANEL_213_UC 2.13寸 UC8151 系 104x212 —— WF0213T1PCZ04（无锡威峰库存屏）首选候选
//      EPD_PANEL_213_SSD 2.13寸 SSD1680 128x250 —— WF0213 次选候选
//      EPD_PANEL_213_IL 2.13寸 IL0373 104x212 —— WF0213 末位候选
//      EPD_PANEL_290C   2.9寸三色(黑白红)，驱动 GxEPD2_290_C90c（SSD1680 控制器，24pin FPC）
//                       2026-11-16 实测换型：手头三色屏背面码 ...-R-V1，卖家口径"微雪 2.9B V4 驱动可显"，
//                       其 init 序列与 GxEPD2_290_C90c 逐条一致(SSD1680)；原按 GDEW029Z10(IL0373)
//                       配的 GxEPD2_290c 与之不兼容(Busy Timeout)，故 290C 固定走 C90c/SSD1680。
//                       注意：三色屏无真局刷（每次刷新全屏重驱动约 15s），且整页 UI 只出
//                       黑白两色（红色需 app 显式用 GxEPD_RED 画）；仅适合试机验证/红字实验
//      ---- 4.2寸 400x300（YMS400300-042CAB 裸屏，贴纸残缺 B-W/B-R 未定，2026-11-30）----
//      EPD_PANEL_420_T91     GDEY042T91（SSD1683，新屏原生局刷）—— 4.2 试屏候选1
//      EPD_PANEL_420         GDEW042T2 / IL0398 经典 4.2 —— 候选2（BUSY 低=忙）
//      EPD_PANEL_420_M01     4.2寸 UC8176 系（GDEW042T2 衍生 M01 排线）—— 候选3
//      EPD_PANEL_420C        4.2寸三色黑白红（IL0398 3C，GDEW042Z10 族）—— 候选4（若为 B-R）
//      EPD_PANEL_420C_Z21    4.2寸三色 Z21（SSD16xx 3C）—— 候选5（若为 B-R）
//      以上 5 环境默认带 -D EPD_SELFTEST（开机画全屏自检图驻留，不联网不进App），
//      判据：串口 Busy Timeout 刷屏=驱动不对换下一 env；出图=命中（详见 src/epd_selftest.cpp）
//      不定义            E029A01 / GDEH029A1（IL3820，BUSY 高=忙）—— 原版 HW3.0 用
//  若开机一直 "Busy Timeout!"，就是驱动类与屏控制器不匹配，换一个环境重烧即可
//  注意：WF0213 系列分辨率(104x212/128x250)小于 UI 版面(296x128)，
//  驱动可点亮但界面会被裁掉右/下边缘，仅适合驱动验证，不适合日常使用
// ============================================================================
#if defined(EPD_PANEL_T5) || defined(EPD_DRIVER_T5) // EPD_DRIVER_T5 为旧宏，保留兼容
#define EPD_PANEL_CLASS GxEPD2_290_T5
#elif defined(EPD_PANEL_T5D)
#define EPD_PANEL_CLASS GxEPD2_290_T5D
#elif defined(EPD_PANEL_WF29T1)
#define EPD_PANEL_CLASS GxEPD2_290_WF29T1 // 威峰价签屏：序列/LUT/极性全按社区已验证 demo
#elif defined(EPD_PANEL_T94)
#define EPD_PANEL_CLASS GxEPD2_290_T94
#elif defined(EPD_PANEL_I6FD)
#define EPD_PANEL_CLASS GxEPD2_290_I6FD
#elif defined(EPD_PANEL_213_UC)
#define EPD_PANEL_CLASS GxEPD2_213_T5D
#elif defined(EPD_PANEL_213_SSD)
#define EPD_PANEL_CLASS GxEPD2_213_BN
#elif defined(EPD_PANEL_213_IL)
#define EPD_PANEL_CLASS GxEPD2_213_flex
#elif defined(EPD_PANEL_290C)
#define EPD_PANEL_CLASS GxEPD2_290_C90c // 2026-11-16 实测：屏为微雪2.9B V4同款(SSD1680)，非 Z10(IL0373)
#elif defined(EPD_PANEL_420_T91)
#define EPD_PANEL_CLASS GxEPD2_420_GDEY042T91 // 4.2寸 400x300 SSD1683（GDEY042T91）
#elif defined(EPD_PANEL_420)
#define EPD_PANEL_CLASS GxEPD2_420 // 4.2寸 400x300 IL0398（GDEW042T2，BUSY 低=忙）
#elif defined(EPD_PANEL_420_M01)
#define EPD_PANEL_CLASS GxEPD2_420_M01 // 4.2寸 400x300 UC8176
#elif defined(EPD_PANEL_420C)
#define EPD_PANEL_CLASS GxEPD2_420c // 4.2寸三色 400x300 IL0398 3C（GDEW042Z10 族）
#elif defined(EPD_PANEL_420C_Z21)
#define EPD_PANEL_CLASS GxEPD2_420c_Z21 // 4.2寸三色 400x300 SSD16xx 3C（Z21）
#else
#define EPD_PANEL_CLASS GxEPD2_290
#endif
// ---- 屏体 VCOM 校准能力（2026-11-16）----------------------------------------
// EPD_VCOM_CALIB：1 = T5(UC8151D) 档表；2 = IL3820(290/E029A01，含未定义宏的默认环境) 档表；
//                 未定义 = 该驱动不支持，设置菜单不出"屏幕校准"项。
// EPD_VCOM_NVS_KEY：校准值按屏种分键存放——同一块主板换屏重烧固件时，
//                  共用一键会让 T5 的 ±0.8V 补码值被 IL3820 当 0x2C 寄存器裸值用（伤屏）。
#if defined(EPD_PANEL_T5) || defined(EPD_DRIVER_T5)
#define EPD_VCOM_CALIB 1
#define EPD_VCOM_NVS_KEY "epdvcom"
#elif !defined(EPD_PANEL_T5D) && !defined(EPD_PANEL_T94) && !defined(EPD_PANEL_I6FD) && \
      !defined(EPD_PANEL_213_UC) && !defined(EPD_PANEL_213_SSD) && !defined(EPD_PANEL_213_IL) && \
      !defined(EPD_PANEL_290C) && !defined(EPD_PANEL_WF29T1) && \
      !defined(EPD_PANEL_420_T91) && !defined(EPD_PANEL_420) && !defined(EPD_PANEL_420_M01) && \
      !defined(EPD_PANEL_420C) && !defined(EPD_PANEL_420C_Z21) // 290C/WF29T1/420系 驱动不读 VCOM 覆盖，校准页对其无效，不出该菜单
#define EPD_VCOM_CALIB 2
#define EPD_VCOM_NVS_KEY "epdvcom290"
#endif
// --------------------------------------------------------------------------------
// 三色屏必须用 GxEPD2_3C 包装（双缓冲黑/红平面）；黑白屏仍用 GxEPD2_BW。
// 两者的公开调用面一致（clearScreen/setFullWindow/display(bool)/powerOff/init），
// 全工程代码无需区分。3C 下 GFX 颜色 0=黑 1=白 行为不变，红色=显式 GxEPD_RED。
#if defined(EPD_PANEL_290C) || defined(EPD_PANEL_420C) || defined(EPD_PANEL_420C_Z21)
extern GxEPD2_3C<EPD_PANEL_CLASS, EPD_PANEL_CLASS::HEIGHT> display;
#else
extern GxEPD2_BW<EPD_PANEL_CLASS, EPD_PANEL_CLASS::HEIGHT> display;
#endif
extern U8G2_FOR_ADAFRUIT_GFX u8g2Fonts;

extern bool force_full_update;
extern int part_refresh_count;
extern int epd_part_max; // 2026-11-02 全刷间隔（nvs key "partmax"，2~40，默认15），hal.init() 加载
extern uint8_t night_sleep;          // 夜间模式屏幕状态，0：不在夜间模式，1：晚安，2：早上好
extern uint8_t night_sleep_today; // 今天是否进入过夜间模式
extern bool LuaRunning;            //全局变量，表示Lua服务器是否运行，用于防止调试时误退出

#define PARAM_GPS "p1"
#define PARAM_FULLUPDATE "p2"
#define PARAM_SLEEPATNIGHT "p3"
#define PARAM_SLEEPATNIGHT_START "p4"
#define PARAM_SLEEPATNIGHT_END "p5"
#define PARAM_SSID "p6"
#define PARAM_PASS "p7"
#define PARAM_CLOCKONLY "p8"

void processRain(float max);
void beginWebServer();
void updateWebServer();
const uint8_t *getBatteryIcon();

#include "hal.h"
#include "weather.h"
#include "myNTP.h"
#include "AppManager.h"
#include "GUI.h"
#include "settings.h"
#include "alarm.h"
#include "peripherals.h"
#include "Buzzer.h"
#include "lua_trans.h"
extern const char *getRealPath(const char *fpath);
extern void setPath(const char *path);

// 2026-11-16：App 兜底守护。放在最末，使 delay 宏只作用于各 .cpp 中
// A_Config 之后的代码（库头文件声明已在前面完成，不受宏影响）。
// 效果：全工程 delay() 自动喂看门狗心跳（任务过滤在函数内部）。
#include "appProtection.h"