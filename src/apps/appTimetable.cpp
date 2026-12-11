// ============================================================================
//  appTimetable.cpp —— 课程表 App（整周网格视图）
//
//  UI：296x128 横屏（rotation 通常为 3），复刻老版 appSchedule 布局：
//    y 0-14    标题行：日期 + 课表标题（JSON "title"）+ 周次，居中
//    y15-31    星期表头（周一..周日），当天整列黑底白字高亮
//    y31-127   课程网格：左侧"上午1~4 / 下午1~2"节次标签，7 列课程格
//              （2026-11-05：网格顶线与表头底线合用同一条 y31 横线，
//               横线全宽画出含左侧标签列，底线与右框线均落在屏内）
//
//  整个学期每周课程一致，因此没有翻页：高亮列随日期自动移动。
//
//  操作：
//    任意键 短按/唤醒 -> 强制重画一次（手动刷新，重传 timetable.json 后生效）
//    左键长按 -> 返回（AppManager 默认）
//    中键长按 -> App 列表（AppManager 默认）
//
//  数据：/timetable.json（格式见 include/timetable.h）
// ============================================================================
#include "AppManager.h"
#include <timetable.h>
#include <home_render.h>

static const uint8_t tt_calendar_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x40, 0x00,
    0x00, 0x02, 0x40, 0x00, 0x00, 0x02, 0x40, 0x00, 0xf0, 0xff, 0xff, 0x0f,
    0x10, 0x02, 0x40, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08,
    0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0xf0, 0xff, 0xff, 0x0f,
    0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08,
    0x90, 0x31, 0xc6, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08,
    0x10, 0x00, 0x00, 0x08, 0x90, 0x31, 0xc6, 0x08, 0x10, 0x00, 0x00, 0x08,
    0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x90, 0x31, 0xc6, 0x08,
    0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0xf0, 0xff, 0xff, 0x0f,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

// 按可用宽度截断 UTF-8 字符串后输出（避免课程名压到相邻列）
static void printClipped(const char *s, int x, int y, int maxW)
{
    char buf[TT_NAME_LEN];
    strncpy(buf, s, TT_NAME_LEN - 1);
    buf[TT_NAME_LEN - 1] = 0;
    while (buf[0] && u8g2Fonts.getUTF8Width(buf) > maxW)
    {
        int l = strlen(buf);
        int k = l - 1;
        while (k > 0 && (buf[k] & 0xC0) == 0x80)
            k--; // 回退到上一个 UTF-8 字符的首字节
        buf[k] = 0;
    }
    u8g2Fonts.setCursor(x, y);
    u8g2Fonts.print(buf);
}

class AppTimetable : public AppBase
{
public:
    AppTimetable()
    {
        name = "timetable";
        title = "课程表";
        description = "一周课程安排";
        image = tt_calendar_bits;
        // 三个键都作为深睡唤醒源：任意键唤醒后强制重画一次
        // ext0 用 wakeupIO[0]，ext1 用 wakeupIO[1] 与 [2]
        wakeupIO[0] = PIN_BUTTONC;
        wakeupIO[1] = PIN_BUTTONL;
        wakeupIO[2] = PIN_BUTTONR;
    }
    void setup();
};

static AppTimetable appTimetable;

// 上次网格绘制对应的本地日期键（RTC 内存，深睡保留；跨天自动变）
RTC_DATA_ATTR static int32_t tt_drawnDayKey = -1;

// ---------------------------------------------------------------------------
//  整周网格视图（复刻老版 appSchedule 布局，296x128）
//    左侧节次标签：6 行以内显示"上午1~4 / 下午1~2"，否则显示"第N节"
//    7 列 = 周一..周日，当天整列黑底白字
//    单元格 = 从该节开始的课程（连堂课程只写在起始格）
// ---------------------------------------------------------------------------
#define TT_GRID_LEFT 30
#define TT_GRID_TOP 31  // 与星期表头底线合用同一条线（旧值 28 会顶进表头区形成双线）
#define TT_ROW_H 16     // 31 + 6*16 = 127，6 行正好落在 128 高屏内（旧值 17 时 130 出屏）

static void drawGrid(const struct tm &t, uint8_t week)
{
    int rows = timetable.slotCount();
    if (rows < 1)
        rows = 6;
    bool manyPeriods = rows > 6; // 节次多于 6 节时左侧改用"第N节"标签
    if (rows > 6)
        rows = 6; // 屏高只放得下 6 行（y31 + 6*16 = 127，正好在屏内）

    const int colW = (SCREEN_WIDTH - TT_GRID_LEFT) / 7; // 38

    int wd = (t.tm_wday == 0) ? 7 : t.tm_wday; // 1=周一 ... 7=周日
    int todayCol = wd - 1;

    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);

    // ======== 标题行 y:0-14 ========
    char titleBuf[96];
    if (week > 0)
        sprintf(titleBuf, "%04d-%d-%d  %s  第%d周",
                t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title(), week);
    else if (timetable.termStart() == 0)
        sprintf(titleBuf, "%04d-%d-%d  %s",
                t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title());
    else
        sprintf(titleBuf, "%04d-%d-%d  %s  假期",
                t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, timetable.title());
    int titleW = u8g2Fonts.getUTF8Width(titleBuf);
    int titleX = (SCREEN_WIDTH - titleW) / 2;
    if (titleX < 2)
        titleX = 2;
    u8g2Fonts.setCursor(titleX, 12);
    u8g2Fonts.print(titleBuf);
    display.drawFastHLine(0, 14, SCREEN_WIDTH, GxEPD_BLACK);

    // ======== 星期表头 y:14-31（当天反色）========
    for (int d = 0; d < 7; d++)
    {
        int x = TT_GRID_LEFT + d * colW;
        bool isToday = (d == todayCol);
        if (isToday)
        {
            display.fillRect(x + 1, 15, colW - 2, 15, GxEPD_BLACK); // 15..29，留白避开 y31 网格线
            u8g2Fonts.setForegroundColor(GxEPD_WHITE);
            u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
        }
        else
        {
            u8g2Fonts.setForegroundColor(GxEPD_BLACK);
            u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
        }
        const char *dn = timetable.dayName((uint8_t)(d + 1));
        int tw = u8g2Fonts.getUTF8Width(dn);
        u8g2Fonts.setCursor(x + (colW - tw) / 2, 27);
        u8g2Fonts.print(dn);
    }
    // 表头底线不再单独画——由下面网格 p=0 的全宽横线（y31）兼任，避免双线重影

    // ======== 网格线（先画线，后面的填充内缩保留线条）========
    // 横线通贯全宽：左侧节次标签列同样有分隔线（旧版从 x30 才起线）
    for (int p = 0; p <= rows; p++)
        display.drawFastHLine(0, TT_GRID_TOP + p * TT_ROW_H, SCREEN_WIDTH, GxEPD_BLACK);
    // 左边界 + 6 条内竖线 + 右框线（旧版 d=7 画在 x=296 出屏，右框线一直缺失）
    // 竖线从星期表头顶 y15 贯穿到底：星期表头同样有列分隔框线
    const int vTop = 15, vH = TT_GRID_TOP - 15 + TT_ROW_H * rows; // y15..126
    for (int d = 0; d <= 6; d++)
        display.drawFastVLine(TT_GRID_LEFT + d * colW, vTop, vH, GxEPD_BLACK);
    display.drawFastVLine(SCREEN_WIDTH - 1, vTop, vH, GxEPD_BLACK);

    // ======== 课程单元格 ========
    for (int d = 0; d < 7; d++)
    {
        // 本周该天的课（week==0 即假期/未设学期时，coursesOfDay 自动忽略周次过滤）
        const TTCourse *dayList[TT_MAX_COURSES];
        int dayCnt = timetable.coursesOfDay((uint8_t)(d + 1), week, dayList, TT_MAX_COURSES);

        int x = TT_GRID_LEFT + d * colW;
        bool isToday = (d == todayCol);

        for (int p = 0; p < rows; p++)
        {
            int y = TT_GRID_TOP + p * TT_ROW_H;
            if (isToday)
            {
                // 黑底内缩 2px，保留网格线可见
                display.fillRect(x + 2, y + 2, colW - 4, TT_ROW_H - 4, GxEPD_BLACK);
                u8g2Fonts.setForegroundColor(GxEPD_WHITE);
                u8g2Fonts.setBackgroundColor(GxEPD_BLACK);
            }
            else
            {
                u8g2Fonts.setForegroundColor(GxEPD_BLACK);
                u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
            }

            const TTCourse *c = NULL;
            for (int i = 0; i < dayCnt; i++)
            {
                if (dayList[i]->startSlot == p)
                {
                    c = dayList[i];
                    break;
                }
            }
            if (c)
            {
                int tw = u8g2Fonts.getUTF8Width(c->name);
                int tx = x + (colW - tw) / 2;
                if (tx < x + 2)
                    tx = x + 2;
                printClipped(c->name, tx, y + 12, colW - 4);
            }
        }
    }

    // ======== 左侧节次标签 ========
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    for (int p = 0; p < rows; p++)
    {
        char lab[12];
        if (!manyPeriods)
        {
            if (p < 4)
                sprintf(lab, "上午%d", p + 1);
            else
                sprintf(lab, "下午%d", p - 3);
        }
        else
        {
            sprintf(lab, "第%d节", p + 1);
        }
        int tw = u8g2Fonts.getUTF8Width(lab);
        int lx = (TT_GRID_LEFT - tw) / 2;
        if (lx < 1)
            lx = 1;
        u8g2Fonts.setCursor(lx, TT_GRID_TOP + p * TT_ROW_H + 12);
        u8g2Fonts.print(lab);
    }
}

static void drawMessage(const char *line1, const char *line2)
{
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    int y = SCREEN_HEIGHT / 2 - (line2 ? 8 : 0);
    if (line1)
    {
        int w = u8g2Fonts.getUTF8Width(line1);
        u8g2Fonts.setCursor((SCREEN_WIDTH - w) / 2, y);
        u8g2Fonts.print(line1);
    }
    if (line2)
    {
        int w = u8g2Fonts.getUTF8Width(line2);
        u8g2Fonts.setCursor((SCREEN_WIDTH - w) / 2, y + 20);
        u8g2Fonts.print(line2);
    }
}

// ---------------------------------------------------------------------------
//  课表页渲染：appTimetable 与 appHome 共用（声明见 home_render.h）
//  始终显示"今天所在的这一周"，高亮列随日期自动移动，无翻页
// ---------------------------------------------------------------------------
void timetable_render()
{
    // ---- 读表 ----
    bool ok = timetable.load();

    // ---- 绘制 ----
    // 2026-11-26 修复：整页绘制前先复位全屏窗口（同月历：防局刷窗口残留导致错位/空白）
    display.setFullWindow();
    display.clearScreen();
    time_t now = hal.now;
    struct tm t;
    localtime_r(&now, &t);
    uint8_t week = timetable.currentWeek(now);

    if (!ok)
    {
        drawMessage("还没有课程表", "把 timetable.json 放进 LittleFS");
    }
    else
    {
        drawGrid(t, week);
    }

    // ---- 刷新 ----
    if (force_full_update || part_refresh_count >= epd_part_max) // 2026-11-02 间隔可配（原硬编码>20）
    {
        display.display(false);
        force_full_update = false;
        part_refresh_count = 0;
    }
    else
    {
        display.display(true);
        part_refresh_count++;
    }
}

// ---------------------------------------------------------------------------
//  首页模式
// ---------------------------------------------------------------------------
int tt_getHomeMode()
{
    int m = hal.pref.getInt("home_mode", 2);
    if (m < 0 || m > 3)
        m = 2;
    return m;
}

void tt_setHomeMode(int mode)
{
    hal.pref.putInt("home_mode", mode);
}

int tt_getRemindMinutes()
{
    int m = hal.pref.getInt("tt_remind", 5);
    if (m < 0)
        m = 0;
    if (m > 60)
        m = 60;
    return m;
}

void tt_setRemindMinutes(int m)
{
    hal.pref.putInt("tt_remind", m);
}

bool tt_homeShouldShowTimetable(time_t now)
{
    if (!timetable.hasData())
        return false;

    int mode = tt_getHomeMode();
    if (mode == 0)
        return false;
    if (mode == 1)
        return true;
    if (mode == 3)
    {
        int period = hal.pref.getInt("home_period", 10);
        if (period < 1)
            period = 1;
        return (((now / 60) / period) & 1) == 1;
    }

    // mode 2：智能 —— 当天有课，且处于"第一节前 30 分钟 ~ 最后一节后 10 分钟"内
    uint8_t week = timetable.currentWeek(now);
    if (week == 0)
        return false;
    struct tm t;
    localtime_r(&now, &t);
    int wd = (t.tm_wday == 0) ? 7 : t.tm_wday;
    const TTCourse *list[TT_MAX_COURSES];
    int n = timetable.coursesOfDay((uint8_t)wd, week, list, TT_MAX_COURSES);
    if (n == 0)
        return false;
    TTSlot s0 = timetable.slotTime(list[0]->startSlot);
    TTSlot e0 = timetable.slotEndTime(list[n - 1]->endSlot);
    int nowMin = t.tm_hour * 60 + t.tm_min;
    int from = s0.hour * 60 + s0.minute - 30;
    int to = e0.hour * 60 + e0.minute + 10;
    return nowMin >= from && nowMin <= to;
}

// ---------------------------------------------------------------------------
//  上课提醒：进入"提前 N 分钟"窗口且当天该节没提醒过，则蜂鸣一次
//  去重键放在 RTC 内存，深睡不丢；冷启动会重置（窗口内重启最多再响一次）
// ---------------------------------------------------------------------------
static RTC_DATA_ATTR int32_t tt_lastRemindKey = -1;

void tt_checkReminder()
{
    int lead = tt_getRemindMinutes();
    if (lead <= 0)
        return;
    if (!timetable.hasData())
        return;

    time_t now = hal.now;
    uint8_t week = timetable.currentWeek(now);
    if (week == 0)
        return;

    struct tm t;
    localtime_r(&now, &t);
    int wd = (t.tm_wday == 0) ? 7 : t.tm_wday;
    const TTCourse *list[TT_MAX_COURSES];
    int n = timetable.coursesOfDay((uint8_t)wd, week, list, TT_MAX_COURSES);
    if (n == 0)
        return;

    int nowMin = t.tm_hour * 60 + t.tm_min;
    for (int i = 0; i < n; i++)
    {
        TTSlot s = timetable.slotTime(list[i]->startSlot);
        int startMin = s.hour * 60 + s.minute;
        int diff = startMin - nowMin;
        if (diff <= 0)
            continue; // 已经开始
        if (diff > lead)
            break; // 列表按开始时间升序，后面都还没到窗口
        int32_t key = (int32_t)(t.tm_yday + 1) * 100 + i;
        if (key == tt_lastRemindKey)
            return;
        tt_lastRemindKey = key;
        Serial.printf("[课表] %s %02d:%02d 上课，提前 %d 分钟提醒\n", list[i]->name, s.hour, s.minute, diff);
        buzzer.append(2600, 120);
        buzzer.append(0, 70);
        buzzer.append(2600, 120);
        buzzer.append(0, 70);
        buzzer.append(3200, 220);
        return;
    }
}

void AppTimetable::setup()
{
    // 整周网格的内容只在"跨天"时才变（高亮列移动）；
    // 按键唤醒则视为手动刷新请求（例如刚通过 /edit 重传了 timetable.json）。
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    bool btnWake = (cause == ESP_SLEEP_WAKEUP_EXT0 || cause == ESP_SLEEP_WAKEUP_EXT1);
    // 用本地日期做签名（不能用 UTC 天数：东八区会在早上 8 点才翻转）
    int32_t dayKey = (hal.timeinfo.tm_year + 1900) * 400 + hal.timeinfo.tm_yday;

    // appSwitched：从别的 App 返回本页（屏幕还残留对方画面），日期签名虽未变也必须重绘
    if (btnWake || appManager.appSwitched || dayKey != tt_drawnDayKey)
    {
        timetable_render();
        tt_drawnDayKey = dayKey;
    }
    tt_checkReminder();

    appManager.noDeepSleep = false;
    // 每分钟醒一次：上课提醒需要分钟粒度；画面只在跨天/按键时才真正重绘
    appManager.nextWakeup = 61 - hal.timeinfo.tm_sec;
}
