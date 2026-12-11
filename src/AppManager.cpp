#include <AppManager.h>
AppManager appManager;
#define MAX_APP_COUNT 128
#if defined(BOARD_YUTOO) || defined(BOARD_HW30)
// 按键唤醒后的一次性交互宽限期是否已发放（每次 GOTOAPP/GOBACK 复位，
// 保证"进/出任意 App 后回到时钟类页面"都能再拿到一个 6s 操作窗口）
// 2026-11-26：随宽限期一起扩展到 HW30（声明/复位/使用四处必须同步，
// 漏声明即本次编译错误 'sWakeGraceDone was not declared'）。
static bool sWakeGraceDone = false;
#endif
AppBase *appList[MAX_APP_COUNT];
int tail = 0;
char RTC_DATA_ATTR latest_appname[36] = "";
void appList_push_back(AppBase *app)
{
    appList[tail++] = app;
}

AppBase::AppBase()
{
    lightsleep = NULL;
    wakeup = NULL;
    exit = NULL;
    deepsleep = NULL;
    appID = appManager.getAValidAppID();
    appManager.increaseValidAppID();
    appList_push_back(this);
}
AppBase::~AppBase()
{
}

AppBase *AppManager::getPtrByName(const char *appName)
{
    for (int16_t i = 0; i < tail; i++)
    {
        if (strcmp(appList[i]->name, appName) == 0)
            return appList[i];
    }
    return NULL;
}

AppBase *AppManager::getRealClock()
{
    bootapp = hal.pref.getString(SETTINGS_PARAM_HOME_APP, "");
    if (bootapp == "")
    {
        hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
        bootapp = "clock";
    }
    if(bootapp == "clock")
    {
        if(config[PARAM_CLOCKONLY] == "1")
        {
            bootapp = "clockonly";
        }
    }
    if (appManager.getPtrByName(bootapp.c_str()) == NULL)
    {
        Serial.println("严重错误 之前设置的App不存在，使用默认时钟App");
        hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
        bootapp = "clockonly";
    }
    AppBase *bootPtr = getPtrByName(bootapp.c_str());
    // 2026-12-07 防呆：开机App指向"隐藏"App（如内置隐藏的"天气预警"，或任意App
    // 之后在APP管理里被隐藏）时，开机直接打开它 → 该App没有可返回的上层、用户
    // 也看不到它，画面卡死只能手动切App。判定用 nvs 有效值（sha(title) 键，与
    // buildAppList 口径一致），clock/clockonly 恒放行，命中则把设置纠正回时钟。
    if (bootPtr != NULL && bootapp != "clock" && bootapp != "clockonly" &&
        !hal.pref.getBool(hal.get_char_sha_key(bootPtr->title), bootPtr->_showInList))
    {
        Serial.printf("[APP] 开机App\"%s\"处于隐藏状态，已回落默认时钟\n", bootapp.c_str());
        hal.pref.putString(SETTINGS_PARAM_HOME_APP, "clock");
        bootapp = (config[PARAM_CLOCKONLY] == "1") ? "clockonly" : "clock";
        bootPtr = getPtrByName(bootapp.c_str());
    }
    return bootPtr;
}

void AppManager::gotoApp(AppBase *appPtr)
{
    if (appPtr == NULL)
        return;
    this->app_to = appPtr;
    method = APPMANAGER_GOTOAPP;
}

void AppManager::goBack()
{
    if (appStack.empty() == true)
    {
        return;
    }
    method = APPMANAGER_GOBACK;
}

// 2026-12-07 防呆：供"没有上层可返回"的退出场景使用（典型：App 被设为开机App
// 直接打开、返回栈为空，goBack 是空操作，画面卡死）。清空返回栈后直接跳转
// 开机主页；skipPushNext 让本次 GOTOAPP 不把退出页压回栈，避免返回链污染。
void AppManager::goHome()
{
    while (!appStack.empty())
        appStack.pop();
    AppBase *home = getRealClock();
    if (home == NULL || home == currentApp)
        return;
    skipPushNext = true;
    app_to = home;
    method = APPMANAGER_GOTOAPP;
}
extern const uint8_t defaultAppIcon[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0xff, 0x00,
    0x00, 0x03, 0x80, 0x01, 0x00, 0x05, 0x40, 0x01, 0x00, 0x09, 0x20, 0x01,
    0x00, 0x11, 0x10, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x81, 0x03, 0x01, 0x00, 0x41, 0x04, 0x01, 0x00, 0x01, 0x04, 0x01,
    0x00, 0x01, 0x02, 0x01, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x01, 0x01,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x11, 0x10, 0x01, 0x00, 0x09, 0x20, 0x01,
    0x00, 0x05, 0x40, 0x01, 0x00, 0x03, 0x80, 0x01, 0x00, 0xfe, 0xff, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t goBackIcon[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0xe0, 0x00, 0x00,
    0x00, 0xb0, 0x00, 0x00, 0x00, 0x98, 0x00, 0x00, 0x00, 0x8c, 0x00, 0x00,
    0x00, 0x86, 0x00, 0x00, 0x00, 0x83, 0xff, 0x07, 0x80, 0x81, 0x00, 0x08,
    0xc0, 0x80, 0x00, 0x10, 0x60, 0x80, 0x00, 0x10, 0x30, 0x80, 0x00, 0x10,
    0x18, 0x80, 0x00, 0x10, 0x30, 0x81, 0x00, 0x14, 0x60, 0x82, 0x00, 0x14,
    0xc0, 0x84, 0xf8, 0x13, 0x80, 0x89, 0x00, 0x08, 0x00, 0xb3, 0xff, 0x07,
    0x00, 0x86, 0x00, 0x00, 0x00, 0x8c, 0x00, 0x00, 0x00, 0x98, 0x00, 0x00,
    0x00, 0xb0, 0x00, 0x00, 0x00, 0xe0, 0x00, 0x00, 0x00, 0xc0, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static const uint8_t wifiIcon[] = {
    0x00, 0x00, 0xf0, 0x0f, 0xfc, 0x3f, 0x1e, 0x78, 0x07, 0xe0, 0xe0, 0x07,
    0xf8, 0x1f, 0x38, 0x1c, 0x00, 0x00, 0x80, 0x01, 0xc0, 0x03, 0x80, 0x01,
    0x00, 0x00};
static AppBase *realAppList[MAX_APP_COUNT];
static int realAppCount = 0;

// 2026-11-02 移植自网友版 App_Preferences_init（方案适配：主工程 AppBase 无 set()，
// 可见性在 buildAppList 集中查 nvs，app 内置 _showInList 值仅作 nvs 缺失时的默认）。
// 播种策略与网友版一致：按各 app 内置默认播种 —— 18 个常规 app 默认解锁显示，
// 调试/演示/系统类（debug/demo/power/oobe/installer 等）默认仍隐藏，
// 可在 "APP管理 → APP是否显示" 中手动解锁。清 nvs 后自动按内置默认重新播种。
void AppManager::App_Preferences_init()
{
    if (hal.pref.getBool("app_pref_init", false))
    {
        return;
    }
    Serial.println("[APP] 初始化APP隐藏控制参数");
    for (int16_t i = 0; i < tail; i++)
    {
        hal.pref.putBool(hal.get_char_sha_key(appList[i]->title), appList[i]->_showInList);
        Serial.printf("[APP] %s 状态:%s\n", appList[i]->title, appList[i]->_showInList ? "显示在列表" : "隐藏");
    }
    hal.pref.putBool("app_pref_init", true);
    Serial.println("[APP] APP隐藏控制参数初始化结束");
}

void buildAppList(bool showHidden)
{
    realAppCount = 0;
    for (int16_t i = 0; i < tail; i++)
    {
        if (showHidden == false)
        {
            // 2026-11-02 显示与否以 nvs（sha256(title) 前15字符为键）为准，内置值为默认
            if (!hal.pref.getBool(hal.get_char_sha_key(appList[i]->title), appList[i]->_showInList))
            {
                continue;
            }
            if (peripherals.checkAvailable(appList[i]->peripherals_requested) != 0)
            {
                continue;
            }
        }
        realAppList[realAppCount] = appList[i];
        realAppCount++;
    }
}
// AppList每页11个，算左上角一个返回共12个
// 先build再show
void AppManager::showAppList(int page)
{
    int totalPage = realAppCount / 11;
    if (realAppCount % 11)
        ++totalPage;
    // 下面是标题部分
    {
        char buf[30];
        display.drawRoundRect(0, 0, 296, 128, 3, 0);
        // 标题栏
        display.drawFastHLine(0, 16, 296, 0);
        u8g2Fonts.setBackgroundColor(1);
        u8g2Fonts.setForegroundColor(0);
        sprintf(buf, "%02d:%02d", hal.timeinfo.tm_hour, hal.timeinfo.tm_min);
        u8g2Fonts.drawUTF8(2, 12, buf);
        if (realAppCount > 11)
        {
            sprintf(buf, "第%d页/共%d页", page + 1, totalPage);
            u8g2Fonts.drawUTF8(40, 12, buf);
        }
        // 右侧状态图标
        int16_t x = 294;
        // 电池
        display.drawXBitmap(x - 20, 0, getBatteryIcon(), 20, 16, 0);
        x -= 20 - 2;
        // 电池电量数值
        u8g2Fonts.setCursor(x - 44, 12);
        u8g2Fonts.printf("%d.%03dV", hal.VCC / 1000, hal.VCC % 1000);
        x -= 50 - 4;
        // WiFi
        if (WiFi.isConnected())
        {
            display.drawXBitmap(x - 16, 2, wifiIcon, 16, 13, 0);
            x -= 16 - 2;
        }
    }
    // 返回按钮
    display.drawXBitmap(12, 21, goBackIcon, 32, 32, 0);
    u8g2Fonts.drawUTF8(16, 65, "返回");
    int pagebase = 11 * page; // 页基数（这一页第一个）
    int pageItemsCount;
    if (page == totalPage - 1)
    {
        pageItemsCount = realAppCount % 11;
        if (pageItemsCount == 0)
            pageItemsCount = 11;
    }
    else
    {
        pageItemsCount = 11;
    }
    for (int16_t i = 0; i < pageItemsCount; i++)
    {
        int16_t x, y;
        x = ((i + 1) / 2) * 49 + 4;
        y = ((i + 1) % 2) * 52 + 21; // App左上角位置
        if (realAppList[pagebase + i]->image != NULL)
        {
            display.drawXBitmap(x + 8, y, realAppList[pagebase + i]->image, 32, 32, 0);
        }
        else
        {
            display.drawXBitmap(x + 8, y, defaultAppIcon, 32, 32, 0);
        }
        int w = u8g2Fonts.getUTF8Width(realAppList[pagebase + i]->title);
        int x_font_offset = 0;
        if (w <= 48)
        {
            x_font_offset = (48 - w) / 2;
        }
        u8g2Fonts.drawUTF8(x + x_font_offset, y + 45, realAppList[pagebase + i]->title);
    }
}
AppBase *AppManager::appSelector(bool showHidden)
{
    bool finished = false; // 是否完成选择，用于超过一页的情况
    int currentPage = 0;
    buildAppList(showHidden);
    int totalPage = realAppCount / 11;
    if (realAppCount % 11)
        ++totalPage;
    int pageItemsCount;
    int selected = 0;
    int last_selected = 0;
    int idleTime = 0;
    bool waitc = false;
    display.swapBuffer(1);
    display.clearScreen();
    showAppList(currentPage);
    display.drawRoundRect(4 - 1, 21 - 2, 50, 50, 5, 0); // 绘制选择框
    // 2026-11-02 修复残影：菜单第一帧全屏全刷（原为纯局刷，历史残影永远无法清除）。
    // 翻页/移动选择框仍为局刷（快速）；退出无选择路径本就在下方 display(false) 全刷。
    display.display(false);
    // 下面是选择
    hal.hookButton();
    while (finished == false)
    {
        if (currentPage == totalPage - 1)
        {
            pageItemsCount = realAppCount % 11;
            if (pageItemsCount == 0)
                pageItemsCount = 11;
        }
        else
        {
            pageItemsCount = 11;
        }
        // 下面是选择
        idleTime = 0;
        waitc = false;
        while (1)
        {
            if (BTN_READ(PIN_BUTTONL) == 1)
            {
                idleTime = 0;
                selected--;
                if (selected < 0)
                {
                    if (totalPage == 1)
                        selected = realAppCount; // 这里没问题，不要改，因为0是返回
                    else
                    {
                        if (currentPage == 0)
                            currentPage = totalPage - 1;
                        else
                            --currentPage;
                        if (currentPage == totalPage - 1)
                        {
                            pageItemsCount = realAppCount % 11;
                            if (pageItemsCount == 0)
                                pageItemsCount = 11;
                        }
                        else
                        {
                            pageItemsCount = 11;
                        }
                        selected = pageItemsCount;
                        break;
                    }
                }
            }
            if (BTN_READ(PIN_BUTTONR) == 1)
            {
                idleTime = 0;
                selected++;
                if (selected > pageItemsCount) // 这里也没问题
                {
                    if (totalPage == 1)
                        selected = 0;
                    else
                    {
                        selected = 0;
                        ++currentPage;
                        if (currentPage == totalPage)
                            currentPage = 0;
                        break;
                    }
                }
            }
            if (BTN_READ(PIN_BUTTONC) == HIGH)
            {
                delay(20);
                if (BTN_READ(PIN_BUTTONC) == HIGH)
                {
                    if (GUI::waitLongPress(PIN_BUTTONC) == true)
                    {
                        selected = 0;
                        waitc = true;
                    }
                    else
                    {
                        finished = true;
                        break;
                    }
                }
            }
            if (selected != last_selected)
            {
                int16_t x, y;
                int16_t last_x, last_y;
                x = (selected / 2) * 49 + 4;
                y = (selected % 2) * 52 + 21; // App左上角位置
                if (last_selected == -1)
                    last_selected = 0;
                last_x = (last_selected / 2) * 49 + 4;
                last_y = (last_selected % 2) * 52 + 21;
                last_selected = selected;
                display.drawRoundRect(last_x - 1, last_y - 2, 50, 50, 5, 1); // 清除上一个选择框
                display.drawRoundRect(x - 1, y - 2, 50, 50, 5, 0);           // 绘制选择框
                display.display(true);
            }
            if (waitc == true)
            {
                waitc = false;
                while (BTN_READ(PIN_BUTTONC) == HIGH)
                    delay(10);
                delay(10);
            }
            delay(10);
            idleTime++;
            if (idleTime > 6000)
            {
                // 60s无操作，自动返回
                selected = 0;
                finished = true;
                break;
            }
        }
        if (finished == false)
        {
            int16_t x, y;
            x = (selected / 2) * 49 + 4;
            y = (selected % 2) * 52 + 21; // App左上角位置
            display.clearScreen();
            showAppList(currentPage);
            display.drawRoundRect(x - 1, y - 2, 50, 50, 5, 0); // 绘制选择框
            last_selected = selected;
            display.display(true);
        }
    }
    hal.unhookButton();
    if (selected == 0)
    {
        display.swapBuffer(0);
        display.display(false);
    }
    else
    {
        display.clearScreen();
        display.setCursor(60, 72);
        display.setFont(&FreeSans18pt7b);
        display.print("Loading...");
        display.display(true);
        // 2026-11-02 把干净的 Loading 页同步回 buffer0：目标 App（及 GUI::menu 首帧全屏全刷）
        // 以 buffer0 为底，不同步会把开菜单前的旧页面（含旧时间）重新刷出来
        display.copyBuffer(0, 1);
        display.swapBuffer(0);
    }
    if (selected == 0)
        return NULL;
    selected -= 1;
    selected += currentPage * 11;
    return realAppList[selected]; // 这里没问题
}

void AppManager::update()
{
    static bool updateAgain = false;
    if (currentApp == NULL && app_to == NULL)
        return; // App还未加载，直接返回
    // 判断是否需要进入App选择界面
    if (method == APPMANAGER_SHOWAPPSELECTOR)
    {
        method = APPMANAGER_NOOPERATION;
        AppBase *res = appSelector();
        if (res != NULL)
        {
            this->app_to = res;
            method = APPMANAGER_GOTOAPP;
            Serial.printf("正在跳转到APP：%d:%s\n", app_to->appID, app_to->name);
            return;
        }
        updateAgain = true;
    }
    else if (method == APPMANAGER_GOTOAPP)
    {
        method = APPMANAGER_NOOPERATION;
        // 注意只能有一个App占有屏幕，所以在切换App时先退出上个App
        if (currentApp != NULL)
        {
            if (currentApp->exit != NULL)
            {
                currentApp->exit();
            }
        }
        attachLocalEvent();
        if (app_to != currentApp && currentApp != NULL && !skipPushNext)
        {
            appStack.push(currentApp);
        }
        skipPushNext = false; // 2026-12-07 防呆：goHome 的"不压栈"标记只生效一次
        // 运行时切换 App = 整页内容更换：第一帧必须全屏刷新，
        // 否则部分刷新叠加在上一页残影上会"糊成一团"。
        // 冷启动（wakeup_cause==UNDEFINED）同样强制一次全屏；
        // 唯独深睡唤醒恢复同一个 App（currentApp==NULL）不强制，
        // 保留时钟页"每分钟一次部分刷新"的低功耗节奏。
        if (currentApp != NULL || esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED)
        {
            force_full_update = true;
            appSwitched = true;
        }
        fTimer = NULL;
        timer_interval = 0;
        nextWakeup = 0;
        noDeepSleep = false;
#if defined(BOARD_YUTOO) || defined(BOARD_HW30)
        sWakeGraceDone = false; // 进入新 App 后，回到睡眠闸口时重新发放交互宽限期
#endif
        appGuardCleanExit(currentApp); // 旧前台 App 完整走完本次驻留 → 清零其异常计数
        currentApp = app_to;
        appGuardSetForeground(currentApp); // 2026-11-16：setup 前登记前台归属，崩溃也能对上账
        if (currentApp->_reentrant)
            strncpy(latest_appname, app_to->name, 36);
        hal.setWakeupIO(currentApp->wakeupIO[0], currentApp->wakeupIO[1], currentApp->wakeupIO[2]);
        if (currentApp->noDefaultEvent)
            hal.detachAllButtonEvents();
        if (peripherals.load(currentApp->peripherals_requested) == false)
        {
            GUI::msgbox("错误", "外设加载失败，APP运行将不稳定");
        }
        currentApp->setup();
        appSwitched = false;
        parameter = "";
        updateAgain = true;
    }
    else if (method == APPMANAGER_GOBACK)
    {
        method = APPMANAGER_NOOPERATION;
        if (appStack.size() == 0)
            return;
        // goback时：currentApp就是当前前台App，appStack未变化
        // 首先执行app退出
        if (currentApp->exit != NULL)
            currentApp->exit();
        appGuardCleanExit(currentApp); // 2026-11-16：正常返回 = 该 App 本次驻留无异常，清计数
        // 然后准备环境
        currentApp = appStack.top();
        appStack.pop();
        appGuardSetForeground(currentApp); // 2026-11-16：返回后的前台归属同样登记
        if (currentApp->_reentrant)
            strncpy(latest_appname, currentApp->name, 36);
        fTimer = NULL;
        timer_interval = 0;
        nextWakeup = 0;
        noDeepSleep = false;
#if defined(BOARD_YUTOO) || defined(BOARD_HW30)
        sWakeGraceDone = false; // 返回上层 App 后，同样重新发放一次交互宽限期
#endif
        // 然后执行前一app初始化
        // 2026-11-26 修复：GOBACK 与 GOTOAPP 分支对称化——返回前重挂默认长按事件。
        // 原缺陷：从设置这类 noDefaultEvent App 返回时从不 attach，导致返回后
        // 长按L(返回)/长按C(应用列表)全部失效。attachLocalEvent() 内部先
        // detachAll 再挂，可安全重复调用；noDefaultEvent==true 的目标 App
        // 仍由紧随其后的 detachAllButtonEvents() 再摘除。
        attachLocalEvent();
        hal.setWakeupIO(currentApp->wakeupIO[0], currentApp->wakeupIO[1], currentApp->wakeupIO[2]);
        if (currentApp->noDefaultEvent)
            hal.detachAllButtonEvents();
        if (peripherals.load(currentApp->peripherals_requested) == false)
        {
            GUI::msgbox("错误", "外设加载失败，APP运行将不稳定");
        }
        // 从上层 App 返回：整页内容更换，强制全屏刷新 + 目标 App 无条件重绘
        force_full_update = true;
        appSwitched = true;
        currentApp->setup();
        appSwitched = false;
        updateAgain = true;
    }
    else
    {
        method = APPMANAGER_NOOPERATION;
    }
    // 判断是否需要执行定时器
    if (fTimer != NULL && hal.now >= timer_triggertime)
    {
        fTimer();
        timer_triggertime = hal.now + timer_interval;
        updateAgain = true;
    }
    if (updateAgain)
    {
        updateAgain = false;
        return;
    }
    if (BTN_READ(PIN_BUTTONL) == 0 && BTN_READ(PIN_BUTTONR) == 0 && BTN_READ(PIN_BUTTONC) == 0 && hal.btnl.isIdle() == true && hal.btnr.isIdle() == true && hal.btnc.isIdle() == true)
    {
#if defined(BOARD_YUTOO) || defined(BOARD_HW30)
        // 2026-11-26：宽限期扩展到 HW30。原缺陷：HW30 时钟页同样"按键唤醒=整机重启
        // (~3s)→刷屏→睡眠闸口"，短按唤醒的用户在闸口前早已松手，click 无回调、
        // 长按来不及判 → 画完即睡，用户感知"时钟页按中间怎么按都不弹菜单"。
        // 只有全程按住熬过重启+刷屏才偶尔命中（实测串口尾部 Hooked 弹菜单即此路径）。
        // 现在按键唤醒(EXT0/EXT1)画完给 6s 交互窗：期间任意键活动顺延计时，
        // 长按L/C 事件触发即转分发；定时器唤醒(每分钟局刷)不给宽限，照旧即睡。
        // 2026-11-13：深睡唤醒=整机重启，按键后前 4~6s 全耗在"重启+墨水屏刷屏"，
        // 画完这一帧立即走到本睡眠闸口，三键一松开就直接深睡——"看一眼之后再按键"
        // 的窗口为 0，用户感知就是"时钟/月历页按什么都没反应"（实测：只有按住不放
        // 熬过整个刷屏，OneButton 才来得及判成长按弹菜单）。
        // YuToo 在按键唤醒后给一次性交互宽限期：距最后一次按键活动 6s 内不入睡；
        // 期间 hal 任务照常 tick，长按L(返回)/长按C(应用列表)事件触发即返回上层分发。
        // 定时器唤醒（跨日自动重绘）不给宽限，画完照旧即睡。
        {
            esp_sleep_wakeup_cause_t wc = esp_sleep_get_wakeup_cause();
            // 2026-11-26 修复（电子书"按键完全无反应"主案）：noDefaultEvent App
            // 一律不进宽限期。这类 App（电子书/设置/贪吃蛇）进前台时被
            // detachAllButtonEvents() 摘光了 OneButton 回调，键值只在自身 setup()
            // 开机的 BTN_READ 轮询里消费。宽限期循环只认"method 被回调改写"，对
            // 它们而言 6s 里按键只顺延计时、无人处理，且设备被扣在 awake 态无法
            // 回深睡——"按=唤醒→开机→画完→6s死窗→睡"，每次都卡死窗里，感知即
            // "按什么都没反应"。跳过宽限恢复其原生交互模型：setup 返回即睡，下一
            // 次按键=全新一次深睡唤醒=重新进 setup 轮询（其设计本就不需要宽限）。
            const bool graceEligible = (currentApp == NULL) || !currentApp->noDefaultEvent;
            if (!sWakeGraceDone && graceEligible && (wc == ESP_SLEEP_WAKEUP_EXT0 || wc == ESP_SLEEP_WAKEUP_EXT1))
            {
                sWakeGraceDone = true;
                Serial.println("[按键] 唤醒后交互宽限期 6s 开始");
                uint32_t t0 = millis();
                while (millis() - t0 < 6000)
                {
                    if (method != APPMANAGER_NOOPERATION)
                    {
                        Serial.println("[按键] 宽限期内触发菜单，转入处理");
                        return; // 交给下一次 update() 顶部的方法分发
                    }
                    if (BTN_READ(PIN_BUTTONL) || BTN_READ(PIN_BUTTONR) || BTN_READ(PIN_BUTTONC))
                        t0 = millis(); // 有按键活动 → 从最后一次活动顺延 6s
                    delay(10);
                }
                Serial.println("[按键] 宽限期结束，无操作，转入睡眠流程");
            }
        }
#endif
        // 准备进入睡眠模式
        // 计算下一次唤醒时间
        int realNextWakeup = 0;
        if (nextWakeup != 0)
        {
            if (nextWakeup > timer_triggertime && fTimer != NULL && timer_triggertime != 0 && timer_interval != 0)
            {
                realNextWakeup = timer_triggertime - hal.now;
            }
            else
            {
                realNextWakeup = nextWakeup;
            }
        }
        else if (fTimer != NULL && timer_triggertime != 0 && timer_interval != 0)
        {
            realNextWakeup = timer_interval;
        }
        else
        {
            realNextWakeup = 0;
        }
        // 2026-11-16 兜底修复：无闹钟时 getNextWakeupMinute()==0，原式
        // (0 - now_min)*60 为负数，传入 goSleep(uint32_t) 变 42 亿秒垃圾睡时
        // ——屏幕定格、按键全"失灵"，即天气预警"死机"的真身。现在：
        // 闹钟无效或算出 ≤0（含跨天为负 → 补一天）后仍 ≤0 的一律归 0，
        // 交给下面的 hal.powerOff 正常关机路径。
        {
            int nextAl = alarms.getNextWakeupMinute();
            if (nextAl > 0)
            {
                int now_min = hal.timeinfo.tm_hour * 60 + hal.timeinfo.tm_min;
                int alarmDelta = (nextAl - now_min) * 60;
                if (alarmDelta <= 0)
                    alarmDelta += 86400; // 闹钟时刻已过/跨天 → 顺延到明天
                if (realNextWakeup == 0)
                    realNextWakeup = alarmDelta;
                else
                    realNextWakeup = min(realNextWakeup, alarmDelta);
            }
            if (realNextWakeup < 0)
                realNextWakeup = 0;
        }
        hal.noDeepSleep = noDeepSleep;
        if (noDeepSleep == true)
        {
            if (currentApp->lightsleep != NULL)
            {
                currentApp->lightsleep();
            }
        }
        else
        {
            if (currentApp->deepsleep != NULL)
            {
                currentApp->deepsleep();
            }
            else if (currentApp->exit != NULL)
            {
                currentApp->exit();
            }
        }
        // 等待锁
        while (hal.SleepUpdateMutex)
            delay(2);
        hal.SleepUpdateMutex = true;
        if (realNextWakeup != 0)
        {
            hal.goSleep(realNextWakeup);
        }
        else
        {
            hal.powerOff(false);
        }
        hal.SleepUpdateMutex = false;
        method = APPMANAGER_NOOPERATION;
        if (currentApp->wakeup != NULL)
        {
            currentApp->wakeup();
        }
    }
}

void AppManager::setTimer(uint32_t second, void (*fn)())
{
    if (second == 0 || fn == NULL)
        return;
    fTimer = fn;
    timer_interval = second;
    timer_triggertime = hal.now + second;
}

void AppManager::clearTimer()
{
    fTimer = NULL;
    timer_interval = 0;
}

void AppManager::attachLocalEvent()
{
    hal.detachAllButtonEvents();
    hal.btnc.attachLongPressStart([](void *scope)
                                  {
                                      AppManager *m = (AppManager *)scope;
                                      if (m->currentApp->noDefaultEvent == false)
                                      {
                                          // 2026-11-26：App 内长按中键=快速回时钟（栈非空即在
                                          // App 里，GOBACK 弹回栈底时钟）；栈底（时钟页）保持
                                          // 原语义进应用列表。列表在时钟页照常长按中键进入。
                                          if (m->appStack.size() == 0)
                                              m->method = APPMANAGER_SHOWAPPSELECTOR;
                                          else
                                          {
                                              m->method = APPMANAGER_GOBACK;
                                              Serial.println("中键长按：返回时钟.");
                                          }
                                      }
                                  },
                                  this);
    hal.btnl.attachLongPressStart([](void *scope)
                                  { if( ((AppManager *)scope)->currentApp->noDefaultEvent == false) {((AppManager *)scope)->method = APPMANAGER_GOBACK; Serial.println("Back."); } },
                                  this);
}
void AppManager::gotoAppBoot(const char *appName)
{
    appStack.push(getRealClock());
    gotoApp(appName);
}

bool AppManager::recover(AppBase *home)
{
    if (latest_appname[0] != 0)
    {
        Serial.print("重新打开上个APP：");
        Serial.println(latest_appname);
        if (home != NULL)
            appStack.push(home);
        else
            appStack.push(getRealClock());
        if(strcmp(latest_appname, "clock") == 0)
        {
            if(strcmp(home->name, "clockonly") == 0)
            {
                Serial.println("已设置离线模式，此App被替换为clockonly");
                gotoApp("clockonly");
                return true;
            }
        }
        gotoApp(latest_appname);
        return true;
    }
    return false;
}