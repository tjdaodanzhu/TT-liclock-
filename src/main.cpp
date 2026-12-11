#include <A_Config.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
U8G2_FOR_ADAFRUIT_GFX u8g2Fonts;
void epd_selftest(); // 见 src/epd_selftest.cpp（仅 -D EPD_SELFTEST 环境定义并调用，其余环境不链接）
void cal420_run();   // 见 src/cal420.cpp（仅 -D EPD_CAL420 环境：4.2寸专用月历固件，其余环境不链接）
// 墨水屏驱动类：由 A_Config.h 按 EPD_PANEL_xxx 宏解析为 EPD_PANEL_CLASS
// 三色屏（EPD_PANEL_290C，SSD1680/C90c）换 GxEPD2_3C 包装（黑/红双缓冲），其余环境仍 GxEPD2_BW
#if defined(EPD_PANEL_290C) || defined(EPD_PANEL_420C) || defined(EPD_PANEL_420C_Z21)
GxEPD2_3C<EPD_PANEL_CLASS, EPD_PANEL_CLASS::HEIGHT> display(EPD_PANEL_CLASS(/*CS=*/CONFIG_SPI_CS, /*DC=*/CONFIG_PIN_DC, /*RST=*/CONFIG_PIN_RST, /*BUSY=*/CONFIG_PIN_BUSY));
#else
GxEPD2_BW<EPD_PANEL_CLASS, EPD_PANEL_CLASS::HEIGHT> display(EPD_PANEL_CLASS(/*CS=*/CONFIG_SPI_CS, /*DC=*/CONFIG_PIN_DC, /*RST=*/CONFIG_PIN_RST, /*BUSY=*/CONFIG_PIN_BUSY));
#endif
// 2026-11-13：1024→2048。原容量只够 p1~p8 八个字符串；新增 birthdays 数组
// （最多5个对象）后 ArduinoJson 内存池实测吃紧——池满时 deserializeJson 会
// 静默截断并经 saveConfig 写坏 config.json，扩容 1KB 一劳永逸
DynamicJsonDocument config(2048);

void task_appManager(void *)
{
    appGuardBindCurrent(); // 2026-11-16：登记为主任务，本任务内 delay() 喂守护心跳
    while (1)
    {
        appManager.update();
        delay(10);
    }
}
#include <LittleFS.h>
#include <bootlogo.h>
void setup()
{
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); //disable brownout detector
    appGuardBindCurrent(); // 2026-11-16：开机 setup 阶段也算主任务心跳（绑 arduino 任务句柄）
    ledcAttachPin(PIN_BUZZER, 0);
    ledcWriteTone(0, 0);
    ledcDetachPin(PIN_BUZZER);
    hal.init();
#if defined(EPD_SELFTEST)
    epd_selftest(); // 4.2寸裸屏点屏自检：画全屏测试图后永久驻留（不联网/不进App），永不返回
#endif
#if defined(EPD_CAL420)
    cal420_run(); // 4.2寸专用月历：联网校时→画月历→深睡到跨日重画（永不返回，见 src/cal420.cpp）
#endif
    appGuardInit(); // 2026-11-16：异常复位结算（肇事 App 自动停用）+ 建 120s 心跳监控任务
    alarms.load();
    alarms.check();
    // 冷启动显示开机图：只有 /boot.lbm 存在时才显示，深睡唤醒不显示
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED &&
        hal.pref.getInt("bootlogo", 1) != 0)
    {
        bootlogo_show(1200);
    }
    Serial.println(ESP.getFreeHeap());
    searchForLuaAPP();
    // 2026-11-02 移植自网友版：首刷播种 APP 显示开关（app_pref_init 防重播，
    // 放在 searchForLuaAPP 之后让 Lua app 也一并播种）
    appManager.App_Preferences_init();
    Serial.println(ESP.getFreeHeap());
    xTaskCreate(task_appManager, "appManager", 20480, NULL, 1, NULL);
    if(hal.pref.getInt("oobe", 0) <= 2)
    {
        appManager.gotoApp("oobe");
        return;
    }
    hal.getTime();
    // 2026-11-16：DS3231 接入时间链路（修"隔段时间有偏差"）：
    // 设备绝大部分时间在深睡，深睡计时靠 ESP32 内部 RC 慢时钟（典型误差
    // 0.5%~3%，即每天 7~40 分钟）。板上焊有 DS3231（±2ppm）时，深睡唤醒=
    // 整机重启，故每次启动都先用 DS3231 校正系统时间，内部 RC 只负责醒来
    // 几秒；NTP 成功后会回写 DS3231（myNTP.cpp::rtcWriteFromSystem）。
    // 没焊 RTC 时 rtcAvailable()=false，什么都不做，行为与原来完全一致。
    if (peripherals.rtcReadToSystem())
    {
        hal.getTime();
    }
    // 2026-11-05 修复"每次刷完固件时间回到默认、要手动去对时"：
    // 本机无 RTC 电池，刷固件/断电后内部 RTC 复位回编译时间。
    // 冷启动(wake=UNDEFINED)且时间无效且配置过 WiFi 时，主动软连接+NTP 一次。
    // 软模式：连不上不弹配网、失败不关机；nvs "bootntp"=0 可关闭（离线使用）。
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED &&
        hal.timeinfo.tm_year < (2016 - 1900) &&
        config[PARAM_SSID] != "" &&
        hal.pref.getBool("bootntp", true))
    {
        Serial.println("[BOOT] 时间无效，尝试开机自动对时");
        display.fillScreen(GxEPD_WHITE);
        u8g2Fonts.setCursor(70, 80);
        u8g2Fonts.print("开机自动对时中...");
        display.display();
        hal.autoConnectWiFi(false);
        if (WiFi.isConnected())
        {
            NTPSync(false);
            hal.getTime();
            Serial.printf("[BOOT] 对时后年份=%d\n", hal.timeinfo.tm_year + 1900);
        }
        else
        {
            Serial.println("[BOOT] WiFi未连上，跳过对时");
        }
    }
    if (hal.timeinfo.tm_year > (2016 - 1900))
    {
        // 判断是否是手动退出夜间模式
        if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0 || esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1)
        {
            if (night_sleep != 0)
            {
                night_sleep = 0;
                night_sleep_today = hal.timeinfo.tm_mday;
            }
        }
        hal.checkNightSleep();
    }
    bool recoverLast = false;
    hal.wakeUpFromDeepSleep = false;
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED)
    {
        hal.wakeUpFromDeepSleep = true;
        recoverLast = appManager.recover(appManager.getRealClock());
    }
    if (recoverLast == false)
    {
        appManager.gotoApp(appManager.getRealClock());
    }
    // 2026-11-05 移植自网友版：每次唤醒(约每分钟)向 /System/temp.log 追加一条温湿度，
    // 供 APP"温湿度历史"绘图；>512KB 自动轮转。开关 nvs "temp_log"（默认开）。
    // 温度与显示端一致，叠加"温度校正"偏移（pref "temoff"，0.1℃单位）。
    if (hal.pref.getBool("temp_log", true) && hal.timeinfo.tm_year > (2016 - 1900))
    {
        peripherals.load_append(PERIPHERALS_AHT20_BIT);
        if (peripherals.checkAvailable(PERIPHERALS_AHT20_BIT) == 0)
        {
            if (LittleFS.exists("/System") == false)
                LittleFS.mkdir("/System");
            File temp_file = LittleFS.open("/System/temp.log", "a");
            if (temp_file)
            {
                if (temp_file.size() > 1024 * 512)
                {
                    temp_file.close();
                    LittleFS.remove("/System/temp.log");
                    temp_file = LittleFS.open("/System/temp.log", "a");
                }
                if (temp_file)
                {
                    sensors_event_t hum_event, temp_event;
                    if (peripherals.aht.getEvent(&hum_event, &temp_event))
                    {
                        float t = temp_event.temperature + hal.pref.getInt("temoff", 0) / 10.0f;
                        temp_file.printf("%04d.%02d.%02d. %02d:%02d:%02d Temperature:%.2f℃ Humidity:%.2f%%\n",
                                         hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday,
                                         hal.timeinfo.tm_hour, hal.timeinfo.tm_min, hal.timeinfo.tm_sec,
                                         t, hum_event.relative_humidity);
                    }
                    temp_file.close();
                }
            }
        }
    }
    return;
}

int NTPCounter = 0;
void loop()
{
    vTaskDelete(NULL);
    vTaskDelay(portMAX_DELAY);
}

/*
if (LittleFS.exists("/test.app") == false)
{
    LittleFS.mkdir("/test.app");
    File f = LittleFS.open("/test.app/conf.lua", "w");
    f.print("title = \"测试\"\n");
    f.close();
    f = LittleFS.open("/test.app/main.lua", "w");
    f.print("function setup()\n");
    f.print("    print(\"Hello World!\")\n");
    f.print("    buzzer.append(1000, 100)\n");
    f.print("end\n");
    f.print("buzzer.append(2000, 100)\n");
    f.print("buzzer.append(0, 100)\n");
    f.close();
}*/