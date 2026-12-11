#include "AppManager.h"

static const uint8_t weather_warning_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xfc, 0xff, 0xff, 0x3f, 0x02, 0x00, 0x50, 0x55,
    0x02, 0x0c, 0xb0, 0x6a, 0x02, 0x12, 0xd0, 0x5f, 0x02, 0x12, 0xb0, 0x68,
    0x02, 0x21, 0xd0, 0x5a, 0x82, 0x4c, 0xb0, 0x68, 0x82, 0x4c, 0xd0, 0x5f,
    0x42, 0x8c, 0xb0, 0x6a, 0x42, 0x8c, 0x50, 0x55, 0x22, 0x00, 0xb1, 0x6f,
    0x12, 0x0c, 0xd2, 0x58, 0x12, 0x0c, 0xb2, 0x6a, 0x0a, 0x00, 0xd4, 0x58,
    0xfa, 0xff, 0xb7, 0x6f, 0x02, 0x00, 0x50, 0x55, 0xfe, 0xff, 0xff, 0x7f,
    0xfe, 0x07, 0x00, 0x40, 0x5e, 0x07, 0x00, 0x40, 0xae, 0xb7, 0x6d, 0x5b,
    0x5e, 0xb7, 0x6d, 0x5b, 0xae, 0x07, 0x00, 0x40, 0xfe, 0x07, 0x00, 0x40,
    0xfc, 0xff, 0xff, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

class AppWarning : public AppBase
{
private:
    /* data */
public:
    AppWarning()
    {
        name = "warning";
        title = "天气预警";
        description = "天气预警信息";
        image = weather_warning_bits;
        _showInList = false;
        _reentrant = false;
    }
    void setup();
};
static AppWarning app;

void AppWarning::setup()
{
    if(BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONC) == 1)
    {
        // 2026-12-07 防呆：本 App 若被设为开机App 直接打开，返回栈为空，原 goBack()
        // 空栈直接 return → 画面卡在本页。空栈时改为回开机主页。
        if (appManager.canGoBack())
            appManager.goBack();
        else
            appManager.goHome();
        return;
    }
    // 2026-11-16 修复①：本 App 从不自设局部窗口，但上一个 App（桌面的分钟局刷等）
    // 可能把 GxEPD2 活动窗口留在小区域——不显式切回全屏窗口，本页整幅内容会被
    // 裁剪丢弃，全刷出来近似空白（"进预警页反而什么都没了"）。
    display.setFullWindow();
    display.clearScreen();
    if (weather.hasAlert)
    {
        GUI::drawWindowsWithTitle(weather.alertTitle, 0, 0, 296, 128);
        u8g2Fonts.setBackgroundColor(1);
        u8g2Fonts.setForegroundColor(0);
        u8g2Fonts.setCursor(18 + 24, 31);
        char *str = weather.alert;
        while (*str)
        {
            if (u8g2Fonts.getCursorX() >= 296 - 16)
            {
                u8g2Fonts.setCursor(18, u8g2Fonts.getCursorY() + 15);
            }
            u8g2Fonts.print(*str);
            str++;
        }
        // 底部提示行（12px 字体基线 122，不与正文起点 31 冲突；正文超界部分本就画到屏外）
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.drawUTF8(8, 122, "按任意键返回");
        display.display(false);
        // 2026-11-16 修复②：原版画完直接 return，nextWakeup=0 落到睡眠闸口，
        // 撞上"闹钟兜底算出负数→goSleep 垃圾睡时"，屏幕定格预警页形同死机，
        // 且预警分支没有任何退出路径。现在：任意键或 30 秒自动返回上层。
        uint32_t t0 = millis();
        bool pressed = false;
        while (millis() - t0 < 30000)
        {
            if (BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONC) == 1)
            {
                pressed = true;
                break;
            }
            delay(20);
        }
        if (pressed)
        {
            // 等松手，防同一按被上层菜单轮询误吃掉
            while (BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONC) == 1)
                delay(10);
            delay(10);
        }
        if (appManager.canGoBack()) // 2026-12-07 防呆：同入口分支，空栈回主页
            appManager.goBack();
        else
            appManager.goHome();
        return;
    }
    else
    {
        u8g2Fonts.drawUTF8(75, 100, "无预警，3秒后自动退出");
        display.display(false);
        delay(3000);
        if (appManager.canGoBack()) // 2026-12-07 防呆：开机App=本App时栈为空，回主页
            appManager.goBack();
        else
            appManager.goHome();
        return;
    }
}
