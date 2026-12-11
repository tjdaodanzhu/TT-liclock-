#include "AppManager.h"
#include <home_render.h>
#include <solarterms.h>
#include <solar2lunar.h>
#include <birthday.h>
static const uint8_t clock_bits[] = {
   0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x1f, 0x00, 0x00, 0xfe, 0x7f, 0x00,
   0x80, 0x1f, 0xf8, 0x01, 0xc0, 0x03, 0xe0, 0x03, 0xe0, 0x01, 0x80, 0x07,
   0xf0, 0x00, 0x00, 0x0f, 0x78, 0x80, 0x01, 0x1e, 0x38, 0x80, 0x01, 0x1c,
   0x1c, 0x80, 0x01, 0x38, 0x1c, 0x80, 0x01, 0x30, 0x0e, 0x80, 0x01, 0x70,
   0x0e, 0x80, 0x01, 0x70, 0x06, 0x80, 0x01, 0x60, 0x06, 0x80, 0x01, 0x60,
   0x06, 0x80, 0x01, 0x60, 0x06, 0x80, 0x03, 0x60, 0x06, 0x80, 0x07, 0x60,
   0x06, 0x00, 0x0e, 0x60, 0x0e, 0x00, 0x1c, 0x70, 0x0e, 0x00, 0x38, 0x30,
   0x1c, 0x00, 0x10, 0x38, 0x1c, 0x00, 0x00, 0x38, 0x38, 0x00, 0x00, 0x1c,
   0x78, 0x00, 0x00, 0x1e, 0xf0, 0x00, 0x00, 0x0f, 0xe0, 0x01, 0x80, 0x07,
   0xc0, 0x07, 0xe0, 0x03, 0x80, 0x1f, 0xf8, 0x01, 0x00, 0xfe, 0x7f, 0x00,
   0x00, 0xf8, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00 };
class AppClockOnly : public AppBase
{
private:
    /* data */
public:
    AppClockOnly()
    {
        name = "clockonly";
        title = "仅时钟";
        description = "仅时钟：节气/生日倒计时、农历";
        image = clock_bits;
    }
    void setup();
};
static AppClockOnly app;
extern const char *dayOfWeek[];

// 底栏左列"节气/生日"交替标志（RTC 内存，深睡保留；每次全刷后翻转，
// 判决与文案计算见 include/birthday.h）
RTC_DATA_ATTR static bool clockShowBday = false;

// 时钟页渲染：由 appClockOnly 与 appHome 共用（声明见 home_render.h）
// 版式（296x128）：
//   y0..15   顶部信息条：日期/星期（左）+ 温湿度（右对齐）+ 电池图标（最右）
//   y17      顶部横线（文字位于线条上方）
//   y31..94  大号时间 inb63_mn（等宽数字，基线93；字格51x82，数字墨迹高63px）
//   y110     底部横线（保留）
//   y125     左：节气倒计时⇄最近一人生日倒计时交替（每次全刷后切换，birthday.h）；
//            右：农历（"丙午[马]年 九月廿一"式）
// 绘制顺序：先画时间，再画顶部信息条，横线最后落笔。fontMode(1) 下文字带白色
// 底框，后画的大字会擦掉先画的横线；当前版式 inb63 墨迹顶 y31 本就不碰 y17，
// 但保持该顺序可在未来换大字号时让重叠直接暴露，而不是被底框掩盖。
void clockface_render()
{
    display.clearScreen();
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(0);
    u8g2Fonts.setBackgroundColor(1);

    // ---- 中间：大号时间（inb63_mn：等宽数字防分钟抖动；等宽字格51px，整串约255px）----
    // 该字体冒号偏低（实测冒号墨迹中心比数字中心低11px，下点沉底），
    // 故分三段绘制：小时、冒号(基线上移11px做视觉居中)、分钟。等宽字格可手算坐标。
    u8g2Fonts.setFont(u8g2_font_inb63_mn);
    char hhStr[3], mmStr[3];
    sprintf(hhStr, "%02d", hal.timeinfo.tm_hour);
    sprintf(mmStr, "%02d", hal.timeinfo.tm_min);
    int wH = u8g2Fonts.getUTF8Width(hhStr); // 两个等宽数字格
    int wC = u8g2Fonts.getUTF8Width(":");   // 一个冒号格
    int xLeft = (296 - (wH * 2 + wC)) / 2;
    u8g2Fonts.setCursor(xLeft, 93);
    u8g2Fonts.print(hhStr);
    u8g2Fonts.setCursor(xLeft + wH, 93 - 11);
    u8g2Fonts.print(":");
    u8g2Fonts.setCursor(xLeft + wH + wC, 93);
    u8g2Fonts.print(mmStr);

    // ---- 顶部信息条（基线12，位于横线上方）----
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    char dateStr[40];
    int wd = hal.timeinfo.tm_wday; // RTC 异常时防越界读 dayOfWeek[]（越界=随机指针打印乱码）
    if (wd < 0 || wd > 6)
        wd = 0;
    sprintf(dateStr, "%02d月%02d日 星期%s", hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday, dayOfWeek[wd]);
    u8g2Fonts.setCursor(10, 12);
    u8g2Fonts.print(dateStr);
    // 温湿度（2026-11-04 用户定版式）：紧跟"星期X"之后显示"温度：27.7℃ 湿度：67%"。
    // 旧版式右对齐"27.7℃ 67%RH"在屏上与相邻元素挤叠，且对齐依赖 getUTF8Width 反推，废弃。
    // 字宽实测（wqy12_t_gb2312 字模解析）：日期串≈90px，温湿度串≈143px（含前置两空格），
    // 合计 100+143=243px < 电池图标左缘 271px，正常永不碰线；仍加守卫，超宽则整段不画。
    if (peripherals.checkAvailable(PERIPHERALS_AHT20_BIT) == 0)
    {
        sensors_event_t hum_event, temp_event; // 本仓库 AHTX0 两参签名：getEvent(湿度, 温度)
        if (peripherals.aht.getEvent(&hum_event, &temp_event))
        {
            // 温度叠加用户校正偏移（pref "temoff" 0.1℃单位，设置->温度校正写入）
            float t = temp_event.temperature + hal.pref.getInt("temoff", 0) / 10.0f;
            float h = hum_event.relative_humidity;
            if (!isnan(t) && !isnan(h))
            {
                char thStr[40];
                sprintf(thStr, "  温度：%.1f℃ 湿度：%.0f%%", t, h);
                int xTh = 10 + u8g2Fonts.getUTF8Width(dateStr);
                if (xTh + u8g2Fonts.getUTF8Width(thStr) <= 296 - 25 - 4) // 不碰电池图标(271起)
                {
                    u8g2Fonts.setCursor(xTh, 12);
                    u8g2Fonts.print(thStr);
                }
            }
        }
    }
    display.drawXBitmap(296 - 25, 0, getBatteryIcon(), 20, 16, 0); // 电池图标 y0..15，不与横线重叠
    display.drawFastHLine(0, 17, 296, 0);                          // 顶部横线（最后画，重叠可见）

    // ---- 底部：横线保留，左列"节气倒计时⇄最近一人生日倒计时"交替
    //（2026-11-13 需求：凡节气倒计时处都交替；规则同月历——未登记生日恒显
    // 节气，节气范围外恒显生日），右侧农历日期（丙午[马]年 九月廿一） ----
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    display.drawFastHLine(0, 110, 296, 0);
    // 农历串先量宽定左缘（lunarX），给左列生日串做宽度预算：
    // 农历串最长约"甲辰[龙]年 闰六月廿九"(~135px) -> lunarX 最小 ~151；
    // 左列最坏情况仍放得下"X生日还有N天"级文案（见 birthday.h 三级压缩）。
    LunarDate lunar = solarToLunar(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday);
    char gz[20], md[20], lunarBuf[44];
    lunarYearGanzhi(lunar.year, gz, sizeof(gz));
    lunarDateString(lunar, md, sizeof(md));
    snprintf(lunarBuf, sizeof(lunarBuf), "%s %s", gz, md);
    int lw = u8g2Fonts.getUTF8Width(lunarBuf);
    const int lunarX = 296 - 10 - lw; // 右边缘留 10px

    char stBuf[32] = "";
    SolarTermCountdown st;
    const bool stOk = nextSolarTerm(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1,
                                    hal.timeinfo.tm_mday, &st);
    if (stOk)
        solarTermCountdownText(st, stBuf, sizeof(stBuf));

    BdayItem bitems[5];
    const BdayItem *bWho = NULL;
    int bDays = -1;
    int nbday = bdayNearest(bitems, 5, hal.timeinfo.tm_year + 1900,
                            hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday, &bWho, &bDays);
    const bool showBday = (bWho != NULL) && (!stOk || clockShowBday);

    char leftBuf[56] = "";
    if (showBday)
    {
        // 预算：x10 起，到农历串左缘前留 8px（原节气串最长 ~92px，预算恒富余）
        bdayFitText(bWho->name, bDays, lunarX - 8 - 10, leftBuf, sizeof(leftBuf));
    }
    else if (stBuf[0])
    {
        snprintf(leftBuf, sizeof(leftBuf), "%s", stBuf);
    }
    if (leftBuf[0])
    {
        u8g2Fonts.setCursor(10, 125);
        u8g2Fonts.print(leftBuf);
    }
    u8g2Fonts.setCursor(lunarX, 125);
    u8g2Fonts.print(lunarBuf);
    Serial.printf("[生日][仅时钟] 登记%d人 最近:%s(%d天) | 节气:%s(%d天) | 本次显示:%s\n",
                  nbday,
                  bWho ? bWho->name : "-", bDays,
                  stOk ? st.name : "-", stOk ? st.daysUntil : -1,
                  showBday ? "生日" : (stOk ? "节气" : "空"));

    // 2026-11-04 诊断：把决策输入与耗时打出来。
    // FULL 实测约 2~4s（0x12 走全刷波形），PART 约 0.3~0.5s（差分波形单相位），
    // 即使不看画面，凭耗时也能分辨代码实际走了哪条分支。
    bool force_pre = force_full_update;
    int cnt_pre = part_refresh_count;
    bool want_full = (force_pre || cnt_pre >= epd_part_max);
    uint32_t t0 = millis();
    if (want_full)
    {
        display.display(false);
        force_full_update = false;
        part_refresh_count = 0;
        clockShowBday = !clockShowBday; // 需求 2026-11-13：每次全刷后，左列"节气/生日"行切换
    }
    else
    {
        display.display(true);
        part_refresh_count++;
    }
    Serial.printf("[EPD] wake=%d force=%d cnt=%d/%d -> %s %lums\n",
                  (int)esp_sleep_get_wakeup_cause(), (int)force_pre, cnt_pre, epd_part_max,
                  want_full ? "FULL" : "PART", (unsigned long)(millis() - t0));
}

void AppClockOnly::setup()
{
    // 时钟页需要温湿度：按 Lua 模块惯例用 load_append 追加 AHT20，
    // 不占用 peripherals_requested（否则 AHT20 缺失时本 App 会被 AppManager 从列表隐藏）
    peripherals.load_append(PERIPHERALS_AHT20_BIT);
    clockface_render();
    appManager.noDeepSleep = false;
    appManager.nextWakeup = 61 - hal.timeinfo.tm_sec;
}
