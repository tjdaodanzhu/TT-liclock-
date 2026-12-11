#include <A_Config.h>
#include <peripherals.h>
// SD 卡总线：
//   YuToo 板：与墨水屏共用 VSPI（SCK=18, MISO=19, MOSI=23），display.init() 已初始化，直接用全局 SPI
//   HW3.0   ：SD 独占 HSPI（12/13/14/15），与墨水屏的 4/16/17/18/19 完全分开，需单独实例化
#if defined(BOARD_HW30)
SPIClass SDSPI(HSPI);
#define SD_SPI_PORT SDSPI
#else
#define SD_SPI_PORT SPI
#endif
Peripherals peripherals;
void Peripherals::check()
{
    display.clearScreen();
    GUI::drawWindowsWithTitle("重新检测外设", 0, 0, 296, 128);
    u8g2Fonts.drawUTF8(20, 30, "检测到硬件更改，正在重新检测外设");
    display.display();
    String msg = "";
    // 先检测I2C设备
    uint16_t i2cbitmask = 0;
    Wire.beginTransmission(AHTX0_I2CADDR_DEFAULT);
    if (Wire.endTransmission() == 0)
    {
        i2cbitmask |= PERIPHERALS_AHT20_BIT;
        msg += "AHT20温度传感器\n";
    }
    Wire.beginTransmission(BMP280_ADDRESS);
    if (Wire.endTransmission() == 0)
    {
        i2cbitmask |= PERIPHERALS_BMP280_BIT;
        msg += "BMP280气压传感器\n";
    }
    Wire.beginTransmission(SGP30_I2CADDR_DEFAULT);
    if (Wire.endTransmission() == 0)
    {
        i2cbitmask |= PERIPHERALS_SGP30_BIT;
        msg += "SGP30空气质量传感器\n";
    }
    Wire.beginTransmission(0x68);
    if (Wire.endTransmission() == 0)
    {
        i2cbitmask |= PERIPHERALS_DS3231_BIT;
        msg += "DS3231高精度RTC\n";
    }
#if defined(BOARD_YUTOO)
    // 2026-12-07：YuToo 主板手焊 RX8025T（地址固定 0x32），复用"RTC 在位"位
    else
    {
        Wire.beginTransmission(0x32);
        if (Wire.endTransmission() == 0)
        {
            i2cbitmask |= PERIPHERALS_DS3231_BIT;
            msg += "RX8025T高精度RTC\n";
        }
    }
#endif
    Serial.printf("Peripherals check OK: 0x%02x\n", i2cbitmask);
    Serial.println(msg);
    Serial.printf("[按键] 检测时电平 L=%d C=%d R=%d\n",
                  BTN_READ(PIN_BUTTONL), BTN_READ(PIN_BUTTONC), BTN_READ(PIN_BUTTONR));
    // 5 秒超时自动关闭：按键异常（粘连/引脚被拉低/接触不良）时不至于把整机挂死在这里
    GUI::msgbox("检测到的外设", msg.c_str(), 5000);
    i2cbitmask |= PERIPHERALS_SD_BIT;
    hal.pref.putUShort(SETTINGS_PARAM_PHERIPHERAL_BITMASK, i2cbitmask);
    uint16_t readback = hal.pref.getUShort(SETTINGS_PARAM_PHERIPHERAL_BITMASK, 0xffff);
    Serial.printf("[外设] 保存 bitmask=0x%02x，回读=0x%02x %s\n",
                  i2cbitmask, readback, (readback == i2cbitmask) ? "OK" : "!! 写入失败（NVS 异常）");
    peripherals_current = i2cbitmask;
    ESP.restart();
}

void Peripherals::init()
{
    Wire.begin(PIN_SDA, PIN_SCL);
#if defined(BOARD_HW30)
    // HW3.0：SD 走独立 HSPI 总线，显式指定引脚
    SDSPI.begin(PIN_SD_SCLK, PIN_SD_MISO, PIN_SD_MOSI, -1);
#else
    // YuToo：SD 与墨水屏共用 VSPI 总线，SPI 已在 display.init() 中初始化完成，这里无需再次 begin
#endif
    peripherals_current = hal.pref.getUShort(SETTINGS_PARAM_PHERIPHERAL_BITMASK, 0xffff);
    if (peripherals_current == 0xffff)
    {
        check();
    }
    if (peripherals_current & PERIPHERALS_SGP30_BIT && sgpInited == false)
    {
        if (!sgp.begin(&Wire, false))
        {
            Serial.println("Sensor not found :(");
            while (1)
                ;
        }
        Serial.print("Found SGP30 serial #");
        Serial.print(sgp.serialnumber[0], HEX);
        Serial.print(sgp.serialnumber[1], HEX);
        Serial.println(sgp.serialnumber[2], HEX);
        sgpInited = true;
    }
}

uint16_t Peripherals::checkAvailable(uint16_t bitmask)
{
    return (peripherals_current & bitmask) ^ bitmask;
}

bool Peripherals::load(uint16_t bitmask)
{
    Serial.printf("[外设] 外设加载：0x%x -> 0x%x，当前安装：0x%x\n", peripherals_load, bitmask, peripherals_current);
    if (bitmask & PERIPHERALS_SD_BIT && (peripherals_load & PERIPHERALS_SD_BIT) == 0)
    {
        // 需要加载TF卡
        // 本板无卡检测引脚（PIN_SD_CARDDETECT=-1），直接尝试挂载
        if (PIN_SD_CARDDETECT < 0 || digitalRead(PIN_SD_CARDDETECT) != 1)
        {
            Serial.println("[外设] 加载TF卡");
            digitalWrite(PIN_SDVDD_CTRL, 0); // 确保外设供电（低电平有效）
            delay(50);
            if (SD.begin(PIN_SD_CS, SD_SPI_PORT) == false)
            {
                delay(100);
                if (SD.begin(PIN_SD_CS, SD_SPI_PORT) == false)
                {
                    GUI::msgbox("错误", "存在TF卡，但无法挂载");
                    SD.end();
                }
            }
        }
    }
    else if ((bitmask & PERIPHERALS_SD_BIT) == 0 && peripherals_load & PERIPHERALS_SD_BIT)
    {
        // 卸载TF卡
        Serial.println("[外设] 卸载TF卡");
        SD.end();
        delay(50);
        // 注意：GPIO27 为外设总电源开关（同时给 I2C 传感器供电），
        // 仅卸载 TF 卡时不切断电源，只在进入休眠时断电
    }
    // 只有sgp和SD卡需要重新加载
    if (bitmask & PERIPHERALS_SGP30_BIT && peripherals_current & PERIPHERALS_SGP30_BIT == 0)
    {
        Serial.println("[外设] 加载SGP30");
        // 需要加载sgp
        sgp.IAQinit();
    }
    else if ((bitmask & PERIPHERALS_SGP30_BIT) == 0 && peripherals_current & PERIPHERALS_SGP30_BIT)
    {
        sgp.softReset();
    }
    // 之后检查有些可选外设
    //  尝试按需初始化外设
    if (bitmask & PERIPHERALS_AHT20_BIT && peripherals_current & PERIPHERALS_AHT20_BIT && ahtInited == false)
    {
        Serial.println("[外设] 首次加载AHT20");
        if (!aht.begin())
        {
            Serial.println("Could not find AHT? Check wiring");
            check();
        }
        ahtInited = true;
    }
    // if (!bmp.begin(BMP280_ADDRESS_ALT, BMP280_CHIPID)) {
    if (bitmask & PERIPHERALS_BMP280_BIT && peripherals_current & PERIPHERALS_BMP280_BIT && bmpInited == false)
    {
        Serial.println("[外设] 首次加载BMP280");
        if (!bmp.begin())
        {
            Serial.println(F("Could not find a valid BMP280 sensor, check wiring or "
                             "try a different address!"));
            check();
        }
        /* Default settings from datasheet. */
        bmp.setSampling(Adafruit_BMP280::MODE_FORCED,    /* Operating Mode. */
                        Adafruit_BMP280::SAMPLING_X2,    /* Temp. oversampling */
                        Adafruit_BMP280::SAMPLING_X16,   /* Pressure oversampling */
                        Adafruit_BMP280::FILTER_X16,     /* Filtering. */
                        Adafruit_BMP280::STANDBY_MS_63); /* Standby time. */
        bmpInited = true;
    }
    // DS3231无需初始化
    peripherals_load = bitmask;
    return true;
}
void Peripherals::load_append(uint16_t bitmask)
{
    int tmp = peripherals_load;
    if ((tmp | bitmask) == tmp) // 已加载则直接返回（原写法 tmp|bitmask==tmp 因优先级错误按此修正）
        return;
    peripherals.load(bitmask | tmp);
}

void Peripherals::sleep()
{
    gpio_deep_sleep_hold_en();
    if (peripherals_load & PERIPHERALS_SD_BIT)
    {
        SD.end();
        delay(50);
        digitalWrite(PIN_SDVDD_CTRL, 1);
    }
    if (peripherals_load & PERIPHERALS_SGP30_BIT)
    {
        sgp.softReset();
        delay(50);
    }
    // 这里不清除加载的设备，唤醒后自动重新加载
}

void Peripherals::wakeup()
{
    if (peripherals_load == 0)
        return;
    uint16_t tmp = peripherals_load;
    peripherals_load = 0;
    load(tmp);
}

// ============================================================================
// 2026-11-16：DS3231 高精度 RTC 接入时间链路
// 背景：设备 97% 时间在深睡，深睡计时靠 ESP32 内部 RC 慢时钟（典型误差
// 0.5%~3%，即每天 7~40 分钟），这是"隔段时间就有偏差"的根源。DS3231 晶振
// ±2ppm（年误差约 1 分钟），由它负责深睡走时：
//   每次启动（深睡唤醒=整机重启）读它校正系统时间 —— main.cpp；
//   每次 NTP 成功后回写它 —— myNTP.cpp::NTPSync。
// 存储约定：芯片内存的是 UTC（读写两端都是本固件，规避时区问题；若用外部
// 工具读芯片，会比北京时间少 8 小时，属预期而非 bug）。
// ============================================================================
#include <time.h>

// ============================================================================
// 2026-12-07：YuToo 板 RX8025T 支持（本段仅在 BOARD_YUTOO 环境编译，
// HW30 全系环境不含一个字节——DS3231 链路行为零变化）
// 背景：YuToo 主板手焊了 EPSON RX-8025T（DTCXO 温度补偿晶振，精度与 DS3231
// 同级）。它与 DS3231 寄存器完全不兼容，且 I2C 地址固定 0x32（DS3231 是 0x68），
// 所以单开驱动分支挂在同一组 rtcXxx() API 下，调用方(main/myNTP/cal420)零改动。
// 依据《RX-8025T Application Manual》：
//  - 00h~06h 时间寄存器：秒/分/时/星期/日/月/年，BCD 编码；星期是二进制 0~6
//    （0=周日，与 tm_wday 同口径）。
//  - 小时寄存器 bit5 双语义：24h 模式=H20（≥20 时的十位），12h 模式=PM 标志；
//    模式开关在控制寄存器2(0Fh) bit5（1=24h，出厂默认 24h）。
//  - FLAG 寄存器(0Dh) bit2=VLF：掉电或从 0V 上电后自动置 1，表示时钟数据已丢
//    失不可信——读到必须拒收；重写全部时间寄存器后写 0 清除。
//  - 本板深睡期间 VCC 由 LDO 常供，芯片不经备份元件维持走时，故不碰 0Ch
//    （RCX 时间保持电容使能 CEN），保持出厂默认。
// 存储口径与 DS3231 分支一致：芯片内存 UTC。
// ============================================================================
#if defined(BOARD_YUTOO)
#define RX8025_I2C_ADDR 0x32

static bool rx8025Probe()
{
    Wire.beginTransmission(RX8025_I2C_ADDR);
    return Wire.endTransmission() == 0;
}

static uint8_t rx8025Bcd2Dec(uint8_t b) { return (uint8_t)(b >> 4) * 10 + (b & 0x0F); }
static uint8_t rx8025Dec2Bcd(uint8_t d) { return (uint8_t)(((d / 10) << 4) | (d % 10)); }
#endif // BOARD_YUTOO

static bool ds3231Probe()
{
    Wire.beginTransmission(0x68);
    return Wire.endTransmission() == 0;
}

bool Peripherals::rtcAvailable()
{
    if (ds3231Probe())
        return true;
#if defined(BOARD_YUTOO)
    if (rx8025Probe())
        return true;
#endif
    return false;
}

// 距 1970-01-01 的天数（Howard Hinnant days_from_civil 算法，免依赖 timegm）
static int32_t rtcDaysFromCivil(int y, uint8_t m, uint8_t d)
{
    y -= m <= 2;
    const int32_t era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = (uint32_t)(y - era * 400);
    const uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

#if defined(BOARD_YUTOO)
// RX8025T 读：时间 7 字节突发 + 控制/标志区（0Dh/0Eh/0Fh）。返回 0=成功
static uint8_t rx8025ReadRegs(uint8_t t[7], uint8_t *flag, uint8_t *ctrl2)
{
    Wire.beginTransmission(RX8025_I2C_ADDR);
    Wire.write((uint8_t)0x00);
    if (Wire.endTransmission(false) != 0)
        return 1;
    if (Wire.requestFrom((int)RX8025_I2C_ADDR, 7) != 7)
        return 2;
    for (uint8_t i = 0; i < 7; i++)
        t[i] = Wire.read();
    Wire.beginTransmission(RX8025_I2C_ADDR);
    Wire.write((uint8_t)0x0D);
    if (Wire.endTransmission(false) != 0)
        return 3;
    if (Wire.requestFrom((int)RX8025_I2C_ADDR, 3) != 3)
        return 4;
    *flag = Wire.read();  // 0Dh FLAG（bit2=VLF）
    Wire.read();          // 0Eh 控制1，未用
    *ctrl2 = Wire.read(); // 0Fh 控制2（bit5: 1=24h）
    return 0;
}

static bool rx8025ReadToSystem()
{
    uint8_t t[7], flag = 0xFF, ctrl2 = 0xFF;
    if (rx8025ReadRegs(t, &flag, &ctrl2))
    {
        Serial.println("[RTC] RX8025T I2C 读取失败");
        return false;
    }
    if (flag & 0x04) // VLF：从未校时或掉过电，数据不可信
    {
        Serial.println("[RTC] RX8025T VLF=1(数据丢失/未校时)，不采用，待 NTP 校时回写");
        return false;
    }
    uint8_t ss = rx8025Bcd2Dec(t[0] & 0x7F), mi = rx8025Bcd2Dec(t[1] & 0x7F);
    uint8_t hh;
    if (ctrl2 & 0x20) // 24h 模式：bit5=H20
        hh = rx8025Bcd2Dec(t[2] & 0x1F) + ((t[2] & 0x20) ? 20 : 0);
    else // 12h 模式：bit5=PM
    {
        hh = rx8025Bcd2Dec(t[2] & 0x1F) % 12;
        if (t[2] & 0x20)
            hh += 12;
    }
    uint16_t y = (uint16_t)(2000 + rx8025Bcd2Dec(t[6]));
    uint8_t mo = rx8025Bcd2Dec(t[5] & 0x1F), da = rx8025Bcd2Dec(t[4] & 0x3F);
    // 与 DS3231 分支同款合法性过滤（垃圾值不配进系统时间）
    if (y < 2020 || y > 2099 || mo < 1 || mo > 12 || da < 1 || da > 31 ||
        hh > 23 || mi > 59 || ss > 59)
    {
        Serial.printf("[RTC] RX8025T 时间无效(读到 %04u-%02u-%02u %02u:%02u:%02u raw小时=%02x)，不采用\n",
                      y, mo, da, hh, mi, ss, t[2]);
        return false;
    }
    time_t epoch = (time_t)rtcDaysFromCivil((int)y, mo, da) * 86400 +
                   (time_t)hh * 3600 + (time_t)mi * 60 + (time_t)ss;
    struct timeval tv;
    tv.tv_sec = epoch;
    tv.tv_usec = 0;
    time_t old;
    time(&old);
    settimeofday(&tv, NULL);
    // NTP 漂移修正基准点挪到"此刻"（同 DS3231 分支的处理，理由见其注释）
    hal.lastsync = epoch;
    Serial.printf("[RTC] 已用RX8025T校正系统时间: %04u-%02u-%02u %02u:%02u:%02u(UTC存法)，与系统原值差 %ld 秒\n",
                  y, mo, da, hh, mi, ss, (long)(epoch - old));
    return true;
}

static bool rx8025WriteFromSystem(time_t now)
{
    struct tm gmt;
    gmtime_r(&now, &gmt);
    uint8_t hr = (uint8_t)gmt.tm_hour;
    uint8_t t[7];
    t[0] = rx8025Dec2Bcd((uint8_t)gmt.tm_sec);
    t[1] = rx8025Dec2Bcd((uint8_t)gmt.tm_min);
    t[2] = rx8025Dec2Bcd(hr % 20); // 24h 口径：bit5=H20
    if (hr >= 20)
        t[2] |= 0x20;
    t[3] = (uint8_t)gmt.tm_wday; // 0=周日，与 tm_wday 一致
    t[4] = rx8025Dec2Bcd((uint8_t)gmt.tm_mday);
    t[5] = rx8025Dec2Bcd((uint8_t)gmt.tm_mon + 1);
    t[6] = rx8025Dec2Bcd((uint16_t)(gmt.tm_year + 1900) % 100);
    Wire.beginTransmission(RX8025_I2C_ADDR);
    Wire.write((uint8_t)0x00);
    for (uint8_t i = 0; i < 7; i++)
        Wire.write(t[i]);
    if (Wire.endTransmission() != 0)
    {
        Serial.println("[RTC] RX8025T 写时间失败(I2C NACK)");
        return false;
    }
    Wire.beginTransmission(RX8025_I2C_ADDR);
    Wire.write((uint8_t)0x0F);
    Wire.write((uint8_t)0x20); // 控制2: bit5=1 → 钉死 24h 模式（其余位回默认）
    bool ok = (Wire.endTransmission() == 0);
    Wire.beginTransmission(RX8025_I2C_ADDR);
    Wire.write((uint8_t)0x0D);
    Wire.write((uint8_t)0x00); // 清 VLF（连同 UF/TF/AF），标志清零后数据才算"已初始化"
    ok = (Wire.endTransmission() == 0) && ok;
    if (ok)
        Serial.printf("[RTC] NTP 校时结果已回写RX8025T: %04d-%02d-%02d %02d:%02d:%02d(UTC存法)\n",
                      gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday,
                      gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
    else
        Serial.println("[RTC] RX8025T 控制/标志寄存器写入失败");
    return ok;
}
#endif // BOARD_YUTOO (RX8025T 读写实现)

bool Peripherals::rtcReadToSystem()
{
#if defined(BOARD_YUTOO)
    // YuToo 双 RTC 可能并存：DS3231(0x68) 优先（沿用旧行为），只有 RX8025T 走新支
    if (!ds3231Probe() && rx8025Probe())
        return rx8025ReadToSystem();
#endif
    if (!rtcAvailable())
        return false;
    rtc.setClockMode(false); // 24 小时制（库默认 12 小时，读小时前必须先设）
    uint16_t y = (uint16_t)(2000 + rtc.getYear());
    uint8_t mo = rtc.getMonth(), da = rtc.getDate();
    uint8_t hh = rtc.getHour(), mi = rtc.getMinute(), ss = rtc.getSecond();
    // I2C 读失败/芯片刚断电：BCD 寄存器返回垃圾值，用合法性过滤
    if (y < 2020 || y > 2099 || mo < 1 || mo > 12 || da < 1 || da > 31 ||
        hh > 23 || mi > 59 || ss > 59)
    {
        Serial.printf("[RTC] DS3231 时间无效(读到 %04u-%02u-%02u %02u:%02u:%02u)，不采用\n",
                      y, mo, da, hh, mi, ss);
        return false;
    }
    time_t epoch = (time_t)rtcDaysFromCivil((int)y, mo, da) * 86400 +
                   (time_t)hh * 3600 + (time_t)mi * 60 + (time_t)ss;
    struct timeval tv;
    tv.tv_sec = epoch;
    tv.tv_usec = 0;
    time_t old;
    time(&old);
    settimeofday(&tv, NULL);
    // NTP 漂移修正的基准点挪到"此刻"，让 hal.getTime() 的频率修正
    // (now-lastsync)*delta/every 不再把刚校好的正确时间搬走
    hal.lastsync = epoch;
    Serial.printf("[RTC] 已用DS3231校正系统时间: %04u-%02u-%02u %02u:%02u:%02u(UTC存法)，与系统原值差 %ld 秒\n",
                  y, mo, da, hh, mi, ss, (long)(epoch - old));
    return true;
}

bool Peripherals::rtcWriteFromSystem()
{
    time_t now;
    time(&now);
    if (now < 1577836800) // 2020-01-01 之前视为系统时间无效，别把垃圾灌给 RTC
        return false;
#if defined(BOARD_YUTOO)
    if (!ds3231Probe() && rx8025Probe())
        return rx8025WriteFromSystem(now);
#endif
    if (!rtcAvailable())
        return false;
    struct tm gmt;
    gmtime_r(&now, &gmt);
    rtc.setClockMode(false); // 写小时前必须先切 24 小时制
    rtc.setYear((byte)(gmt.tm_year + 1900 - 2000));
    rtc.setMonth((byte)(gmt.tm_mon + 1));
    rtc.setDate((byte)gmt.tm_mday);
    rtc.setDoW((byte)(gmt.tm_wday == 0 ? 7 : gmt.tm_wday)); // 库约定 1=周一..7=周日
    rtc.setHour((byte)gmt.tm_hour);
    rtc.setMinute((byte)gmt.tm_min);
    rtc.setSecond((byte)gmt.tm_sec); // setSecond 顺带清 OSF 停振标志
    Serial.printf("[RTC] NTP 校时结果已回写DS3231: %04d-%02d-%02d %02d:%02d:%02d(UTC存法)\n",
                  gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday,
                  gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
    return true;
}
