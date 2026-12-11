#pragma once
// ============================================================================
//  home_render.h —— 首页共用渲染与课程表提醒
//
//  appClockOnly / appTimetable / appHome 三个 App 共用这里的入口，
//  避免"时钟页"和"课表页"在不同 App 里各写一份布局。
//
//  home_mode（存于 NVS，键名 "home_mode"，默认 2）：
//      0  只显示时钟
//      1  只显示课表
//      2  智能（当天有课且处在课前30分钟~课后10分钟窗口内显示课表，其余显示时钟）
//      3  定时轮换（键 "home_period" 为分钟数，默认 10，时钟/课表交替）
// ============================================================================
#include <Arduino.h>

// 绘制并刷新时钟页（大时间 + 日期 + 电池）
void clockface_render();

// 绘制并刷新课表页（整周网格，无翻页，高亮列随日期自动移动）
void timetable_render();

// 当前是否应显示课表（按 home_mode 判定）
bool tt_homeShouldShowTimetable(time_t now);

// 上课前提提醒：进入提前窗口且当天该节未提醒过则蜂鸣一次
void tt_checkReminder();

// 各模式的读写辅助（设置菜单使用）
int tt_getHomeMode();
void tt_setHomeMode(int mode);
int tt_getRemindMinutes();      // 0 表示关闭提醒
void tt_setRemindMinutes(int m);
