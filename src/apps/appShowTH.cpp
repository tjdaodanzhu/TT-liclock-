// ============================================================================
//  appShowTH.cpp —— 温湿度历史曲线（移植自网友版 LiClock-self-use，2026-11-05）
//
//  数据源：main.cpp 每次唤醒追加的 /System/temp.log（>512KB 自动轮转，
//  行格式 "YYYY.MM.DD. HH:MM:SS Temperature:xx.xx℃ Humidity:xx.xx%"）。
//  温度已含"温度校正"偏移，与首页显示一致。
//  画布：上半区温度点图 / 下半区湿度点图，按 min~max±10% 自适应缩放。
//
//  移植适配：去掉网友版 set()（本仓库可见性由 buildAppList 集中查 nvs）；
//  无数据时给出提示框而非静默返回；raw 缓冲分配失败有保护。
// ============================================================================
#include "AppManager.h"

#define SCREEN_WIDTH 296
#define SCREEN_HEIGHT 128
#define MAX_POINTS 296 // 屏幕宽度限制
#define MARGIN_TOP 15
#define MARGIN_BOTTOM 15
#define GRAPH_HEIGHT_ (SCREEN_HEIGHT - MARGIN_TOP - MARGIN_BOTTOM)

struct EnvData
{
    float temp;
    float humi;
};

class AppShowTH : public AppBase
{
private:
public:
    AppShowTH()
    {
        name = "THHistory";
        title = "温湿度.."; // 2026-11-05：原名"温湿度历史"与应用列表里相邻文字重叠，缩短
        description = "温湿度历史数据图表";
        image = NULL;
        _showInList = true;
    }
    int parseDataFile(const char *path, EnvData *data, int maxCount);
    int sampleData(EnvData *src, int srcCount, EnvData *dest, int maxDestCount);
    void drawGraph(EnvData *data, int count);
    void setup();
};
static AppShowTH appShowTH;

int AppShowTH::parseDataFile(const char *path, EnvData *data, int maxCount)
{
    File file = LittleFS.open(path, "r");
    if (!file)
        return 0;
    int count = 0;
    while (file.available() && count < maxCount)
    {
        String line = file.readStringUntil('\n');
        int tempPos = line.indexOf("Temperature:");
        int humiPos = line.indexOf("Humidity:");
        if (tempPos != -1 && humiPos != -1)
        {
            String tempStr = line.substring(tempPos + 12, humiPos - 3); // 去掉末尾 "℃ "
            String humiStr = line.substring(humiPos + 9, line.length() - 1);
            data[count].temp = tempStr.toFloat();
            data[count].humi = humiStr.toFloat();
            count++;
        }
    }
    file.close();
    return count;
}

int AppShowTH::sampleData(EnvData *src, int srcCount, EnvData *dest, int maxDestCount)
{
    if (srcCount <= maxDestCount)
    {
        memcpy(dest, src, srcCount * sizeof(EnvData));
        return srcCount;
    }
    float step = (float)srcCount / (float)maxDestCount;
    int destCount = 0;
    for (float i = 0; i < srcCount && destCount < maxDestCount; i += step)
        dest[destCount++] = src[(int)i];
    return destCount;
}

void AppShowTH::drawGraph(EnvData *data, int count)
{
    display.fillScreen(GxEPD_WHITE);

    float minTemp = data[0].temp, maxTemp = data[0].temp;
    float minHumi = data[0].humi, maxHumi = data[0].humi;
    for (int i = 1; i < count; i++)
    {
        if (data[i].temp < minTemp) minTemp = data[i].temp;
        if (data[i].temp > maxTemp) maxTemp = data[i].temp;
        if (data[i].humi < minHumi) minHumi = data[i].humi;
        if (data[i].humi > maxHumi) maxHumi = data[i].humi;
    }
    // 边界缓冲 ±10%；恒定值时给 ±1 度/±1% 的兜底量程，避免 map 除 0
    float tempRange = maxTemp - minTemp;
    float humiRange = maxHumi - minHumi;
    if (tempRange < 0.01) { minTemp -= 1; maxTemp += 1; }
    if (humiRange < 0.01) { minHumi -= 1; maxHumi += 1; }
    tempRange = maxTemp - minTemp;
    humiRange = maxHumi - minHumi;
    minTemp -= tempRange * 0.1;
    maxTemp += tempRange * 0.1;
    minHumi -= humiRange * 0.1;
    maxHumi += humiRange * 0.1;

    display.drawLine(0, MARGIN_TOP, SCREEN_WIDTH, MARGIN_TOP, GxEPD_BLACK);
    display.drawLine(0, SCREEN_HEIGHT - MARGIN_BOTTOM, SCREEN_WIDTH, SCREEN_HEIGHT - MARGIN_BOTTOM, GxEPD_BLACK);
    display.drawLine(0, MARGIN_TOP + GRAPH_HEIGHT_ / 2, SCREEN_WIDTH, MARGIN_TOP + GRAPH_HEIGHT_ / 2, GxEPD_BLACK);

    u8g2Fonts.setCursor(5, 13);
    u8g2Fonts.printf("Temp: %.1fC-%.1fC", minTemp, maxTemp);
    u8g2Fonts.setCursor(SCREEN_WIDTH - 110, 13);
    u8g2Fonts.printf("Humi: %.0f%%-%.0f%%", minHumi, maxHumi);

    for (int i = 0; i < count; i++) // 温度（上半区）
    {
        int x = map(i, 0, count - 1, 0, SCREEN_WIDTH - 1);
        int y = map(data[i].temp, minTemp, maxTemp, MARGIN_TOP + GRAPH_HEIGHT_ / 2 - 1, MARGIN_TOP + 1);
        display.drawPixel(x, y, GxEPD_BLACK);
    }
    for (int i = 0; i < count; i++) // 湿度（下半区）
    {
        int x = map(i, 0, count - 1, 0, SCREEN_WIDTH - 1);
        int y = map(data[i].humi, minHumi, maxHumi, SCREEN_HEIGHT - MARGIN_BOTTOM - 1, MARGIN_TOP + GRAPH_HEIGHT_ / 2 + 1);
        display.drawPixel(x, y, GxEPD_BLACK);
    }
    display.display();
}

void AppShowTH::setup()
{
    const int maxRawData = 5000; // 最大 5000 个数据点（raw 缓冲 40KB，失败有保护）
    EnvData *rawData = new (std::nothrow) EnvData[maxRawData];
    if (!rawData)
    {
        GUI::msgbox("提示", "内存不足，无法加载历史数据");
        appManager.goBack();
        return;
    }
    int rawCount = parseDataFile("/System/temp.log", rawData, maxRawData);
    Serial.printf("[TH] raw data points: %d\n", rawCount);
    if (rawCount == 0)
    {
        delete[] rawData;
        GUI::msgbox("提示", "暂无历史数据。\n记录开关在 设置→其它设置→温湿度记录，\n开启后随唤醒逐分钟累积。");
        appManager.goBack();
        return;
    }
    EnvData *sampledData = new (std::nothrow) EnvData[MAX_POINTS];
    if (!sampledData)
    {
        delete[] rawData;
        GUI::msgbox("提示", "内存不足");
        appManager.goBack();
        return;
    }
    int sampledCount = sampleData(rawData, rawCount, sampledData, MAX_POINTS);
    drawGraph(sampledData, sampledCount);
    delete[] rawData;
    delete[] sampledData;
    hal.wait_input();
    appManager.goBack();
}
