#pragma once
// ============================================================================
//  timetable.h —— 课程表数据层
//
//  数据文件：LittleFS 根目录 /timetable.json
//  格式示例：
//  {
//    "title": "我的课程表",             // 课表标题（可选，显示在网格页顶部）
//    "termStart": "2026-09-01",       // 学期第一周的周一（YYYY-MM-DD）
//    "weeks": 20,                      // 学期总周数
//    "slots": ["08:00","08:55","10:00","10:55","14:00","14:55","16:00","16:55"],
//    "courses": [
//      {"n":"高等数学","r":"A101","d":1,"s":0,"e":1,"w":"1-16"},
//      {"n":"大学物理","r":"B203","d":2,"s":2,"e":3,"w":"1-16,18"},
//      {"n":"体育","r":"操场","d":5,"s":6,"e":7,"w":"2-15"}
//    ]
//  }
//
//  字段说明：
//    d : 星期，1=周一 ... 7=周日
//    s : 起始节次（0-based，对应 slots 数组下标）
//    e : 结束节次（0-based，含）
//    w : 周次，支持 "1-16"（连续）、"1,3,5"（枚举）、"1-8,10-16"（混合）、
//        "odd"（单周）、"even"（双周）；省略则视为全周
//  容量上限见下方宏，超出部分会被丢弃（Serial 会打印告警）
// ============================================================================

#include <Arduino.h>

#define TT_MAX_COURSES 64     // 最多课程条目
#define TT_MAX_SLOTS 16       // 最多节次
#define TT_NAME_LEN 32        // 课程名 UTF-8 字节数（中文约 10 字）
#define TT_ROOM_LEN 16        // 教室 UTF-8 字节数（中文约 5 字）
#define TT_TITLE_LEN 64       // 课表标题 UTF-8 字节数

struct TTCourse
{
    char name[TT_NAME_LEN];
    char room[TT_ROOM_LEN];
    uint8_t day;       // 1=周一 ... 7=周日
    uint8_t startSlot; // 0-based
    uint8_t endSlot;   // 0-based，含
    uint32_t weekMask; // bit0=第1周 ... bit31=第32周
};

struct TTSlot
{
    uint8_t hour;
    uint8_t minute;
};

class Timetable
{
public:
    /**
     * @brief 从 LittleFS 加载课表
     * @return true 加载成功且有课程；false 文件不存在/解析失败/无课程
     */
    bool load(const char *path = "/timetable.json");

    /** @brief 清空内存中的课表 */
    void clear();

    bool hasData() const { return _count > 0; }
    int courseCount() const { return _count; }
    int slotCount() const { return _slotCount; }

    /** @brief 取第 index 个节次的开始时间，越界返回 00:00 */
    TTSlot slotTime(int index) const;

    /** @brief 第 index 个节次的结束时间（= 下一节开始时间；最后一节 +45 分钟） */
    TTSlot slotEndTime(int index) const;

    /**
     * @brief 当前是学期第几周
     * @param now 当前时间戳
     * @return 1..weeks；不在学期范围内返回 0
     */
    uint8_t currentWeek(time_t now) const;

    /**
     * @brief 收集某天在指定周次上的课程，按开始节次升序
     * @param day      1..7
     * @param week     1..weeks，传 0 表示忽略周次过滤
     * @param out      输出数组
     * @param maxOut   输出数组容量
     * @return 实际写入条数
     */
    int coursesOfDay(uint8_t day, uint8_t week, const TTCourse **out, int maxOut) const;

    /**
     * @brief 找出"下一节课"（今天还没开始的最近一节，或明天的第一节）
     * @param now       当前时间戳
     * @param todayIdx  输出：今日课程在 coursesOfDay 结果中的下标，-1 表示不是今天
     * @param outCourse 输出：课程指针
     * @return true 找到
     */
    bool nextCourse(time_t now, int *todayIdx, const TTCourse **outCourse) const;

    uint8_t weeks() const { return _weeks; }
    time_t termStart() const { return _termStart; }
    /** @brief 课表标题（JSON "title" 字段，未设置时返回默认值"课程表"） */
    const char *title() const { return _title[0] ? _title : "课程表"; }

    static const char *dayName(uint8_t day); // 1 -> "周一"

private:
    TTCourse _courses[TT_MAX_COURSES];
    int _count = 0;
    TTSlot _slots[TT_MAX_SLOTS];
    int _slotCount = 0;
    time_t _termStart = 0;
    uint8_t _weeks = 20;
    char _title[TT_TITLE_LEN] = "";

    bool parseWeekMask(const char *expr, uint32_t *mask) const;
};

extern Timetable timetable;
