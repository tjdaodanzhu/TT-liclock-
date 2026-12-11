// ============================================================================
//  appCalendar.cpp —— 月历 App（公历当月网格 + 农历）
//
//  UI：296x128 横屏（2026-11-12 改版：B左网格 + D右栏 混合版式）
//    左侧 196px：星期表头做成黑底白字通栏（0..14，周日为一周之始）
//                + 日期无框线排布：logisoso16 大数字，动态行距——第一行基线34、
//                  最后一行基线恒为125（贴屏幕底部），行间断点均分（5行月更疏朗）
//                + 周日列/周六列网点灰底（4px 点阵，墨水屏上呈浅灰，铺到末行基线+3）
//                + 今日 = 黑底圆 r10 + 白字；底部无收口线（留白，2026-11-12 用户定稿）
//    右侧 200px 起（x=198..199 双像素粗竖线分隔，内容全部右对齐到 x=293）：
//      "M月 YYYY"（基线12） / 当月日大号数字 logisoso62（基线76）
//      / "周X · 农历"（基线94） / 行4 = 节气倒计时 与 最近一人生日倒计时 交替
//       （基线110；2026-11-13 需求：每次全屏刷新后翻转；生日名单在网页配置页
//       维护，config.birthdays 最多5人，公历/农历均可，农历闰月按最早同数字月、
//       无三十按廿九；未设生日→恒显节气，无节气数据→恒显生日；
//       生日=今天显示"姓名生日快乐"） / 黑底白字"第N周"ISO周数徽章（y113..125，右贴边）
//
//  与课程表一样属于"时钟类"静态页面：没有翻页，跨日/跨月自动切换。
//
//  操作：
//    任意键 短按/唤醒 -> 强制重画一次（手动刷新）
//    左键长按 -> 返回（AppManager 默认）
//    中键长按 -> App 列表（AppManager 默认）
//    时序要点（2026-11-13）：深睡唤醒=整机重启，画完这一帧本会立刻回深睡。
//    YuToo 分支在 AppManager 睡眠闸口加了"按键唤醒后 6s 交互宽限期"：
//    刷屏结束后的 6 秒内（每按一键顺延）长按 L/C 仍然有效，不必按住熬过刷屏。
//
//  农历：include/solar2lunar.h（数据表覆盖 1901-2099）
// ============================================================================
#include "AppManager.h"
#include <solar2lunar.h>
#include <solarterms.h>

static const uint8_t calendar_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x60, 0x00,
    0x00, 0x06, 0x60, 0x00, 0x00, 0x06, 0x60, 0x00,
    0xF8, 0xFF, 0xFF, 0x1F, 0xF8, 0xFF, 0xFF, 0x1F,
    0xF8, 0xFF, 0xFF, 0x1F, 0xF8, 0xFF, 0xFF, 0x1F,
    0xF8, 0xFF, 0xFF, 0x1F, 0xF8, 0xFF, 0xFF, 0x1F,
    0xF8, 0xFF, 0xFF, 0x1F, 0x08, 0x00, 0x00, 0x10,
    0x08, 0x00, 0x00, 0x10, 0xC8, 0xE3, 0xF1, 0x3C,
    0xC8, 0xE3, 0xF1, 0x3C, 0xC8, 0xE3, 0xF1, 0x3C,
    0xC8, 0xE3, 0xF1, 0x3C, 0x08, 0xF0, 0x03, 0x10,
    0xC8, 0xF3, 0xF3, 0x3C, 0xC8, 0xF3, 0xF3, 0x3C,
    0xC8, 0xF3, 0xF3, 0x3C, 0xC8, 0xF3, 0xF3, 0x3C,
    0x08, 0xF0, 0x03, 0x10, 0xC8, 0xF3, 0xF3, 0x3C,
    0xC8, 0xE3, 0xF1, 0x3C, 0xC8, 0xE3, 0xF1, 0x3C,
    0xC8, 0xE3, 0xF1, 0x3C, 0x08, 0x00, 0x00, 0x10,
    0x08, 0x00, 0x00, 0x10, 0xF8, 0xFF, 0xFF, 0x1F,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

class AppCalendar : public AppBase
{
public:
    AppCalendar()
    {
        name = "calendar";
        title = "月历";
        description = "日历+农历+节气";
        image = calendar_bits;
        // 三个键都作为深睡唤醒源：任意键唤醒后强制重画一次
        wakeupIO[0] = PIN_BUTTONC;
        wakeupIO[1] = PIN_BUTTONL;
        wakeupIO[2] = PIN_BUTTONR;
    }
    void setup();
};
static AppCalendar appCalendar;

// 上次绘制对应的本地日期键（RTC 内存，深睡保留；跨日自动变）
RTC_DATA_ATTR static int32_t cal_drawnDayKey = -1;

// ---------------- 布局常量（296x128） ----------------
#define CAL_COL 28        // 日期列宽，7 列共 196px（2026-11-12 二改：竖线再右移、列距拉大）
#define CAL_HEAD_Y 13     // 星期表头基线
#define CAL_ROW0_Y 34     // 第一行日期基线（16px 数字顶 y≈18，离表头留 3px）
#define CAL_ROW_LAST 125  // 最后一行日期基线：恒贴屏幕底部，行距按行数动态均分
#define CAL_RIGHT_X 200   // 右侧信息区起点（200..296，右栏可用宽 ~94px，最长行约92px）
#define CAL_GRID_Y0 16    // 周末网点灰顶边（紧贴星期表头 0..15 之下）

static const char *const calDayNames[7] = {"日", "一", "二", "三", "四", "五", "六"};
static const char *const calWeekdays[7] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};

// 周末列网点灰底：4px 栅格每格一个像素、棋盘隔半取点（与 case_adapt 预览同逻辑）
static void calDither(int x0, int y0, int y1)
{
    for (int yy = y0; yy < y1; yy += 4)
        for (int xx = x0; xx < x0 + CAL_COL; xx += 4)
            if ((((xx + yy) >> 2) & 1) == 0)
                display.drawPixel(xx, yy, GxEPD_BLACK);
}

// ISO 8601 周数：把日期推到"本周四"，周四所在年的年内天数 / 7 + 1
static int calIsoWeek(struct tm t)
{
    int w = (t.tm_wday + 6) % 7; // 周一=0 ... 周日=6
    t.tm_mday += 3 - w;          // 推到周四（mktime 负责跨月归一化）
    mktime(&t);
    return t.tm_yday / 7 + 1;
}

static int daysInMonth(int y, int m) // m: 1..12
{
    static const int dm[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dm[m - 1];
}

// ---------------- 生日提醒（2026-11-13） ----------------
// 数据源 config.birthdays（网页配置页维护，最多5人）：
//   [{"n":"姓名","l":0公历/1农历,"m":月,"d":日}, ...]
// 交替显示开关 calShowBday 放 RTC 内存：深睡=重启也不丢，每次全屏刷后翻转。
struct BdayItem
{
    char name[24]; // UTF-8，网页端限 6 汉字
    int m;         // 1..12
    int d;         // 1..30
    bool lunar;
};

// 节气/birthday 行切换标志（RTC 内存，深睡保留；上电复位为 false=先显节气）
RTC_DATA_ATTR static bool calShowBday = false;

static int bdayLoad(BdayItem *items, int maxN)
{
    int n = 0;
    // 用 Const 视图读取：非 const 的 config["birthdays"] 在键不存在时会插入空键、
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

// termJdn 的逆运算：儒略日序数 -> 公历日期（Howard Hinnant civil_from_days）
static void jdnToDate(long jd, int *y, int *m, int *d)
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
static int bdayDaysSolar(int ty, int tm, int td, int bm, int bd)
{
    long today = termJdn(ty, tm, td);
    long t = termJdn(ty, bm, bd > daysInMonth(ty, bm) ? daysInMonth(ty, bm) : bd);
    if (t < today)
        t = termJdn(ty + 1, bm, bd > daysInMonth(ty + 1, bm) ? daysInMonth(ty + 1, bm) : bd);
    return (int)(t - today);
}

// 农历生日距下一次出现的天数（今天=0）。
// 闰月归并：只按"数字月"匹配，闰X月与X月谁先到算谁；
// 三十归并：该农历月没有三十时，按廿九（月最后一天）过。
static int bdayDaysLunar(int ty, int tm, int td, int bm, int bd)
{
    long today = termJdn(ty, tm, td);
    for (int n = 0; n <= 400; n++) // 农历一年内必有下一次，400 天富余
    {
        int y, m, d;
        jdnToDate(today + n, &y, &m, &d);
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
            jdnToDate(today + n + 1, &y2, &m2, &d2);
            LunarDate nx = solarToLunar(y2, m2, d2);
            if (nx.day == 1 && nx.month != ld.month) // 次日进新月 => 廿九即月末，视作"三十"
                return n;
        }
    }
    return -1;
}

// 生日行文本并按右栏预算自适应压缩：
//   首选"距X生日还有N天" → 放不下退"X生日还有N天" → 再放不下名字截断补…
//   生日当天用"X生日快乐"。依赖调用前 u8g2Fonts 已设为 wqy12 正文字体。
static void bdayFitText(const char *name, int days, int budget, char *out, size_t n)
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

// ---------------------------------------------------------------------------
static void calendar_render()
{
    // 2026-11-26 修复：整页绘制前先复位全屏窗口。设置等 App 的局刷窗口若残留，
    // drawPixel 会按旧窗口裁剪/错位，导致返回月历后整页空白。
    display.setFullWindow();
    display.clearScreen();
    struct tm t = hal.timeinfo;

    int year = t.tm_year + 1900;
    int month = t.tm_mon + 1;
    int dim = daysInMonth(year, month);

    // 1 号是星期几（tm_wday: 0=周日，正好与本页"周日起始"一致）
    struct tm first = t;
    first.tm_mday = 1;
    mktime(&first);
    int offset = first.tm_wday;

    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);

    // ======== 星期表头：黑底白字通栏 y:0..14（今日不做表头反色，靠圆圈区分） ========
    display.fillRect(0, 0, 7 * CAL_COL, 15, GxEPD_BLACK);
    u8g2Fonts.setForegroundColor(GxEPD_WHITE);
    u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
    for (int c = 0; c < 7; c++)
    {
        int w = u8g2Fonts.getUTF8Width(calDayNames[c]);
        u8g2Fonts.setCursor(c * CAL_COL + (CAL_COL - w) / 2, CAL_HEAD_Y);
        u8g2Fonts.print(calDayNames[c]);
    }
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);

    int rowsUsed = (offset + dim + 6) / 7; // 本月份占用的行数（4~6）

    // 动态行距：首行基线 34、末行基线恒 125（贴底），中间行按断点均分
    auto rowBase = [rowsUsed](int r) -> int {
        if (rowsUsed <= 1)
            return CAL_ROW_LAST;
        return CAL_ROW0_Y + (CAL_ROW_LAST - CAL_ROW0_Y) * r / (rowsUsed - 1);
    };

    // ======== 周末列网点灰底（先铺底，数字压在上面；铺到末行基线下 3px） ========
    calDither(0, CAL_GRID_Y0, CAL_ROW_LAST + 3);          // 周日列
    calDither(6 * CAL_COL, CAL_GRID_Y0, CAL_ROW_LAST + 3); // 周六列

    // ======== 日期排布（logisoso16 大数字，无框线；今日跳过，圆圈单独画） ========
    u8g2Fonts.setFont(u8g2_font_logisoso16_tn);
    for (int d = 1; d <= dim; d++)
    {
        if (d == t.tm_mday)
            continue;
        int idx = offset + d - 1;
        int x = (idx % 7) * CAL_COL;
        int base = rowBase(idx / 7);
        char buf[4];
        sprintf(buf, "%d", d);
        int w = u8g2Fonts.getUTF8Width(buf);
        u8g2Fonts.setCursor(x + (CAL_COL - w) / 2, base);
        u8g2Fonts.print(buf);
    }

    // ======== 今日 = 黑底圆 r10 + 白字（方案A样式） ========
    // 圆内白字必须用 12px 细体：logisoso16 粗点阵在白字黑底时笔画间隙仅 1~2px，
    // 墨水屏局刷会把白字糊成一坨（2026-11-12 实物验证）；圆外黑字仍用 16px 粗体
    {
        int idx = offset + t.tm_mday - 1;
        int cx = (idx % 7) * CAL_COL;
        int base = rowBase(idx / 7);
        display.fillCircle(cx + CAL_COL / 2, base - 7, 10, GxEPD_BLACK);
        char buf[4];
        sprintf(buf, "%d", t.tm_mday);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        int w = u8g2Fonts.getUTF8Width(buf);
        u8g2Fonts.setForegroundColor(GxEPD_WHITE);
        u8g2Fonts.setBackgroundColor(GxEPD_BLACK); // 透明模式下字模盒内补黑，防灰边
        u8g2Fonts.setCursor(cx + (CAL_COL - w) / 2, base - 3); // 基线=圆心(base-7)+4，视觉居中
        u8g2Fonts.print(buf);
        u8g2Fonts.setForegroundColor(GxEPD_BLACK);
        u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    }

    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312); // 右栏恢复 12px 中文

    // ============ 右侧信息区（D 版式：粗竖线 + 右对齐到 x=293 + 周数徽章） ============
    const int RRE = 293; // 右栏右缘（贴屏幕右边留 3px）
    char buf[40];
    int w;

    // ---- 分隔：x=198/199 双像素粗竖线（CAL_RIGHT_X-2/-1） ----
    display.drawFastVLine(CAL_RIGHT_X - 2, 4, 121, GxEPD_BLACK);
    display.drawFastVLine(CAL_RIGHT_X - 1, 4, 121, GxEPD_BLACK);

    // ---- 行1："M月 YYYY"（基线12，右对齐） ----
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    sprintf(buf, "%d月 %d", month, year);
    w = u8g2Fonts.getUTF8Width(buf);
    u8g2Fonts.setCursor(RRE - w, 12);
    u8g2Fonts.print(buf);

    // ---- 行2：当月日大号数字（logisoso62，基线76，右对齐） ----
    //          字高 62px，占 y≈14..76，与行1(基线12)不重叠
    sprintf(buf, "%d", t.tm_mday);
    u8g2Fonts.setFont(u8g2_font_logisoso62_tn);
    w = u8g2Fonts.getUTF8Width(buf);
    if (w > 296 - CAL_RIGHT_X) // 兜底：两位也仅 ~64px，正常不触发
        w = 296 - CAL_RIGHT_X;
    u8g2Fonts.setCursor(RRE - w, 76);
    u8g2Fonts.print(buf);

    // ---- 行3："周X · 农历"（基线94，右对齐；最长约99px < 117px 右栏） ----
    LunarDate lunar = solarToLunar(year, month, t.tm_mday);
    char lunarStr[24];
    lunarDateString(lunar, lunarStr, sizeof(lunarStr));
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    sprintf(buf, "%s · %s", calWeekdays[t.tm_wday], lunarStr);
    w = u8g2Fonts.getUTF8Width(buf);
    u8g2Fonts.setCursor(RRE - w, 94);
    u8g2Fonts.print(buf);

    // ---- 行4：节气倒计时 与 最近生日倒计时 交替（基线110，右对齐） ----
    // 交替规则（2026-11-13 需求）：calShowBday 标志每次全屏刷新后翻转；
    // 未登记任何生日 → 恒显节气；节气数据范围外 → 恒显生日；谁都没有 → 该行留空。
    BdayItem bitems[5];
    int nbday = bdayLoad(bitems, 5);
    int bDays = -1;
    const BdayItem *bWho = NULL;
    for (int i = 0; i < nbday; i++)
    {
        int dd = bitems[i].lunar ? bdayDaysLunar(year, month, t.tm_mday, bitems[i].m, bitems[i].d)
                                 : bdayDaysSolar(year, month, t.tm_mday, bitems[i].m, bitems[i].d);
        if (dd >= 0 && (bWho == NULL || dd < bDays)) // 并列取登记靠前的
        {
            bDays = dd;
            bWho = &bitems[i];
        }
    }
    SolarTermCountdown st;
    bool stOk = nextSolarTerm(year, month, t.tm_mday, &st);
    bool showBday = (bWho != NULL) && (!stOk || calShowBday);
    if (showBday)
    {
        char bBuf[56];
        bdayFitText(bWho->name, bDays, RRE - CAL_RIGHT_X - 1, bBuf, sizeof(bBuf));
        w = u8g2Fonts.getUTF8Width(bBuf);
        u8g2Fonts.setCursor(RRE - w, 110);
        u8g2Fonts.print(bBuf);
    }
    else if (stOk)
    {
        char stBuf[32];
        solarTermCountdownText(st, stBuf, sizeof(stBuf));
        w = u8g2Fonts.getUTF8Width(stBuf); // 最长"距小寒还有13天"约 84px
        u8g2Fonts.setCursor(RRE - w, 110);
        u8g2Fonts.print(stBuf);
    }
    Serial.printf("[生日] 登记%d人 最近:%s(%d天) | 节气:%s(%d天) | 本次显示:%s\n",
                  nbday,
                  bWho ? bWho->name : "-", bDays,
                  stOk ? st.name : "-", stOk ? st.daysUntil : -1,
                  showBday ? "生日" : (stOk ? "节气" : "空"));

    // ---- 行5：ISO 周数徽章（黑底白字，右贴边，y113..125） ----
    sprintf(buf, "第%d周", calIsoWeek(t));
    w = u8g2Fonts.getUTF8Width(buf);
    int bw = w + 8;
    int bx = RRE - bw;
    display.fillRect(bx, 113, bw, 13, GxEPD_BLACK);
    u8g2Fonts.setForegroundColor(GxEPD_WHITE);
    u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
    u8g2Fonts.setCursor(bx + (bw - w) / 2, 124);
    u8g2Fonts.print(buf);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);

    // ======== 刷新 ========
    if (force_full_update || part_refresh_count >= epd_part_max) // 2026-11-02 间隔可配（原硬编码>20）
    {
        display.display(false);
        force_full_update = false;
        part_refresh_count = 0;
        calShowBday = !calShowBday; // 需求 2026-11-13：每次全刷后，右栏"节气/生日"行切换
    }
    else
    {
        display.display(true);
        part_refresh_count++;
    }
}

// ---------------------------------------------------------------------------
void AppCalendar::setup()
{
    // 月历内容只在跨日时才变；按键唤醒视为手动刷新请求
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    bool btnWake = (cause == ESP_SLEEP_WAKEUP_EXT0 || cause == ESP_SLEEP_WAKEUP_EXT1);
    // 本地日期签名（不能用 UTC 天数：东八区早上 8 点才翻转）
    int32_t dayKey = (hal.timeinfo.tm_year + 1900) * 400 + hal.timeinfo.tm_yday;

    // appSwitched：从别的 App 返回本页（屏幕还残留对方画面），日期签名虽未变也必须重绘
    if (btnWake || appManager.appSwitched || dayKey != cal_drawnDayKey)
    {
        calendar_render();
        cal_drawnDayKey = dayKey;
    }

    appManager.noDeepSleep = false;
    // 月历没有分钟级内容：直接睡到下一个本地零点，跨日/跨月自动切换
    int secOfDay = hal.timeinfo.tm_hour * 3600 + hal.timeinfo.tm_min * 60 + hal.timeinfo.tm_sec;
    int32_t toMidnight = 86400 - secOfDay;
    appManager.nextWakeup = (toMidnight > 60) ? toMidnight : 60;
}
