// ============================================================================
//  appPcMonitor.cpp —— PC 运行状态网络监视（2026-11-12 新增，仅 LiClock_pcmon 分支）
//
//  原理：电脑端跑 pc_agent/pc_monitor.py（psutil + nvidia-smi），每 2 秒把
//  CPU/内存/GPU/显存/网速/最高CPU进程 打包成 JSON，UDP 广播（或单播）到
//  本机的 8123 端口；本 App 进入后监听该端口，收到就缓存，按 2.5s 节奏
//  局部刷新上屏，每 60 次局刷穿插一次全刷消鬼影。任意按键退出。
//
//  协议（UTF-8 JSON，字段全部可选，缺什么显示 "--"）：
//    cpu:%, ct:℃, ram:%, ru:G, rt:G, gpu:%, gt:℃, gu:G, gtot:G,
//    up:KB/s, dn:KB/s, top:进程名, host:电脑名
//
//  功耗提示：页面停留期间 WiFi 常连 + 周期性局刷，请用 USB 供电长时间看。
//  退出时主动 WiFi.disconnect()，与 appBilibili 口径一致。
// ============================================================================
#include "AppManager.h"
#include <WiFiUdp.h>
#include <ArduinoJson.h>

#define PCM_W        296
#define PCM_H        128
#define PCM_PORT     8123      // 与 pc_monitor.py 一致
#define PCM_DRAW_MS  2500      // 局刷节奏（电脑端 2s 推一包，2.5s 刷一次刚好）
#define PCM_FULL_EVERY 60      // 每 60 次局刷穿插一次全刷（约 2.5 分钟）消鬼影
#define PCM_TIMEOUT_MS 10000   // 超过 10 秒没收到包 = 离线

class AppPcMonitor : public AppBase
{
private:
    struct PcData
    {
        float cpu, ct, ram, ru, rt;
        float gpu, gt, gu, gtot;
        float up, dn;
        char top[16];
        char host[20];
        bool hasGpu;
    } data, shown;              // data=最新收到, shown=已上屏（用于判断要不要重画）
    uint32_t lastRx = 0;        // 最近一次收到包 millis()
    bool everRx = false;
    uint32_t rxCount = 0;       // 本次进入 App 以来的收包计数
    uint16_t partialCnt = 0;
    char ipStr[16] = "";
    char lastSrc[16] = "";     // 诊断：最近一个发包方的 IP
    uint32_t rawRxCount = 0;   // 诊断：JSON 解析前的原始收包计数

    void parsePacket(WiFiUDP &udp);
    bool dataChanged();
    void drawPage(bool partialHint);
    void drawBar(int x, int y, int w, int h, float pct);
    void drawCell(int cx, int cy, const char *label, float pct,
                  const char *detail, void (*icon)(int, int));
    void fmtRate(char *buf, size_t n, float kbs);
    bool anyKey();
public:
    AppPcMonitor()
    {
        name = "PcMonitor";
        title = "PC监视";
        description = "UDP接收电脑CPU/GPU/网速状态";
        image = NULL;
        _showInList = true;
    }
    void setup();
};
static AppPcMonitor appPcMonitor;

// ---------------------------------------------------------------- 工具实现

bool AppPcMonitor::anyKey()
{
    // 与 hal.wait_input / GUI::msgbox 同一口径：本板按键高电平=按下
    return BTN_READ(PIN_BUTTONC) == 1 || BTN_READ(PIN_BUTTONL) == 1 ||
           BTN_READ(PIN_BUTTONR) == 1;
}

void AppPcMonitor::fmtRate(char *buf, size_t n, float kbs)
{
    if (kbs < 0) { snprintf(buf, n, "--"); return; }
    if (kbs < 1024) snprintf(buf, n, "%.0fK/s", kbs);
    else snprintf(buf, n, "%.1fM/s", kbs / 1024.0f);
}

void AppPcMonitor::parsePacket(WiFiUDP &udp)
{
    int len = udp.parsePacket();
    if (len <= 0) return;
    if (len > 512)
    {
        // 超大包必须读走丢弃：ESP32 的 parsePacket 对未读包反复返回同一长度，
        // 不消费会让外层 while(parsePacket()>0) 死循环卡死 App
        char sink[64];
        int remain = len;
        while (remain > 0)
        {
            int r = udp.read(sink, remain > 64 ? 64 : remain);
            if (r <= 0) break;
            remain -= r;
        }
        return;
    }
    static char buf[513];
    udp.read(buf, len);
    buf[len] = 0;
    // 诊断：任何到达网卡的原始包都计数并打印（与 JSON 成败无关）
    rawRxCount++;
    strlcpy(lastSrc, udp.remoteIP().toString().c_str(), sizeof(lastSrc));
    Serial.printf("[PC监视][RAW] #%u from %s len=%d\n", rawRxCount, lastSrc, len);
    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, buf) != DeserializationError::Ok) return;

    // 新字段先填"无数据"缺省，再按收到的覆盖
    PcData d;
    d.cpu = d.ct = d.ram = d.ru = d.rt = -1;
    d.gpu = d.gt = d.gu = d.gtot = -1;
    d.up = d.dn = -1;
    d.hasGpu = false;
    d.top[0] = d.host[0] = 0;

    JsonObject o = doc.as<JsonObject>();
    if (o["cpu"].is<float>() || o["cpu"].is<int>()) d.cpu  = o["cpu"];
    if (o["ct"].is<float>()   || o["ct"].is<int>())   d.ct   = o["ct"];
    if (o["ram"].is<float>()  || o["ram"].is<int>())  d.ram  = o["ram"];
    if (o["ru"].is<float>()   || o["ru"].is<int>())   d.ru   = o["ru"];
    if (o["rt"].is<float>()   || o["rt"].is<int>())   d.rt   = o["rt"];
    if (o["gpu"].is<float>()  || o["gpu"].is<int>()) { d.gpu = o["gpu"]; d.hasGpu = true; }
    if (o["gt"].is<float>()   || o["gt"].is<int>())   d.gt   = o["gt"];
    if (o["gu"].is<float>()   || o["gu"].is<int>())   d.gu   = o["gu"];
    if (o["gtot"].is<float>() || o["gtot"].is<int>()) d.gtot = o["gtot"];
    if (o["up"].is<float>()   || o["up"].is<int>())   d.up   = o["up"];
    if (o["dn"].is<float>()   || o["dn"].is<int>())   d.dn   = o["dn"];
    strlcpy(d.top,  o["top"]  | (const char *)"", sizeof(d.top));
    strlcpy(d.host, o["host"] | (const char *)"", sizeof(d.host));

    data = d;
    lastRx = millis();
    rxCount++;
    // 串口收包证据：首包 + 之后每 30 包打一次（排障用，证明包真的到了）
    if (rxCount == 1 || rxCount % 30 == 0)
        Serial.printf("[PC监视] 第%u包 from %s len=%d\n", rxCount,
                      udp.remoteIP().toString().c_str(), len);
    everRx = true;
}

bool AppPcMonitor::dataChanged()
{
    // 简单粗暴：整结构比对。12 个 float + 两个短字符串，代价可忽略
    return memcmp(&data, &shown, sizeof(PcData)) != 0;
}

void AppPcMonitor::drawBar(int x, int y, int w, int h, float pct)
{
    display.drawRect(x, y, w, h, GxEPD_BLACK);
    if (pct < 0) return; // 无数据 = 空框
    if (pct > 100) pct = 100;
    int fw = (int)(w * pct / 100.0f);
    if (fw >= 3) display.fillRect(x + 1, y + 1, fw - 2, h - 2, GxEPD_BLACK);
}

// ---------- 线条图标（16px 级，纯 drawRect/Line，不占字库） ----------
static void iconCpu(int x, int y) // CPU：封装+核心+四边引脚
{
    display.drawRect(x + 3, y + 3, 10, 10, GxEPD_BLACK);
    display.drawRect(x + 6, y + 6, 4, 4, GxEPD_BLACK);
    for (int i = 0; i < 3; i++)
    {
        int o = x + 5 + i * 3;
        display.drawLine(o, y, o, y + 2, GxEPD_BLACK);
        display.drawLine(o, y + 13, o, y + 15, GxEPD_BLACK);
        display.drawLine(x, o, x + 2, o, GxEPD_BLACK);
        display.drawLine(x + 13, o, x + 15, o, GxEPD_BLACK);
    }
}
static void iconMem(int x, int y) // 内存条：颗粒格+金手指
{
    display.drawRect(x, y + 1, 16, 8, GxEPD_BLACK);
    display.drawLine(x + 5, y + 2, x + 5, y + 8, GxEPD_BLACK);
    display.drawLine(x + 10, y + 2, x + 10, y + 8, GxEPD_BLACK);
    for (int i = 0; i < 3; i++)
        display.drawLine(x + 2 + i * 5, y + 10, x + 3 + i * 5, y + 10, GxEPD_BLACK);
}
static void iconGpu(int x, int y) // 显卡：外壳+风扇+挡板
{
    display.drawRect(x + 1, y, 14, 10, GxEPD_BLACK);
    display.drawCircle(x + 8, y + 5, 3, GxEPD_BLACK);
    display.drawPixel(x + 8, y + 5, GxEPD_BLACK);
    display.drawLine(x + 1, y + 11, x + 6, y + 11, GxEPD_BLACK);
}
static void iconVram(int x, int y) // 显存颗粒：横放芯片+缺角+上下引脚
{
    display.drawRect(x + 1, y + 4, 14, 7, GxEPD_BLACK);
    display.drawCircle(x + 4, y + 7, 1, GxEPD_BLACK);
    for (int i = 0; i < 4; i++)
    {
        int o = x + 3 + i * 3;
        display.drawLine(o, y + 2, o, y + 3, GxEPD_BLACK);
        display.drawLine(o, y + 12, o, y + 13, GxEPD_BLACK);
    }
}

// ASCII 串宽（tn 数字字体等宽；明细串均为 ASCII）
static int asciiW(const char *s)
{
    int w = 0;
    for (const char *p = s; *p; p++)
        w += u8g2_GetGlyphWidth(&u8g2Fonts.u8g2, (uint8_t)*p);
    return w;
}

// 单个象限：图标+标签(左上) | 明细(右上对齐) | 特大数字+% | 底部细进度条
// 单元格 148 宽 × 46 高，(cx,cy) 为左上角
void AppPcMonitor::drawCell(int cx, int cy, const char *label, float pct,
                            const char *detail, void (*icon)(int, int))
{
    icon(cx + 6, cy + 2);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setCursor(cx + 26, cy + 13);
    u8g2Fonts.print(label);
    if (detail && detail[0])
    {
        u8g2Fonts.setCursor(cx + 144 - asciiW(detail), cy + 13);
        u8g2Fonts.print(detail);
    }

    char num[8];
    if (pct >= 0) snprintf(num, sizeof(num), "%.0f", pct > 100 ? 100.0f : pct);
    else strcpy(num, "--");
    u8g2Fonts.setFont(u8g2_font_fub20_tn); // 已链入的 20px 粗体等宽数字
    u8g2Fonts.setCursor(cx + 119 - asciiW(num), cy + 34); // 数字右缘 119，基线 34
    u8g2Fonts.print(num);
    if (pct >= 0)
    {
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setCursor(cx + 125, cy + 34); // % 与数字右缘留 6px
        u8g2Fonts.print("%");
    }
    // 进度条贴单元格底边当"加粗基线"：cy+39+4=cy+43，两行分别恰好接 60/106 网格线
    drawBar(cx + 4, cy + 39, 140, 4, pct);
}

void AppPcMonitor::drawPage(bool fullRefresh)
{
    bool offline = !everRx || (millis() - lastRx > PCM_TIMEOUT_MS);
    const PcData &d = shown;

    display.fillScreen(GxEPD_WHITE);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    u8g2Fonts.setFontMode(1);

    // ---- 页眉 ----
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setCursor(4, 11);
    u8g2Fonts.print(!everRx ? "PC监视 · 等待数据" : (offline ? "PC监视 · 已离线" : "PC监视"));
    u8g2Fonts.setCursor(PCM_W - 4 - asciiW(ipStr), 11);
    u8g2Fonts.print(ipStr);
    display.drawLine(0, 14, PCM_W, 14, GxEPD_BLACK);
    // 四象限网格
    display.drawLine(147, 14, 147, 106, GxEPD_BLACK);
    display.drawLine(0, 60, PCM_W, 60, GxEPD_BLACK);
    display.drawLine(0, 106, PCM_W, 106, GxEPD_BLACK);

    // ---- 四象限 ----
    char det[24];
    // CPU
    if (d.ct > 0) snprintf(det, sizeof(det), "%.0fC", d.ct);
    else det[0] = 0;
    drawCell(0, 16, "CPU", d.cpu, det, iconCpu);
    // 内存
    if (d.ru >= 0 && d.rt > 0) snprintf(det, sizeof(det), "%.1f/%.0fG", d.ru, d.rt);
    else det[0] = 0;
    drawCell(148, 16, "内存", d.ram, det, iconMem);
    // GPU
    if (d.gt > 0) snprintf(det, sizeof(det), "%.0fC", d.gt);
    else if (!d.hasGpu) snprintf(det, sizeof(det), "无N卡");
    else det[0] = 0;
    drawCell(0, 62, "GPU", d.gpu, det, iconGpu);
    // 显存
    if (d.gu >= 0 && d.gtot > 0)
    {
        snprintf(det, sizeof(det), "%.1f/%.0fG", d.gu, d.gtot);
        drawCell(148, 62, "显存", d.gu / d.gtot * 100.0f, det, iconVram);
    }
    else drawCell(148, 62, "显存", -1, "", iconVram);

    // ---- 底栏 ----
    char line[56];
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    if (!everRx)
    {
        u8g2Fonts.setCursor(4, 120);
        u8g2Fonts.print("等待电脑端 pc_monitor.py 推送…");
    }
    else
    {
        char up[12], dn[12];
        fmtRate(up, sizeof(up), d.up);
        fmtRate(dn, sizeof(dn), d.dn);
        snprintf(line, sizeof(line), "↑%s ↓%s", up, dn);
        u8g2Fonts.setCursor(4, 120);
        u8g2Fonts.print(line);
        u8g2Fonts.setCursor(150, 120);
        if (offline) u8g2Fonts.print("已离线:查脚本/同网段");
        else if (d.top[0])
        {
            snprintf(line, sizeof(line), "占最高:%s", d.top);
            u8g2Fonts.print(line);
        }
    }

    display.display(fullRefresh); // true=全刷消鬼影 false=局刷
    partialCnt = fullRefresh ? 0 : partialCnt + 1;
}

// ---------------------------------------------------------------- 主流程

void AppPcMonitor::setup()
{
    if (!WiFi.isConnected())
        hal.autoConnectWiFi(false); // 软连接：失败不弹配网界面
    if (!WiFi.isConnected())
    {
        GUI::msgbox("提示", "WiFi 未连接。\n先到 网络/WiFi 设置里联网，再进本应用。");
        appManager.goBack();
        return;
    }

    WiFiUDP udp;
    udp.begin(PCM_PORT);
    WiFiUDP udpTx;   // 诊断探针：时钟→电脑方向，每 5s 广播一次 :8124 信标
    udpTx.begin(0);
    strlcpy(ipStr, WiFi.localIP().toString().c_str(), sizeof(ipStr));
    Serial.printf("[PC监视] 监听 UDP :%d，本机IP=%s（电脑脚本默认广播，无需填IP）\n",
                  PCM_PORT, ipStr);

    bool exitApp = false;
    uint32_t lastDraw = 0;
    uint32_t startMs = millis();
    uint32_t lastBeat = 0, beatNo = 0;   // 诊断心跳
    bool rxHintShown = false;
    bool offlineShown = true; // 屏上当前是否处于"离线/无数据"态（首帧即此态）

    // 全字段置"无数据"(-1) 并立刻推一帧，屏幕不留进入本应用前的旧画面
    data = shown = PcData{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, "", "", false};
    drawPage(true);
    lastDraw = millis();
    while (!exitApp)
    {
        // 收包（非阻塞，可能一次有多包，循环清空）
        while (udp.parsePacket() > 0)
            parsePacket(udp);

        uint32_t nowMs = millis();
        bool nowOffline = !everRx || (nowMs - lastRx > PCM_TIMEOUT_MS);
        if (nowMs - lastDraw >= PCM_DRAW_MS && (dataChanged() || nowOffline != offlineShown))
        {
            // 全刷触发：①攒满 PCM_FULL_EVERY 次局刷周期消累积鬼影
            //           ②等待/离线↔在线状态切换（LOADING 页退场必须全刷，否则残影）
            bool full = partialCnt >= PCM_FULL_EVERY || (nowOffline != offlineShown);
            shown = data;
            drawPage(full);
            offlineShown = nowOffline;
            lastDraw = nowMs;
        }

        if (anyKey())
        {
            while (anyKey()) delay(20); // 等松手
            exitApp = true;
        }
        // 20 秒仍未收到任何包：串口打一次排障提示（多半是广播被拦/不在同一网段）
        if (!everRx && !rxHintShown && nowMs - startMs > 20000)
        {
            rxHintShown = true;
            Serial.printf("[PC监视] 20秒未收到任何包。请电脑上试单播: python pc_monitor.py %s\n", ipStr);
        }
        // ===== 诊断心跳：每 5s 串口打印 + 向网络发 :8124 信标 =====
        // 电脑端 zhenduan.bat 若收到信标 = "时钟→电脑" 方向通；
        // rawRx 是否在涨 = "电脑→时钟" 方向包到没到网卡。两向独立取证。
        if (nowMs - lastBeat >= 5000)
        {
            lastBeat = nowMs;
            beatNo++;
            Serial.printf("[PC监视][HB%u] rssi=%d rawRx=%u rx=%u 距上次包=%lums src=%s\n",
                          beatNo, WiFi.RSSI(), (unsigned long)rawRxCount,
                          (unsigned long)rxCount,
                          (unsigned long)(everRx ? nowMs - lastRx : 999999), lastSrc);
            IPAddress dst;
            if (!dst.fromString(lastSrc)) dst = IPAddress(255, 255, 255, 255);
            udpTx.beginPacket(dst, 8124);
            udpTx.printf("LICHB %u rssi=%d rawRx=%lu ip=%s", beatNo, WiFi.RSSI(),
                         (unsigned long)rawRxCount, ipStr);
            udpTx.endPacket();
        }
        if (!WiFi.isConnected())
        {
            GUI::msgbox("提示", "WiFi 已断开，退出 PC 监视");
            exitApp = true;
        }
        delay(50);
    }

    udp.stop();
    udpTx.stop();
    WiFi.disconnect();
    appManager.goBack();
}
