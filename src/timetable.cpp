// ============================================================================
//  timetable.cpp —— 课程表数据层实现
//  依赖：LittleFS（/timetable.json）、ArduinoJson(工程自带 v6)
// ============================================================================
#include <A_Config.h>
#include <timetable.h>
#include <time.h>

Timetable timetable;

// ---------------------------------------------------------------------------
// 基础
// ---------------------------------------------------------------------------
void Timetable::clear()
{
    _count = 0;
    _slotCount = 0;
    _termStart = 0;
    _weeks = 20;
    _title[0] = 0;
}

TTSlot Timetable::slotTime(int index) const
{
    TTSlot t = {0, 0};
    if (index < 0 || index >= _slotCount)
        return t;
    return _slots[index];
}

TTSlot Timetable::slotEndTime(int index) const
{
    TTSlot t = {0, 0};
    if (_slotCount == 0)
        return t;
    if (index + 1 < _slotCount)
        return _slots[index + 1];
    // 最后一节：默认 45 分钟
    int mins = _slots[_slotCount - 1].hour * 60 + _slots[_slotCount - 1].minute + 45;
    t.hour = (mins / 60) % 24;
    t.minute = mins % 60;
    return t;
}

const char *Timetable::dayName(uint8_t day)
{
    static const char *names[] = {"", "周一", "周二", "周三", "周四", "周五", "周六", "周日"};
    if (day < 1 || day > 7)
        return "未知";
    return names[day];
}

// ---------------------------------------------------------------------------
// 周次表达式解析
//   "1-16"       连续
//   "1,3,5"      枚举
//   "1-8,10-16"  混合
//   "odd"/"even" 单/双周
// ---------------------------------------------------------------------------
bool Timetable::parseWeekMask(const char *expr, uint32_t *mask) const
{
    *mask = 0;
    if (expr == NULL || *expr == 0)
        return false;
    if (strcasecmp(expr, "odd") == 0)
    {
        for (int i = 0; i < 32; i += 2)
            *mask |= (1UL << i); // 第 1、3、5... 周
        return true;
    }
    if (strcasecmp(expr, "even") == 0)
    {
        for (int i = 1; i < 32; i += 2)
            *mask |= (1UL << i);
        return true;
    }
    const char *p = expr;
    while (*p)
    {
        while (*p == ',' || *p == ' ' || *p == '\t')
            p++;
        if (*p == 0)
            break;
        char *end = NULL;
        long a = strtol(p, &end, 10);
        if (end == p)
        {
            p++;
            continue;
        }
        p = end;
        long b = a;
        if (*p == '-')
        {
            p++;
            b = strtol(p, &end, 10);
            if (end != p)
                p = end;
        }
        if (a < 1)
            a = 1;
        if (b > 32)
            b = 32;
        for (long i = a; i <= b; i++)
            *mask |= (1UL << (i - 1));
    }
    return *mask != 0;
}

// ---------------------------------------------------------------------------
// 加载
// ---------------------------------------------------------------------------
bool Timetable::load(const char *path)
{
    clear();
    File f = LittleFS.open(path, "r");
    if (!f)
    {
        Serial.printf("[课表] 文件不存在：%s\n", path);
        return false;
    }
    size_t sz = f.size();
    if (sz == 0 || sz > 65536)
    {
        Serial.printf("[课表] 文件大小异常：%u\n", (unsigned)sz);
        f.close();
        return false;
    }
    // 放堆上，避免 16KB 占满任务栈
    DynamicJsonDocument *doc = new DynamicJsonDocument(16384);
    if (doc == NULL)
    {
        f.close();
        return false;
    }
    DeserializationError err = deserializeJson(*doc, f);
    f.close();
    if (err)
    {
        Serial.printf("[课表] JSON 解析失败：%s\n", err.c_str());
        delete doc;
        return false;
    }

    // 学期起始日（第一周周一）
    const char *termStart = (*doc)["termStart"] | "";
    int y = 0, m = 0, d = 0;
    if (termStart[0] && sscanf(termStart, "%d-%d-%d", &y, &m, &d) == 3)
    {
        struct tm tmStart;
        memset(&tmStart, 0, sizeof(tmStart));
        tmStart.tm_year = y - 1900;
        tmStart.tm_mon = m - 1;
        tmStart.tm_mday = d;
        tmStart.tm_hour = 0;
        tmStart.tm_min = 0;
        tmStart.tm_sec = 0;
        tmStart.tm_isdst = 0;
        _termStart = mktime(&tmStart);
    }
    // 课表标题（可选，网格页顶部显示）
    const char *title = (*doc)["title"] | "";
    strncpy(_title, title, TT_TITLE_LEN - 1);
    _title[TT_TITLE_LEN - 1] = 0;

    int weeks = (*doc)["weeks"] | 20;
    if (weeks < 1)
        weeks = 1;
    if (weeks > 32)
        weeks = 32;
    _weeks = (uint8_t)weeks;

    // 节次时间表
    JsonArray slots = (*doc)["slots"].as<JsonArray>();
    for (JsonVariant v : slots)
    {
        if (_slotCount >= TT_MAX_SLOTS)
            break;
        const char *s = v.as<const char *>();
        int hh = 0, mm = 0;
        if (s && sscanf(s, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60)
        {
            _slots[_slotCount].hour = (uint8_t)hh;
            _slots[_slotCount].minute = (uint8_t)mm;
            _slotCount++;
        }
    }

    // 课程条目
    JsonArray courses = (*doc)["courses"].as<JsonArray>();
    for (JsonVariant v : courses)
    {
        if (_count >= TT_MAX_COURSES)
        {
            Serial.println("[课表] 课程条目超过上限，后面的被忽略");
            break;
        }
        TTCourse c;
        memset(&c, 0, sizeof(c));
        uint8_t day = v["d"] | 0;
        if (day < 1 || day > 7)
            continue;
        const char *n = v["n"] | "";
        const char *r = v["r"] | "";
        if (n[0] == 0)
            continue;
        strncpy(c.name, n, TT_NAME_LEN - 1);
        strncpy(c.room, r, TT_ROOM_LEN - 1);
        c.day = day;
        c.startSlot = (uint8_t)(v["s"] | 0);
        c.endSlot = (uint8_t)(v["e"] | (int)c.startSlot);
        if (c.endSlot < c.startSlot)
            c.endSlot = c.startSlot;
        const char *w = v["w"] | "";
        if (w[0] == 0)
            c.weekMask = 0xFFFFFFFFUL; // 未写周次 = 每周都有
        else if (!parseWeekMask(w, &c.weekMask))
            c.weekMask = 0xFFFFFFFFUL;
        _courses[_count++] = c;
    }
    delete doc;

    Serial.printf("[课表] 已加载 %d 门课、%d 个节次，学期起始 %s，共 %d 周\n",
                  _count, _slotCount, termStart[0] ? termStart : "(未设置)", _weeks);
    return _count > 0;
}

// ---------------------------------------------------------------------------
// 查询
// ---------------------------------------------------------------------------
uint8_t Timetable::currentWeek(time_t now) const
{
    if (_termStart == 0 || now <= _termStart)
        return 0;
    long days = (long)((now - _termStart) / 86400L);
    int w = (int)(days / 7) + 1;
    if (w < 1 || w > _weeks)
        return 0;
    return (uint8_t)w;
}

int Timetable::coursesOfDay(uint8_t day, uint8_t week, const TTCourse **out, int maxOut) const
{
    int cnt = 0;
    for (int i = 0; i < _count && cnt < maxOut; i++)
    {
        const TTCourse &c = _courses[i];
        if (c.day != day)
            continue;
        if (week >= 1 && week <= 32 && (c.weekMask & (1UL << (week - 1))) == 0)
            continue;
        out[cnt++] = &c;
    }
    // 按开始节次升序（条目少，插入排序足够）
    for (int i = 1; i < cnt; i++)
    {
        const TTCourse *t = out[i];
        int j = i - 1;
        while (j >= 0 && out[j]->startSlot > t->startSlot)
        {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = t;
    }
    return cnt;
}

bool Timetable::nextCourse(time_t now, int *todayIdx, const TTCourse **outCourse) const
{
    *todayIdx = -1;
    *outCourse = NULL;
    if (_count == 0)
        return false;

    struct tm tmv;
    localtime_r(&now, &tmv);
    uint8_t week = currentWeek(now);
    int nowMin = tmv.tm_hour * 60 + tmv.tm_min;
    // tm_wday: 0=周日，转换成 1=周一 ... 7=周日
    int wd = (tmv.tm_wday == 0) ? 7 : tmv.tm_wday;

    const TTCourse *list[TT_MAX_COURSES];
    int n = coursesOfDay((uint8_t)wd, week, list, TT_MAX_COURSES);
    for (int i = 0; i < n; i++)
    {
        TTSlot s = slotTime(list[i]->startSlot);
        if (s.hour * 60 + s.minute > nowMin)
        {
            *todayIdx = i;
            *outCourse = list[i];
            return true;
        }
    }
    // 往后找 7 天
    for (int dd = 1; dd <= 7; dd++)
    {
        int wd2 = ((wd - 1 + dd) % 7) + 1;
        uint8_t wk = week;
        if (week > 0 && (wd - 1 + dd) >= 7)
            wk = (uint8_t)(week + ((wd - 1 + dd) / 7));
        n = coursesOfDay((uint8_t)wd2, wk, list, TT_MAX_COURSES);
        if (n > 0)
        {
            *todayIdx = -1;
            *outCourse = list[0];
            return true;
        }
    }
    return false;
}
