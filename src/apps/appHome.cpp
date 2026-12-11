// ============================================================================
//  appHome.cpp —— 精美时钟首页 v2
//
//  2026-11-04 按用户要求：取消原"时钟+课表"轮换显示模式，整页改为参照
//  模板图的精美时钟版式；同日实机反馈五项修正：
//   1) "温度/湿度"标签居中对齐数值组（原左对齐）
//   2) ℃/% 与数字重叠 -> 根因见下方"库行为要点1"，排字改按步进和定位
//   3) 温湿度显示为 大字整数 + 小字".6℃"/"%"（如 27.6℃：27大、.6℃小）
//   4) 时钟字体拉大：fub42(墨迹高43) -> fub49(50) -> logisoso 细长体系列
//      （典型态 62 号墨迹高62，最宽 78 号，带 8 档自动降档保护）
//   5) 天气药丸黑块无字 -> 根因见下方"库行为要点2"，白字改透明模式绘制
//  课表数据仍照常加载，仅保留"上课前蜂鸣提醒"功能（不再上屏显示）。
//
//  版式 v2（296x128，case_adapt/pretty_home2.py 三态栅格化逐元素断言）：
//   y2..15    顶部：左"室外24℃"（下划线） 中"距立冬还有2天"⇄"距X生日还有N天"
//             （2026-11-13 需求：与月历同款交替——每次全刷后切换；未登记生日
//             恒显节气；节气数据范围外恒显生日；宽度按左右信息条之间的预算压缩）
//             右"室外88%"（下划线）
//   y17..105  中部：大号时间 logisoso_tn 细长体（典型 62 号：数字31x62 步进40，
//             冒号上移5px，基线92）；两侧数值组过宽时按
//             78/62/58/54/50/46/42/38 八档降档（档位表由 pretty_home2.py
//             ladder() 从字模实测推导，注释内 TABLE 与 tfs[] 一致），
//             保证时间墨迹与两侧数值组之间至少 5px 间隙
//   左右两列：基线70 —— "27"大字 fub20 + ".6℃"小字 wqy12 同基线（湿度"67"+小号%）；
//             基线92 —— "温度/湿度"标签居中对齐整组数值（左列起点5，右列墨迹右缘290）
//   y108      底部横线（左右两段，中间让给天气药丸；无药丸则通栏）
//   y110..126 左：电池图标+百分比/USB  中：黑底白字天气药丸（缺天气→农历） 右："11月04日 周三"
//
//  库行为要点（U8g2_for_Adafruit_GFX 本仓库版，两处实机异常的共同根因）：
//   1) getUTF8Width 返回"墨迹宽"（末字按实际墨迹宽+x偏移校正），而 print 的光标
//      推进是各字 delta 步进和——用 getUTF8Width 的结果去定位后续字符会向左偏，
//      这正是前版 ℃/% 压在数字上的原因。排字定位一律用 u8AdvWidth()（步进和）；
//      只有墨迹边缘判定（居中对齐、碰撞检测）才用 getUTF8Width。
//   2) setFontMode(n)：n=1 透明（只画前景像素）、n=0 不透明（背景像素也画），
//      且 setFont 内部会把模式重置回 0。黑底白字必须先 setFontMode(1) 再打印，
//      否则文字先被自己的白色背景框糊掉——即前版药丸"只有黑块没有字"。
//
//  省电与原首页一致：每分钟深睡唤醒重绘一帧，局刷/全刷门控不变。
// ============================================================================
#include "AppManager.h"
#include <timetable.h>
#include <home_render.h>
#include <solarterms.h>
#include <solar2lunar.h>
#include <birthday.h>

extern const char *dayOfWeek[];

// 顶栏中栏"节气/生日"交替标志（RTC 内存，深睡保留；每次全刷后翻转，
// 判决与文案计算见 include/birthday.h）
RTC_DATA_ATTR static bool homeShowBday = false;

static const uint8_t home_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x0f, 0x00, 0x00, 0xe0, 0x38, 0x00, 0x00, 0x30, 0x62, 0x00, 0x00,
    0x18, 0xc2, 0x00, 0x00, 0x08, 0x82, 0x00, 0x00, 0x0c, 0x82, 0xfd, 0x7f,
    0x04, 0x02, 0xfd, 0x7f, 0x04, 0x07, 0x01, 0x00, 0x04, 0x08, 0x01, 0x00,
    0x0c, 0xb0, 0x01, 0x00, 0x08, 0x80, 0x00, 0x00, 0x18, 0xc0, 0x00, 0x00,
    0x30, 0x60, 0x00, 0x00, 0xe0, 0x38, 0xfc, 0x7f, 0x80, 0x0f, 0xfc, 0x7f,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xfc, 0x7f, 0x00, 0x00, 0xfc, 0x7f, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0xff, 0x00, 0x00,
    0xf8, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

// 彩云天气代码 → 中文（下标与 weather.cpp weather_codes 20 项一一对应）
static const char *const weather_cn[20] = {
    "晴", "晴", "多云", "多云", "阴",
    "轻度霾", "中度霾", "重度霾",
    "小雨", "中雨", "大雨", "暴雨",
    "雾",
    "小雪", "中雪", "大雪", "暴雪",
    "浮尘", "扬沙", "风"};

// 电量百分比文案：USB 供电时电压法失效，直接显示 "USB"；
// 电池按 3400/3700/3900/4150mV -> 0/25/65/100% 分段线性（与 getBatteryIcon 档位同调偏保守）
static void batteryText(char *buf, size_t n)
{
    if (hal.USBPluggedIn)
    {
        snprintf(buf, n, "USB");
        return;
    }
    int mv = hal.VCC;
    int pct;
    if (mv <= 3400) pct = 0;
    else if (mv <= 3700) pct = (mv - 3400) / 12;            // 0..25
    else if (mv <= 3900) pct = 25 + (mv - 3700) * 2 / 5;    // 25..65
    else if (mv <= 4150) pct = 65 + (mv - 3900) * 35 / 250; // 65..100
    else pct = 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    snprintf(buf, n, "%d%%", pct);
}

// 当前字体的字符串步进和（= print 之后光标实际推进量，用于排字定位）。
// 仅限纯 ASCII（数字/. - : ℃走 wqy12 的串不用本函数，改用 getUTF8Width 判墨迹边缘即可）；
// u8g2_GetGlyphWidth 返回 delta，本仓库版 u8g2 的 u8g2 成员与 glyph_x_offset 均为 public。
static int u8AdvWidth(const char *s)
{
    int t = 0;
    for (const char *p = s; *p; p++)
        t += u8g2_GetGlyphWidth(&u8g2Fonts.u8g2, (uint8_t)*p);
    return t;
}

static void pretty_clock_render()
{
    display.clearScreen();
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(0);
    u8g2Fonts.setBackgroundColor(1);

    const bool wOK = (weather.lastupdate != 0); // 天气文件缺失时 realtime 全零，必须隐藏

    // ============================ 顶部信息条 ============================
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    char buf[48];

    // 左：室外温度（无天气数据 -> "室外--℃"），文字下方带短横线（模板样式）
    if (wOK)
        snprintf(buf, sizeof(buf), "室外%d℃", (int)weather.realtime.temperature / 10);
    else
        snprintf(buf, sizeof(buf), "室外--℃");
    int w = u8g2Fonts.getUTF8Width(buf);
    u8g2Fonts.setCursor(8, 12);
    u8g2Fonts.print(buf);
    display.drawFastHLine(8, 15, w, 0);
    const int infoLeftEnd = 8 + w; // 左串墨迹右缘：中栏宽度预算用

    // 右：室外湿度
    if (wOK)
        snprintf(buf, sizeof(buf), "室外%d%%", (int)weather.realtime.humidity);
    else
        snprintf(buf, sizeof(buf), "室外--%%"); // 裸 % 会被 nano-printf 当残缺 %s → 读野指针崩溃，必须 %%（2026-11-16 修复）
    w = u8g2Fonts.getUTF8Width(buf);
    int xR = 288 - w;
    u8g2Fonts.setCursor(xR, 12);
    u8g2Fonts.print(buf);
    display.drawFastHLine(xR, 15, w, 0);

    // 中：节气倒计时 ⇄ 最近一人生日倒计时（模板"又是美好的一天"的位置）。
    // 判决与文案计算见 include/birthday.h（与月历/仅时钟/精美时钟2 同源）；
    // homeShowBday 每次全刷后翻转：
    // 未登记生日 → 恒显节气；节气数据范围外 → 恒显生日；谁都没有 → 留空。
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
    const bool showBday = (bWho != NULL) && (!stOk || homeShowBday);

    char midBuf[56] = "";
    if (showBday)
    {
        // 宽度预算：左"室外x℃"与右"室外x%"两串墨迹之间，左右各留 8px 间隙
        int budget = xR - 8 - (infoLeftEnd + 8);
        if (budget < 60)
            budget = 60; // 两侧都撑满时的极端下限（生日串本身已被三级压缩）
        bdayFitText(bWho->name, bDays, budget, midBuf, sizeof(midBuf));
    }
    else if (stBuf[0])
    {
        snprintf(midBuf, sizeof(midBuf), "%s", stBuf);
    }
    if (midBuf[0])
    {
        int wc = u8g2Fonts.getUTF8Width(midBuf);
        int xc = (296 - wc) / 2;
        // 预算内本不该越界，夹一次保平安：不许压到左右两侧信息条
        if (xc + wc > xR - 8)
            xc = xR - 8 - wc;
        if (xc < infoLeftEnd + 8)
            xc = infoLeftEnd + 8;
        u8g2Fonts.setCursor(xc, 12);
        u8g2Fonts.print(midBuf);
    }
    Serial.printf("[生日][首页] 登记%d人 最近:%s(%d天) | 节气:%s(%d天) | 本次显示:%s\n",
                  nbday,
                  bWho ? bWho->name : "-", bDays,
                  stOk ? st.name : "-", stOk ? st.daysUntil : -1,
                  showBday ? "生日" : (stOk ? "节气" : "空"));

    // ==================== 两侧：室内温湿度（AHT20） ====================
    float inT = NAN, inH = NAN;
    if (peripherals.checkAvailable(PERIPHERALS_AHT20_BIT) == 0)
    {
        sensors_event_t hum_event, temp_event; // 本仓库 AHTX0 两参签名：getEvent(湿度, 温度)
        if (peripherals.aht.getEvent(&hum_event, &temp_event))
        {
            // 温度叠加用户校正偏移（见 appHome2 同款注释；pref "temoff" 0.1℃单位）
            inT = temp_event.temperature + hal.pref.getInt("temoff", 0) / 10.0f;
            inH = hum_event.relative_humidity;
        }
    }

    const int X_L = 5;      // 左列数值起点
    const int X_R = 290;    // 右列数值墨迹右缘
    const int BASE_VAL = 70; // 数值基线（大小字同基线，27.6℃ 读作一行）
    const int BASE_LBL = 92; // "温度/湿度"标签基线
    char bigBuf[8], smallBuf[12];

    // ---- 左列：温度 "27"+".6℃"（大字 fub20 + 小字 wqy12，同基线） ----
    int leftInkEnd;
    int t10 = isnan(inT) ? -9999 : (int)lroundf(inT * 10.0f); // 十分位取整，如 27.6 -> 276
    if (t10 >= 0)
    {
        sprintf(bigBuf, "%d", t10 / 10);      // 大字整数部分（fub20 等宽步进15）
        sprintf(smallBuf, ".%d℃", t10 % 10); // 小字小数+单位
        u8g2Fonts.setFont(u8g2_font_fub20_tn);
        int advBig = u8AdvWidth(bigBuf);                      // 步进和：小字落点
        int inkBigEnd = X_L + u8g2Fonts.getUTF8Width(bigBuf); // 墨迹右缘：判定用
        u8g2Fonts.setCursor(X_L, BASE_VAL);
        u8g2Fonts.print(bigBuf);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setCursor(X_L + advBig, BASE_VAL);
        u8g2Fonts.print(smallBuf);
        int inkSmallEnd = X_L + advBig + u8g2Fonts.getUTF8Width(smallBuf);
        leftInkEnd = inkBigEnd > inkSmallEnd ? inkBigEnd : inkSmallEnd;
    }
    else
    {
        // 负温或无传感器：wqy12 小号整串（负号/℃ 都有）
        if (!isnan(inT))
            snprintf(bigBuf, sizeof(bigBuf), "%.1f℃", inT);
        else
            snprintf(bigBuf, sizeof(bigBuf), "--℃");
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setCursor(X_L, BASE_VAL);
        u8g2Fonts.print(bigBuf);
        leftInkEnd = X_L + u8g2Fonts.getUTF8Width(bigBuf);
    }
    // "温度"标签：整组数值（含小字）水平居中
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    {
        int lw = u8g2Fonts.getUTF8Width("温度");
        u8g2Fonts.setCursor((X_L + leftInkEnd) / 2 - lw / 2, BASE_LBL);
        u8g2Fonts.print("温度");
    }

    // ---- 右列：湿度 "67"+"%"（大字+小字，墨迹右缘对齐 X_R） ----
    int rightInkStart, xVR;
    if (!isnan(inH))
    {
        sprintf(bigBuf, "%d", (int)lroundf(inH));
        u8g2Fonts.setFont(u8g2_font_fub20_tn);
        int advBig = u8AdvWidth(bigBuf);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        int gwPct = u8g2Fonts.getUTF8Width("%"); // 实测墨迹宽 6
        xVR = X_R - advBig - gwPct;
        u8g2Fonts.setFont(u8g2_font_fub20_tn);
        u8g2Fonts.setCursor(xVR, BASE_VAL);
        u8g2Fonts.print(bigBuf);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setCursor(xVR + advBig, BASE_VAL);
        u8g2Fonts.print("%");
    }
    else
    {
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        xVR = X_R - u8g2Fonts.getUTF8Width("--%");
        u8g2Fonts.setCursor(xVR, BASE_VAL);
        u8g2Fonts.print("--%");
    }
    rightInkStart = xVR; // fub20 数字墨迹 x 偏移 ≥0，最左即光标位
    {
        int lw = u8g2Fonts.getUTF8Width("湿度");
        u8g2Fonts.setCursor((xVR + X_R) / 2 - lw / 2, BASE_LBL);
        u8g2Fonts.print("湿度");
    }

    // ==================== 中部：大时间（按两侧组宽自动选档） ====================
    // 改用 u8g2 细长时钟体 logisoso：数字墨迹顶满字身（62号数字墨迹31x62、
    // 等宽步进40），同宽预算下比 fub49(墨迹高50) 高出 24% 且字形窄长。
    // 冒号按"墨迹中心与数字中心对齐"上移（值=font_measure2.py 实测墨迹差/2），
    // 基线=数字墨迹在竖向带 [17,105]（顶栏下划线15下、底栏横线108上）垂直居中，
    // 逐档推导见 case_adapt/pretty_home2.py ladder()，TABLE 打印与下表逐项一致。
    struct TimeFontSel
    {
        const uint8_t *font;
        int colonShift;
        int base;
    };
    static const TimeFontSel tfs[] = {
        {u8g2_font_logisoso78_tn, 7, 100},
        {u8g2_font_logisoso62_tn, 5, 92},
        {u8g2_font_logisoso58_tn, 5, 90},
        {u8g2_font_logisoso54_tn, 4, 88},
        {u8g2_font_logisoso50_tn, 5, 86},
        {u8g2_font_logisoso46_tn, 4, 84},
        {u8g2_font_logisoso42_tn, 4, 82},
        {u8g2_font_logisoso38_tn, 3, 80},
    };
    const int NTFS = sizeof(tfs) / sizeof(tfs[0]);
    char hhStr[3], mmStr[3];
    sprintf(hhStr, "%02d", hal.timeinfo.tm_hour);
    sprintf(mmStr, "%02d", hal.timeinfo.tm_min);
    const TimeFontSel *pick = NULL;
    int pickXL = 0, advHH = 0, advC = 0, advMM = 0;
    for (int i = 0; i < NTFS; i++)
    {
        u8g2Fonts.setFont(tfs[i].font);
        advHH = u8AdvWidth(hhStr);
        advC = u8AdvWidth(":");
        advMM = u8AdvWidth(mmStr);
        int sum = advHH + advC + advMM;
        int xL = (296 - sum) / 2;
        u8g2_GetGlyphWidth(&u8g2Fonts.u8g2, (uint8_t)hhStr[0]); // 副作用取首字墨迹左偏移
        int inkL = xL + u8g2Fonts.u8g2.glyph_x_offset;
        int inkR = xL + sum - advMM + u8g2Fonts.getUTF8Width(mmStr); // 末段墨迹右缘
        if (inkL >= leftInkEnd + 5 && inkR <= rightInkStart - 5)
        {
            pick = &tfs[i];
            pickXL = xL;
            break;
        }
    }
    if (pick == NULL)
    {
        // 理论不可达（最窄档38号 HH:MM 步进和仅 91，两侧组最坏 71/239 也放得下），兜底保平安
        pick = &tfs[NTFS - 1];
        u8g2Fonts.setFont(pick->font);
        advHH = u8AdvWidth(hhStr);
        advC = u8AdvWidth(":");
        advMM = u8AdvWidth(mmStr);
        pickXL = (296 - (advHH + advC + advMM)) / 2;
    }
    u8g2Fonts.setFont(pick->font);
    u8g2Fonts.setCursor(pickXL, pick->base);
    u8g2Fonts.print(hhStr);
    u8g2Fonts.setCursor(pickXL + advHH, pick->base - pick->colonShift);
    u8g2Fonts.print(":");
    u8g2Fonts.setCursor(pickXL + advHH + advC, pick->base);
    u8g2Fonts.print(mmStr);

    // ============================ 底部栏 ============================
    // 中：天气药丸（黑底圆角+白字）。无天气数据时降级显示农历（如"九月廿一"）。
    char pillTxt[20] = "";
    if (wOK)
    {
        uint16_t wn = weather.realtime.weathernum;
        snprintf(pillTxt, sizeof(pillTxt), "%s", wn < 20 ? weather_cn[wn] : "未知");
    }
    else
    {
        LunarDate lunar = solarToLunar(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday);
        char md[20];
        lunarDateString(lunar, md, sizeof(md));
        snprintf(pillTxt, sizeof(pillTxt), "%s", md);
    }
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    const bool hasPill = (pillTxt[0] != 0);
    const int PILL_Y = 110, PILL_H = 17;
    int pillX0 = 6, pillW = 0;
    if (hasPill)
    {
        pillW = u8g2Fonts.getUTF8Width(pillTxt) + 28; // 左右各 14px 内边距
        pillX0 = (296 - pillW) / 2;
        if (pillX0 < 100) pillX0 = 100;               // 药丸再宽也不许压到左侧电量文字(止~70)
        if (pillX0 + pillW > 200) pillX0 = 200 - pillW; // 也不许压到右侧日期(起~206)
        display.fillRoundRect(pillX0, PILL_Y, pillW, PILL_H, 8, 0); // 黑底
        // 左右两段横线，中间让给药丸（模板样式）
        display.drawFastHLine(6, 108, pillX0 - 12, 0);
        display.drawFastHLine(pillX0 + pillW + 6, 108, 290 - (pillX0 + pillW + 6), 0);
        // 黑底白字：必须透明模式 is_transparent=1（setFontMode(1)）。
        // 本库 setFontMode(0) 反而是"背景也画"：bg=1 先铺白框再画白前景，
        // 文字被自己的白色背景糊掉——即上一版"黑块无字"的根因。
        u8g2Fonts.setFontMode(1);
        u8g2Fonts.setForegroundColor(1);
        u8g2Fonts.setCursor(pillX0 + 14, PILL_Y + 13);
        u8g2Fonts.print(pillTxt);
        u8g2Fonts.setForegroundColor(0);
    }
    else
    {
        display.drawFastHLine(6, 108, 284, 0); // 通栏横线
    }

    // 左：电池图标 + 电量/USB
    display.drawXBitmap(8, 111, getBatteryIcon(), 20, 16, 0);
    batteryText(buf, sizeof(buf));
    u8g2Fonts.setCursor(32, 124);
    u8g2Fonts.print(buf);

    // 右：日期 星期X
    int wd = hal.timeinfo.tm_wday; // RTC 异常时防越界读 dayOfWeek[]
    if (wd < 0 || wd > 6)
        wd = 0;
    sprintf(buf, "%02d月%02d日 周%s", hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday, dayOfWeek[wd]);
    u8g2Fonts.setCursor(290 - u8g2Fonts.getUTF8Width(buf), 124);
    u8g2Fonts.print(buf);

    // ==================== 刷新决策（与 clockface_render 同门控） ====================
    // FULL≈2~4s，PART≈0.3~0.5s；每 epd_part_max 次局刷插一次全刷去残影。
    bool force_pre = force_full_update;
    int cnt_pre = part_refresh_count;
    bool want_full = (force_pre || cnt_pre >= epd_part_max);
    uint32_t t0 = millis();
    if (want_full)
    {
        display.display(false);
        force_full_update = false;
        part_refresh_count = 0;
        homeShowBday = !homeShowBday; // 需求 2026-11-13：每次全刷后，中栏"节气/生日"行切换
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

class AppHome : public AppBase
{
public:
    AppHome()
    {
        name = "home";
        title = "精美时钟";
        description = "精美时钟：温湿度、节气/生日倒计时、天气";
        image = home_bits;
        // 三个键都作为深睡唤醒源：任意键唤醒后立即重画一帧
        wakeupIO[0] = PIN_BUTTONC;
        wakeupIO[1] = PIN_BUTTONL;
        wakeupIO[2] = PIN_BUTTONR;
        // 2026-11-04 起为单页版式，不再存在"上一页记录"需要清理：
        // exit/deepsleep 均不注册（AppManager 对空回调是安全空操作，
        // 原"每分钟必全刷"陷阱即源自 exit 被深睡 fallback 误调，见当日提交记录）。
    }
    void setup();
};

static AppHome appHome;

void AppHome::setup()
{
    // 两侧室内温湿度：追加加载 AHT20（不占用 peripherals_requested，
    // 否则传感器缺失时本 App 会被 AppManager 从列表隐藏；渲染端已有 NaN 保护）
    peripherals.load_append(PERIPHERALS_AHT20_BIT);
    // 首页仍代管课表"上课前蜂鸣提醒"（课表本身不再上屏显示；
    // 开关在 设置 -> 其它设置 -> 上课提醒）
    timetable.load();
    tt_checkReminder();

    pretty_clock_render();

    appManager.noDeepSleep = false;
    // 每分钟醒一次刷分钟位；上课提醒也需要分钟粒度
    appManager.nextWakeup = 61 - hal.timeinfo.tm_sec;
}
