#include <appProtection.h>
#include "AppManager.h"
#include <esp_system.h>
#include <settings.h>

// 实现说明见 include/appProtection.h

#define APP_GUARD_TIMEOUT_S 120      // 主任务失联判死秒数
#define APP_GUARD_FAIL_LIMIT 2       // 连续异常次数达到即自动停用
#define APP_GUARD_MAGIC 0xA69C0DE5u  // RTC 内存冷启动为随机值，用魔数判有效

volatile uint32_t appGuardHeartbeat = 0;

static TaskHandle_t guardMainTasks[2] = {NULL, NULL}; // [0]=arduino setup/loop 任务 [1]=appManager 任务

RTC_DATA_ATTR uint32_t appGuardForeMagic = 0;
RTC_DATA_ATTR char appGuardForeName[36] = "";   // 前台 App 的 name（唯一标识，boot 键存的就是它）
RTC_DATA_ATTR char appGuardForeTitle[32] = "";  // 前台 App 的 title（列表显示名，nvs 隐藏键按它算）
RTC_DATA_ATTR bool appGuardWdtFired = false;    // 本次重启是否由守护任务强制触发

void appGuardFeed()
{
    appGuardHeartbeat++;
}

void appGuardBindCurrent()
{
    TaskHandle_t h = xTaskGetCurrentTaskHandle();
    if (guardMainTasks[0] == NULL || guardMainTasks[0] == h)
        guardMainTasks[0] = h; // setup 阶段：arduino 任务；重复绑定同句柄无害
    else if (guardMainTasks[1] == NULL || guardMainTasks[1] == h)
        guardMainTasks[1] = h; // task_appManager：登记为第二主任务
}

void appGuardedDelay(unsigned long ms)
{
    TaskHandle_t h = xTaskGetCurrentTaskHandle();
    if (h == guardMainTasks[0] || h == guardMainTasks[1])
        appGuardHeartbeat++;
    // 与 Arduino 原版 delay 语义逐一对齐：0ms 只让出调度，>0ms 走同名 tick 换算，时序零差异
    if (ms == 0)
        vTaskDelay(0);
    else
        vTaskDelay(pdMS_TO_TICKS(ms));
}

void appGuardSetForeground(AppBase *app)
{
    if (app == NULL)
    {
        appGuardForeMagic = 0;
        appGuardForeName[0] = 0;
        appGuardForeTitle[0] = 0;
        return;
    }
    strncpy(appGuardForeName, app->name ? app->name : "", 35);
    appGuardForeName[35] = 0;
    strncpy(appGuardForeTitle, app->title ? app->title : "", 31);
    appGuardForeTitle[31] = 0;
    appGuardForeMagic = APP_GUARD_MAGIC;
}

void appGuardCleanExit(AppBase *app)
{
    if (app == NULL || app->title == NULL || app->title[0] == 0)
        return;
    // nvs 同一键名不同数据类型各存各的：隐藏开关 putBool(u8)，异常计数 putUInt(u32)，互不冲突
    if (hal.pref.getUInt(hal.get_char_sha_key(app->title), 0) != 0)
        hal.pref.putUInt(hal.get_char_sha_key(app->title), 0);
}

static void appGuardTask(void *)
{
    uint32_t last = 0;
    uint32_t stall = 0;
    bool started = false; // 等主任务第一次喂心跳后才起算，开机阶段不误杀
    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        uint32_t hb = appGuardHeartbeat;
        if (!started)
        {
            if (hb != 0)
            {
                started = true;
                last = hb;
            }
            continue;
        }
        if (hb != last)
        {
            last = hb;
            stall = 0;
            continue;
        }
        if (++stall >= APP_GUARD_TIMEOUT_S)
        {
            Serial.printf("[守护] 主任务 %u 秒无心跳 → 判死强制重启（当时前台：%s）\n",
                          (unsigned)APP_GUARD_TIMEOUT_S, appGuardForeName);
            Serial.flush();
            appGuardWdtFired = true; // esp_restart 的复位原因是 SW，靠这个标志认领"守护击杀"
            esp_restart();
        }
    }
}

void appGuardInit()
{
    esp_reset_reason_t rr = esp_reset_reason();
    bool abnormal = (rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT ||
                     rr == ESP_RST_WDT || (rr == ESP_RST_SW && appGuardWdtFired));
    appGuardWdtFired = false;
    if (abnormal && appGuardForeMagic == APP_GUARD_MAGIC && appGuardForeName[0])
    {
        const char *key = hal.get_char_sha_key(appGuardForeTitle[0] ? appGuardForeTitle : appGuardForeName);
        uint32_t cnt = hal.pref.getUInt(key, 0) + 1;
        hal.pref.putUInt(key, cnt);
        Serial.printf("[守护] 上次会话异常终止(原因%d)，前台App「%s」(%s)，累计第%u次\n",
                      (int)rr, appGuardForeTitle, appGuardForeName, (unsigned)cnt);
        if (cnt >= APP_GUARD_FAIL_LIMIT)
        {
            hal.pref.putBool(key, false); // 与"APP是否显示"/buildAppList 同一把键：置 false = 停用
            hal.pref.putUInt(key, 0);
            Serial.printf("[守护] 「%s」连续%d次异常 → 已自动停用（APP管理→APP是否显示 可人工恢复）\n",
                          appGuardForeTitle, (unsigned)cnt);
            if (hal.pref.getString(SETTINGS_PARAM_HOME_APP, "") == String(appGuardForeName))
            {
                hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
                Serial.println("[守护] 它原是开机App，已复位为默认时钟");
            }
        }
    }
    // 无论正常与否，本次结算后清空归属，避免一次事故重复计账
    appGuardForeMagic = 0;
    appGuardForeName[0] = 0;
    appGuardForeTitle[0] = 0;

    // 钉 core0、优先级 5（高于 appManager 的 1）：core1 上的 App 死循环也拦不住它
    xTaskCreatePinnedToCore(appGuardTask, "appGuard", 3072, NULL, 5, NULL, 0);
    Serial.println("[守护] App兜底守护已启动（心跳超时120s，连续2次异常自动停用App）");
}
