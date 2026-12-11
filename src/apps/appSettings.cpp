#include "AppManager.h"
#include <home_render.h>
static const uint8_t settings_bits[] = {
    0x00, 0x00, 0xf0, 0x00, 0x00, 0x00, 0xfc, 0x03, 0x00, 0x00, 0xff, 0x03,
    0x00, 0x80, 0xc7, 0x03, 0x00, 0xc0, 0xe3, 0x01, 0x00, 0xc0, 0xf1, 0x00,
    0x00, 0xc0, 0x78, 0x70, 0x00, 0xe0, 0x38, 0x78, 0x00, 0xe0, 0x38, 0xfc,
    0x00, 0x60, 0x30, 0xfe, 0x00, 0xe0, 0xf0, 0xef, 0x00, 0xe0, 0xf0, 0xe7,
    0x00, 0xe0, 0x80, 0x63, 0x00, 0x70, 0x00, 0x70, 0x00, 0x38, 0x00, 0x38,
    0x00, 0x1c, 0x00, 0x3c, 0x00, 0x0e, 0xb8, 0x1f, 0x00, 0x07, 0xfc, 0x0f,
    0x80, 0x03, 0xfe, 0x01, 0xc0, 0x01, 0x07, 0x00, 0xe0, 0x80, 0x03, 0x00,
    0x70, 0xc0, 0x01, 0x00, 0x38, 0xe0, 0x00, 0x00, 0x1c, 0x70, 0x00, 0x00,
    0x0e, 0x38, 0x00, 0x00, 0x07, 0x1c, 0x00, 0x00, 0x27, 0x0e, 0x00, 0x00,
    0x07, 0x07, 0x00, 0x00, 0x86, 0x03, 0x00, 0x00, 0xfe, 0x01, 0x00, 0x00,
    0xfc, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00, 0x00};

static const menu_item settings_menu_main[] =
    {
        {NULL, "退出"},
        {NULL, "时间设置"},
        {NULL, "闹钟设置"},
        {NULL, "网络设置"},
        {NULL, "重新扫描外设"},
        {NULL, "其它设置"},
        {NULL, "关于"},
#if defined(EPD_VCOM_CALIB)
        {NULL, "屏幕校准"}, // 2026-11-16：VCOM 逐档试值（T5 与 IL3820/290 支持，档表随屏种）
#endif
        {NULL, NULL},
};

static const menu_item settings_menu_time[] =
    {
        {NULL, "返回上一级"},
        {NULL, "手动触发NTP"},
        {NULL, "时间同步间隔设置"},
        {NULL, "RTC线性偏移修正"},
        {NULL, "离线模式"},
        {NULL, NULL},
};
static const menu_item settings_menu_network[] =
    {
        {NULL, "返回上一级"},
        {NULL, "ESPTouch配网"},
        {NULL, "启动HTTP服务器"},
        {NULL, "ESPNow设备扫描"},
        {NULL, "蓝牙扫描"},
        {NULL, "退出Bilibili账号"},
        {NULL, NULL},
};

static const menu_item settings_menu_peripheral[] =
    {
        {NULL, "返回上一级"},
        {NULL, "重新扫描外设"},
        {NULL, "AHT20"},
        {NULL, "BMP280"},
        {NULL, "SGP30"},
        {NULL, "DS3231"},
        {NULL, "SD卡"},
        {NULL, NULL},
};

static const menu_item settings_menu_other[] =
    {
        {NULL, "返回上一级"},
        {NULL, "屏幕方向"},
        {NULL, "天气更新间隔"},
        {NULL, "墨水屏全刷间隔"},
        {NULL, "立即更新天气"},
        {NULL, "主屏幕应用选择"},
        {NULL, "上课提醒"},
        {NULL, "温度校正（室内）"},
        {NULL, "温湿度记录"},
        {NULL, "已安装应用管理"},
        {NULL, "恢复出厂设置"},
        {NULL, NULL},
};

// 2026-11-04：首页已改为"精美时钟"单页（用户要求取消 时钟+课表 轮换模式），
// 原 settings_menu_home（首页显示模式四选一）随之下线；原位置改为"上课提醒"开关。

class AppSettings : public AppBase
{
private:
    /* data */
    String toApp = "";
    bool hasToApp = false;

public:
    AppSettings()
    {
        name = "settings";
        title = "设置";
        description = "简单的设置";
        image = settings_bits;
        noDefaultEvent = true;
    }
    void setup();
    void menu_time();
    void menu_alarm();
    void menu_network();
    void menu_peripheral();
    void menu_other();
    void menu_about(); // 2026-11-16：关于页（原菜单项挂着但无实现）
#if defined(EPD_VCOM_CALIB)
    void menu_vcom_calib(); // 2026-11-16：屏幕校准（VCOM 逐档试值存 NVS，档表随屏种）
#endif
};
static AppSettings app;

void AppSettings::setup()
{
    display.clearScreen();
    GUI::drawWindowsWithTitle("设置", 0, 0, 296, 128);
    u8g2Fonts.drawUTF8(120, 75, "请稍等...");
    // 下面是设置菜单
    int res = 0;
    bool end = false;
    while (end == false && hasToApp == false)
    {
        // 2026-11-02：原此处 display(false)（每次进入设置全局刷新一次）已移除——
        // GUI::menu 第一帧自带全屏全刷，保留会造成双闪并反复刷出"请稍等"过渡页
        res = GUI::menu("设置", settings_menu_main);
        switch (res)
        {
        case 0:
            end = true;
            break;
        case 1:
            // 时间设置
            menu_time();
            break;
        case 2:
            // 闹钟设置
            menu_alarm();
            break;
        case 3:
            // 网络设置
            menu_network();
            break;
        case 4:
            // 重新扫描外设
            peripherals.check();
            break;
        case 5:
            // 其它设置
            menu_other();
            break;
        case 6:
            // 关于
            menu_about();
            break;
#if defined(EPD_VCOM_CALIB)
        case 7:
            // 屏幕校准（VCOM）
            menu_vcom_calib();
            break;
#endif
        default:
            break;
        }
    }
    if (hasToApp == true)
    {
        hasToApp = false;
        if (toApp != "")
        {
            appManager.gotoApp(toApp.c_str());
        }
        return;
    }
    appManager.goBack();
}

// 时间设置
void AppSettings::menu_time()
{
    int res = 0;
    bool end = false;
    while (end == false && hasToApp == false)
    {
        res = GUI::menu("时间设置", settings_menu_time);
        switch (res)
        {
        case 0:
            end = true;
            break;
        case 1:
            // 手动触发NTP
            if (GUI::msgbox_yn("手动触发NTP", "将连接WiFi并同步时间") == true)
            {
                // 同步时间（软失败：不关机，如实提示结果）
                hal.autoConnectWiFi();
                bool ok = NTPSync(false);
                hal.getTime();
                GUI::msgbox("手动触发NTP", ok ? "同步完成" : "同步失败，请检查WiFi/路由器");
            }
            break;
        case 2:
            // 时间同步间隔设置
            {
                const menu_item menu[] = {
                    {NULL, "取消"},
                    {NULL, "禁用时间同步"},
                    {NULL, "2小时"},
                    {NULL, "4小时"},
                    {NULL, "6小时"},
                    {NULL, "12小时"},
                    {NULL, "24小时"},
                    {NULL, "36小时"},
                    {NULL, "48小时"},
                    {NULL, NULL},
                };
                res = GUI::menu("时间同步间隔设置", menu);
                if (res > 0)
                {
                    // 设置时间同步间隔
                    hal.pref.putUChar(SETTINGS_PARAM_NTP_INTERVAL, res - 1);
                    GUI::msgbox("时间同步间隔设置", "设置完成");
                }
            }
            break;
        case 3:
            // RTC线性偏移修正
            toApp = "rtcoffset";
            hasToApp = true;
            end = true;
            break;
        case 4:
            // 离线模式
            if (GUI::msgbox_yn("仅时钟模式", "是否启用仅时钟模式？", "仅时钟", "天气时钟"))
            {
                // 启用
                config[PARAM_CLOCKONLY] = "1";
                hal.saveConfig();
            }
            else
            {
                config[PARAM_CLOCKONLY] = "0";
                hal.saveConfig();
            }
        default:
            break;
        }
    }
}

// 闹钟设置
void AppSettings::menu_alarm()
{
    int res = 0;
    bool end = false;
    menu_item settings_menu_alarm[] = {
        {NULL, "返回上一级"},
        {NULL, NULL},
        {NULL, NULL},
        {NULL, NULL},
        {NULL, NULL},
        {NULL, NULL},
        {NULL, "闹钟铃声"},
        {NULL, NULL},
    };
    const menu_item settings_menu_alarm_sub[] = {
        {NULL, "返回"},
        {NULL, "时间"},
        {NULL, "重复周期"},
        {NULL, NULL},
    };
    const menu_item settings_menu_alarm_time[] = {
        {NULL, "返回"},
        {NULL, "关闭"},
        {NULL, "单次"},
        {NULL, "周一到周五"},
        {NULL, "周六日"},
        {NULL, "周一"},
        {NULL, "周二"},
        {NULL, "周三"},
        {NULL, "周四"},
        {NULL, "周五"},
        {NULL, "周六"},
        {NULL, "周日"},
        {NULL, "手动输入"},
        {NULL, NULL},
    };
    char alarm_buf[5][30];
    char alarm_buf_week[25];
    char bit_week[7] = {0};
    while (end == false && hasToApp == false)
    {
        // 读取闹钟设置
        for (int i = 0; i < 5; ++i)
        {
            if (alarms.alarm_table[i].enable == 0)
            {
                sprintf(alarm_buf[i], "%d：%02d:%02d，关闭", i + 1, alarms.alarm_table[i].time / 60, alarms.alarm_table[i].time % 60, alarms.getEnable(alarms.alarm_table + i).c_str());
            }
            else
            {
                sprintf(alarm_buf[i], "%d：%02d:%02d,%s", i + 1, alarms.alarm_table[i].time / 60, alarms.alarm_table[i].time % 60, alarms.getEnable(alarms.alarm_table + i).c_str());
            }
            settings_menu_alarm[i + 1].title = alarm_buf[i];
        }
        res = GUI::menu("闹钟设置", settings_menu_alarm);
        if (res == 0)
            break;
        if (res == 6)
        {
            const char *str = GUI::fileDialog("请选择闹钟铃声文件", false, "buz");
            if (str)
            {
                hal.pref.putString(SETTINGS_PARAM_ALARM_TONE, String(str));
            }
            else
            {
                if (GUI::msgbox_yn("你选择了返回", "是否使用默认铃声，或者保留之前的设置", "使用默认", "取消"))
                {
                    hal.pref.remove(SETTINGS_PARAM_ALARM_TONE);
                }
            }
        }
        int selected = res - 1;
        res = GUI::menu(alarm_buf[selected], settings_menu_alarm_sub);
        switch (res)
        {
        case 0:
            break;
        case 1:
        {
            alarms.alarm_table[selected].time = GUI::msgbox_time("请输入闹钟时间", alarms.alarm_table[selected].time);
            if (alarms.alarm_table[selected].enable == 0)
                alarms.alarm_table[selected].enable = ALARM_ENABLE_ONCE;
            break;
        }
        case 2:
        {
            int res;
            res = GUI::menu("请选择重复周期", settings_menu_alarm_time);
            enum alarm_enable_enum res_table[] = {
                ALARM_DISABLE,
                ALARM_ENABLE_ONCE,
                (enum alarm_enable_enum)0b00111110,
                (enum alarm_enable_enum)0b01000001,
                ALARM_ENABLE_MONDAY,
                ALARM_ENABLE_TUESDAY,
                ALARM_ENABLE_WEDNESDAY,
                ALARM_ENABLE_THURSDAY,
                ALARM_ENABLE_FRIDAY,
                ALARM_ENABLE_SATDAY,
                ALARM_ENABLE_SUNDAY,
            };
            switch (res)
            {
            case 0:
                break;
            case 12:
            {
                int time = GUI::msgbox_number("输入重复周期Bitmap", 3, alarms.alarm_table[selected].enable);
                alarms.alarm_table[selected].enable = (enum alarm_enable_enum)(time % 256);
            }
            break;
            default:
                alarms.alarm_table[selected].enable = (enum alarm_enable_enum)(res_table[(res - 1) % 11]);
                break;
            }
        }
        break;
        default:
            break;
        }
    }
    alarms.save();
}

// 网络设置
void AppSettings::menu_network()
{
    int res = 0;
    bool end = false;
    while (end == false && hasToApp == false)
    {
        res = GUI::menu("网络设置", settings_menu_network);
        switch (res)
        {
        case 0:
            end = true;
            break;
        case 1:
            // ESPTouch配网
            hal.WiFiConfigSmartConfig();
            break;
        case 2:
            // 启动HTTP服务器
            toApp = "webserver";
            hasToApp = true;
            end = true;
            break;
        case 3:
            // ESPNow设备扫描
            break;
        case 4:
            // 蓝牙扫描
            break;
        case 5:
            // 退出Bilibili账号
            if (LittleFS.exists("/blCookies.txt"))
            {
                LittleFS.remove("/blCookies.txt");
                GUI::msgbox("完成", "Bilibili账户登录信息已删除");
                break;
            }
            else
            {
                GUI::msgbox("提示", "Bilibili Cookies不存在");
                break;
            }
            break;
        default:
            break;
        }
    }
}

#include <nvs_flash.h>
// 其它设置
void AppSettings::menu_other()
{
    int res = 0;
    bool end = false;
    while (end == false && hasToApp == false)
    {
        res = GUI::menu("其它设置", settings_menu_other);
        switch (res)
        {
        case 0:
            end = true;
            break;
        case 1:
            // 屏幕方向
            if (GUI::msgbox_yn("屏幕方向选择", "正常意为开关在屏幕左上，否则为右下", "正常（右）", "反转（左）"))
            {
                hal.pref.putUChar(SETTINGS_PARAM_SCREEN_ORIENTATION, 3);
            }
            else
            {
                hal.pref.putUChar(SETTINGS_PARAM_SCREEN_ORIENTATION, 1);
            }
            display.display();
            GUI::msgbox("提示", "按键控制方式请修改GPIO宏定义"); // 为了节省内存并加快速度
            break;
        case 2:
            // 天气更新间隔
            {
                int res = GUI::msgbox_number("请输入天气更新间隔", 2, atoi(config[PARAM_FULLUPDATE].as<const char *>()));
                if (res <= 5 || res > 40)
                {
                    res = 20;
                }
                char tmp[4];
                sprintf(tmp, "%d", res);
                config[PARAM_FULLUPDATE] = tmp;
                hal.saveConfig();
                break;
            }
        case 3:
            // 墨水屏全刷间隔：局刷累计该次数后强制一次全屏全刷（2~40，超范围回落默认15）
            {
                int res = GUI::msgbox_number("请输入全刷间隔", 2, hal.pref.getUChar("partmax", 15));
                if (res < 2 || res > 40)
                {
                    res = 15;
                }
                hal.pref.putUChar("partmax", (uint8_t)res);
                epd_part_max = res; // 立即生效（各App每帧读取全局值）
                GUI::msgbox("设置成功", "刷新N次局刷后执行一次全屏刷新");
                break;
            }
        case 4:
            // 立即更新天气
            {
                String res = String(weather.refresh());
                res = "代码：" + res;
                GUI::msgbox("更新完成", res.c_str());
                break;
            }
        case 5:
            // 主屏幕应用选择
            {
                AppBase *tmp = appManager.appSelector(true);
                if (tmp)
                {
                    Serial.println(tmp->name);
                    if (GUI::msgbox_yn("警告", "选择不兼容的App可能会导致无法开机，是否确认？") == true)
                    {
                        if(strcmp(tmp->name, "clock") == 0)
                        {
                            config[PARAM_CLOCKONLY] = "0";
                            hal.saveConfig();
                            hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
                        }
                        else if(strcmp(tmp->name, "clockonly") == 0)
                        {
                            config[PARAM_CLOCKONLY] = "0";
                            hal.saveConfig();
                            hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
                        }
                        else
                        {
                            hal.pref.putString(SETTINGS_PARAM_HOME_APP, tmp->name);
                        }
                        GUI::msgbox("设置成功", "重启或下次唤醒后生效");
                    }
                }
                break;
            }
        case 6:
            // 上课提醒（首页改为精美时钟后不再轮换显示课表，提醒功能保留）
            if (GUI::msgbox_yn("上课提醒", "上课前 5 分钟蜂鸣提醒？（选“取消”可关闭）", "开启", "关闭"))
                tt_setRemindMinutes(5);
            else
                tt_setRemindMinutes(0);
            break;
        case 7:
            // 温度校正（室内）：以其他测温设备的实际温度为基准，自动求偏移存 NVS。
            // 背景：AHT20 紧贴电路板+密闭外壳存在自发热，实测常偏高 1~3℃；
            //       偏移以 0.1℃ 为单位存 pref "temoff"（int），各显示端读取叠加。
            // 输入框预填当前原始读数×10，用户只需按基准表微调即可。
            {
                sensors_event_t hum_ev, temp_ev; // 本仓库签名：getEvent(湿度, 温度)
                if (!peripherals.aht.getEvent(&hum_ev, &temp_ev))
                {
                    GUI::msgbox("温度校正", "未检测到AHT20传感器");
                    break;
                }
                int raw10 = (int)(temp_ev.temperature * 10.0f +
                                  (temp_ev.temperature >= 0 ? 0.5f : -0.5f));
                GUI::msgbox("温度校正", "输入基准设备实测温度x10，如26.5度输入265");
                int ref10 = GUI::msgbox_number("实际温度x10", 4, raw10 < 0 ? 0 : raw10);
                int off10 = ref10 - raw10;
                if (off10 < -990 || off10 > 990)
                {
                    GUI::msgbox("温度校正", "偏移超±99.9度，未保存");
                    break;
                }
                hal.pref.putInt("temoff", off10);
                char obuf[48];
                sprintf(obuf, "偏移%+d.%d度已保存", off10 / 10, (off10 < 0 ? -off10 : off10) % 10);
                GUI::msgbox("校正完成", obuf);
                break;
            }
        case 8:
            // 温湿度记录开关（2026-11-05 随"温湿度历史"APP 移植新增）：
            // 开启后 main.cpp 每次唤醒向 /System/temp.log 追加一条（>512KB 轮转），
            // 供 APP"温湿度历史"绘制曲线。默认开启。
            {
                bool on = hal.pref.getBool("temp_log", true);
                if (GUI::msgbox_yn("温湿度记录", on ? "当前：开启\n关闭后不再记录，历史曲线仍可查看"
                                                    : "当前：关闭\n开启后随唤醒逐分钟记录温湿度",
                                   "开启", "关闭") == on)
                    break; // 用户选择与当前一致，不写
                hal.pref.putBool("temp_log", !on);
                GUI::msgbox("温湿度记录", !on ? "已开启记录" : "已停止记录（已有历史保留）");
            }
            break;
        case 9:
            // 已安装应用管理
            toApp = "installer";
            hasToApp = true;
            end = true;
            return;
            break;
        case 10:
            // 恢复出厂设置
            {
                if (GUI::msgbox_yn("此操作不可撤销", "是否恢复出厂设置？"))
                {
                    if (GUI::msgbox_yn("这是最后一次提示", "将格式化nvs和LittleFS存储区", "取消（右）", "确认（左）") == false)
                    {
                        display.clearScreen();
                        u8g2Fonts.drawUTF8(30, 40, "正在格式化NVS存储");
                        display.display();
                        nvs_flash_erase();
                        display.clearScreen();
                        u8g2Fonts.drawUTF8(30, 40, "正在格式化LittleFS存储");
                        display.display(true);
                        LittleFS.end();
                        LittleFS.format();
                        display.clearScreen();
                        u8g2Fonts.drawUTF8(30, 40, "完成，正在重启");
                        display.display(true);
                        ESP.restart();
                    }
                }
            }
            break;
        default:
            break;
        }
    }
}

// 2026-11-04：原 menu_home()（首页显示模式四选一 + 轮换周期 + 顺带设置上课提醒）
// 已随"时钟+课表"轮换模式下线；上课提醒改为 case 6 直接设置。

// 2026-11-16 新增：关于页。原"关于"菜单项在 settings_menu_main[6] 挂着但
// setup() 的 switch 没有分支，按了没反应；本次补实现。
// 板型/屏驱动为编译期宏（与开机串口 BUILD INFO 同源），拼进标题栏；
// 正文为固件来源声明与改动概要；底行左=编译时刻 右=返回提示。
void AppSettings::menu_about()
{
#if defined(BOARD_YUTOO)
    const char *boardName = "YuToo";
#elif defined(BOARD_HW30)
    const char *boardName = "HW3.0";
#else
    const char *boardName = "未知板";
#endif
#if defined(EPD_PANEL_T5)
    const char *panelName = "T5";
#elif defined(EPD_PANEL_T5D)
    const char *panelName = "T5D";
#elif defined(EPD_PANEL_T94)
    const char *panelName = "T94";
#elif defined(EPD_PANEL_I6FD)
    const char *panelName = "I6FD";
#elif defined(EPD_PANEL_213_UC) || defined(EPD_PANEL_213_SSD) || defined(EPD_PANEL_213_IL)
    const char *panelName = "213";
#else
    const char *panelName = "290";
#endif

    hal.hookButton();
    display.clearScreen();
    char titleBuf[40];
    snprintf(titleBuf, sizeof(titleBuf), "关于 · %s · %s", boardName, panelName);
    GUI::drawWindowsWithTitle(titleBuf, 0, 0, 296, 128);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);

    // 主文两行（居中）
    const char *line1 = "本固件基于 LiClock 原版固件开发";
    const char *line2 = "2026 年由 Tyler 修改与维护";
    int w;
    w = u8g2Fonts.getUTF8Width(line1);
    u8g2Fonts.setCursor((296 - w) / 2, 32);
    u8g2Fonts.print(line1);
    w = u8g2Fonts.getUTF8Width(line2);
    u8g2Fonts.setCursor((296 - w) / 2, 48);
    u8g2Fonts.print(line2);

    display.drawFastHLine(12, 56, 272, 0);

    // 改动要点（左对齐条目）
    u8g2Fonts.setCursor(20, 72);
    u8g2Fonts.print("· 主板部分元器件调整与适配");
    u8g2Fonts.setCursor(20, 86);
    u8g2Fonts.print("· 适配多款 2.9 寸墨水屏");
    u8g2Fonts.setCursor(20, 100);
    u8g2Fonts.print("· 增加并优化多个 APP 功能");

    // 底行：左=编译时刻 右=返回提示
    char buildBuf[40];
    snprintf(buildBuf, sizeof(buildBuf), "编译 " __DATE__ " " __TIME__);
    u8g2Fonts.setCursor(8, 120);
    u8g2Fonts.print(buildBuf);
    const char *tip = "任意键返回";
    w = u8g2Fonts.getUTF8Width(tip);
    u8g2Fonts.setCursor(288 - w, 120);
    u8g2Fonts.print(tip);

    display.display(false); // 全刷一次：静态页面要求字迹干净，退出后 menu 自行重绘

    // 任意键返回（按键处理与 GUI::msgbox 同款）
    while (1)
    {
        if (BTN_READ(PIN_BUTTONL) == HIGH || BTN_READ(PIN_BUTTONC) == HIGH || BTN_READ(PIN_BUTTONR) == HIGH)
            break;
        delay(10);
    }
    // 等松手，防止这一按的余温被 menu() 的按键轮询吃掉变成误选
    while (BTN_READ(PIN_BUTTONL) == HIGH || BTN_READ(PIN_BUTTONC) == HIGH || BTN_READ(PIN_BUTTONR) == HIGH)
        delay(10);
    hal.unhookButton();
}

#if defined(EPD_VCOM_CALIB)
// 2026-11-16：VCOM 屏体校准页（T5 与 IL3820/290 通用，档表随屏种）。两类屏逐片
// VCOM 个体差异都大：T5 固定 0x08 表现为个别屏整体发暗、灰重；库存 E029A01 普遍
// 偏淡、灰蒙。本页逐档试值：左/右键换档，每档以新 VCOM 全刷预览（两类驱动都在
// 每次刷新初始化重写 VCOM 寄存器，即时生效）；中键写入 NVS 持久化（默认档直接
// 删键回自然默认）；任意键按住≥1秒不保存退出。
// 值为"屏体"属性随屏不随主板；NVS 键按屏种分离，换屏重烧互不污染。换屏后重新校准。
void AppSettings::menu_vcom_calib()
{
#if EPD_VCOM_CALIB == 1
    // T5 候选档（UC8151D VCOM_DC 二进制补码，LSB=0.025V）：约 -0.8V ~ +0.8V 共 11 档，含出厂档 0x08
    static const uint8_t vcomSteps[] = {0xE0, 0xE8, 0xF0, 0xF8, 0x00, 0x04, 0x08, 0x0C, 0x10, 0x18, 0x20};
    const uint8_t vcomFactory = 0x08;
#define VCOM_FACTORY_LABEL "(出厂档)"
#else
    // IL3820(290/E029A01) 候选档：0x2C VCOM 寄存器，出厂 0xA8，按本项目实测口径
    // 只在 ±8 内扫描（步进 2 共 9 档）；单向偏移过远=对屏单向直流偏置，长期伤屏。
    static const uint8_t vcomSteps[] = {0xA0, 0xA2, 0xA4, 0xA6, 0xA8, 0xAA, 0xAC, 0xAE, 0xB0};
#ifndef EPD_290_VCOM
#define EPD_290_VCOM 0xA8 // 与 lib/GxEPD2/src/epd/GxEPD2_290.cpp 回落值一致；hw30_290 经 build_flags 定义为 0xAC 时两边同步可见
#endif
    const uint8_t vcomFactory = EPD_290_VCOM; // 默认档=编译期值（hw30_290 为 0xAC）
#define VCOM_FACTORY_LABEL "(默认档)"
#endif
    const int stepCount = (int)(sizeof(vcomSteps) / sizeof(vcomSteps[0]));

    uint8_t saved = hal.pref.getUChar(EPD_VCOM_NVS_KEY, 0xFF);
    uint8_t cur = (saved == 0xFF) ? vcomFactory : saved;
    int idx = stepCount - 1;
    for (int i = 0; i < stepCount; i++)
        if (vcomSteps[i] == cur)
        {
            idx = i;
            break;
        }

    hal.hookButton();
    while (1)
    {
        uint8_t v = vcomSteps[idx];
        epd_vcom_override = v; // 预览即时生效：下一次刷新初始化即采用该值

        display.clearScreen();
        char title[40];
        snprintf(title, sizeof(title), "屏幕校准 %d/%d", idx + 1, stepCount);
        GUI::drawWindowsWithTitle(title, 0, 0, 296, 128);
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setBackgroundColor(1);
        u8g2Fonts.setForegroundColor(0);

        // 测试图：实心黑块 / 空心白块 / 棋盘格 —— 判"黑得下去、白得干净"
        display.fillRect(16, 36, 60, 44, 0);
        display.drawRect(84, 36, 60, 44, 0);
        for (int cy = 0; cy < 4; cy++)
            for (int cx = 0; cx < 4; cx++)
                if (((cx + cy) & 1) == 0)
                    display.fillRect(152 + cx * 15, 36 + cy * 11, 15, 11, 0);
        u8g2Fonts.setCursor(16, 94);
        u8g2Fonts.print("黑块");
        u8g2Fonts.setCursor(84, 94);
        u8g2Fonts.print("白块");
        u8g2Fonts.setCursor(152, 94);
        u8g2Fonts.print("棋盘格");

        char info[56];
        snprintf(info, sizeof(info), "VCOM=0x%02X%s", v,
                 v == vcomFactory ? VCOM_FACTORY_LABEL : (v == cur ? "(已保存)" : ""));
        int w = u8g2Fonts.getUTF8Width(info);
        u8g2Fonts.setCursor((296 - w) / 2, 110);
        u8g2Fonts.print(info);
        const char *tip = "左:- 右:+ 中:保存 长按退出";
        w = u8g2Fonts.getUTF8Width(tip);
        u8g2Fonts.setCursor((296 - w) / 2, 123);
        u8g2Fonts.print(tip);

        display.display(false); // 全刷预览：新 VCOM 在本次刷新中即生效
        Serial.printf("[屏校准] 预览 VCOM=0x%02X（第%d/%d档）\n", v, idx + 1, stepCount);

        // 等待一次按键并测按住时长：先记录首个按下的键，松开结算
        int btn = -1;
        uint32_t t0 = 0;
        while (1)
        {
            bool l = BTN_READ(PIN_BUTTONL) == HIGH;
            bool c = BTN_READ(PIN_BUTTONC) == HIGH;
            bool r = BTN_READ(PIN_BUTTONR) == HIGH;
            if (l || c || r)
            {
                if (btn < 0)
                {
                    btn = l ? 0 : (c ? 1 : 2);
                    t0 = millis();
                }
            }
            else if (btn >= 0)
                break; // 按下过且已完全松开
            delay(20);
        }
        if (millis() - t0 >= 1000)
        {
            // 长按退出：放弃所有未保存预览，回落到已存值（下一次全刷自动恢复）
            epd_vcom_override = saved;
            Serial.println("[屏校准] 长按退出，未保存");
            break;
        }
        if (btn == 0)
        {
            if (idx > 0)
                idx--;
        }
        else if (btn == 2)
        {
            if (idx < stepCount - 1)
                idx++;
        }
        else
        {
            // 中键保存：默认档删键回自然默认（驱动各自回落值），其余写 NVS（键按屏种分离）
            if (v == vcomFactory)
            {
                hal.pref.remove(EPD_VCOM_NVS_KEY);
                epd_vcom_override = 0xFF;
            }
            else
            {
                hal.pref.putUChar(EPD_VCOM_NVS_KEY, v);
                epd_vcom_override = v;
            }
            Serial.printf("[屏校准] 已保存 VCOM=0x%02X\n", v);
            break; // 返回设置菜单（menu 首帧自带全刷，即为保存后的确认）
        }
    }
    hal.unhookButton();
}
#endif // EPD_VCOM_CALIB