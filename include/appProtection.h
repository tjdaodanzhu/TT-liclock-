#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

class AppBase;

// ============================================================================
// 2026-11-16 App 运行兜底守护（appProtection）
// 目标：任何 App（含网页/TF 安装的第三方 Lua 应用）出问题，系统必须能恢复
//       运行，不许"死机"。三层机制：
//  ① 前台归属记录：每次 App 切换把 App 名/标题写进 RTC 内存（跨重启保留）。
//     异常复位（panic/看门狗/守护强制重启）后开机结算：前台 App 记 1 次
//     异常；连续 2 次自动停用——写入与"APP是否显示"同一把 nvs 隐藏键
//     （sha(title) 前 15 字符，可在 APP管理里人工恢复）；若它是开机 App，
//     开机 App 自动复位为默认时钟。App 正常完成 setup() 并成功切换走，
//     计数清零（不误伤健康 App）。
//  ② 心跳 + 监控任务：appManager 任务（以及开机 setup 阶段）内每一次
//     delay() 都算一次心跳——本宏把 delay 包成 appGuardedDelay，仅当调用
//     任务是绑定的主任务时才喂心跳（hal 定时器任务等照常 delay 不算数）。
//     监控任务钉 core0、优先级 5：app 在 core1 死循环也压不住它。
//     心跳 120s 无变化 → 打印 → esp_restart()，配合①把肇事 App 拉黑。
//     合法长等待（菜单等用户按键、电子书翻页）内部都有 delay → 不误杀。
//  ③ 睡眠时长兜底（在 AppManager.cpp 睡眠闸口）：唤醒间隔算出 ≤0 一律归 0
//     走正常 powerOff，杜绝负数进 goSleep 变垃圾睡时（天气预警"死机"根因）。
// 已知边界：纯计算无 delay 的超长循环（>120s）会被误判——appEBook 建索引
// 循环已显式补喂心跳；新写 App 若有同类循环，循环体里调 appGuardFeed()。
// ============================================================================

extern volatile uint32_t appGuardHeartbeat; // 主任务心跳计数（喂在 appGuardedDelay/显式 feed）

void appGuardInit();          // hal.init() 之后调用：开机异常结算 + 建监控任务
void appGuardFeed();          // 显式喂心跳（无 delay 的长循环内部调用）
void appGuardBindCurrent();   // 绑定"当前任务"为主任务（setup 与 task_appManager 各调一次）
void appGuardSetForeground(AppBase *app); // App 切换：setup() 之前记录前台 App
void appGuardCleanExit(AppBase *app);     // App 正常被替换/退出：清零其异常计数

void appGuardedDelay(unsigned long ms);   // 带心跳的 delay 替身（vTaskDelay 实现，勿再调 delay）

// 全工程 delay 自动喂心跳（本宏随 A_Config.h 传播到所有 .cpp；
// 任务过滤在 appGuardedDelay 内部，非主任务的 delay 不喂）
#define delay(ms) appGuardedDelay(ms)
