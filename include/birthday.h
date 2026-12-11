#pragma once
// ============================================================================
//  birthday.h —— 生日提醒共用计算（2026-11-13）
//
//  凡显示"节气倒计时"的地方都要与"距最近一人生日"交替显示（用户需求），
//  本头文件把判决与文案计算收敛为唯一来源：
//      appHome（精美时钟中栏）/ appClockOnly（仅时钟底栏左）/
//      appHome2（精美时钟2底栏中）。
//  appCalendar（月历行4）内保留一份同构的自包含拷贝（已实机验收，为避免
//  回归不动它）；若日后改动本文件的算法，请同步校准那份拷贝与
//  case_adapt/test_bday_logic.py（离线 1:1 移植，212 用例）。
//
//  数据源 config.birthdays（网页配置页维护，最多 5 人）：
//      [{"n":"姓名","l":0公历/1农历,"m":月,"d":日}, ...]
//  判决规则（各 App 统一）：
//      showBday = 有可显示的寿星 && (!有节气数据 || 本 App 的交替标志)
//      未登记任何生日 -> 恒显节气；节气数据范围外 -> 恒显生日；都没有 -> 留空。
//  交替标志由各 App 自持：RTC_DATA_ATTR bool，display(false) 全刷分支后翻转
//  （各页面互不干扰；深睡=重启也不丢）。
//
//  依赖（调用方翻译单元需先包含）：A_Config.h 的 extern config、
//  u8g2Fonts 全局（bdayFitText 量宽用，调用前需已设 wqy12 正文字体）。
// ============================================================================
#include <Arduino.h>
#include <string.h>
#include <A_Config.h>    // extern DynamicJsonDocument config + ArduinoJson
#include <solarterms.h>  // termJdn（公历 -> 儒略日序数）
#include <solar2lunar.h> // solarToLunar（公历 -> 农历）

struct BdayItem
{
    char name[24]; // UTF-8，网页端限 6 汉字
    int m;         // 1..12
    int d;         // 1..30
    bool lunar;
};

static inline int bdayLoad(BdayItem *items, int maxN)
{
    int n = 0;
    // Const 视图只读：非 const 的 config["birthdays"] 在键不存在时会插入空键、
    // 白白消耗 JSON 池（6.18 行为），Const 下标则只读返回 null -> 空数组
    JsonVariantConst cfg = config;
    JsonArrayConst arr = cfg["birthdays"].as<JsonArrayConst>();
    for (JsonVariantConst o : arr)
    {
        if (n >= maxN)
            break;
        const char *nm = o["n"];
        int m = o["m"] | 0, d = o["d"] | 0, l = o["l"] | 0;
        if (nm == NULL || nm[0] == 0 || m < 1 || m > 12 || d < 1 || d > 30)
            continue;
        strncpy(items[n].name, nm, sizeof(items[n].name) - 1);
        items[n].name[sizeof(items[n].name) - 1] = 0;
        items[n].m = m;
        items[n].d = d;
        items[n].lunar = (l != 0);
        n++;
    }
    return n;
}

static inline int bdayDaysInMonth(int y, int m) // m: 1..12
{
    static const int dm[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dm[m - 1];
}

// termJdn 的逆运算：儒略日序数 -> 公历日期（Howard Hinnant civil_from_days）
static inline void bdayJdnToDate(long jd, int *y, int *m, int *d)
{
    long z = jd + 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = (long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    unsigned mm = mp + (mp < 10 ? 3 : -9);
    *y = (int)(yy + (mm <= 2 ? 1 : 0));
    *m = (int)mm;
    *d = (int)dd;
}

// 公历生日距下一次出现的天数（今天=0；2月29日在平年顺延到2月28日过）
static inline int bdayDaysSolar(int ty, int tm, int td, int bm, int bd)
{
    long today = termJdn(ty, tm, td);
    long t = termJdn(ty, bm, bd > bdayDaysInMonth(ty, bm) ? bdayDaysInMonth(ty, bm) : bd);
    if (t < today)
        t = termJdn(ty + 1, bm, bd > bdayDaysInMonth(ty + 1, bm) ? bdayDaysInMonth(ty + 1, bm) : bd);
    return (int)(t - today);
}

// 农历生日距下一次出现的天数（今天=0）。
// 闰月归并：只按"数字月"匹配，闰X月与X月谁先到算谁；
// 三十归并：该农历月没有三十时，按廿九（月最后一天）过。
static inline int bdayDaysLunar(int ty, int tm, int td, int bm, int bd)
{
    long today = termJdn(ty, tm, td);
    for (int n = 0; n <= 400; n++) // 农历一年内必有下一次，400 天富余
    {
        int y, m, d;
        bdayJdnToDate(today + n, &y, &m, &d);
        if (y > 2098) // solarToLunar 数据表止于 2099，留出 +1 天探测余量
            break;
        LunarDate ld = solarToLunar(y, m, d);
        if (ld.month != bm)
            continue;
        if (ld.day == bd)
            return n;
        if (bd == 30 && ld.day == 29)
        {
            int y2, m2, d2;
            bdayJdnToDate(today + n + 1, &y2, &m2, &d2);
            LunarDate nx = solarToLunar(y2, m2, d2);
            if (nx.day == 1 && nx.month != ld.month) // 次日进新月 => 廿九即月末，视作"三十"
                return n;
        }
    }
    return -1;
}

// 登记名单中距最近的一人：返回登记人数；*whoOut/*daysOut 输出结果（无人时 NULL/-1）
static inline int bdayNearest(BdayItem *items, int cap, int ty, int tm, int td,
                              const BdayItem **whoOut, int *daysOut)
{
    int n = bdayLoad(items, cap);
    const BdayItem *who = NULL;
    int days = -1;
    for (int i = 0; i < n; i++)
    {
        int dd = items[i].lunar ? bdayDaysLunar(ty, tm, td, items[i].m, items[i].d)
                                : bdayDaysSolar(ty, tm, td, items[i].m, items[i].d);
        if (dd >= 0 && (who == NULL || dd < days)) // 并列取登记靠前的
        {
            days = dd;
            who = &items[i];
        }
    }
    *whoOut = who;
    *daysOut = days;
    return n;
}

// 生日行文本并按预算自适应压缩：
//   首选"距X生日还有N天" → 放不下退"X生日还有N天" → 再放不下名字截断补…
//   生日当天用"X生日快乐"。依赖调用前 u8g2Fonts 已设为 wqy12 正文字体。
static inline void bdayFitText(const char *name, int days, int budget, char *out, size_t n)
{
    char tail[28];
    if (days <= 0)
        snprintf(tail, sizeof(tail), "生日快乐");
    else
        snprintf(tail, sizeof(tail), "生日还有%d天", days);
    char cand[56];
    if (days > 0)
    {
        snprintf(cand, sizeof(cand), "距%s%s", name, tail);
        if (u8g2Fonts.getUTF8Width(cand) <= budget)
        {
            snprintf(out, n, "%s", cand);
            return;
        }
    }
    snprintf(cand, sizeof(cand), "%s%s", name, tail);
    if (u8g2Fonts.getUTF8Width(cand) <= budget)
    {
        snprintf(out, n, "%s", cand);
        return;
    }
    // 名字按 UTF-8 字符逐个保留到放得下为止，结尾补省略号
    int avail = budget - u8g2Fonts.getUTF8Width(tail) - u8g2Fonts.getUTF8Width("…");
    char nmCut[24] = "";
    int acc = 0;
    for (const char *p = name; *p;)
    {
        unsigned char c = (unsigned char)*p;
        int len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        char ch[5] = {0, 0, 0, 0, 0};
        for (int k = 0; k < len && p[k]; k++) ch[k] = p[k];
        int cw = u8g2Fonts.getUTF8Width(ch);
        if (acc + cw > avail)
            break;
        strncat(nmCut, ch, sizeof(nmCut) - strlen(nmCut) - 1);
        acc += cw;
        p += len;
    }
    snprintf(cand, sizeof(cand), "%s…%s", nmCut, tail);
    snprintf(out, n, "%s", cand);
}
