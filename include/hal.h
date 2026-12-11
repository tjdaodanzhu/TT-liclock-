#ifndef __HAL_H__
#define __HAL_H__
#include <A_Config.h>
#include <Preferences.h>
#include "OneButton.h"
// 2026-11-16：屏体 VCOM 校准值（定义在 hal.cpp，开机从 NVS 加载；0xFF=未校准走默认）
// 支持 T5(UC8151D，默认 0x08) 与 290(IL3820，默认 EPD_290_VCOM) 两种驱动，档表见 appSettings 校准页
extern uint8_t epd_vcom_override;
class HAL
{
public:
    void saveConfig();
    void loadConfig();
    void getTime();
    // 2026-11-02 移植自网友版：以 sha256(str) 前15字符为 nvs 键名（APP显示控制等使用）
    char *get_char_sha_key(const char *str, bool mode = false);
    char key[16]; // 存储经过SHA-256运算后结果的前15个字符
    void WiFiConfigSmartConfig();
    void WiFiConfigManual();
    void ReqWiFiConfig();
    /**
     * @brief 初始化
     * @return true 需要全屏刷新
     * @return false 不需要全屏刷新
     */
    bool init();
    // 2026-11-05：forceConfig=false 为软连接模式（开机自动对时等场景）：
    // 失败不弹配网界面、直接返回，由调用方查 WiFi.isConnected()
    void autoConnectWiFi(bool forceConfig = true);
    void powerOff(bool displayMessage = true);
    void goSleep(uint32_t sec = 0);
    void update();
    int getNTPMinute();
    void checkNightSleep();
    // io1 走 ext0；io2/io3 走 ext1 位掩码（io3 传 -1 表示不用）
    void setWakeupIO(int io1, int io2, int io3 = -1);
    void copy(File &newFile, File &file);
    void rm_rf(const char *path);
    // 2026-11-05 移植自网友版：按 "/sd" "/littlefs" 前缀分发的文件操作 + 按键等待
    File open(const char *path, const char *mode = "r");
    bool remove(const char *path);
    void wait_input(); // 阻塞等待任意按键按下并松开（active-high 轮询）
    struct tm timeinfo;
    time_t now;
    int global_hour_offset = 0;
    time_t lastsync = 1;
    int32_t every = 100;
    int32_t delta = 0;
    int32_t upint = 2 * 60;                 // NTP同步间隔
    int32_t last_update_delta = 0x7FFFFFFF; // 上次更新时修正时间与实际时间的差值
    Preferences pref;
    int16_t VCC = 0;
    bool USBPluggedIn = false;
    bool isCharging = false;
    // 按键消抖器极性必须跟板子实际电平走（2026-11-13 定案）：
    // HW30 ：仅输入脚 GPIO34/35/39，不按=低、按下=高 → activeLow=false，无内部上拉可关。
    // YuToo：GPIO32/0/34，空闲被板上上拉读高、按下接地 → activeLow=true；
    //        pullupActive=true 给 32/0 补内部上拉（34 无此功能，pinMode 空转，靠外部上拉）。
#if defined(BOARD_YUTOO)
    OneButton btnr = OneButton(PIN_BUTTONR, true, true);
    OneButton btnl = OneButton(PIN_BUTTONL, true, true);
    OneButton btnc = OneButton(PIN_BUTTONC, true, true);
#else
    OneButton btnr = OneButton(PIN_BUTTONR, false, false);
    OneButton btnl = OneButton(PIN_BUTTONL, false, false);
    OneButton btnc = OneButton(PIN_BUTTONC, false, false);
#endif
    void hookButton()
    {
        _hookButton = true;
        Serial.printf("[按键] 进入对话框前 L=%d C=%d R=%d\n",
                      BTN_READ(PIN_BUTTONL), BTN_READ(PIN_BUTTONC), BTN_READ(PIN_BUTTONR));
        uint32_t _t0 = millis();
        while (BTN_READ(PIN_BUTTONR) == HIGH || BTN_READ(PIN_BUTTONL) == HIGH || BTN_READ(PIN_BUTTONC) == HIGH)
        {
            // 防卡死：按键粘连 / 引脚被持续拉高时，最多等 3 秒就强制继续
            if (millis() - _t0 > 3000)
            {
                Serial.printf("[按键] !! 3 秒内未释放 L=%d C=%d R=%d，强制继续\n",
                              BTN_READ(PIN_BUTTONL), BTN_READ(PIN_BUTTONC), BTN_READ(PIN_BUTTONR));
                break;
            }
            delay(10);
        }
        delay(10);
        Serial.println("Hooked");
    }
    void unhookButton()
    {
        uint32_t _t0 = millis();
        while (BTN_READ(PIN_BUTTONR) == HIGH || BTN_READ(PIN_BUTTONL) == HIGH || BTN_READ(PIN_BUTTONC) == HIGH)
        {
            if (millis() - _t0 > 3000)
            {
                Serial.printf("[按键] !! 退出对话框时键仍被按住 L=%d C=%d R=%d，强制继续\n",
                              BTN_READ(PIN_BUTTONL), BTN_READ(PIN_BUTTONC), BTN_READ(PIN_BUTTONR));
                break;
            }
            delay(10);
        }
        delay(10);
        _hookButton = false;
        Serial.println("Unhooked");
    }
    void detachAllButtonEvents()
    {
        btnr.attachClick(NULL);
        btnr.attachDoubleClick(NULL);
        btnr.attachLongPressStart(NULL);
        btnr.attachDuringLongPress(NULL);
        btnr.attachLongPressStop(NULL);
        btnr.attachMultiClick(NULL);
        btnr.attachClick(NULL, NULL);
        btnr.attachDoubleClick(NULL, NULL);
        btnr.attachLongPressStart(NULL, NULL);
        btnr.attachDuringLongPress(NULL, NULL);
        btnr.attachLongPressStop(NULL, NULL);
        btnr.attachMultiClick(NULL, NULL);
        
        btnl.attachClick(NULL);
        btnl.attachDoubleClick(NULL);
        btnl.attachDuringLongPress(NULL);
        btnl.attachLongPressStop(NULL);
        btnl.attachMultiClick(NULL);
        btnl.attachClick(NULL, NULL);
        btnl.attachDoubleClick(NULL, NULL);
        btnl.attachLongPressStart(NULL, NULL);
        btnl.attachDuringLongPress(NULL, NULL);
        btnl.attachLongPressStop(NULL, NULL);
        btnl.attachMultiClick(NULL, NULL);

        btnc.attachClick(NULL);
        btnc.attachDoubleClick(NULL);
        btnc.attachLongPressStart(NULL);
        btnc.attachDuringLongPress(NULL);
        btnc.attachLongPressStop(NULL);
        btnc.attachMultiClick(NULL);
        btnc.attachClick(NULL, NULL);
        btnc.attachDoubleClick(NULL, NULL);
        btnc.attachLongPressStart(NULL, NULL);
        btnc.attachDuringLongPress(NULL, NULL);
        btnc.attachLongPressStop(NULL, NULL);
        btnc.attachMultiClick(NULL, NULL);
    }
    bool noDeepSleep = false;
    bool SleepUpdateMutex = false;
    bool _hookButton = false; // 不要修改这个
    bool wakeUpFromDeepSleep = false;
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    // [0] 走 ext0，[1]/[2] 走 ext1 位掩码；[2]=-1 表示该键不参与唤醒
    int _wakeupIO[3] = {PIN_BUTTONC, PIN_BUTTONL, -1};

private:
};
extern HAL hal;
#endif