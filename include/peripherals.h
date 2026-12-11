#pragma once
#include <Arduino.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_SGP30.h>
#include <Wire.h>
#include <SD.h>
#include <DS3231.h>
#define PERIPHERALS_SD_BIT 1
#define PERIPHERALS_AHT20_BIT 2
#define PERIPHERALS_BMP280_BIT 4
#define PERIPHERALS_SGP30_BIT 8
#define PERIPHERALS_DS3231_BIT 16

class Peripherals
{
private:
    /* data */
    uint16_t peripherals_current = 0; // 当前设备安装的外设
    uint16_t peripherals_load = 0;    // 当前已经加载的外设
    bool ahtInited = false;
    bool bmpInited = false;
    bool sgpInited = false;
public:
    void check();                              // 重新检测外设情况
    void init();                               // 系统加载时从闪存加载外设信息
    uint16_t checkAvailable(uint16_t bitmask); // 检测请求的外设是否存在，如果存在则返回0,否则返回缺失的外设
    bool load(uint16_t bitmask);           // 按照bitmask加载外设
    void sleep();                              // 进入休眠模式，禁用所有外设
    void wakeup();                             // 尝试从休眠模式恢复之前的状态
    bool isSDLoaded()
    {
        return (peripherals_load & PERIPHERALS_SD_BIT) == PERIPHERALS_SD_BIT;
    }
    void load_append(uint16_t bitmask);
    // 2026-11-16：DS3231 接入时间链路（存储与约定见 peripherals.cpp 实现处注释）
    // 2026-12-07：同一组 API 下增加 RX8025T 分支（仅 BOARD_YUTOO 编译，芯片在
    // I2C 0x32；两块板都走"0x68 优先、RX8025T 兜底"的探测顺序，HW30 行为不变）
    bool rtcAvailable();       // DS3231(0x68) 或 RX8025T(0x32, 仅YuToo编译) 有应答
    bool rtcReadToSystem();    // RTC 时间 -> 系统时间（读值有效才生效，返回是否生效）
    bool rtcWriteFromSystem(); // 系统时间 -> RTC（系统时间有效且芯片在位才写）
    // 下面是传感器实例
    Adafruit_AHTX0 aht;
    Adafruit_BMP280 bmp;
    Adafruit_SGP30 sgp;
    DS3231 rtc;
};
extern Peripherals peripherals;
