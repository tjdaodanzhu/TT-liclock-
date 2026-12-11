#include "hal.h"
#include <LittleFS.h>
#include "esp_spi_flash.h"

// 2026-11-02 全刷间隔：局刷累计达到该次数后强制一次全屏全刷（2~40，默认15）。
// hal.init() 从 nvs("clock"/"partmax") 加载；"设置→其它设置→墨水屏全刷间隔" 修改。
int epd_part_max = 15;
// 2026-11-16：屏体 VCOM 校准值（0xFF=未校准走各自默认）。
// T5 与 IL3820(290) 驱动都在每次全刷/局刷初始化时读取；"设置→屏幕校准"写入并持久化，
// NVS 键按屏种分离（EPD_VCOM_NVS_KEY），见 A_Config.h 说明。
uint8_t epd_vcom_override = 0xFF;
// 2026-11-16：曾加入"全刷双遍驱动"灰屏救援（epd_full_double），实测第二遍 0x12
// 会把刷新前旧画面拉回来（系统乱刷、校准页预览退回上一帧），已整体移除。
// 教训见 GxEPD2_290_T5.cpp 文件头；NVS 旧键 "epdfull2" 废弃无人读取，无副作用。

void task_hal_update(void *)
{
    while (1)
    {
        if (hal._hookButton)
        {
            while (BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONC) == 1)
            {
                hal.btnr.tick();
                hal.btnl.tick();
                hal.btnc.tick();
                delay(10);
            }
            hal.btnr.tick();
            hal.btnl.tick();
            while (hal._hookButton)
            {
                while (hal.SleepUpdateMutex)
                    delay(5);
                hal.update();
                delay(10);
            }
            while (BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONC) == 1)
            {
                delay(10);
            }
        }
        while (hal.SleepUpdateMutex)
            delay(5);
        hal.SleepUpdateMutex = true;
        hal.btnr.tick();
        hal.btnl.tick();
        hal.btnc.tick();
        hal.SleepUpdateMutex = false;
        delay(10);
        while (hal.SleepUpdateMutex)
            delay(5);
        hal.SleepUpdateMutex = true;
        hal.btnr.tick();
        hal.btnl.tick();
        hal.btnc.tick();
        hal.update();
        hal.SleepUpdateMutex = false;
        delay(10);
    }
}
// ========== 2026-11-02 移植自网友版 LiClock-self-use：sha key 生成 ==========
#include <esp32/rom/sha.h>
char *HAL::get_char_sha_key(const char *str, bool mode)
{
    SHA_CTX ctx;
    uint8_t hash[32];  // SHA-256产生32字节哈希
    char hex_hash[65]; // 64 字节的十六进制字符串 + 1 字节的 null 终止符
    ets_sha_enable();
    ets_sha_init(&ctx);                                                    // 初始化上下文
    ets_sha_update(&ctx, SHA2_256, (const uint8_t *)str, strlen(str) * 8); // 更新哈希值
    ets_sha_finish(&ctx, SHA2_256, hash);                                  // 完成哈希计算
    ets_sha_disable();
    if (mode)
    {
        for (int i = 0; i < 15; i++)
        {
            // 将字节映射到可打印ASCII字符范围 (33-126)
            key[i] = (hash[i] % 94) + 33;
        }
    }
    else
    {
        for (int j = 0; j < 32; j++)
        {
            sprintf(hex_hash + j * 2, "%02x", hash[j]);
        }
        strncpy(key, hex_hash, 15);
    } // 截取前 15 个字符作为 key
    key[15] = '\0'; // 确保字符串以 null 结尾
    return key;
}
// ========== get_char_sha_key 移植结束 ==========
void HAL::saveConfig()
{
    File configFile = LittleFS.open("/config.json", "w");
    if (!configFile)
    {
        Serial.println("Failed to open config file for writing");
        return;
    }
    serializeJson(config, configFile);
    configFile.close();
}
void HAL::loadConfig()
{
    File configFile = LittleFS.open("/config.json", "r");
    if (!configFile)
    {
        Serial.println("Failed to open config file");
        return;
    }
    deserializeJson(config, configFile);
    configFile.close();
}

void HAL::getTime()
{
    int64_t tmp;
    time(&now);
    if (delta != 0 && lastsync < now)
    {
        // 下面修正时钟频率偏移
        tmp = now - lastsync;
        tmp *= delta;
        tmp /= every;
        now -= tmp;
    }
    localtime_r(&now, &timeinfo);
}

void HAL::WiFiConfigSmartConfig()
{
#include "img_esptouch.h"
    display.fillScreen(GxEPD_WHITE);
    display.drawXBitmap(0, 0, esptouch_bits, 296, 128, GxEPD_BLACK);
    display.display();
    WiFi.beginSmartConfig();
    int count = 0;
    while (WiFi.status() != WL_CONNECTED)
    {
        delay(500);
        Serial.print(".");
        ++count;
        if (count >= 240) // 120秒超时
        {
            Serial.println("SmartConfig超时");
            display.fillScreen(GxEPD_WHITE);
            u8g2Fonts.setCursor(70, 80);
            u8g2Fonts.print("SmartConfig超时");
            display.display();
            delay(100);
            hal.powerOff(false);
            ESP.restart();
        }
    }
    Serial.println("WiFi connected");
    config[PARAM_SSID] = WiFi.SSID();
    config[PARAM_PASS] = WiFi.psk();
    hal.saveConfig();
}

#include <DNSServer.h>
#include <esp_mac.h>
void HAL::WiFiConfigManual()
{
    DNSServer dnsServer;
#include "img_manual.h"
    // 2026-11-16：热点密码改为网卡 MAC 后四字节派生的定值（8 位纯数字，
    // 同一台设备永远不变）。原"每次开机随机"与手机凭据缓存天然冲突：
    // 配过的手机换环境再连时拿旧缓存密码去握手新随机密码，必报"无法加入
    // 此网络"。改定值后手机记住一次即永久自动连；屏幕/二维码逻辑不变，
    // 首次使用仍扫屏上二维码即可。
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char pwBuf[9];
    uint32_t pwv = ((uint32_t)mac[2] << 24 | (uint32_t)mac[3] << 16 |
                    (uint32_t)mac[4] << 8 | (uint32_t)mac[5]) % 100000000UL;
    snprintf(pwBuf, sizeof(pwBuf), "%08lu", (unsigned long)pwv);
    String passwd = String(pwBuf);
    String str = "WIFI:T:WPA2;S:WeatherClock;P:" + passwd + ";;";
    // 2026-11-16：开热点前彻底断开 STA、单模 AP。autoConnectWiFi 失败路径
    // 进来时 STA 仍开着 autoReconnect，在后台不停扫描重连旧路由器；ESP32
    // 单射频被抢时隙，手机关联/认证帧被丢，是"密码对了也偶发加不进去"的
    // 来源。配网完成后本来就走重启，断开不影响原有流程。
    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    WiFi.softAP("WeatherClock", passwd.c_str());
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    dnsServer.start(53, "*", IPAddress(192, 168, 4, 1));
    beginWebServer();
    Serial.printf("[配网] 热点已启动 SSID=WeatherClock 密码=%s 本机IP=%s\n",
                  passwd.c_str(), WiFi.softAPIP().toString().c_str());
    display.fillScreen(GxEPD_WHITE);
    display.drawXBitmap(0, 0, wifi_manual_bits, 296, 128, GxEPD_BLACK);
    QRCode qrcode;
    uint8_t qrcodeData[qrcode_getBufferSize(7)];
    qrcode_initText(&qrcode, qrcodeData, 6, 0, str.c_str());
    Serial.println(qrcode.size);
    for (uint8_t y = 0; y < qrcode.size; y++)
    {
        // Each horizontal module
        for (uint8_t x = 0; x < qrcode.size; x++)
        {
            display.fillRect(2 * x + 20, 2 * y + 20, 2, 2, qrcode_getModule(&qrcode, x, y) ? GxEPD_BLACK : GxEPD_WHITE);
        }
    }
    display.setFont(&FreeSans9pt7b);
    display.setCursor(192, 124);
    display.print(passwd);
    display.display();
    uint32_t last_millis = millis();
    while (1)
    {
        dnsServer.processNextRequest();
        updateWebServer();
        delay(5);
        if (WiFi.softAPgetStationNum() == 0)
        {
            last_millis = millis();
        }
        if (millis() - last_millis > 600000) // 10分钟超时
        {
            Serial.println("手动配置超时");
            display.fillScreen(GxEPD_WHITE);
            u8g2Fonts.setCursor(70, 80);
            u8g2Fonts.print("手动配置超时");
            display.display();
            delay(100);
            hal.powerOff(false);
            ESP.restart();
        }
        if (LuaRunning)
            continue;
        // 左键退出：高电平=按下，加消抖避免毛刺误判
        if (BTN_READ(PIN_BUTTONL) == 1)
        {
            uint32_t _db = millis();
            while (BTN_READ(PIN_BUTTONL) == 1 && millis() - _db < 300)
                delay(10);
            if (BTN_READ(PIN_BUTTONL) == 1) // 稳定高电平 300ms 才确认是真实按键
            {
                while (BTN_READ(PIN_BUTTONL) == 1)
                    delay(20);
                ESP.restart();
                break;
            }
        }
    }
}
void HAL::ReqWiFiConfig()
{
    display.fillScreen(GxEPD_WHITE);
    u8g2Fonts.setCursor(0, 20);
    u8g2Fonts.print("无法连接到WiFi");
    u8g2Fonts.setCursor(0, 40);
    u8g2Fonts.print("向左:网页配置");
    u8g2Fonts.setCursor(0, 60);
    u8g2Fonts.print("向右:SmartConfig");
    u8g2Fonts.setCursor(0, 80);
    u8g2Fonts.print("中间:离线模式");
    display.display();
    uint32_t last_millis = millis();
    while (1)
    {
        // 三键消抖：高电平=按下
        if (BTN_READ(PIN_BUTTONL) == 1)
        {
            uint32_t _db = millis();
            while (BTN_READ(PIN_BUTTONL) == 1 && millis() - _db < 200)
                delay(10);
            if (BTN_READ(PIN_BUTTONL) == 1)
            {
                WiFiConfigManual();
            }
        }
        if (BTN_READ(PIN_BUTTONR) == 1)
        {
            uint32_t _db = millis();
            while (BTN_READ(PIN_BUTTONR) == 1 && millis() - _db < 200)
                delay(10);
            if (BTN_READ(PIN_BUTTONR) == 1)
            {
                WiFiConfigSmartConfig();
            }
        }
        if (BTN_READ(PIN_BUTTONC) == 1)
        {
            uint32_t _db = millis();
            while (BTN_READ(PIN_BUTTONC) == 1 && millis() - _db < 200)
                delay(10);
            if (BTN_READ(PIN_BUTTONC) == 1)
            {
                WiFi.disconnect(true);
                config[PARAM_CLOCKONLY] = "1";
                hal.saveConfig();
                ESP.restart();
                break;
            }
        }
        delay(5);
        if (millis() - last_millis > 60000) // 1分钟超时
        {
            Serial.println("WiFi配置方式选择超时");
            break;
        }
    }
    if (WiFi.isConnected() == false)
    {
        // 2026-11-06 修复配网死锁：原来"此界面 60 秒无人操作"会悄悄把
        // config.json 的 p8(仅时钟模式)写成"1"再重启。后果：
        // ① 网页配置页 GET config.json 会把"仅时钟"下拉框预选成开启，
        //    用户填完 SSID 保存时表单原样把 p8=1 提交回去，配了个寂寞；
        // ② OOBE 第2步见 p8=1 && oobe=2 直接写 oobe=3 判定"离线完成"；
        // ③ 主页为天气时钟时重启直接落 clockonly，再按键看似"又重启"。
        // 现在超时只返回，不写配置不重启；只有三选一里"中间键"或
        // 设置→仅时钟模式 这类用户明示动作才会持久化离线模式。
        Serial.println("[WiFi] 配网选择超时，保持原配置返回");
    }
}

bool HAL::init()
{
    bool timeerr = false;
    bool initial = true;
    setenv("TZ", "CST-8", 1);
    tzset();
    // 读取时钟偏移
    pref.begin("clock");
#if defined(EPD_VCOM_NVS_KEY)
    epd_vcom_override = pref.getUChar(EPD_VCOM_NVS_KEY, 0xFF); // 2026-11-16：VCOM 屏体校准值（必须先于 display.init）
    if (epd_vcom_override != 0xFF)
        Serial.printf("[屏校准] VCOM=0x%02X（键 %s）\n", epd_vcom_override, EPD_VCOM_NVS_KEY);
#endif
#if defined(EPD_PANEL_290C) || defined(EPD_PANEL_WF29T1) || defined(EPD_PANEL_420C) || defined(EPD_PANEL_420C_Z21)
    // 2026-11-30：4.2寸三色候选（420C/Z21）并入——3C 系驱动均无可用局刷，同走恒全刷。
    // 2026-11-16：三色屏无真局刷（C90c._Update_Part 空转 91ms 不动像素）。强制
    // epd_part_max=0 使各 App 门控 (cnt>=max) 恒真 → 每次都是 FULL，串口日志如实
    // 打 FULL ~15000ms，底栏"节气/生日"切换每刷生效；菜单/闹钟等未走门控的
    // display(true) 由 GxEPD2_3C 包装器统一升全刷兜底（双保险，见该文件）。
    // 2026-11-26：WF29T1 价签屏同理——社区 demo 无局刷波形，GxEPD2_290_WF29T1
    // 把一切 refresh 走全屏(~2s)，门控恒真让 App 层行为与驱动一致。
    epd_part_max = 0;
#else
    epd_part_max = constrain(pref.getUChar("partmax", 15), 2, 40); // 2026-11-02 全刷间隔
#endif
    if (pref.getUInt("lastsync") == 0)
    {
        pref.putUInt("lastsync", 1);  // 上次同步时间的准确时间
        pref.putInt("every", 100);    // 两次校准间隔多久
        pref.putInt("delta", 0);      // 这两次校准之间时钟偏差秒数，时钟时间-准确时间
        pref.putInt("upint", 2 * 60); // NTP同步间隔
    }
    lastsync = pref.getUInt("lastsync", 1); // 上次同步时间的准确时间
    every = pref.getInt("every", 100);      // 两次校准间隔多久
    delta = pref.getInt("delta", 0);        // 这两次校准之间时钟偏差秒数，时钟时间-准确时间
    upint = pref.getInt("upint", 2 * 60);   // NTP同步间隔
    getTime();
    // 系统“自检”
    if ((timeinfo.tm_year < (2016 - 1900)))
    {
        timeerr = true;              // 需要同步时间
        pref.putUInt("lastsync", 1); // 清除上次同步时间，但不清除时钟偏移信息
        lastsync = 1;
    }
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED)
        initial = false;
    // 下面进行初始化
    esp_task_wdt_init(portMAX_DELAY, false);
    // 2026-11-13：按键输入模式按板级极性配置。
    // YuToo=低有效（32/0 开内部上拉兜底，34 靠板上外部上拉）；HW30=维持裸 INPUT。
    pinMode(PIN_BUTTONR, BTN_INPUT_MODE(PIN_BUTTONR));
    pinMode(PIN_BUTTONL, BTN_INPUT_MODE(PIN_BUTTONL));
    pinMode(PIN_BUTTONC, BTN_INPUT_MODE(PIN_BUTTONC));
#if PIN_CHARGING >= 0
    pinMode(PIN_CHARGING, INPUT);
#endif
#if PIN_SD_CARDDETECT >= 0
    pinMode(PIN_SD_CARDDETECT, INPUT_PULLUP);
#endif
    pinMode(PIN_SDVDD_CTRL, OUTPUT);
#if defined(BOARD_YUTOO)
    // 2026-11-13：YuToo 板上电即打开外设电源总闸（低=供电）。
    // 依据：实测屏对 RST 脉冲毫无 BUSY 应答，怀疑墨水屏 VBAT 挂在 GPIO27
    // 控制的电源轨上；HW30 的屏电来自独立 boost，才允许"默认断电"。
    digitalWrite(PIN_SDVDD_CTRL, 0);
#else
    digitalWrite(PIN_SDVDD_CTRL, 1); // 与原版一致：默认断电（此脚=SD卡/外设电源，1=断电，0=供电）
#endif
    digitalWrite(PIN_BUZZER, 0);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, 0);

    xTaskCreate(task_hal_update, "hal_update", 2048, NULL, 10, NULL);
    Serial.begin(115200);
    WiFi.mode(WIFI_OFF);
    // 固件身份横幅：开机即可确认板型/屏驱动/引脚，避免再靠日志猜是哪个环境
    Serial.println(F("==== BUILD INFO ===="));
#if defined(BOARD_YUTOO)
    Serial.println(F("[ENV] board=BOARD_YUTOO"));
#elif defined(BOARD_HW30)
    Serial.println(F("[ENV] board=BOARD_HW30"));
#else
    Serial.println(F("[ENV] board=<未定义板型!>"));
#endif
#if defined(EPD_PANEL_T5)
    Serial.println(F("[ENV] panel=EPD_PANEL_T5  GxEPD2_290_T5  (UC8151D, BUSY 低=忙)"));
#elif defined(EPD_PANEL_T5D)
    Serial.println(F("[ENV] panel=EPD_PANEL_T5D GxEPD2_290_T5D (UC8151D, BUSY 低=忙)"));
#elif defined(EPD_PANEL_WF29T1)
    Serial.println(F("[ENV] panel=EPD_PANEL_WF29T1 GxEPD2_290_WF29T1 (威峰WF0290T1PBZ03 价签屏, UC8151族, BUSY 高=忙, 2bpp单平面, 仅全屏刷新)"));
#elif defined(EPD_PANEL_T94)
    Serial.println(F("[ENV] panel=EPD_PANEL_T94 GxEPD2_290_T94 (SSD1680)"));
#elif defined(EPD_PANEL_I6FD)
    Serial.println(F("[ENV] panel=EPD_PANEL_I6FD GxEPD2_290_I6FD"));
#elif defined(EPD_PANEL_213_UC)
    Serial.println(F("[ENV] panel=EPD_PANEL_213_UC GxEPD2_213_T5D (UC8151, 104x212, WF0213候选1)"));
#elif defined(EPD_PANEL_213_SSD)
    Serial.println(F("[ENV] panel=EPD_PANEL_213_SSD GxEPD2_213_BN (SSD1680, 128x250, WF0213候选2)"));
#elif defined(EPD_PANEL_213_IL)
    Serial.println(F("[ENV] panel=EPD_PANEL_213_IL GxEPD2_213_flex (IL0373, 104x212, WF0213候选3)"));
#elif defined(EPD_PANEL_290)
    Serial.println(F("[ENV] panel=EPD_PANEL_290 GxEPD2_290 (IL3820/E029A01, BUSY 高=忙)"));
#elif defined(EPD_PANEL_290C)
    // 2026-11-16：三色屏分支。此前缺本分支，290c 固件开机兜底误报"默认 GxEPD2_290"
    Serial.println(F("[ENV] panel=EPD_PANEL_290C GxEPD2_290_C90c 三色 (SSD1680/微雪2.9B V4同款, BUSY 高=忙, 无局刷)"));
#elif defined(EPD_PANEL_420_T91)
    Serial.println(F("[ENV] panel=EPD_PANEL_420_T91 GxEPD2_420_GDEY042T91 4.2寸黑白 (SSD1683, 400x300, 4.2试屏候选1)"));
#elif defined(EPD_PANEL_420)
    Serial.println(F("[ENV] panel=EPD_PANEL_420 GxEPD2_420 4.2寸黑白 (IL0398/GDEW042T2, 400x300, BUSY 低=忙, 候选2)"));
#elif defined(EPD_PANEL_420_M01)
    Serial.println(F("[ENV] panel=EPD_PANEL_420_M01 GxEPD2_420_M01 4.2寸黑白 (UC8176, 400x300, 候选3)"));
#elif defined(EPD_PANEL_420C)
    Serial.println(F("[ENV] panel=EPD_PANEL_420C GxEPD2_420c 4.2寸三色 (IL0398 3C/GDEW042Z10族, 400x300, 无局刷, 候选4)"));
#elif defined(EPD_PANEL_420C_Z21)
    Serial.println(F("[ENV] panel=EPD_PANEL_420C_Z21 GxEPD2_420c_Z21 4.2寸三色 (SSD16xx 3C/Z21, 400x300, 无局刷, 候选5)"));
#else
    Serial.println(F("[ENV] panel=默认 GxEPD2_290 (IL3820/E029A01, BUSY 高=忙)"));
#endif
#if defined(EPD_SELFTEST)
    Serial.println(F("[ENV] *** EPD_SELFTEST 点屏自检固件：画测试图后驻留，不联网不进App ***"));
#endif
    Serial.printf("[ENV] pins MOSI=%d SCK=%d CS=%d DC=%d RST=%d BUSY=%d\n",
                  CONFIG_SPI_MOSI, CONFIG_SPI_SCK, CONFIG_SPI_CS,
                  CONFIG_PIN_DC, CONFIG_PIN_RST, CONFIG_PIN_BUSY);
    Serial.println(F("======================"));
    // 2026-11-13 屏在位探针：对 RST 打一个硬复位脉冲，任何通电正常的墨水屏
    // 控制器复位期间都会把 BUSY 拉高若干毫秒。300ms 采样窗口内若只见到单一
    // 电平（恒0或恒1）= 屏未供电/排线没插好/坏屏——此时后面 display.init 的
    // 等忙会毫秒级静默放行，整屏刷新"跑完"却一个像素都不动，也不会报超时。
    pinMode(CONFIG_PIN_RST, OUTPUT);
    digitalWrite(CONFIG_PIN_RST, 1);
    pinMode(CONFIG_PIN_BUSY, INPUT);
    delay(2);
    digitalWrite(CONFIG_PIN_RST, 0);
    delay(2); // 手册要求 RST 低脉冲 >= 10us，这里给足
    digitalWrite(CONFIG_PIN_RST, 1);
    int seenH = 0, seenL = 0;
    for (int i = 0; i < 3000; i++)
    {
        digitalRead(CONFIG_PIN_BUSY) ? seenH++ : seenL++;
        delayMicroseconds(100);
    }
    String probeMsg = (seenH && seenL)
                          ? String("有跳变=屏在位且供电OK")
                          : String("无跳变=屏未供电/排线/坏屏(BUSY恒") + (seenH ? "高" : "低") + ")";
#if defined(EPD_PANEL_290C) || defined(EPD_PANEL_420_T91) || defined(EPD_PANEL_420C) || defined(EPD_PANEL_420C_Z21)
    // 2026-11-16：SSD1680 系硬复位后不自报 BUSY（空闲恒=低电平，收到命令后才拉高
    // 表示忙，微雪 2.9b V4 官方驱动注释"0: idle, 1: busy"一致）。本探针的
    // "复位必跳变"假设对三色屏不成立，恒低不能再当"屏未供电/坏屏"判据。
    // 2026-11-30：420 系中 T91(SSD1683)/420C(Z21=SSD16xx) 同族行为并入；
    // 420C(IL0398 3C) 复位理应拉 BUSY，但为避免自检烧录时被误报"屏坏"误导，
    // 一并走宽松文案——真接不通，后续 display 阶段 Busy Timeout 会如实暴露。
    if (!(seenH && seenL))
        probeMsg = String("无跳变(SSD16xx/3C系复位后可能不拉BUSY，恒低=空闲电平，此判据对此驱动无效，看后续刷屏)");
#endif
    Serial.printf("[EPD-PROBE] RST pulse -> BUSY H=%d L=%d %s\n", seenH, seenL, probeMsg.c_str());
#ifdef EPD_T5D_REGDIAG
    // 2026-12-08：屏试验环境（仅 -D EPD_T5D_REGDIAG 的 env）打开 GxEPD2 耗时诊断，
    // 串口打 _PowerOn/_Update_Full/_Update_Part : 微秒数——全刷/局刷快慢用数字说话。
    display.init(115200, initial);
#else
    display.init(0, initial);
#endif
    // 2026-11-04 诊断：wake=3(TIMER)/1(EXT0)/2(EXT1) 时 initial 必须为 0，
    // 否则 _initial_refresh 会把每次局刷降级成全屏刷新（FULL）
    Serial.printf("[EPD] wake=%d initial=%d\n", (int)esp_sleep_get_wakeup_cause(), initial);
    display.setRotation(pref.getUChar(SETTINGS_PARAM_SCREEN_ORIENTATION, 3));
    display.setTextColor(GxEPD_BLACK);
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312b);
    u8g2Fonts.begin(display);
    // 复位时检查左键是否按下，可以用于无限重启时临时关机。
    // 2026-11-13 二次修复：YuToo 板 L 键线(GPIO32)即使开内部下拉(~45k)仍读高
    // （外部上拉电阻远小于 45k），该保护会在每次硬复位后误弹"已关机"并深睡，
    // 表现为"保存配网后重启就失联"。此保护仅在 HW30 保留，YuToo 直接禁用。
#if !defined(BOARD_YUTOO)
    pinMode(PIN_BUTTONL, INPUT_PULLDOWN);
    delay(5);
    bool lHeld = (BTN_READ(PIN_BUTTONL) == 1);
    pinMode(PIN_BUTTONL, INPUT);
    if (lHeld && (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED))
    {
        powerOff(true);
        ESP.restart();
    }
#endif
    if (LittleFS.begin(false) == false)
    {
        display.fillScreen(GxEPD_WHITE);
        u8g2Fonts.setCursor(70, 80);
        u8g2Fonts.print("等待LittleFS格式化");
        display.display();
        LittleFS.format();
        if (LittleFS.begin(false) == false)
        {
            Serial.println("LittleFS格式化失败");
            display.fillScreen(GxEPD_WHITE);
            u8g2Fonts.setCursor(70, 80);
            u8g2Fonts.print("LittleFS格式化失败");
            display.display(true);
            delay(100);
            powerOff(false);
            ESP.restart();
        }
    }
    if(LittleFS.exists("/config.json") == false)
    {
        Serial.println("正在写入默认配置");
        File f = LittleFS.open("/config.json", "w");
        f.print(DEFAULT_CONFIG);
        f.close();
    }
    loadConfig();
    weather.begin();
    peripherals.init();
    buzzer.init();
    if (initial == false && timeerr == false)
    {
        return false;
    }
    return true;
}

// ==== 2026-11-26 Tyler：历史 WiFi 自动切换（存 NVS，独立于 config.json）====
// 需求：换个地方（家里/公司）不用重新配网，开机按"主网络 → 最近用过的备份网"
// 依次尝试。备份网放 NVS 两个槽位（wifih0*/wifih1*，越近越靠前）——刻意不放
// config.json：网页 /conf 保存是整包 deserialize 覆盖，config.json 里的扩展
// 字段会被配置页表单抹掉。连接成功后：同 SSID 挪到槽0（去重），新 SSID 挤掉
// 最旧的；若连上的是备份网，顺带升级为主网络(p6/p7)，网页显示与下次开机
// 首选保持同步。
static const char *const WIFI_HIST_KEY_SSID[2] = {"wifih0s", "wifih1s"};
static const char *const WIFI_HIST_KEY_PASS[2] = {"wifih0p", "wifih1p"};

static void wifiHistUpsert(const String &ssid, const String &pass)
{
    if (ssid == "")
        return;
    String s0 = hal.pref.getString(WIFI_HIST_KEY_SSID[0], "");
    String p0 = hal.pref.getString(WIFI_HIST_KEY_PASS[0], "");
    String s1 = hal.pref.getString(WIFI_HIST_KEY_SSID[1], "");
    String p1 = hal.pref.getString(WIFI_HIST_KEY_PASS[1], "");
    if (s0 == ssid)
    {
        hal.pref.putString(WIFI_HIST_KEY_PASS[0], pass); // 已当头，只更新密码
        return;
    }
    if (s1 == ssid)
    {
        // 槽1升头，原头下移
        hal.pref.putString(WIFI_HIST_KEY_SSID[1], s0);
        hal.pref.putString(WIFI_HIST_KEY_PASS[1], p0);
        hal.pref.putString(WIFI_HIST_KEY_SSID[0], ssid);
        hal.pref.putString(WIFI_HIST_KEY_PASS[0], pass);
        return;
    }
    // 全新网络：头插，原头挤到槽1（最旧的自动淘汰）
    hal.pref.putString(WIFI_HIST_KEY_SSID[1], s0);
    hal.pref.putString(WIFI_HIST_KEY_PASS[1], p0);
    hal.pref.putString(WIFI_HIST_KEY_SSID[0], ssid);
    hal.pref.putString(WIFI_HIST_KEY_PASS[0], pass);
}

void HAL::autoConnectWiFi(bool forceConfig)
{
    if (WiFi.isConnected())
    {
        return;
    }
    // 下面连接WiFi
    if (config[PARAM_SSID] == "")
    {
        // 软模式且从未配过网：直接返回，不弹配网
        if (!forceConfig)
        {
            Serial.println("[WiFi] 未配置SSID，软模式跳过");
            return;
        }
        ReqWiFiConfig();
    }
    // ---- 2026-11-26：候选列表 = 主网络(p6/p7) + NVS 两个备份槽（去重）----
    // 主网络沿用原 20s + 重试一次（冷启动射频校准假超时）；备份网各 10s 单枪
    //（路由器不在时 ESP 扫描阶段就报失败，实际等不满），总耗时可控。
    WiFi.setHostname("weatherclock");
    WiFi.mode(WIFI_STA);
    struct WifiCand
    {
        String ssid;
        String pass;
        bool primary;
    };
    WifiCand cands[3];
    int nc = 0;
    cands[nc].ssid = config[PARAM_SSID].as<String>();
    cands[nc].pass = config[PARAM_PASS].as<String>();
    cands[nc].primary = true;
    nc++;
    for (int h = 0; h < 2; h++)
    {
        String s = pref.getString(WIFI_HIST_KEY_SSID[h], "");
        if (s == "")
            continue;
        bool dup = false;
        for (int i = 0; i < nc; i++)
            if (cands[i].ssid == s)
            {
                dup = true;
                break;
            }
        if (dup)
            continue;
        cands[nc].ssid = s;
        cands[nc].pass = pref.getString(WIFI_HIST_KEY_PASS[h], "");
        cands[nc].primary = false;
        nc++;
    }
    bool ok = false;
    int okIdx = -1;
    for (int i = 0; i < nc && !ok; i++)
    {
        if (i > 0)
            WiFi.disconnect(); // 停掉上一个候选的 autoReconnect 后台扫描
        Serial.printf("[WiFi] 尝试连接(%d/%d)：%s\n", i + 1, nc, cands[i].ssid.c_str());
        WiFi.begin(cands[i].ssid.c_str(), cands[i].pass.c_str());
        appGuardFeed(); // waitForConnectResult 为无 delay 阻塞等待，进等待前喂狗
        if (WiFi.waitForConnectResult(cands[i].primary ? 20000 : 10000) != WL_CONNECTED)
        {
            // 2026-11-05：冷启动首次连接射频要现场校准，关联+DHCP 常超 20s
            // 造成"假超时"。仅主网络再给一个窗口（此时射频已热、路由器也认识
            // 这台设备，第二次几乎必成），之后才判死。
            if (cands[i].primary)
            {
                Serial.println("[WiFi] 首次连接超时，重试一次");
                WiFi.disconnect();
                delay(200);
                WiFi.begin(cands[i].ssid.c_str(), cands[i].pass.c_str());
                appGuardFeed();
                if (WiFi.waitForConnectResult(20000) == WL_CONNECTED)
                {
                    ok = true;
                    okIdx = i;
                }
            }
        }
        else
        {
            ok = true;
            okIdx = i;
        }
    }
    if (!ok)
    {
        sntp_stop();
        if (forceConfig)
            hal.ReqWiFiConfig();
        return;
    }
    if (!cands[okIdx].primary)
    {
        // 备份网连上了 → 升级为主网络，下次开机首选即最近实际可用
        Serial.printf("[WiFi] 备份网络已连通，升级为主网络：%s\n", cands[okIdx].ssid.c_str());
        config[PARAM_SSID] = cands[okIdx].ssid;
        config[PARAM_PASS] = cands[okIdx].pass;
        hal.saveConfig();
    }
    wifiHistUpsert(WiFi.SSID(), WiFi.psk()); // 连成即入历史表（挪到最前）
    // 2026-11-05：waitForConnectResult 返回时 DHCP 可能还没拿到 IP/DNS，
    // 紧接着的 hostByName 会立刻失败（手动NTP失败的元凶之一）。等 IP 就绪。
    if (WiFi.isConnected())
    {
        uint32_t t0 = millis();
        while ((uint32_t)WiFi.localIP() == 0 && millis() - t0 < 5000)
            delay(100);
    }
    sntp_stop();
}
static void set_sleep_set_gpio_interrupt()
{
#if defined(BOARD_YUTOO)
    // 2026-11-13：YuToo 按键低电平有效，深睡必须"低电平唤醒"，否则空闲高电平
    // 让唤醒条件恒成立→刚睡就弹醒（乱飘的另一半原因）。
    // GPIO0(中键) 只能走 ext0；GPIO32/34 走 ext1 ANY_LOW
    //（经典 ESP32 的 ext1 低电平唤醒仅支持 GPIO32~39，GPIO0 混进掩码会被拒）。
    // GPIO34 深睡期间无上拉来源时靠板上外部上拉维持高电平。
    esp_sleep_enable_ext0_wakeup((gpio_num_t)hal._wakeupIO[0], 0);
    uint64_t mask = 0;
    if (hal._wakeupIO[1] >= 32)
        mask |= (1ULL << hal._wakeupIO[1]);
    if (hal._wakeupIO[2] >= 32)
        mask |= (1ULL << hal._wakeupIO[2]);
    // 注：本 core 的 IDF 老枚举名为 ESP_EXT1_WAKEUP_ALL_LOW（IDF v5 起改名
    // ESP_EXT1_WAKEUP_ANY_LOW，因硬件实际行为一直是"任一掩码脚低即唤醒"，
    // 旧名 ALL_LOW 属误导）。此处用 ALL_LOW = 任意一键按下(低)唤醒，语义正确。
    if (mask)
        esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ALL_LOW);
#else
    // HW30 按键高电平有效：拨动到高电平时唤醒。ext0 唤醒电平=1（高电平）
    esp_sleep_enable_ext0_wakeup((gpio_num_t)hal._wakeupIO[0], 1);
    // ext1 支持多键位掩码（GPIO32~39）；_wakeupIO[2] < 0 表示该键不参与唤醒
    uint64_t mask = (1ULL << hal._wakeupIO[1]);
    if (hal._wakeupIO[2] >= 0)
        mask |= (1ULL << hal._wakeupIO[2]);
    esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_HIGH);
#endif
}
static void pre_sleep()
{
    peripherals.sleep();
    set_sleep_set_gpio_interrupt();
    // 注意：不能用 display.hibernate()！
    // IL0373 深度睡眠(0x07/0xA5)会清空控制器 RAM（差分局刷依赖的"旧画面"寄存器），
    // 唤醒后第一次局刷将拿不到有效旧帧，导致严重残影。
    // 改用 powerOff()（仅关闭高压驱动，RAM 保留），与 YuToo 固件行为一致。
    display.powerOff();
    buzzer.waitForSleep();
    delay(10);
    digitalWrite(PIN_BUZZER, 0);
}
void HAL::goSleep(uint32_t sec)
{
    hal.getTime();
    long nextSleep = 0;
    if (sec != 0)
        nextSleep = sec;
    else
    {
        nextSleep = 1;
    }
    Serial.printf("下次唤醒:%ld s\n", nextSleep);
    // 2026-11-30 修复：原 nextSleep * 1000000UL 是 32 位乘法，sec>4294 即溢出：
    //   结果为负 → IDF 拒绝设定时器（deep sleep 只等按键，跨日自动换页从未生效）；
    //   结果为随机小正值 → 表现为"每隔几十秒全刷一次"（醒来照画）。改 64 位。
    //   RTC 定时器硬件上限≈7.8h(2^32µs)，削顶 7h；cal420 对分段醒做了透传续睡。
    uint64_t sleepUs = (uint64_t)nextSleep * 1000000ULL;
    const uint64_t SLEEP_US_MAX = 25200ULL * 1000000ULL; // 7h < 硬件上限 7.8h
    if (sleepUs > SLEEP_US_MAX)
        sleepUs = SLEEP_US_MAX;
    pre_sleep();
    esp_err_t timerErr = esp_sleep_enable_timer_wakeup(sleepUs);
    if (timerErr != ESP_OK)
        Serial.printf("!! timer_wakeup 失败 err=%d\n", (int)timerErr);
    if (noDeepSleep)
    {
        esp_light_sleep_start();
        display.init(0, false);
        peripherals.wakeup();
    }
    else
    {
        esp_deep_sleep_start();
    }
}

void HAL::powerOff(bool displayMessage)
{
    if (displayMessage)
    {
        display.setFullWindow();
        display.fillScreen(GxEPD_WHITE);
        u8g2Fonts.setCursor(120, 70);
        u8g2Fonts.print("已关机");
        display.display();
    }
    force_full_update = true;
    pre_sleep();
    WiFi.disconnect(true);
    set_sleep_set_gpio_interrupt();
    if (noDeepSleep)
    {
        esp_light_sleep_start();
        display.init(0, false);
        peripherals.wakeup();
    }
    else
    {
        esp_deep_sleep_start();
    }
}

void HAL::update(void)
{
    getTime();
#if defined(BOARD_HW30)
    // ---- 原版 HW3.0 ----
    // VCC 系统电源轨（电池经 Q1 切换后的那一段）由 R2/R3 各 100k 二分压到 GPIO33，
    // 满量程 7.23V 对应 ADC 满码 4096，与原作者固件一致
    uint32_t acc = 0;
    for (int i = 0; i < 10; i++)
        acc += analogRead(PIN_ADC);
    uint32_t cnt = acc / 10;
    VCC = (int16_t)(cnt * BOARD_VCC_FULL_SCALE_MV / BOARD_ADC_FULL_CODE);
    // 电池满电 4.2V 永远到不了 4400mV，只有插 USB（VCC≈5V）才会超过
    USBPluggedIn = (VCC > BOARD_USB_DETECT_MV);
    // CHRG 是 LTH7R 的开漏输出，R10 100k 上拉到 3V3，低电平 = 充电中
    isCharging = (digitalRead(PIN_CHARGING) == 0);
    static int32_t lastPrintedHW = -1000;
    if (abs((int32_t)VCC - lastPrintedHW) > 50)
    {
        lastPrintedHW = VCC;
        Serial.printf("[电量] ADC counts=%u, VCC: %d.%03dV, USB=%d, CHG=%d\n",
                      cnt, VCC / 1000, VCC % 1000, USBPluggedIn, isCharging);
    }
#else
    // ---- YuToo 板 ----
    // 电池经分压电阻接 PIN_ADC（YuToo BAT_ADC_PIN=36），需按分压比换算回真实电压
    // 实测该 YuToo 板的实际分压比约 0.11（即 1:9 上拉/下拉，pin ≈ Vbat * 0.11），不是 YuToo function.h
    // 注释里写的 0.85（那是错的，实测充电中 raw=458mV 对应电池 4.2V 推得）
    // 若与万用表实测有偏差，调整分子/分母（显示偏低则改大分子，偏高则改小）
    analogSetPinAttenuation(PIN_ADC, ADC_11db);  // 显式设为 11dB 量程
    uint32_t adc = 0;
    for (int i = 0; i < 10; i++)
    {
        adc += analogReadMilliVolts(PIN_ADC);
    }
    uint32_t raw_mV = adc / 10;      // 引脚电压 mV
    int raw_cnt = analogRead(PIN_ADC); // 原始 12-bit counts（0~4095）便于核对
    VCC = raw_mV * BOARD_VCC_NUM / BOARD_VCC_DEN; // 换算为电池电压 mV
    // 调试：电压变化超过 50mV 时打印一次，便于校准
    static int32_t lastPrinted = -1000;
    if (abs((int32_t)VCC - lastPrinted) > 50)
    {
        lastPrinted = VCC;
        Serial.printf("[电量] 引脚: %lumV (counts=%d), 电池: %d.%03dV\n", raw_mV, raw_cnt, VCC / 1000, VCC % 1000);
    }
    // USB 插入检测：USB ADC 原始值大于 200 认为已插入
    USBPluggedIn = (analogRead(PIN_USBADC) > 200);
    // 本机无独立充电检测引脚（PIN_CHARGING=-1），插入 USB 即视为充电中
    isCharging = USBPluggedIn;
#endif
}
int HAL::getNTPMinute()
{
    int res[] = {
        0,
        2 * 60,
        4 * 60,
        6 * 60,
        12 * 60,
        24 * 60,
        36 * 60,
        48 * 60,
    };
    int val = pref.getUChar(SETTINGS_PARAM_NTP_INTERVAL, 1);
    return res[val];
}
#include "img_goodnightmorning.h"
uint8_t RTC_DATA_ATTR night_sleep_today = -1; // 用于判断今天是否退出过夜间模式
uint8_t RTC_DATA_ATTR night_sleep = 0;
void HAL::checkNightSleep()
{
    if (hal.timeinfo.tm_year < (2016 - 1900))
    {
        Serial.println("[夜间模式] 时间错误，直接返回");
        return;
    }
    if (config[PARAM_SLEEPATNIGHT].as<String>() == "0")
    {
        Serial.println("[夜间模式] 夜间模式已禁用");
        return;
    }
    if (night_sleep_today == hal.timeinfo.tm_mday)
    {
        Serial.println("[夜间模式] 当天暂时退出夜间模式");
        return;
    }
    if (hal.timeinfo.tm_year < (2016 - 1900))
    {
        Serial.println("[夜间模式] 时间错误");
        night_sleep = 0;
        night_sleep_today = -1;
        return;
    }
    String tmp = config[PARAM_SLEEPATNIGHT_START].as<String>();
    // 转换时间数据到分钟
    int sleepStart = tmp.substring(0, 2).toInt() * 60 + tmp.substring(3, 5).toInt();
    tmp = config[PARAM_SLEEPATNIGHT_END].as<String>();
    int sleepEnd = tmp.substring(0, 2).toInt() * 60 + tmp.substring(3, 5).toInt();
    bool end_at_nextday = sleepStart > sleepEnd; // 是否在第二天结束
    int now = hal.timeinfo.tm_hour * 60 + hal.timeinfo.tm_min;
    uint8_t night_sleep_pend = 0; // 当前夜间模式状态
    if (end_at_nextday)
    {
        if (now >= sleepStart)
        {
            // 晚安
            night_sleep_pend = 1;
        }
        else if (now < sleepEnd)
        {
            // 早上好
            night_sleep_pend = 2;
        }
        else
        {
            night_sleep_pend = 0;
        }
    }
    else
    {
        int mid = sleepStart + sleepEnd;
        mid = mid / 2;
        if (now >= sleepStart && now <= sleepEnd)
        {
            if (now < mid)
            {
                night_sleep_pend = 1;
            }
            else
            {
                night_sleep_pend = 2;
            }
        }
        else
        {
            night_sleep_pend = 0;
        }
    }
    // 判断当前屏幕显示
    if (night_sleep != night_sleep_pend)
    {
        Serial.println("[DEBUG] 夜间模式重绘");
        night_sleep = night_sleep_pend;
        display.clearScreen();
        if (night_sleep == 1)
        {
            // 晚安
            display.drawXBitmap(0, 0, goodnight_bits, 296, 128, 0);
        }
        else if (night_sleep == 2)
        {
            // 早上好
            display.drawXBitmap(0, 0, goodmorning_bits, 296, 128, 0);
        }
        display.display(false);
    }
    // 判断是否进入睡眠
    if (night_sleep != 0)
    {
        hal.goSleep(1800); // 休眠半小时再看
    }
}
void HAL::setWakeupIO(int io1, int io2, int io3)
{
    _wakeupIO[0] = io1;
    _wakeupIO[1] = io2;
    _wakeupIO[2] = io3;
}
void HAL::copy(File &newFile, File &file)
{
    char *buf = (char *)malloc(512);
    size_t currentsize = 0;
    if (!buf)
    {
        Serial.println("内存已满");
        ESP.restart();
    }
    while (1)
    {
        appGuardFeed(); // 2026-11-16：大文件拷贝循环内无 delay，逐块喂守护心跳
        currentsize = file.readBytes(buf, 512);
        if (currentsize == 0)
            break;
        newFile.write((uint8_t *)buf, currentsize);
    }
    free(buf);
}

// ===== 2026-11-05 移植自网友版：带文件系统前缀分发的文件操作 =====
// 路径约定与 GUI::fileDialog 返回值一致："/sd/..." 走 TF 卡，"/littlefs/..." 走 LittleFS，
// 无前缀按 LittleFS 处理。返回的 File 关闭前请确保对应文件系统仍处于挂载状态。
File HAL::open(const char *path, const char *mode)
{
    if (strncmp(path, "/sd/", 4) == 0)
    {
        peripherals.load_append(PERIPHERALS_SD_BIT);
        return SD.open(path + 3, mode); // 保留前导 '/'
    }
    if (strncmp(path, "/littlefs/", 10) == 0)
        return LittleFS.open(path + 9, mode);
    return LittleFS.open(path, mode);
}
bool HAL::remove(const char *path)
{
    if (strncmp(path, "/sd/", 4) == 0)
    {
        peripherals.load_append(PERIPHERALS_SD_BIT);
        return SD.remove(path + 3);
    }
    if (strncmp(path, "/littlefs/", 10) == 0)
        return LittleFS.remove(path + 9);
    return LittleFS.remove(path);
}
void HAL::wait_input()
{
    // 本板按键按下为高电平（与 GUI::msgbox 轮询口径一致）；
    // 网友版此处走 lightsleep，主工程 HAL 无 can_light_sleep/btn_activelow，改纯轮询。
    while (!(BTN_READ(PIN_BUTTONC) == 1 || BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1))
        delay(100);
    while (BTN_READ(PIN_BUTTONC) == 1 || BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1)
        delay(20);
}
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

void HAL::rm_rf(const char *path)
{
    DIR *dp;
    struct dirent *entry;
    struct stat statbuf;

    // 打开目录
    if ((dp = opendir(path)) == NULL)
    {
        perror("opendir");
        return;
    }

    // 迭代读取目录中的文件
    while ((entry = readdir(dp)) != NULL)
    {
        // 获取文件的完整路径
        char filePath[256];
        sprintf(filePath, "%s/%s", path, entry->d_name);

        // 获取文件信息
        if (stat(filePath, &statbuf) == -1)
        {
            perror("lstat");
            continue;
        }

        // 判断是否是目录
        if (S_ISDIR(statbuf.st_mode))
        {
            // 忽略.和..目录
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            {
                continue;
            }

            // 递归删除子目录
            rm_rf(filePath);
        }
        else
        {
            // 删除文件
            if (remove(filePath) != 0)
            {
                perror("remove");
            }
        }
    }

    // 关闭目录
    closedir(dp);

    // 删除空目录
    if (rmdir(path) != 0)
    {
        perror("rmdir");
    }
}

HAL hal;