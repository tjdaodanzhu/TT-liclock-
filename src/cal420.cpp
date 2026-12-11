// ============================================================================
//  cal420.cpp —— 4.2寸(400x300, GDEY042T91)多页固件（-D EPD_CAL420 启用）
//
//  页面环（NVS "c420pg" 记忆，L 键循环翻页）：
//    1/4 日历   —— 月历（版式参照用户实拍价签月历卡，黑白等效还原红圈/红字/红底列）
//    2/4 天气   —— 彩云数据大字温度+图标+今日高低+室外湿度/气压+室内 AHT20+2h降水柱状图
//    3/4 课表   —— /timetable.json 与2.9寸同格式同布局（等比放大），今日整列黑底白字自动随日期移动
//    4/4 照片   —— /photos/*.BMP（1bit 400x300，tools/photo2bmp.py 转换；
//                  24bit 图固件内 Bayer 8x8 有序抖动转二值，T91 无 4 灰阶驱动）
//
//  按键（醒后 15s 交互窗口，每次按键顺延；ext1 无法区分 L/R 故靠轮询而非唤醒原因）：
//    L = 下一页（循环）    C = 重绘当前页    R = 照片页下一张 / 其他页=重绘
//    C 长按 3s = 上传模式（浏览器传 BMP 照片 / timetable.json 课表，免 USB 免 Filesystem 镜像）
//    交互窗口结束 → 存页码 → 深睡（hal.goSleep，外设断电+powerOff 全套）
//
//  数据源与刷新策略：
//    日历：solar2lunar.h(农历干支) + solarterms.h(节气) + 内置节日表，全离线
//    天气：weather 对象（彩云 API）。仅"计划唤醒(跨日)且联网"时 refresh() 一次；
//          按键唤醒永不联网 → 醒后 ~3s 出图；离线时画上次缓存+更新时间戳
//    课/照：TF 卡优先（手动探测，无卡自动落 LittleFS=固件内置 data/ 镜像）。每次重绘现读
//    时间：DS3231 直读优先；计划唤醒才 WiFi+NTP（成功自动回写 DS3231）
//
//  版式细节（日历页，保留原注释）：
//    顶栏  = 大字"YYYY年MM月DD日"+星期 | 右：电压+电池图标、农历干支生肖年
//    表头  = 黑底白字星期条；周末两列 白底黑字带框（= 参考图红底列的黑白等效）
//    网格  = 7列×57px，logisoso24 大数字 + 小字行；周末列 4px 网点浅灰底
//    今日  = 黑实心圆白字（= 参考图红圈的黑白等效）
//    小字行 = 节日 > 农历初一(显"X月") > 节气 > 农历日；节日/节气/月首 wqy16
// ============================================================================
#if defined(EPD_CAL420)
#include <A_Config.h>
#include <solar2lunar.h>
#include <solarterms.h>
#include <weather.h> // Weather 对象（ArduinoJson/SD/peripherals 均已由 A_Config 链引入）
#include <ESPAsyncWebServer.h> // 上传模式（本文件整体在 EPD_CAL420 保护内，不影响其他环境）
#include <timetable.h>         // 课表数据层：与 2.9 寸共用 /timetable.json（src/timetable.cpp）

// ---------------- 文件后端（TF 卡 / LittleFS 自动二选一） ----------------
// 2026-11-30：本板 TF 卡槽可能未焊接。peripherals.load() 挂载失败会弹 GUI::msgbox
// 等人点（本固件无 GUI 消费），所以不走 peripherals，手动探测 SD：
//   探测成功 → 优先 SD 卡（换卡换照片免重烧）
//   探测失败 → LittleFS（VS Code "Upload Filesystem Image" 把 data/ 烧进 960KB 分区）
// 探测过 SD 且挂载成功才在深睡前 SD.end()+断外设电（与 peripherals.sleep 一致）。
static int c4FsMode = -1; // -1=未探测 0=LittleFS 1=SD 卡
static bool fs420Probe()
{
    if (c4FsMode >= 0)
        return c4FsMode == 1;
    extern SPIClass SDSPI;           // HSPI 独立总线（peripherals.init 已按引脚 begin）
    digitalWrite(PIN_SDVDD_CTRL, 0); // 外设供电（低有效），与 peripherals.load 同款时序
    delay(60);
    bool sdok = SD.begin(PIN_SD_CS, SDSPI);
    if (!sdok)
    {
        delay(100);                  // 二试（同 peripherals.load 的容错）
        sdok = SD.begin(PIN_SD_CS, SDSPI);
    }
    c4FsMode = sdok ? 1 : 0;
    Serial.printf("[cal420] 文件后端: %s\n", sdok ? "SD 卡" : "LittleFS");
    return sdok;
}
static File fs420Open(const char *p, const char *m) { return fs420Probe() ? SD.open(p, m) : LittleFS.open(p, m); }
static File fs420OpenDir(const char *p) { return fs420Probe() ? SD.open(p) : LittleFS.open(p); }
static void fs420SleepCleanup()
{
    if (c4FsMode == 1) // SD 挂载过：注销+断外设电（LittleFS 无需清理）
    {
        SD.end();
        delay(50);
        digitalWrite(PIN_SDVDD_CTRL, 1);
        c4FsMode = -1;
    }
}

// ---------------- 画布常量（400x300, rotation 0） ----------------
#define C4_W      400
#define C4_H      300
#define C4_COL    57              // 7 列 × 57 = 399
#define C4_HEAD_Y 42              // 星期表头顶边
#define C4_HEAD_H 24              // 表头高
#define C4_GRID_Y 68              // 网格顶边
#define C4_PAD_R  4               // 右缘留白（右对齐基准 = C4_W - C4_PAD_R）
#define C4_FOOT_Y (C4_H - 20)     // 底部黑信息条顶边（天气/课表/照片页共用）

static const char *const c4DayNames[7] = {"日", "一", "二", "三", "四", "五", "六"};
static const char *const c4Weekdays[7] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
// 课表页周序（周一起）
static const char *const c4MonFirst[7] = {"一", "二", "三", "四", "五", "六", "日"};

// 天气现象中文名（与 weathernum 0..19 对齐，源自 appHome 同款表）
static const char *const c4WeatherCn[20] = {"晴", "晴", "多云", "多云", "阴", "轻度霾", "中度霾", "重度霾",
                                            "小雨", "中雨", "大雨", "暴雨", "雾", "小雪", "中雪", "大雪",
                                            "暴雪", "浮尘", "扬沙", "风"};

// ---------------- 页面环 ----------------
enum Page420
{
    PG_CAL = 0,
    PG_WEATHER,
    PG_SCHED,
    PG_PHOTO,
    PG_COUNT
};

// ---------------- 节日表 ----------------
struct DayFest
{
    uint8_t m, d;
    const char *name;
};
static const DayFest festSolar[] = {
    {1, 1, "元旦"},   {2, 14, "情人节"}, {3, 8, "妇女节"},  {3, 12, "植树节"},
    {5, 1, "劳动节"}, {5, 4, "青年节"},  {6, 1, "儿童节"},  {7, 1, "建党节"},
    {8, 1, "建军节"}, {9, 10, "教师节"}, {10, 1, "国庆节"}, {12, 25, "圣诞节"},
};
static const DayFest festLunar[] = {
    {1, 1, "春节"},   {1, 15, "元宵节"}, {5, 5, "端午节"}, {7, 7, "七夕"},
    {7, 15, "中元节"}, {8, 15, "中秋节"}, {9, 9, "重阳节"}, {12, 8, "腊八节"},
};

// 第N个周w（w: tm_wday, 0=日）。母亲节=5月第2个周日；父亲节=6月第3个周日
static int nthWdayOk(int y, int m, int d, int wday, int month, int nth)
{
    if (m != month || wday != 0)
        return 0;
    return (d >= 1 + (nth - 1) * 7 && d <= 7 + (nth - 1) * 7);
}

static int daysInMonth420(int y, int m)
{
    static const int dm[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dm[m - 1];
}

// 某天是否节气日，是则返回节气名
static const char *solarTermOn(int y, int m, int d)
{
    if (y < TERM_YEAR0 || y - TERM_YEAR0 >= TERM_YEARS)
        return NULL;
    for (int j = 0; j < 24; j++)
        if ((j / 2 + 1) == m && termDays[y - TERM_YEAR0][j] == d)
            return termNames[j];
    return NULL;
}

// 小字行决策：返回文本+是否用大字号（节日/节气/月首=true）
static const char *subLineFor(int y, int m, int d, int wday, const LunarDate &l, bool nextIsLunarNewYear, bool *big)
{
    *big = false;
    for (const auto &f : festSolar)
        if (f.m == m && f.d == d) { *big = true; return f.name; }
    if (nthWdayOk(y, m, d, wday, 5, 2)) { *big = true; return "母亲节"; }
    if (nthWdayOk(y, m, d, wday, 6, 3)) { *big = true; return "父亲节"; }
    if (nextIsLunarNewYear) { *big = true; return "除夕"; }
    for (const auto &f : festLunar)
        if (f.m == l.month && f.d == l.day) { *big = true; return f.name; }
    if (l.day == 1) { *big = true; return lunarMonthNames[l.month]; } // "六月"=月首
    const char *term = solarTermOn(y, m, d);
    if (term) { *big = true; return term; }
    return lunarDayNames[l.day]; // 初一..三十
}

// ================= 共用绘制小件 =================

static void pageBegin()
{
    display.setFullWindow();
    display.setRotation(0); // 4.2 native 横屏（hal.init 按 prefs 设的 3 是给 2.9 竖屏的）
    display.clearScreen(GxEPD_WHITE);
}

static void pageFlush(const char *tag)
{
    uint32_t t0 = millis();
    display.display(false); // 墨水屏每日一刷/按键一刷，恒全刷
    Serial.printf("[cal420] %s 全刷完成 %lu ms\n", tag, millis() - t0);
}

// 底部黑底白字信息条（左状态+右按键提示）
static void drawFootBar(const char *leftMsg, const char *rightMsg)
{
    display.fillRect(0, C4_FOOT_Y, C4_W, 20, GxEPD_BLACK);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setForegroundColor(GxEPD_WHITE);
    u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
    u8g2Fonts.setCursor(4, C4_H - 6);
    u8g2Fonts.print(leftMsg);
    int w = u8g2Fonts.getUTF8Width(rightMsg);
    u8g2Fonts.setCursor(C4_W - 4 - w, C4_H - 6);
    u8g2Fonts.print(rightMsg);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
}

// 按当前字体把字符串裁剪到 maxW 宽（UTF-8 码点安全，从尾部逐码点删）
static void fitTextWidth(char *s, int maxW)
{
    if (u8g2Fonts.getUTF8Width(s) <= maxW)
        return;
    int n = strlen(s);
    while (n > 0)
    {
        int i = n - 1;
        while (i > 0 && ((uint8_t)s[i] & 0xC0) == 0x80)
            i--; // 回退到码点首字节
        n = i;
        s[n] = 0;
        if (u8g2Fonts.getUTF8Width(s) <= maxW)
            break;
    }
}

// ×10 定点温度 → "12.5" / "-3.5"
static void fmtTenths(char *dst, size_t n, int16_t v)
{
    if (v < 0)
        snprintf(dst, n, "-%d.%d", (-v) / 10, (-v) % 10);
    else
        snprintf(dst, n, "%d.%d", v / 10, v % 10);
}

// xbitmap 图标 2 倍放大绘制（drawXBitmap 不支持缩放；LSB 在左）
static void drawIco2x(int x0, int y0, const ico_desc &ic)
{
    int bw = (ic.width + 7) / 8;
    for (int y = 0; y < ic.height; y++)
        for (int xb = 0; xb < bw; xb++)
        {
            uint8_t bits = ic.data[y * bw + xb];
            if (!bits)
                continue;
            for (int b = 0; b < 8; b++)
                if (bits & (1 << b))
                    display.fillRect(x0 + (xb * 8 + b) * 2, y0 + y * 2, 2, 2, GxEPD_BLACK);
        }
}

// 4px 栅格棋盘网点（= 灰底；与 296 版月历同技法）
static void ditherRect420(int x0, int w, int y0, int y1)
{
    for (int yy = y0; yy < y1; yy += 4)
        for (int xx = x0; xx < x0 + w; xx += 4)
            if ((((xx + yy) >> 2) & 1) == 0)
                display.drawPixel(xx, yy, GxEPD_BLACK);
}

// 占位提示页（SD 未插 / 无数据等）
static void renderPlaceholder(const char *big, const char *l2, const char *l3, const char *l4)
{
    pageBegin();
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    int w = u8g2Fonts.getUTF8Width(big);
    u8g2Fonts.setCursor((C4_W - w) / 2, 120);
    u8g2Fonts.print(big);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    const char *ls[3] = {l2, l3, l4};
    int y = 160;
    for (const char *s : ls)
    {
        if (!s || !*s)
            continue;
        w = u8g2Fonts.getUTF8Width(s);
        u8g2Fonts.setCursor((C4_W - w) / 2, y);
        u8g2Fonts.print(s);
        y += 24;
    }
    pageFlush("占位页");
}

// ================= 1/4 日历页 =================

// ---------------- 顶栏 ----------------
static void drawTopBar(int y, int m, int d, int wday, const LunarDate &l)
{
    char buf[40];

    // ---- 右上行1：电压 + 电池图标（VCC 2:1 分压，参考图 "3.1V" 同款语义） ----
    int mv = (int)(analogRead(PIN_ADC) * (BOARD_VCC_FULL_SCALE_MV / (float)BOARD_ADC_FULL_CODE));
    if (mv >= 2500)
    {
        const int iw = 22, ih = 11;               // 电池图标体（不含正极端子）
        int textW;
        snprintf(buf, sizeof(buf), "%.1fV", mv / 1000.0f);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        textW = u8g2Fonts.getUTF8Width(buf);
        int ix = C4_W - C4_PAD_R - (iw + 3);      // +3=正极端子
        int iy = 1;
        u8g2Fonts.setCursor(ix - 4 - textW, 11);
        u8g2Fonts.print(buf);
        display.drawRect(ix, iy, iw, ih, GxEPD_BLACK);
        display.fillRect(ix + iw, iy + 3, 3, ih - 6, GxEPD_BLACK);
        float ratio;
        if (mv >= BOARD_USB_DETECT_MV) ratio = 1.0f;              // USB 供电 = 画满
        else ratio = (mv - 3000) / 1200.0f;                       // 3.0V空 ~ 4.2V满
        if (ratio < 0) ratio = 0;
        if (ratio > 1) ratio = 1;
        int fillW = (int)(ratio * (iw - 4));
        if (fillW > 0)
            display.fillRect(ix + 2, iy + 2, fillW, ih - 4, GxEPD_BLACK);
    }

    // ---- 右上行2：农历月日 + 干支生肖年（"十一月三十 丙午马年"，右对齐） ----
    {
        const int idx = (l.year - 4) % 12;
        snprintf(buf, sizeof(buf), "%s%s%s %s%s%s年",
                 l.isLeap ? "闰" : "", lunarMonthNames[l.month],
                 lunarDayNames[l.day], lunarGan[(l.year - 4) % 10], lunarZhi[idx], lunarAnimal[idx]);
        u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
        int w = u8g2Fonts.getUTF8Width(buf);
        u8g2Fonts.setCursor(C4_W - C4_PAD_R - w, 33);
        u8g2Fonts.print(buf);
    }

    // ---- 左侧大字："2026年11月30日 星期一"（数字 logisoso24，中文 wqy16 混排） ----
    {
        int x = 6, base = 34;
        char num[8];
        u8g2Fonts.setFont(u8g2_font_logisoso24_tn);
        sprintf(num, "%d", y);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print(num);
        x += u8g2Fonts.getUTF8Width(num);
        u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print("年");
        x += u8g2Fonts.getUTF8Width("年");
        u8g2Fonts.setFont(u8g2_font_logisoso24_tn);
        sprintf(num, "%02d", m);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print(num);
        x += u8g2Fonts.getUTF8Width(num);
        u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print("月");
        x += u8g2Fonts.getUTF8Width("月");
        u8g2Fonts.setFont(u8g2_font_logisoso24_tn);
        sprintf(num, "%02d", d);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print(num);
        x += u8g2Fonts.getUTF8Width(num);
        u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print("日");
        x += u8g2Fonts.getUTF8Width("日") + 10;
        u8g2Fonts.setCursor(x, base); u8g2Fonts.print(c4Weekdays[wday]);
    }
}

// ---------------- 星期表头 ----------------
static void drawHead()
{
    display.fillRect(0, C4_HEAD_Y, C4_W, C4_HEAD_H, GxEPD_BLACK);
    // 周末两列反白（= 参考图红底列）：白底 + 黑框
    display.fillRect(0, C4_HEAD_Y, C4_COL, C4_HEAD_H, GxEPD_WHITE);
    display.drawRect(0, C4_HEAD_Y, C4_COL, C4_HEAD_H, GxEPD_BLACK);
    display.fillRect(6 * C4_COL, C4_HEAD_Y, C4_COL, C4_HEAD_H, GxEPD_WHITE);
    display.drawRect(6 * C4_COL, C4_HEAD_Y, C4_COL, C4_HEAD_H, GxEPD_BLACK);

    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    for (int c = 0; c < 7; c++)
    {
        bool weekend = (c == 0 || c == 6);
        u8g2Fonts.setForegroundColor(weekend ? GxEPD_BLACK : GxEPD_WHITE);
        u8g2Fonts.setBackgroundColor(weekend ? GxEPD_WHITE : GxEPD_BLACK);
        int w = u8g2Fonts.getUTF8Width(c4DayNames[c]);
        u8g2Fonts.setCursor(c * C4_COL + (C4_COL - w) / 2, C4_HEAD_Y + 18);
        u8g2Fonts.print(c4DayNames[c]);
    }
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
}

// ---------------- 月格主渲染 ----------------
static void renderCalendar()
{
    pageBegin();

    struct tm t = hal.timeinfo;
    int year = t.tm_year + 1900, month = t.tm_mon + 1;
    int dim = daysInMonth420(year, month);
    struct tm first = t;
    first.tm_mday = 1;
    mktime(&first);
    int offset = first.tm_wday; // 0=周日，列序与参考图一致
    int rowsUsed = (offset + dim + 6) / 7;

    drawTopBar(year, month, t.tm_mday, t.tm_wday, solarToLunar(year, month, t.tm_mday));
    drawHead();

    // 周末两列灰底（先铺，数字压上）
    ditherRect420(0, C4_COL, C4_GRID_Y, C4_H - 2);
    ditherRect420(6 * C4_COL, C4_COL, C4_GRID_Y, C4_H - 2);

    // 行基线：首行数字顶贴网格顶，末行小字贴屏幕底（4~6 行均分）
    const int baseFirst = C4_GRID_Y + 24;              // 数字基线（顶=C4_GRID_Y）
    const int baseLast  = C4_H - 6 - 13;               // 末行数字基线：小字(+13)底 ≈ 屏底-6
    auto baseN = [&](int r) -> int {
        if (rowsUsed <= 1)
            return baseLast;
        return baseFirst + (baseLast - baseFirst) * r / (rowsUsed - 1);
    };

    char buf[24];
    for (int d = 1; d <= dim; d++)
    {
        int idx = offset + d - 1;
        int col = idx % 7, row = idx / 7;
        int cx = col * C4_COL + C4_COL / 2;   // 列中心
        int bn = baseN(row);                    // 数字基线
        int wday = (offset + d - 1) % 7;        // 与列一致（0=周日）

        LunarDate l = solarToLunar(year, month, d);
        // 除夕判定：次日农历为正月初一
        int nd = d + 1, ny = year, nm = month;
        if (nd > dim) { nd = 1; nm++; if (nm > 12) { nm = 1; ny++; } }
        bool nextNewYear = false;
        if (ny <= 2098)
        {
            LunarDate l2 = solarToLunar(ny, nm, nd);
            nextNewYear = (l2.month == 1 && l2.day == 1);
        }
        bool big;
        const char *sub = subLineFor(year, month, d, wday, l, nextNewYear, &big);

        if (d == t.tm_mday)
        {
            // ---- 今日：黑实心圆 r18，数字+农历白字都在圆内（防小行距互贴） ----
            int cy = bn - 2;
            display.fillCircle(cx, cy, 18, GxEPD_BLACK);
            u8g2Fonts.setForegroundColor(GxEPD_WHITE);
            u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
            u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
            sprintf(buf, "%d", d);
            int w = u8g2Fonts.getUTF8Width(buf);
            u8g2Fonts.setCursor(cx - w / 2, bn - 7);
            u8g2Fonts.print(buf);
            w = u8g2Fonts.getUTF8Width(sub);
            u8g2Fonts.setCursor(cx - w / 2, bn + 11);
            u8g2Fonts.print(sub);
            u8g2Fonts.setForegroundColor(GxEPD_BLACK);
            u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
            continue;
        }

        // ---- 普通日：logisoso24 数字 + 小字行（wqy16=节日/节气/月首，wqy12=农历日） ----
        u8g2Fonts.setFont(u8g2_font_logisoso24_tn);
        sprintf(buf, "%d", d);
        int w = u8g2Fonts.getUTF8Width(buf);
        u8g2Fonts.setCursor(cx - w / 2, bn);
        u8g2Fonts.print(buf);
        u8g2Fonts.setFont(big ? u8g2_font_wqy16_t_gb2312 : u8g2_font_wqy12_t_gb2312);
        w = u8g2Fonts.getUTF8Width(sub);
        u8g2Fonts.setCursor(cx - w / 2, bn + 13);
        u8g2Fonts.print(sub);
    }

    pageFlush("日历页");
}

// 对时失败时的占位页（只画一次，防止每 10 分钟重试把墨水屏折腾坏）
static void renderWaiting()
{
    pageBegin();
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    const char *s1 = "等待网络校时";
    const char *s2 = "连上 WiFi 后会自动显示日历";
    const char *s3 = "每 10 分钟自动重试一次";
    int w1 = u8g2Fonts.getUTF8Width(s1), w2 = u8g2Fonts.getUTF8Width(s2), w3 = u8g2Fonts.getUTF8Width(s3);
    u8g2Fonts.setCursor((C4_W - w1) / 2, 130); u8g2Fonts.print(s1);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setCursor((C4_W - w2) / 2, 170); u8g2Fonts.print(s2);
    u8g2Fonts.setCursor((C4_W - w3) / 2, 192); u8g2Fonts.print(s3);
    display.display(false);
}

// ================= 2/4 天气页 =================

static void renderWeather()
{
    // ---- 室内温湿度（AHT20，加载即采样；温度校正沿用 "temoff"） ----
    bool indoorOk = false;
    float inT = 0, inH = 0;
    peripherals.load_append(PERIPHERALS_AHT20_BIT);
    if (peripherals.checkAvailable(PERIPHERALS_AHT20_BIT) == 0)
    {
        sensors_event_t hum_ev, temp_ev;
        if (peripherals.aht.getEvent(&hum_ev, &temp_ev))
        {
            indoorOk = true;
            inT = temp_ev.temperature + hal.pref.getInt("temoff", 0) / 10.0f;
            inH = hum_ev.relative_humidity;
        }
    }

    if (weather.lastupdate == 0)
    {
        // 从未成功联网刷新过天气（缓存空）
        renderPlaceholder("暂无天气数据",
                          "设备联网（每日零点计划唤醒）时",
                          "自动获取一次彩云天气",
                          "请确认 WiFi 已配置并可用");
        return;
    }

    pageBegin();
    struct tm t = hal.timeinfo;
    char buf[64];

    // ---- 头部：日期+星期 ----
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    snprintf(buf, sizeof(buf), "%d月%d日 %s", t.tm_mon + 1, t.tm_mday, c4Weekdays[t.tm_wday]);
    u8g2Fonts.setCursor(6, 22);
    u8g2Fonts.print(buf);

    int y0 = 30; // 主区顶边（有预警则下移）

    // ---- 预警横条（有预警才画，压黑底白字） ----
    if (weather.hasAlert && weather.alertTitle[0])
    {
        display.fillRect(0, y0, C4_W, 22, GxEPD_BLACK);
        strncpy(buf, weather.alertTitle, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = 0;
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        fitTextWidth(buf, C4_W - 8);
        u8g2Fonts.setForegroundColor(GxEPD_WHITE);
        u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
        u8g2Fonts.setCursor(4, y0 + 16);
        u8g2Fonts.print(buf);
        u8g2Fonts.setForegroundColor(GxEPD_BLACK);
        u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
        y0 = 58;
    }

    // ---- 左：天气图标（2 倍放大）+ 现象名 ----
    uint8_t wn = weather.realtime.weathernum;
    if (wn >= 20)
        wn = 0;
    const ico_desc &ic = weather_icons_day[wn];
    int iconX = 16, iconY = y0 + 4;
    if (ic.width * 2 <= 140 && ic.height * 2 <= 160)
        drawIco2x(iconX, iconY, ic);
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    {
        const char *cn = c4WeatherCn[wn];
        int w = u8g2Fonts.getUTF8Width(cn);
        int cx = iconX + ic.width; // 图标 2x 后中心
        u8g2Fonts.setCursor(cx - w / 2, iconY + ic.height * 2 + 18);
        u8g2Fonts.print(cn);
    }

    // ---- 中：大字温度（整数 logisoso62 + 小数 logisoso32 + ℃） ----
    {
        int16_t tt = weather.realtime.temperature;
        int ip = tt / 10;                       // C++ 向零截断：-35→-3
        int fp = (tt < 0 ? -tt : tt) % 10;      // 小数位取绝对值
        int x = 125, base = y0 + 62;
        char num[8];
        u8g2Fonts.setFont(u8g2_font_logisoso62_tn);
        sprintf(num, "%d", ip);
        u8g2Fonts.setCursor(x, base);
        u8g2Fonts.print(num);
        x += u8g2Fonts.getUTF8Width(num);
        u8g2Fonts.setFont(u8g2_font_logisoso32_tn);
        sprintf(num, ".%d", fp);
        u8g2Fonts.setCursor(x, base);
        u8g2Fonts.print(num);
        x += u8g2Fonts.getUTF8Width(num);
        u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
        u8g2Fonts.setCursor(x + 1, base);
        u8g2Fonts.print("℃");
        // 今日最高/最低
        char a[12], b[12];
        fmtTenths(a, sizeof(a), weather.five_days[0].max);
        fmtTenths(b, sizeof(b), weather.five_days[0].min);
        snprintf(buf, sizeof(buf), "今日 %s℃ / %s℃", a, b);
        u8g2Fonts.setCursor(125, y0 + 92);
        u8g2Fonts.print(buf);
    }

    // ---- 右：数据列（右对齐 394，wqy12 逐行） ----
    {
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        int base = y0 + 16;
        auto row = [&](const char *s) {
            int w = u8g2Fonts.getUTF8Width(s);
            u8g2Fonts.setCursor(C4_W - 6 - w, base);
            u8g2Fonts.print(s);
            base += 20;
        };
        snprintf(buf, sizeof(buf), "室外湿度 %.1f%%", weather.realtime.humidity / 100.0);
        row(buf);
        snprintf(buf, sizeof(buf), "气压 %dhPa", (int)weather.realtime.pressure);
        row(buf);
        if (indoorOk)
        {
            snprintf(buf, sizeof(buf), "室内 %.1f℃", inT);
            row(buf);
            snprintf(buf, sizeof(buf), "室内湿度 %.1f%%", inH);
            row(buf);
        }
        else
            row("室内 --（无AHT20）");
    }

    // ---- 分钟级降水自然语言描述（desc2 优先，超宽截断） ----
    {
        strncpy(buf, weather.desc2[0] ? weather.desc2 : weather.desc1, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = 0;
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        fitTextWidth(buf, C4_W - 16);
        u8g2Fonts.setCursor(8, 198);
        u8g2Fonts.print(buf);
    }

    // ---- 2 小时降水柱状图：12 柱（10min/柱），rain[] ×100 mm/h ----
    {
        const int chX = 8, chBase = 258, chMaxH = 48, barW = 26, barStep = 32;
        uint32_t avg[12];
        uint32_t peak = 0;
        for (int b = 0; b < 12; b++)
        {
            uint32_t sum = 0;
            for (int j = 0; j < 10; j++)
                sum += weather.rain[b * 10 + j];
            avg[b] = sum / 10;
            if (avg[b] > peak)
                peak = avg[b];
        }
        uint32_t scale = peak > 500 ? peak : 500; // 无雨时满量程 5mm/h
        display.drawFastHLine(chX, chBase, 12 * barStep - (barStep - barW), GxEPD_BLACK); // 基线
        for (int b = 0; b < 12; b++)
        {
            int h = (int)((uint64_t)avg[b] * chMaxH / scale);
            if (h > chMaxH)
                h = chMaxH;
            int bx = chX + b * barStep;
            if (h > 0)
                display.fillRect(bx, chBase - h, barW, h, GxEPD_BLACK);
            else
                display.drawFastHLine(bx, chBase - 1, barW, GxEPD_BLACK); // 无雨矮条
        }
        // 刻度文字
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setCursor(chX, 272);
        u8g2Fonts.print("现在");
        const char *m1 = "1小时";
        u8g2Fonts.setCursor(chX + 6 * barStep - u8g2Fonts.getUTF8Width(m1) / 2, 272);
        u8g2Fonts.print(m1);
        const char *m2 = "2小时";
        u8g2Fonts.setCursor(chX + 12 * barStep - (barStep - barW) - u8g2Fonts.getUTF8Width(m2), 272);
        u8g2Fonts.print(m2);
    }

    // ---- 底部信息条 ----
    {
        time_t lu = weather.lastupdate;
        struct tm lt;
        localtime_r(&lu, &lt);
        char foot[48];
        snprintf(foot, sizeof(foot), "2/4 更新于 %02d-%02d %02d:%02d", lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
        drawFootBar(foot, "L:下一页 R/C:刷新 C长按:上传");
    }

    pageFlush("天气页");
}

// ================= 3/4 课表页 =================
// 数据文件：/timetable.json —— 与 2.9 寸版**同一格式、同一数据层、同一布局语义**
// （src/timetable.cpp + apps/appTimetable.cpp 的 drawGrid 等比放大到 400x300）：
// slots+courses 条目、termStart/weeks 学期周次过滤；slots 无时间可解析时按 2.9
// 规则回落 6 行"上午1~4/下午1~2"；今日整列黑底白字，高亮列随日期自动移动。

struct SchedCell
{
    char name[16];
    char room[12];
};
static uint8_t gPeriodCnt = 0; // 网格行数（1..10），口径同 2.9 drawGrid 的 rows

// UTF-8 安全截断拷贝：不在多字节字符中间断开（课表名多为中文）
static void cpyUtf8(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    while (i + 1 < n && src[i])
    {
        unsigned char ch = src[i];
        size_t step = ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : ch >= 0xC0 ? 2 : 1;
        if (i + step > n - 1)
            break;
        for (size_t k = 0; k < step; k++)
            dst[i + k] = src[i + k];
        i += step;
    }
    dst[i] = 0;
}

// 返回 true=已备好可绘制（grid 已填充）；false 时看 gSchedFailMsg
static const char *gSchedFailMsg = NULL;
static bool loadSchedule(SchedCell grid[7][10])
{
    gSchedFailMsg = NULL;
    if (!LittleFS.exists("/timetable.json"))
    {
        gSchedFailMsg = "未找到 /timetable.json";
        return false;
    }
    if (!timetable.load()) // 与 2.9 寸同一数据层（内置 LittleFS /timetable.json）
    {
        gSchedFailMsg = "解析失败或无课程";
        return false;
    }
    // 行数口径**逐条复刻 appTimetable/drawGrid**：slotCount=能按时间解析的节数；
    // 一个都解析不出（如 slots 写 "上午1" 这类占位名——2.9 寸的常规用法）时回落
    // 6 行（= 上午1~4/下午1~2）。此前照抄 slotCount 未挡 0，226/0 除零崩溃 →
    // crash 重启撞上 hal.init 的 L 键紧急关机 → 屏幕上只剩"已关机"（2026-11-30 事故）。
    int R = timetable.slotCount();
    if (R < 1)
        R = 6;
    if (R > 10)
        R = 10; // 2.9 屏高封顶 6 行；4.2 空间足，放宽到 10 行
    gPeriodCnt = (uint8_t)R;
    memset(grid, 0, sizeof(SchedCell) * 7 * 10);
    struct tm t2 = hal.timeinfo;
    uint8_t week = timetable.currentWeek(mktime(&t2)); // 0=学期外/未设 → 不按周次过滤
    Serial.printf("[cal420] 课表: %d门课 槽%d(画%d行) 周%u\n",
                  timetable.courseCount(), timetable.slotCount(), R, week);
    for (int d = 0; d < 7; d++)
    {
        const TTCourse *list[24];
        int n = timetable.coursesOfDay(d + 1, week, list, 24);
        for (int i = 0; i < n; i++)
        {
            const TTCourse &c = *list[i];
            if (c.startSlot >= (uint8_t)R)
                continue; // 超出行数的课不画（与 2.9 六行封顶同款行为）
            SchedCell &cell = grid[d][c.startSlot];
            if (cell.name[0])
                continue; // 同格撞车取首条（同 2.9 逐格扫描取第一条匹配）
            cpyUtf8(cell.name, c.name, sizeof(cell.name));
            cpyUtf8(cell.room, c.room, sizeof(cell.room));
        }
    }
    return true;
}

// 布局=2.9 寸 appTimetable/drawGrid 的等比放大（400x300）：标题行(日期+title+周次/
// 假期)居中有下划线 → 星期表头（今日列黑底白字）→ 全宽横线/贯穿竖线/右框线的实心
// 网格 → 今日整列黑底白字（黑块内缩保线）→ 左侧"上午1~4/下午1~2"（>6 行"第N节"）。
// 课名居中、UTF-8 安全截断；不显示上课时间（与 2.9 一致，它也从不在网格画时间）。
static void renderSchedule()
{
    static SchedCell grid[7][10];
    if (!loadSchedule(grid))
    {
        renderPlaceholder("还没有课程表",
                          gSchedFailMsg ? gSchedFailMsg : "",
                          "格式与 2.9 寸通用 timetable.json",
                          "长按 C 3s 网页上传（或 Upload FS Image）");
        return;
    }

    pageBegin();
    struct tm t = hal.timeinfo;
    int wd = (t.tm_wday == 0) ? 7 : t.tm_wday; // 1=周一..7=周日（同 2.9 换算）
    int todayCol = wd - 1;
    struct tm t2 = t;
    uint8_t week = timetable.currentWeek(mktime(&t2));
    char buf[128];

    // ---- 标题行（同 2.9：日期 + 课表标题 + 周次/假期，居中）----
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    if (week)
        snprintf(buf, sizeof(buf), "%04d-%d-%d  %s  第%d周",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title(), week);
    else if (timetable.termStart() == 0)
        snprintf(buf, sizeof(buf), "%04d-%d-%d  %s",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title());
    else
        snprintf(buf, sizeof(buf), "%04d-%d-%d  %s  假期",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title());
    for (int guard = 0; guard < 40 && u8g2Fonts.getUTF8Width(buf) > C4_W - 8; guard++)
    {
        int l = strlen(buf);
        if (l < 8)
            break;
        int k = l - 1;
        while (k > 0 && ((uint8_t)buf[k] & 0xC0) == 0x80)
            k--; // 回退到 UTF-8 首字节再截断
        buf[k] = 0;
    }
    int tw = u8g2Fonts.getUTF8Width(buf);
    int tx = (C4_W - tw) / 2;
    if (tx < 2)
        tx = 2;
    u8g2Fonts.setCursor(tx, 18);
    u8g2Fonts.print(buf);
    display.drawFastHLine(0, 22, C4_W, GxEPD_BLACK);

    // ---- 网格几何：左标签列 52px，7 天列各 49px；行高自适应 ----
    const int LCOL = 52, colW = (C4_W - LCOL) / 7; // 49
    const int gx0 = LCOL;
    const int headY = 23, gridTop = 47; // 星期表头区 23..46
    int rows = gPeriodCnt;               // 1..10，loadSchedule 已挡 0
    int rowH = (286 - gridTop) / rows;
    int vH = gridTop - (headY + 1) + rowH * rows; // 竖线贯穿星期表头（同 2.9）
    int tgx = gx0 + todayCol * colW;

    // ---- 网格线（同 2.9：横线全宽含标签列、竖线从表头顶贯穿到底、右框线在屏内）----
    for (int p = 0; p <= rows; p++)
        display.drawFastHLine(0, gridTop + p * rowH, C4_W, GxEPD_BLACK);
    for (int d = 0; d <= 6; d++)
        display.drawFastVLine(gx0 + d * colW, headY + 1, vH, GxEPD_BLACK);
    display.drawFastVLine(gx0 + 7 * colW - 1, headY + 1, vH, GxEPD_BLACK);

    // ---- 星期表头（今日列黑底白字）----
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    for (int d = 0; d < 7; d++)
    {
        int x = gx0 + d * colW;
        bool isToday = (d == todayCol);
        if (isToday)
        {
            display.fillRect(x + 1, headY + 1, colW - 2, gridTop - headY - 3, GxEPD_BLACK);
            u8g2Fonts.setForegroundColor(GxEPD_WHITE);
            u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
        }
        int w = u8g2Fonts.getUTF8Width(c4MonFirst[d]);
        u8g2Fonts.setCursor(x + (colW - w) / 2, headY + 18);
        u8g2Fonts.print(c4MonFirst[d]);
        if (isToday)
        {
            u8g2Fonts.setForegroundColor(GxEPD_BLACK);
            u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
        }
    }

    // ---- 课程行：今日整列黑底（内缩保线）→ 课名居中 → 左侧节次标签 ----
    int todayCount = 0;
    for (int p = 0; p < rows; p++)
    {
        int y = gridTop + p * rowH;
        display.fillRect(tgx + 2, y + 2, colW - 4, rowH - 4, GxEPD_BLACK);
        for (int d = 0; d < 7; d++)
        {
            SchedCell &cell = grid[d][p];
            if (!cell.name[0])
                continue;
            bool isToday = (d == todayCol);
            if (isToday)
            {
                todayCount++;
                u8g2Fonts.setForegroundColor(GxEPD_WHITE);
                u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
            }
            else
            {
                u8g2Fonts.setForegroundColor(GxEPD_BLACK);
                u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
            }
            u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
            char nm[16];
            cpyUtf8(nm, cell.name, sizeof(nm));
            fitTextWidth(nm, colW - 6);
            int w = u8g2Fonts.getUTF8Width(nm);
            u8g2Fonts.setCursor(gx0 + d * colW + (colW - w) / 2, y + rowH / 2 + 6);
            u8g2Fonts.print(nm);
        }
        // 左侧节次标签（同 2.9 公式：≤6 行上午/下午，>6 行第N节）
        char lab[12];
        if (rows <= 6)
        {
            if (p < 4)
                snprintf(lab, sizeof(lab), "上午%d", p + 1);
            else
                snprintf(lab, sizeof(lab), "下午%d", p - 3);
        }
        else
            snprintf(lab, sizeof(lab), "第%d节", p + 1);
        u8g2Fonts.setFont(rows <= 6 ? u8g2_font_wqy16_t_gb2312 : u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setForegroundColor(GxEPD_BLACK);
        u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
        int lw = u8g2Fonts.getUTF8Width(lab);
        int lx = (LCOL - lw) / 2;
        if (lx < 1)
            lx = 1;
        u8g2Fonts.setCursor(lx, y + rowH / 2 + 6);
        u8g2Fonts.print(lab);
    }

    snprintf(buf, sizeof(buf), "3/4 今天 %d 节课", todayCount);
    drawFootBar(buf, "L:下一页 R/C:重读 C长按:上传");
    pageFlush("课表页");
}

// ================= 4/4 照片页 =================
// /photos/ 下 1bit BMP（tools/photo2bmp.py 转换，400x300；也兼容 24bit）
// T91 无 4 灰阶接口 → Bayer 8x8 有序抖动二值化，逐行流式读（不整图入内存）

#define PHOTO_MAX 20
static char photoNames[PHOTO_MAX][13];
static int photoCount = 0;
static uint16_t photoIdx = 0;

static const uint8_t bayer8[64] = {
     0, 32,  8, 40,  2, 34, 10, 42,
    48, 16, 56, 24, 50, 18, 58, 26,
    12, 44,  4, 36, 14, 46,  6, 38,
    60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,
    51, 19, 59, 27, 49, 17, 57, 25,
    15, 47,  7, 39, 13, 45,  5, 37,
    63, 31, 55, 23, 61, 29, 53, 21};

static int scanPhotos()
{
    photoCount = 0;
    File dir = fs420OpenDir("/photos");
    if (!dir || !dir.isDirectory())
    {
        if (dir)
            dir.close();
        return 0;
    }
    while (File entry = dir.openNextFile())
    {
        if (!entry.isDirectory())
        {
            const char *nm = entry.name();
            const char *base = strrchr(nm, '/'); // ESP32 core 一般只回文件名，防呆去路径前缀
            if (base)
                nm = base + 1;
            int len = strlen(nm);
            if (len > 4 && len < 13 &&
                (strcmp(nm + len - 4, ".BMP") == 0 || strcmp(nm + len - 4, ".bmp") == 0))
            {
                strncpy(photoNames[photoCount], nm, 12);
                photoNames[photoCount][12] = 0;
                if (++photoCount >= PHOTO_MAX)
                {
                    entry.close();
                    break;
                }
            }
        }
        entry.close();
    }
    dir.close();
    return photoCount;
}

// BMP（1bit 或 24bit）→ 全屏二值图（24bit 走 Bayer 抖动；最近邻缩放 400x300）。true=成功
static bool renderBmp(const char *path)
{
    File f = fs420Open(path, "r");
    if (!f)
        return false;
    uint8_t hdr[62]; // 1bit 需读到调色板两项（偏移 54..61）
    bool ok = false;
    do
    {
        if (f.read(hdr, 62) != 62 || hdr[0] != 'B' || hdr[1] != 'M')
            break;
        auto rd32 = [](const uint8_t *p) -> uint32_t {
            return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
        };
        uint32_t dataOff = rd32(hdr + 10);
        int32_t w = (int32_t)rd32(hdr + 18);
        int32_t h = (int32_t)rd32(hdr + 22);
        uint16_t bpp = hdr[28] | (hdr[29] << 8);
        uint32_t comp = rd32(hdr + 30);
        if (w <= 0 || h == 0 || (bpp != 24 && bpp != 1) || comp != 0)
            break; // 仅支持 24bit / 1bit 无压缩
        bool topDown = h < 0;
        if (topDown)
            h = -h;
        // 1bit 调色板两项（BGRX）：比较亮度决定"位=0 是黑还是白"
        bool blackIsZero = true;
        if (bpp == 1)
        {
            int l0 = (hdr[56] * 77 + hdr[55] * 151 + hdr[54] * 28) >> 8;
            int l1 = (hdr[60] * 77 + hdr[59] * 151 + hdr[58] * 28) >> 8;
            blackIsZero = l0 <= l1;
        }
        int rowSize = (bpp == 24) ? ((w * 3 + 3) & ~3) : (((w + 31) / 32) * 4);
        uint8_t *row = (uint8_t *)malloc(rowSize);
        if (!row)
            break;
        for (int ty = 0; ty < C4_H; ty++)
        {
            int32_t sy;
            if (!topDown) // 常规 BMP 自底向上
                sy = h - 1 - (int32_t)((int64_t)ty * h / C4_H);
            else
                sy = (int32_t)((int64_t)ty * h / C4_H);
            if (sy < 0)
                sy = 0;
            if (sy >= h)
                sy = h - 1;
            if (!f.seek(dataOff + (uint32_t)sy * rowSize))
                break;
            if (f.read(row, rowSize) != rowSize)
                break;
            for (int tx = 0; tx < C4_W; tx++)
            {
                int32_t sx = (int32_t)((int64_t)tx * w / C4_W);
                if (sx >= w)
                    sx = w - 1;
                bool black;
                if (bpp == 1)
                {
                    // 1bit：MSB 在左；"位值==0"且 0 号色更暗 → 该像素为黑
                    bool bit = (row[sx >> 3] >> (7 - (sx & 7))) & 1;
                    black = ((bit == 0) == blackIsZero);
                }
                else
                {
                    const uint8_t *p = row + sx * 3;   // BMP 字节序 B G R
                    int lum = (p[2] * 77 + p[1] * 151 + p[0] * 28) >> 8;
                    int th = bayer8[(ty & 7) * 8 + (tx & 7)] * 4 + 2; // 2..254
                    black = (lum < th);                // Bayer 有序抖动二值化
                }
                if (black)
                    display.drawPixel(tx, ty, GxEPD_BLACK);
            }
        }
        free(row);
        ok = true;
    } while (0);
    f.close();
    return ok;
}

static void renderPhoto()
{
    if (scanPhotos() == 0)
    {
        renderPlaceholder("照片页：无照片",
                          "photo2bmp.py 转 1bit BMP",
                          "C 长按 3s 无线传图 / 或 Upload Filesystem Image",
                          "L:翻页 R:下一张");
        return;
    }
    if (photoIdx >= photoCount)
    {
        photoIdx = 0;
        hal.pref.putUShort("c420ph", 0);
    }

    pageBegin();
    char path[40];
    snprintf(path, sizeof(path), "/photos/%s", photoNames[photoIdx]);
    if (!renderBmp(path))
    {
        renderPlaceholder("照片读取失败",
                          photoNames[photoIdx],
                          "仅支持 1/24 位未压缩 BMP（无 16bit）",
                          "请用 tools/photo2bmp.py 重新转换");
        return;
    }

    char foot[64];
    snprintf(foot, sizeof(foot), "4/4 %s (%d/%d)", photoNames[photoIdx], photoIdx + 1, photoCount);
    drawFootBar(foot, "L:下一页 R:下一张 C长按:上传");
    pageFlush("照片页");
}

// ================= 页面调度 + 按键交互窗口 =================

static void drawPage(uint8_t page)
{
    switch (page)
    {
    case PG_WEATHER: renderWeather(); break;
    case PG_SCHED:   renderSchedule(); break;
    case PG_PHOTO:   renderPhoto(); break;
    default:         renderCalendar(); break;
    }
}

static void waitBtnRelease(uint32_t timeoutMs)
{
    uint32_t t0 = millis();
    while (BTN_READ(PIN_BUTTONL) || BTN_READ(PIN_BUTTONC) || BTN_READ(PIN_BUTTONR))
    {
        if (millis() - t0 > timeoutMs)
            break; // 防粘连挂死（同 hal.hookButton 思路）
        delay(10);
    }
}

// ================= 上传模式（交互窗口内 C 长按 3 秒进入） =================
// 浏览器 http://<IP>/ 一个页面传两种文件（均固定落 LittleFS 内置存储；
// SD 卡场景拔卡用电脑改更快，不走网络）：
//  · 照片 /up：multipart 流式写 /photos/photoN.BMP（N 自动递增，≤400KB/张，
//    流首魔数 "BM" 校验，数量 PHOTO_MAX 封顶）；列表页可逐张删除。
//  · 课表 /upc：流式暂存 /timetable.up → ArduinoJson 试解析 + 至少 1 门有效课
//    → 通过才原子替换 /timetable.json，失败旧表原样保留；/view 可看当前内容。
// STA 连不上自动开热点 LiClock420（密码 12345678，192.168.4.1），手机连
// 热点即可传。任意键/10 分钟无操作退出 → 回内容页 → 正常入睡。
static AsyncWebServer *upSrv = NULL;
static File upFile;    // 上传进行中的文件句柄（空=未开始/已结束）
static String upPath;  // 本次上传目标路径
static String upErr;   // 本次上传失败原因（空=成功）

static String upSanitize(String name)
{
    int slash = name.lastIndexOf('/');
    if (slash >= 0)
        name = name.substring(slash + 1);
    slash = name.lastIndexOf('\\');
    if (slash >= 0)
        name = name.substring(slash + 1);
    String s;
    for (unsigned i = 0; i < name.length() && s.length() < 12; i++)
    {
        char ch = name[i];
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
            ch == '_' || ch == '-' || ch == '.')
            s += ch;
    }
    while (s.endsWith(".") || s.endsWith("-"))
        s.remove(s.length() - 1);
    return s;
}
// 新上传开始前的清场：上一次若因客户端断线留下半截文件/未清状态，一律丢弃
static void upTakeOver()
{
    if (upFile)
    {
        upFile.close();
        upFile = File();
    }
    if (upPath != "")
        LittleFS.remove(upPath.c_str());
    upErr = "";
    upPath = "";
}
static int upCountPhotos()
{
    int n = 0;
    File dir = LittleFS.open("/photos");
    if (!dir)
        return 0;
    File f = dir.openNextFile();
    while (f)
    {
        String nm = f.name();
        bool isDir = f.isDirectory();
        f.close();
        if (!isDir && (nm.endsWith(".BMP") || nm.endsWith(".bmp")))
            n++;
        f = dir.openNextFile();
    }
    dir.close();
    return n;
}
static String upPageHtml()
{
    String s;
    s.reserve(4500);
    int n = upCountPhotos();
    unsigned freeKB = (unsigned)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024);
    s += "<!DOCTYPE html><meta charset=utf-8>"
         "<meta name=viewport content='width=device-width,initial-scale=1'>"
         "<title>LiClock 上传</title><h3>LiClock 上传（照片 / 课程表）</h3>";
    s += "已存 " + String(n) + "/" + String(PHOTO_MAX) + " 张，剩余约 " + String(freeKB) + "KB<br><br>";
    s += "<input type=file id=f accept='.bmp,.BMP'> <button onclick=up()>上传</button><p id=r></p>";
    s += "<script>async function up(){var f=document.getElementById('f').files[0];"
         "if(!f){alert('先选 photo2bmp.py 转好的 BMP 文件');return}"
         "var fd=new FormData();fd.append('file',f,'photo.BMP');"
         "document.getElementById('r').innerText='上传中 '+Math.round(f.size/1024)+'KB ...';"
         "try{var r=await fetch('/up',{method:'POST',body:fd});"
         "document.getElementById('r').innerText=await r.text();}"
         "catch(e){document.getElementById('r').innerText='失败: '+e}"
         "setTimeout(function(){location.reload()},1500);}"
         "async function upj(){var j=document.getElementById('j').files[0];"
         "if(!j){alert('先选 timetable.json 文件');return}"
         "var fd=new FormData();fd.append('file',j,'timetable.json');"
         "document.getElementById('rj').innerText='上传中 '+Math.round(j.size/1024)+'KB ...';"
         "try{var r=await fetch('/upc',{method:'POST',body:fd});"
         "document.getElementById('rj').innerText=await r.text();}"
         "catch(e){document.getElementById('rj').innerText='失败: '+e}"
         "setTimeout(function(){location.reload()},1500);}</script><hr>";
    File dir = LittleFS.open("/photos");
    if (dir)
    {
        File f = dir.openNextFile();
        while (f)
        {
            String nm = f.name();
            unsigned kb = (unsigned)(f.size() / 1024);
            bool isDir = f.isDirectory();
            f.close();
            if (!isDir && upSanitize(nm) == nm && (nm.endsWith(".BMP") || nm.endsWith(".bmp")))
                s += "&#9679; " + nm + " (" + String(kb) + "KB) <a href='/del?f=" + nm + "'>[删]</a><br>";
            f = dir.openNextFile();
        }
        dir.close();
    }
    s += "<p style='color:#888'>图片先用 tools/photo2bmp.py 转成 1bit BMP（400x300 约 15KB/张）。</p><hr>";
    // ---- 课程表区 ----
    bool hasC = false;
    unsigned ckb = 0;
    File cj = LittleFS.open("/timetable.json", "r");
    if (cj)
    {
        hasC = true;
        ckb = (unsigned)(cj.size() / 1024);
        cj.close();
    }
    s += "<h4>课程表 timetable.json</h4>";
    s += hasC ? ("当前: 已安装 " + String(ckb) + "KB <a href='/view'>[查看内容]</a>")
              : "当前: 未安装";
    s += "<br><input type=file id=j accept='.json,.JSON'> <button onclick=upj()>上传课程表</button><p id=rj></p>";
    s += "<p style='color:#888'>与 2.9 寸通用同一份文件：termStart/weeks/slots/courses"
         "（支持单双周、连堂），≤32KB。上传后设备端立即试解析，校验失败不会覆盖旧课表。</p>";
    return s;
}
static void upOnIndex(AsyncWebServerRequest *request)
{
    request->send(200, "text/html; charset=utf-8", upPageHtml());
}
static void upOnUpload(AsyncWebServerRequest *request, const String &filename, size_t index,
                       uint8_t *data, size_t len, bool final)
{
    (void)request;
    (void)filename;
    if (index == 0)
        upTakeOver(); // 新会话：丢弃上次断线的半截状态
    if (upErr != "")
        return; // 本次已作废：后续块全部丢弃
    if (!upFile)
    {
        if (index == 0 && len >= 2 && data[0] == 'B' && data[1] == 'M')
        {
            if (upCountPhotos() >= PHOTO_MAX)
                upErr = "照片位已满(20)";
            else
            {
                LittleFS.mkdir("/photos");
                upPath = "";
                for (int k = 1; k <= PHOTO_MAX; k++)
                {
                    String p = String("/photos/photo") + k + ".BMP";
                    if (!LittleFS.exists(p.c_str()))
                    {
                        upPath = p;
                        break;
                    }
                }
                if (upPath == "")
                    upErr = "无空位号";
                else
                {
                    upFile = LittleFS.open(upPath.c_str(), "w");
                    if (!upFile)
                        upErr = "写入打开失败";
                }
            }
        }
        else
            upErr = "仅支持 BMP";
        if (upErr != "")
            return;
    }
    if (index + len > 400 * 1024)
    {
        upFile.close();
        upFile = File();
        LittleFS.remove(upPath.c_str());
        upErr = "超过 400KB 上限";
        return;
    }
    if (len && upFile.write(data, len) != len)
    {
        upFile.close();
        upFile = File();
        LittleFS.remove(upPath.c_str());
        upErr = "存储空间满";
        return;
    }
    if (final && upFile)
    {
        upFile.close();
        upFile = File();
        Serial.printf("[cal420] 上传已存 %s (%u KB)\n", upPath.c_str(), (unsigned)(index / 1024));
    }
}
static void upOnUpDone(AsyncWebServerRequest *request)
{
    String msg = (upErr == "") ? ("OK 已存 " + upPath) : ("失败: " + upErr);
    Serial.printf("[cal420] 上传结束: %s\n", msg.c_str());
    upErr = "";
    upPath = "";
    request->send(200, "text/plain; charset=utf-8", msg);
}
// ---- 课表上传：/timetable.up 暂存 → 试解析（2.9 寸通用格式）→ 原子替换 ----
static void upOnCourses(AsyncWebServerRequest *request, const String &filename, size_t index,
                        uint8_t *data, size_t len, bool final)
{
    (void)request;
    (void)filename;
    if (index == 0)
        upTakeOver(); // 新会话：丢弃上次断线的半截状态
    if (upErr != "")
        return; // 本次已作废：后续块全部丢弃
    if (!upFile)
    {
        upPath = "/timetable.up";
        upFile = LittleFS.open(upPath.c_str(), "w");
        if (!upFile)
        {
            upErr = "写入打开失败(空间满?)";
            return;
        }
    }
    if (index + len > 32 * 1024)
    {
        upFile.close();
        upFile = File();
        LittleFS.remove(upPath.c_str());
        upErr = "超过 32KB 上限";
        return;
    }
    if (len && upFile.write(data, len) != len)
    {
        upFile.close();
        upFile = File();
        LittleFS.remove(upPath.c_str());
        upErr = "存储空间满";
        return;
    }
    if (final && upFile)
    {
        upFile.close();
        upFile = File();
        bool ok = false;
        File g = LittleFS.open("/timetable.up", "r");
        if (g)
        {
            DynamicJsonDocument doc(16384); // 与 Timetable::load 同容量
            DeserializationError e = deserializeJson(doc, g);
            g.close();
            // 判据 = Timetable::load 的成功判据：JSON 能解析 + courses 至少 1 条
            // d∈1..7 且课名非空。slots 不强制时间格式——"上午1"式占位名是 2.9 寸
            // 常规写法，行数与左侧标签由渲染端按 2.9 同款规则回落
            if (!e && doc["courses"].is<JsonArray>())
            {
                for (JsonVariant v : doc["courses"].as<JsonArray>())
                {
                    if (!v.is<JsonObject>())
                        continue;
                    int d = v["d"] | 0;
                    const char *n = v["n"] | "";
                    if (d >= 1 && d <= 7 && n[0])
                    {
                        ok = true;
                        break;
                    }
                }
            }
        }
        if (!ok)
        {
            LittleFS.remove("/timetable.up");
            upErr = "JSON 校验失败(旧课表保留)";
            return;
        }
        LittleFS.remove("/timetable.json");
        if (!LittleFS.rename("/timetable.up", "/timetable.json"))
        {
            LittleFS.remove("/timetable.up");
            upErr = "替换失败";
            return;
        }
        upPath = "/timetable.json"; // done 消息显示最终路径
        Serial.println(F("[cal420] 课程表已更新 /timetable.json"));
    }
}
static void upOnCoursesDone(AsyncWebServerRequest *request)
{
    String msg = (upErr == "") ? "OK 课程表已更新" : ("失败: " + upErr);
    Serial.printf("[cal420] 课表上传结束: %s\n", msg.c_str());
    upErr = "";
    upPath = "";
    request->send(200, "text/plain; charset=utf-8", msg);
}
static void upOnView(AsyncWebServerRequest *request)
{
    File f = LittleFS.open("/timetable.json", "r");
    if (!f)
    {
        request->send(404, "text/plain; charset=utf-8", "未安装课程表");
        return;
    }
    String s = f.readString();
    f.close();
    if (s.length() > 8000)
        s = s.substring(0, 8000) + "\n...(截断，完整内容见电脑上的源文件)";
    request->send(200, "text/plain; charset=utf-8", s);
}
static void upOnDel(AsyncWebServerRequest *request)
{
    if (request->hasArg("f"))
    {
        String nm = request->arg("f");
        if (nm != "" && upSanitize(nm) == nm && !nm.startsWith("."))
        {
            String p = "/photos/" + nm;
            if (LittleFS.exists(p.c_str()))
            {
                LittleFS.remove(p.c_str());
                Serial.printf("[cal420] 已删除 %s\n", p.c_str());
            }
        }
    }
    request->redirect("/");
}
static void upSetupServer()
{
    if (upSrv)
        return; // 每次开机只建实例+挂路由一次（重复挂会泄漏 handler）
    upSrv = new AsyncWebServer(80);
    upSrv->on("/", HTTP_GET, upOnIndex);
    upSrv->on("/up", HTTP_POST, upOnUpDone, upOnUpload);
    upSrv->on("/upc", HTTP_POST, upOnCoursesDone, upOnCourses);
    upSrv->on("/view", HTTP_GET, upOnView);
    upSrv->on("/del", HTTP_GET, upOnDel);
    upSrv->onNotFound([](AsyncWebServerRequest *r) { r->redirect("/"); });
    upSrv->begin();
}
static void drawUploadPage(const char *url, int cnt)
{
    pageBegin();
    u8g2Fonts.setFont(u8g2_font_wqy16_t_gb2312);
    const char *s1 = "照片 / 课表 上传模式";
    int w = u8g2Fonts.getUTF8Width(s1);
    u8g2Fonts.setCursor((C4_W - w) / 2, 105);
    u8g2Fonts.print(s1);
    w = u8g2Fonts.getUTF8Width(url);
    u8g2Fonts.setCursor((C4_W - w) / 2, 150);
    u8g2Fonts.print(url);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    char l3[64];
    snprintf(l3, sizeof(l3), "已存 %d/%d 张 · 图≤400KB 课表≤32KB", cnt, PHOTO_MAX);
    int wl = u8g2Fonts.getUTF8Width(l3);
    u8g2Fonts.setCursor((C4_W - wl) / 2, 185);
    u8g2Fonts.print(l3);
    const char *s4 = "浏览器打开上方地址 传 BMP / JSON";
    wl = u8g2Fonts.getUTF8Width(s4);
    u8g2Fonts.setCursor((C4_W - wl) / 2, 209);
    u8g2Fonts.print(s4);
    const char *s5 = "任意键退出 · 10 分钟无操作自动退出";
    wl = u8g2Fonts.getUTF8Width(s5);
    u8g2Fonts.setCursor((C4_W - wl) / 2, 233);
    u8g2Fonts.print(s5);
    pageFlush("上传模式");
}
static void uploadMode()
{
    Serial.println(F("[cal420] 进入上传模式(照片/课表)"));
    if (!WiFi.isConnected())
        hal.autoConnectWiFi(false); // p6/p7 主网络 + NVS 备份网络
    bool ap = false;
    if (!WiFi.isConnected())
    {
        WiFi.mode(WIFI_AP);
        WiFi.softAP("LiClock420", "12345678");
        ap = true;
    }
    String url = "http://" + (ap ? WiFi.softAPIP().toString() : WiFi.localIP().toString()) + "/";
    Serial.printf("[cal420] 上传服务 %s (AP=%d)\n", url.c_str(), ap);
    upSetupServer();
    waitBtnRelease(3000); // 进入所用的长按键可能还按着
    drawUploadPage(url.c_str(), upCountPhotos());
    uint32_t t0 = millis();
    while (millis() - t0 < 10UL * 60UL * 1000UL)
    {
        if (BTN_READ(PIN_BUTTONL) || BTN_READ(PIN_BUTTONC) || BTN_READ(PIN_BUTTONR))
        {
            waitBtnRelease(3000);
            break;
        }
        delay(100);
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    Serial.println(F("[cal420] 上传模式结束"));
}

// 画完当前页后的交互窗口：轮询按键，15s 空闲退出（每次按键顺延）。
// 返回 true = C 长按 3s 请求进入上传模式（调用方负责 uploadMode+回画）。
static bool interactionWindow(uint8_t &page)
{
    const uint32_t IDLE_MS = 15000;
    waitBtnRelease(3000); // 唤醒键可能还按着
    uint32_t lastAct = millis();
    Serial.println(F("[cal420] 交互窗口开启（L翻页 C刷新 R照片下张 C长按3s传图，15s 空闲回睡）"));
    for (;;)
    {
        if (millis() - lastAct > IDLE_MS)
            break;
        bool l = BTN_READ(PIN_BUTTONL);
        bool c = BTN_READ(PIN_BUTTONC);
        bool r = BTN_READ(PIN_BUTTONR);
        if (!(l || c || r))
        {
            delay(30);
            continue;
        }
        uint32_t tPress = millis();
        bool hold = true;
        while (hold && millis() - tPress < 6000) // 按住计时（6s 封顶防粘连挂死）
        {
            hold = BTN_READ(PIN_BUTTONL) || BTN_READ(PIN_BUTTONC) || BTN_READ(PIN_BUTTONR);
            if (hold && BTN_READ(PIN_BUTTONC) && millis() - tPress >= 3000)
                break; // C 长按达标：不等松手立即触发
            delay(10);
        }
        uint32_t held = millis() - tPress;
        if (c && held >= 3000)
        {
            Serial.println(F("[cal420] C 长按 -> 上传模式"));
            return true;
        }
        if (l)
        {
            page = (page + 1) % PG_COUNT;
            hal.pref.putUChar("c420pg", page);
            Serial.printf("[cal420] 翻页 -> %d\n", page);
        }
        else if (r && page == PG_PHOTO && photoCount > 0)
        {
            photoIdx = (photoIdx + 1) % photoCount;
            hal.pref.putUShort("c420ph", photoIdx);
        }
        drawPage(page);
        lastAct = millis();
    }
    hal.pref.putUChar("c420pg", page);
    Serial.println(F("[cal420] 交互窗口结束"));
    return false;
}

// ---------------- 主入口（永不返回） ----------------
void cal420_run()
{
    Serial.println(F("[cal420] 4.2寸多页固件启动（日历/天气/课表/照片）"));
    // 按键唤醒源：C=ext0、L/R=ext1（与日常固件同源，goSleep→pre_sleep 生效）
    hal.setWakeupIO(PIN_BUTTONC, PIN_BUTTONL, PIN_BUTTONR);
    esp_sleep_wakeup_cause_t wc = esp_sleep_get_wakeup_cause();
    bool btnWake = (wc == ESP_SLEEP_WAKEUP_EXT0 || wc == ESP_SLEEP_WAKEUP_EXT1);
    Serial.printf("[cal420] 唤醒原因=%d(0上电 1ext0 2ext1 4timer) btnWake=%d\n", (int)wc, btnWake);

    // ① 先用 DS3231 校正系统时间（毫秒级）。日历精确到日、天气/节次精确到分，够用。
    if (peripherals.rtcReadToSystem())
        hal.getTime();
    bool timeOk = (hal.timeinfo.tm_year > (2016 - 1900));

    // ①′ 分段睡眠"透传"：RTC 定时器硬件上限≈7.8h，hal.goSleep 已削顶 7h，
    //    睡到次日零点会被拆成多段。timer 醒且日期与上次出图日(c420d)相同
    //    = 半路分段醒：不联网、不刷屏、不开按键窗，直接续睡剩余时间（屏幕无感）。
    //    真正到零点那次 timer 醒必然已跨日期 → 走完整流程（校时+刷天气+重画）。
    if (wc == ESP_SLEEP_WAKEUP_TIMER && timeOk &&
        termJdn(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday)
            == hal.pref.getLong("c420d", 0))
    {
        int secOfDay = hal.timeinfo.tm_hour * 3600 + hal.timeinfo.tm_min * 60 + hal.timeinfo.tm_sec;
        long toMidnight = 86400 - secOfDay;
        Serial.printf("[cal420] 分段睡眠中转(剩余 %ld s)，续睡不刷屏\n", toMidnight);
        hal.goSleep(constrain(toMidnight, 60, 86400));
        ESP.restart(); // 不应到达：goSleep 睡下去必重启
    }

    // ② 按键唤醒(手动刷新) 且 RTC 时间有效 → 跳过联网直接画（醒后 ~3s 出图）。
    //    联网+NTP 是原按键响应 5~20s 的元凶，仅保留给：
    //    a) 计划唤醒（跨日/重试，每日一次校准并回写 DS3231、顺带刷天气） b) RTC 失效兜底
    bool online = false;
    if (btnWake && timeOk)
    {
        Serial.println(F("[cal420] 按键唤醒：用 DS3231 时间，跳过联网"));
    }
    else
    {
        hal.autoConnectWiFi(false); // 软模式：连不上不弹配网
        online = WiFi.isConnected();
        if (online)
        {
            NTPSync(false); // 成功会回写 DS3231（myNTP 内建），日常 RTC 恒准
            hal.getTime();
        }
        timeOk = (hal.timeinfo.tm_year > (2016 - 1900));
    }
    uint8_t page = hal.pref.getUChar("c420pg", 0);
    if (page >= PG_COUNT)
        page = 0;

    // 每次醒都重画（2026-11-30 修正）。原"日期没变且非按键唤醒就跳过绘制"
    // 的门控有致命 bug：重烧/当日重新上电的 POWERON 唤醒全部命中跳过 →
    // 画面停留在旧内容，15s 后静默深睡 —— 现象=用户报"烧录了不显示、串口无声"。
    // 墨水屏虽自持图像，但固件不能假设屏上就是本页当前内容。
    long todayJdn = timeOk ? termJdn(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday) : 0;
    if (timeOk)
    {
        drawPage(page);
        hal.pref.putLong("c420d", todayJdn);
        hal.pref.putUChar("c420w", 0); // 已成功出图，清"等待页"锁
    }
    else if (hal.pref.getUChar("c420w", 0) == 0)
    {
        renderWaiting();
        hal.pref.putUChar("c420w", 1);
    }

    // 画完之后在线才顺带刷天气（放画后：重烧时先见画面，不被 HTTP 拖住观感）。
    // 天气有更新且正停在天气页 → 补画一次让新数据上台面。
    if (online && timeOk)
    {
        int8_t wr = weather.refresh();
        Serial.printf("[cal420] weather.refresh=%d\n", wr);
        if (wr == 0 && page == PG_WEATHER)
            drawPage(page);
    }

    if (timeOk)
    {
        if (interactionWindow(page)) // true = C 长按，请求传图
        {
            uploadMode();
            drawPage(page); // 回内容页（新照片立即可翻）
        }
    } // 画完后的按键窗口（无按键 15s 自动流到下面的睡眠逻辑）

    uint32_t sleepSec;
    if (!timeOk)
    {
        sleepSec = 600; // 对时失败：10 分钟后重试
    }
    else
    {
        int secOfDay = hal.timeinfo.tm_hour * 3600 + hal.timeinfo.tm_min * 60 + hal.timeinfo.tm_sec;
        long toMidnight = 86400 - secOfDay;
        sleepSec = constrain(toMidnight, 60, 86400); // 跨日/跨月自动切换
    }
    fs420SleepCleanup(); // 探测/挂载过 SD 则注销+断电（LittleFS 无需清理）
    hal.goSleep(sleepSec); // 深睡；唤醒=整机重启回到本函数
}
#endif // EPD_CAL420
