// ============================================================================
//  4.2寸裸屏点屏自检（-D EPD_SELFTEST 启用，见 platformio.ini 的 hw30_420* 系环境）
//
//  背景：4.2寸屏（背面丝印 YMS400300-042CAB-B-W?/B-R?，贴纸残缺）控制器型号与
//  黑白/三色均未确定。把 5 个驱动候选按 platformio.ini 注释顺序逐个烧录，哪个
//  能让屏画出整幅测试图哪个就是对的。驱动类不匹配最坏只是 Busy Timeout/无显示，
//  不会伤屏。
//
//  判据（串口 115200 + 看屏）：
//    串口连续 "Busy Timeout!"、屏无变化      → 驱动不对，烧下一个候选 env
//    屏出整幅测试图，串口 [SELFTEST] 全刷耗时
//    黑白 ≈1.5~3s / 三色 ≈10~25s             → 命中，记住 env 名
//
//  自检图内容：四边双边框 + 25px 刻度尺(每100px加长) + 中心十字 + 四角实心块 +
//  25%/50%/75% 三种密度网点块（验极性反相与 4bit 错位）+ 驱动类名/分辨率文本；
//  三色环境额外画红色块与红字（验红通道）。
//
//  运行时机：hal.init() 之后（串口/屏探针/display.init 均已完成）。画完永久驻留：
//  不联网、不进 App、不深睡，可安心挂着串口观察。
//  驱动命中后：删掉该 env 的 "-D EPD_SELFTEST" 行即得日常固件（UI 按 296x128
//  版面绘制，在 400x300 上会被裁边，4.2 版面重排属后续任务）。
// ============================================================================
#if defined(EPD_SELFTEST)
#include <A_Config.h>

#define ST_STR2(x) #x
#define ST_STR(x) ST_STR2(x)

// 当前环境是否三色（GxEPD2_3C 包装，红色=GxEPD_RED）
#if defined(EPD_PANEL_290C) || defined(EPD_PANEL_420C) || defined(EPD_PANEL_420C_Z21)
#define ST_IS_3C 1
#else
#define ST_IS_3C 0
#endif

static void stCenterText(uint16_t W, int16_t y, const String &s)
{
    int16_t w = u8g2Fonts.getUTF8Width(s.c_str());
    if (w < 0)
        w = 0;
    int16_t x = (W - w) / 2;
    if (x < 2)
        x = 2;
    u8g2Fonts.setCursor(x, y);
    u8g2Fonts.print(s);
}

// mode: 0≈25%黑 1≈50%棋盘 2≈75%黑（黑白反相或 nibble 错位时图案会明显异常）
static void stDotBlock(uint16_t x0, uint16_t y0, uint16_t s, uint8_t mode)
{
    for (uint16_t j = 0; j < s; j++)
        for (uint16_t i = 0; i < s; i++)
        {
            bool on;
            if (mode == 0)
                on = ((i >> 1) & 1) && ((j >> 1) & 1);
            else if (mode == 1)
                on = (((i >> 1) + (j >> 1)) & 1) != 0;
            else
                on = !(((i >> 2) & 1) && ((j >> 2) & 1));
            if (on)
                display.drawPixel(x0 + i, y0 + j, GxEPD_BLACK);
        }
}

void epd_selftest()
{
    display.setFullWindow();
    display.setRotation(0); // 屏原生横屏（4.2寸 = 400x300），无视 hal.init 按 prefs 设的 2.9 寸朝向
    const uint16_t W = display.width();
    const uint16_t H = display.height();
    Serial.printf("[SELFTEST] driver=%s  canvas=%ux%u  3C=%d\n",
                  ST_STR(EPD_PANEL_CLASS), W, H, ST_IS_3C);

    display.fillScreen(GxEPD_WHITE);

    // ---- 四边双边框 ----
    display.drawRect(0, 0, W, H, GxEPD_BLACK);
    display.drawRect(1, 1, W - 2, H - 2, GxEPD_BLACK);

    // ---- 周边刻度尺：每25px一道，每100px加长（看分辨率/扫描方向/错位） ----
    for (uint16_t x = 25; x < W - 2; x += 25)
    {
        const uint16_t len = (x % 100 == 0) ? 12 : 6;
        display.drawFastVLine(x, 2, len, GxEPD_BLACK);
        display.drawFastVLine(x, H - 1 - len, len, GxEPD_BLACK);
    }
    for (uint16_t y = 25; y < H - 2; y += 25)
    {
        const uint16_t len = (y % 100 == 0) ? 12 : 6;
        display.drawFastHLine(2, y, len, GxEPD_BLACK);
        display.drawFastHLine(W - 1 - len, y, len, GxEPD_BLACK);
    }

    // ---- 中心十字（横线=水平中线；竖线只走上半，给下方灰阶块/红块让位） ----
    display.drawFastHLine(34, H / 2, W - 68, GxEPD_BLACK);
    display.drawFastVLine(W / 2, 68, H / 2 - 68, GxEPD_BLACK);

    // ---- 四角实心块（看四角对位与扫描原点） ----
    const uint16_t B = 24;
    display.fillRect(3, 3, B, B, GxEPD_BLACK);
    display.fillRect(W - B - 3, 3, B, B, GxEPD_BLACK);
    display.fillRect(3, H - B - 3, B, B, GxEPD_BLACK);
    display.fillRect(W - B - 3, H - B - 3, B, B, GxEPD_BLACK);

    // ---- 三种密度网点块（反相/错位判据） ----
    const uint16_t s = 44;
    const uint16_t gap = 24;
    const uint16_t bx = (W - (s * 3 + gap * 2)) / 2;
    const uint16_t by = H / 2 + 16;
    stDotBlock(bx, by, s, 0);
    stDotBlock(bx + s + gap, by, s, 1);
    stDotBlock(bx + (s + gap) * 2, by, s, 2);

    // ---- 文本（后画保证不被图案盖掉） ----
    stCenterText(W, 30, String("SELFTEST ") + W + "x" + H);
    stCenterText(W, 50, String(ST_STR(EPD_PANEL_CLASS)));
    stCenterText(W, H - 20, String("出图清晰无错位=驱动命中  串口另有全刷耗时"));

#if ST_IS_3C
    // 红通道验证：红块 + 红字（黑白包装环境不编入）
    display.fillRect(W / 2 - 60, by + s + 14, 120, 22, GxEPD_RED);
    u8g2Fonts.setForegroundColor(GxEPD_RED);
    stCenterText(W, by + s + 44, String("上方色块与本行文字应为红色(红通道)"));
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
#endif

    uint32_t t0 = millis();
    display.display(true); // 同步全刷（内部等 BUSY 走完才返回）
    uint32_t dt = millis() - t0;
    Serial.printf("[SELFTEST] 全刷完成 %lu ms（%.1f s）—— 屏上有整幅测试图=驱动命中\n",
                  dt, dt / 1000.0);
    Serial.println(F("[SELFTEST] 已驻留：不休眠/不进App/不联网。若屏无图+此前串口刷 Busy Timeout，烧下一个候选 env"));
    while (1)
        delay(1000);
}
#endif // EPD_SELFTEST
