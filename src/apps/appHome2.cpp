// ============================================================================
//  appHome2.cpp —— 精美时钟2 v3（用户实拍模板 1:1 复刻 + 两轮实机反馈）
//
//  与 appHome（精美时钟 v3）并存的第二种首页风格，在
//  设置 -> 其它设置 -> 主屏幕应用选择 里选"精美时钟2"后生效（写入 boot 偏好）。
//
//  v2 四点调整（2026-11-04 实机反馈）：
//   1) 卡片框改"开口式"：从屏幕左上/右上角顶点起画，屏幕左右外缘的竖线不画
//   2) "周X"药丸右缘贴左卡内竖线、"MM-DD"药丸左缘贴右卡内竖线；
//      电量徽标贴屏幕左缘 x0、年份徽标贴屏幕右缘 x295
//   3) 中央时间 3D 效果：8邻域±1 描边 + 右下(4,4) 投影 + 白芯镂空
//   4) 底部进度条 = 电池百分比（USB 供电=满格；0%=空框）
//
//  v3 两点调整（2026-11-04 第二轮实机反馈）：
//   A) 圆角弧原逐点画法在切点处 dx 跳变留斜向缺口（"框线不连贯"），改扫描带
//      填充：dy=0..8 逐行填 [内弧r7..外弧r8] x 线段，每行水平连续、行间重叠，
//      横线-弧-竖线全程 4-邻接连通（validator 逐像素断言）
//  v5（同日）：字体整体更换为用户自选"爱点风雅黑"（home2_fonts.h，
//  case_adapt/ttf2u8g2.py 编译成 u8g2 格式并逐像素对拍自验）：
//  中央时间=等宽数字步进39 墨迹顶42..44；卡片=CARD_A/CARD_B 双档降档；
//  3D 描边+投影+白芯与挤出算法不变。版权：个人烧录自用，分发需查授权。
//
//   B) 中央时间上下两行（HH/MM），字形横向挤出 T_FAT=2px
//      （字模 x、x+1、x+2 三幅叠画：竖笔+2px、字宽+2px），数字间 T_GAP=12px
//      字距（v4 反馈加大两倍）；描边/投影/白芯对挤出后的字形做，立体感不变。
//      时/分两行共用同一 pos/rxi 公式，改 T_GAP 一处两行同步生效。
//      爱点体数字步进恒39、墨迹包络 [基线-44..基线]，度量表 FDX/FDW 在
//      home2_fonts.h（生成器与字库同源自验）。基线 B1=47/B2=97：上行墨迹 y3..47
//      （投影至52）、下行 y54..97（描边+投影至102），互不叠压、不碰框。
//      x0 使 [首字墨迹左..末字挤出右缘+阴影4] 在 x148 居中并夹紧
//      [76, 215]，外描边/阴影均不碰两侧卡片竖线。
//
//  版式（296x128，case_adapt/pretty_home3.py 三态栅格化零碰撞断言）：
//   左卡片 x0..74 ：温度计图标 | 室内温度 爱点体 CARD_A 纯黑大数字(>59 降档
//                   CARD_B，基线58，中心 x36) | 药丸 y68..83 | 电量徽标 y86..100
//   右卡片 x221..295：水滴图标 | 室内湿度(中心 x259) | 药丸 | 年份徽标
//   中央   x75..220 ：上下两行 爱点体 挤出立体时间（基线47/97）
//   底部   y110..113：电量进度条；节气⇄生日倒计时文字基线126（空则不画；
//                   交替规则同月历，计算见 include/birthday.h）
//
//  本库注意：setFontMode(1)=透明、setFont 会把模式复位为 0，setFont 后须重设；
//  getUTF8Width=墨迹宽、print 光标推进=Σdelta，排字定位一律用 u8Adv2Width。
//  省电与门控同 appHome：每分钟深睡唤醒重绘一帧，局刷/全刷按全局计数。
// ============================================================================
#include "AppManager.h"
#include <home_render.h>
#include <solarterms.h>
#include <birthday.h>
#include <math.h>
// ---- 字体集切换（两套头文件内部符号同名，二选一包含）----
//   1 = 爱点风雅黑（home2_fonts.h）    2 = Black Ops One（home2_fonts_bop.h）
//   也可在 platformio.ini 用 build_flags = -DHOME2_FONT_SET=1 覆盖
#ifndef HOME2_FONT_SET
#define HOME2_FONT_SET 2
#endif
#if HOME2_FONT_SET == 2
#include "home2_fonts_bop.h"  // Black Ops One 三字体+度量表（ttf2u8g2.py 生成）
#else
#include "home2_fonts.h"      // 爱点风雅黑 三字体+度量表（ttf2u8g2.py 生成）
#endif

extern const char *dayOfWeek[];

// 底栏"节气/生日"交替标志（RTC 内存，深睡保留；每次全刷后翻转，
// 判决与文案计算见 include/birthday.h）
RTC_DATA_ATTR static bool home2ShowBday = false;

// 应用列表 32x32 图标（开口双卡片+中央上下两行时间 剪影）
static const uint8_t home2_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe,
    0x0f, 0xf0, 0x7f, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08,
    0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0xe8, 0x17,
    0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0xe8, 0x17, 0x00,
    0x00, 0xe8, 0x17, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00,
    0x08, 0x10, 0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0xe8,
    0x17, 0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0xe8, 0x17, 0x00, 0x00, 0x08, 0x10,
    0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00, 0x00, 0x08, 0x10, 0x00,
    0x00, 0x08, 0x10, 0x00, 0xfe, 0x0f, 0xf0, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// 温度计 16x28 / 水滴 17x24 / 闪电 8x9（pretty_home3.py 矢量绘制导出，LSB=左）
static const uint8_t ic_thermo_bits[] = {
    0xc0, 0x03, 0x20, 0x04, 0x20, 0x04, 0x20, 0x04, 0x20, 0x04, 0x20, 0x04, 0x20,
    0x04, 0xa0, 0x05, 0xa0, 0x05, 0xa0, 0x05, 0xa0, 0x05, 0xa0, 0x05, 0xa0, 0x05,
    0xa0, 0x05, 0xe0, 0x07, 0xf8, 0x0f, 0xfc, 0x1f, 0xbe, 0x3d, 0xce, 0x39, 0xe7,
    0x73, 0xf7, 0x77, 0xf7, 0x77, 0xf7, 0x77, 0xe7, 0x73, 0xce, 0x39, 0x1e, 0x3c,
    0xfc, 0x1f, 0xf8, 0x0f};
static const uint8_t ic_drop_bits[] = {
    0x00, 0x01, 0x00, 0x80, 0x03, 0x00, 0xc0, 0x07, 0x00, 0xe0, 0x0f, 0x00, 0xf0,
    0x1f, 0x00, 0xf0, 0x1f, 0x00, 0xf8, 0x3f, 0x00, 0xfc, 0x7f, 0x00, 0xfe, 0xff,
    0x00, 0xff, 0xff, 0x01, 0xdc, 0x7f, 0x00, 0xec, 0x7f, 0x00, 0xee, 0xff, 0x00,
    0xee, 0xff, 0x00, 0xde, 0xff, 0x00, 0xfe, 0xff, 0x01, 0xfe, 0xff, 0x00, 0xfe,
    0xff, 0x00, 0xfe, 0xff, 0x00, 0xfc, 0x7f, 0x00, 0xfc, 0x7f, 0x00, 0xf8, 0x3f,
    0x00, 0xe0, 0x0f, 0x00, 0x00, 0x01, 0x00};
static const uint8_t ic_bolt_bits[] = {
    0x78, 0x3c, 0x1e, 0x3f, 0x78, 0x3c, 0x1e, 0x0f, 0x07};

// v5：中央大时间换"爱点风雅黑"定制字库（home2_fonts.h，ttf2u8g2.py 生成，
// 数字等宽步进 T_DADV=39、墨迹顶=基线-42..-44、底=基线，FDX/FDW 同头文件）。
#define T_GAP 12    // 行内两数字间额外字距（v4 加大两倍；新体更窄可再调大）
#define T_FAT 2     // 字形横向挤出像素（"宽一点胖一点"：竖笔+2、字宽+2）

// 版式几何（与 pretty_home3.py 常量一致）
#define CARD_L_XOUT 74        // 左卡内竖线 x73/74
#define CARD_R_XOUT 221       // 右卡内竖线 x221/222
#define CARD_YBOT 104
#define CL_CX 36              // 卡片内容中心
#define CR_CX 259
#define T_B1 47               // 上行 HH 基线（爱点体墨迹顶44：y3..47，投影+描边至 51）
#define T_B2 97               // 下行 MM 基线（墨迹 y53..97，投影+描边至 102，与上行留隙）

// 电量：返回百分比，USB 供电返回 -1（文字显示 USB、进度条满格）
static int battery2Pct(void)
{
    if (hal.USBPluggedIn)
        return -1;
    int mv = hal.VCC;
    int pct;
    if (mv <= 3400) pct = 0;
    else if (mv <= 3700) pct = (mv - 3400) / 12;
    else if (mv <= 3900) pct = 25 + (mv - 3700) * 2 / 5;
    else if (mv <= 4150) pct = 65 + (mv - 3900) * 35 / 250;
    else pct = 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

static void battery2Text(char *buf, size_t n)
{
    int pct = battery2Pct();
    if (pct < 0)
        snprintf(buf, n, "USB");
    else
        snprintf(buf, n, "%d%%", pct);
}

// 当前字体步进和（= print 后光标推进量，排字定位专用；墨迹判定才用 getUTF8Width）
static int u8Adv2Width(const char *s)
{
    int t = 0;
    for (const char *p = s; *p; p++)
        t += u8g2_GetGlyphWidth(&u8g2Fonts.u8g2, (uint8_t)*p);
    return t;
}

// ============ 开口卡片框：屏幕角起画，圆角扫描带填充（每行连续，无断点） ============
// 旧逐点弧（每 dy 一个像素点）在切点处 dx 跳变 4px 留斜向缺口 = 实机"框线不连贯"。
// 现逐行填 [内弧r7..外弧r8] 的 x 线段：每行水平连续、相邻行必有重叠像素，
// 横线-弧-竖线全程 4-邻接连通（validator 对每个框像素断言至少一个邻接框像素）。
static int isq2(int v)
{
    return v > 0 ? (int)(sqrtf((float)v) + 0.5f) : 0;
}
static void cornerBand(int cx, int cy, int sy, int side)
{
    for (int dy = 0; dy <= 8; dy++)
    {
        int xo = isq2(64 - dy * dy); // 外弧 r8
        int xi = isq2(49 - dy * dy); // 内弧 r7
        int y = cy + sy * dy;
        if (side > 0) // 弧在 x>=cx 半平面（左卡右侧圆角）
            for (int x = cx + xi; x <= cx + xo; x++)
                display.drawPixel(x, y, 0);
        else // 镜像（右卡左侧圆角）
            for (int x = cx - xo; x <= cx - xi; x++)
                display.drawPixel(x, y, 0);
    }
}
static void openCardL(void)
{
    display.drawFastHLine(0, 0, 67, 0);          // 上外线 y0  x0..66
    display.drawFastHLine(0, 1, 67, 0);          // 上内线
    display.drawFastHLine(0, CARD_YBOT, 67, 0);
    display.drawFastHLine(0, CARD_YBOT - 1, 67, 0);
    display.drawFastVLine(CARD_L_XOUT, 8, 89, 0);     // 右外竖线 y8..96
    display.drawFastVLine(CARD_L_XOUT - 1, 8, 89, 0); // 右内竖线
    cornerBand(66, 8, -1, +1);
    cornerBand(66, 96, +1, +1);
}
static void openCardR(void)
{
    display.drawFastHLine(229, 0, 67, 0);   // 上外线 x229..295
    display.drawFastHLine(229, 1, 67, 0);
    display.drawFastHLine(229, CARD_YBOT, 67, 0);
    display.drawFastHLine(229, CARD_YBOT - 1, 67, 0);
    display.drawFastVLine(CARD_R_XOUT, 8, 89, 0);     // 左外竖线
    display.drawFastVLine(CARD_R_XOUT + 1, 8, 89, 0); // 左内竖线
    cornerBand(229, 8, -1, -1);
    cornerBand(229, 96, +1, -1);
}

// ============ 中央上下两行时间：爱点体横向挤出 + 描边 + 右下投影 + 白芯 ============
static const int8_t sOff[8][2] = {
    {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};

// 画一行（两位数字）：字形在 x、x+1..x+T_FAT 叠画成"挤出胖体"，再对整体做
// 8邻域±1 描边 + 右下(4,4) 投影（投影自身也描边）+ 白芯镂空。
// 黑=所有(挤出份×17偏移)绘制叠加；白芯=T_FAT+1 份原色白绘制，与 validator 同法。
// v6 列对齐：两行不再各自居中（"1"墨迹宽30 vs "4"宽44，逐行居中会导致
// 上下行左缘错位）。改为两行共用固定"墨迹左缘"列位 XL1/XL2，字形原点=
// 列位-FDX[数字]，十位对十位、个位对个位必然对齐。XL1 按字体组典型墨宽
// (min+max)/2 整体居中于 x148，两字体组（BOP/爱点）通用。
static void drawTimeRow(int d0, int d1, int base)
{
    int mn = FDW[0], mx = FDW[0];
    for (int i = 1; i < 10; i++)
    {
        if (FDW[i] < mn) mn = FDW[i];
        if (FDW[i] > mx) mx = FDW[i];
    }
    int xl1 = 148 - (T_DADV + T_GAP + (mn + mx) / 2 + T_FAT + 4) / 2; // 十位列墨迹左缘
    int xl2 = xl1 + T_DADV + T_GAP;                                    // 个位列墨迹左缘
    // 保险夹：最宽字也不碰两侧卡片竖线（描边±1+投影4）
    if (xl2 + mx + T_FAT + 5 > 220)
        xl2 = 220 - mx - T_FAT - 5;
    if (xl1 < 76)
        xl1 = 76;
    int pos[2] = {xl1 - FDX[d0], xl2 - FDX[d1]}; // 字模绘制原点（含各自左轴承修正）
    char ch[2] = {(char)('0' + d0), (char)('0' + d1)};

    u8g2Fonts.setFont(home2_font_time);
    u8g2Fonts.setFontMode(1); // setFont 会复位为 0，必须重设：1=透明
    u8g2Fonts.setForegroundColor(0);
    for (int f = 0; f <= T_FAT; f++)
        for (int pass = 0; pass < 17; pass++)
        {
            int ox, oy;
            if (pass < 8)
            {
                ox = sOff[pass][0];
                oy = sOff[pass][1];
            }
            else if (pass == 8)
            {
                ox = 4;
                oy = 4;
            }
            else
            {
                ox = 4 + sOff[pass - 9][0];
                oy = 4 + sOff[pass - 9][1];
            }
            ox += f; // 横向挤出
            for (int i = 0; i < 2; i++)
            {
                u8g2Fonts.setCursor(pos[i] + ox, base + oy);
                u8g2Fonts.print(ch[i]);
            }
        }
    u8g2Fonts.setForegroundColor(1); // 白芯盖出镂空立体效果
    for (int f = 0; f <= T_FAT; f++)
        for (int i = 0; i < 2; i++)
        {
            u8g2Fonts.setCursor(pos[i] + f, base);
            u8g2Fonts.print(ch[i]);
        }
    u8g2Fonts.setForegroundColor(0);
}

// 卡片大数字：爱点风雅黑 CARD_A（纯黑），步进和>59 降档 CARD_B（"100.0" 等 5 字极端值）
static void drawCardNum(const char *s, int cx, int base)
{
    u8g2Fonts.setFont(home2_font_cardA);
    int adv = u8Adv2Width(s);
    if (adv > 59)
    {
        u8g2Fonts.setFont(home2_font_cardB);
        adv = u8Adv2Width(s);
    }
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(0);
    u8g2Fonts.setCursor(cx - adv / 2, base);
    u8g2Fonts.print(s);
}

// 圆角药丸（1px 描边 + wqy12 黑字，y68..83）；px=左边缘
static void drawPillAt(const char *s, int px)
{
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    int tw = u8g2Fonts.getUTF8Width(s);
    int pw = tw + 10;
    display.drawRoundRect(px, 68, pw, 16, 4, 0);
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(0);
    u8g2Fonts.setCursor(px + 5, 80);
    u8g2Fonts.print(s);
}
// 左卡药丸：右缘贴 x71（内竖线 73 前留 1px）
static void drawPillR(const char *s)
{
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    int pw = u8g2Fonts.getUTF8Width(s) + 10;
    drawPillAt(s, 72 - pw);
}
// 右卡药丸：左缘起 x224（内竖线 222 后留 1px）
static void drawPillL(const char *s) { drawPillAt(s, 224); }

// 黑底白字徽标（y86..100），x=左缘；withBolt=true 左侧 8x9 白闪电
static void drawBadgeAt(const char *s, int x, bool withBolt)
{
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    int tw = u8g2Fonts.getUTF8Width(s);
    int bw = tw + (withBolt ? 22 : 10);
    display.fillRoundRect(x, 86, bw, 15, 3, 0);
    if (withBolt)
        display.drawXBitmap(x + 2, 88, ic_bolt_bits, 8, 9, 1); // 白闪电
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(1); // 黑底白字必须透明模式+前景白
    u8g2Fonts.setCursor(x + (withBolt ? 12 : 5), 97);
    u8g2Fonts.print(s);
    u8g2Fonts.setForegroundColor(0);
}

static void pretty2_render()
{
    display.clearScreen();
    u8g2Fonts.setFontMode(1);
    u8g2Fonts.setForegroundColor(0);
    u8g2Fonts.setBackgroundColor(1);

    // ======================== 开口卡片框 ========================
    openCardL();
    openCardR();

    // ======================== 图标 ========================
    display.drawXBitmap(CL_CX - 8, 6, ic_thermo_bits, 16, 28, 0);
    display.drawXBitmap(CR_CX - 8, 8, ic_drop_bits, 17, 24, 0);

    // ======================== 中央上下两行 3D 时间 ========================
    drawTimeRow(hal.timeinfo.tm_hour / 10, hal.timeinfo.tm_hour % 10, T_B1);
    drawTimeRow(hal.timeinfo.tm_min / 10, hal.timeinfo.tm_min % 10, T_B2);

    // ======================== 卡片数字（AHT20） ========================
    float inT = NAN, inH = NAN;
    char buf[24];
    if (peripherals.checkAvailable(PERIPHERALS_AHT20_BIT) == 0)
    {
        sensors_event_t hum_event, temp_event; // 本仓库 AHTX0 两参签名：getEvent(湿度, 温度)
        if (peripherals.aht.getEvent(&hum_event, &temp_event))
        {
            // 温度叠加用户校正偏移（设置->其它设置->温度校正，0.1℃单位存
            // pref "temoff"；AHT20 自发热+密闭壳通常偏高 1~3℃，未校正时为 0）
            inT = temp_event.temperature + hal.pref.getInt("temoff", 0) / 10.0f;
            inH = hum_event.relative_humidity;
        }
    }
    if (!isnan(inT))
        snprintf(buf, sizeof(buf), "%.1f", inT);
    else
        snprintf(buf, sizeof(buf), "--");
    drawCardNum(buf, CL_CX, 58);
    if (!isnan(inH))
        snprintf(buf, sizeof(buf), "%.1f", inH);
    else
        snprintf(buf, sizeof(buf), "--");
    drawCardNum(buf, CR_CX, 58);

    // ======================== 药丸：贴内侧竖线 ========================
    int wd = hal.timeinfo.tm_wday; // RTC 异常防越界
    if (wd < 0 || wd > 6)
        wd = 0;
    snprintf(buf, sizeof(buf), "周%s", dayOfWeek[wd]);
    drawPillR(buf);
    snprintf(buf, sizeof(buf), "%02d-%02d", hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday);
    drawPillL(buf);

    // ======================== 徽标：贴屏幕左右缘 ========================
    battery2Text(buf, sizeof(buf));
    drawBadgeAt(buf, 0, true);
    snprintf(buf, sizeof(buf), "%04d", hal.timeinfo.tm_year + 1900);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312); // 宽度量测必须在 wqy12 下
    drawBadgeAt(buf, 296 - (u8g2Fonts.getUTF8Width(buf) + 10), false);

    // ======================== 底部：电量进度条 + 节气文字 ========================
    display.drawRect(3, 110, 291, 4, 0);
    int pct = battery2Pct();
    int barpct = (pct < 0) ? 100 : pct; // USB=满格
    int fill = 289 * barpct / 100;
    if (barpct > 0 && fill < 2)
        fill = 2;
    if (fill > 0)
        display.fillRect(4, 111, fill, 2, 0);

    // 底栏居中行：节气倒计时 ⇄ 最近一人生日倒计时（2026-11-13 需求：凡显示
    // 节气倒计时的地方都交替）。规则同月历：每次全刷后翻转；未登记生日恒显
    // 节气；节气数据范围外恒显生日；谁都没有则留空。本行左右无同排元素
    // （徽标在 y86..100、进度条在 y110..113 之上），宽度预算给全宽 276px。
    char stBuf[32] = "";
    SolarTermCountdown st;
    const bool stOk = nextSolarTerm(hal.timeinfo.tm_year + 1900, hal.timeinfo.tm_mon + 1,
                                    hal.timeinfo.tm_mday, &st);
    if (stOk)
        solarTermCountdownText(st, stBuf, sizeof(stBuf));

    BdayItem bitems[5];
    const BdayItem *bWho = NULL;
    int bDays = -1;
    int nbday = bdayNearest(bitems, 5, hal.timeinfo.tm_year + 1900,
                            hal.timeinfo.tm_mon + 1, hal.timeinfo.tm_mday, &bWho, &bDays);
    const bool showBday = (bWho != NULL) && (!stOk || home2ShowBday);

    char midBuf[56] = "";
    if (showBday)
        bdayFitText(bWho->name, bDays, 276, midBuf, sizeof(midBuf));
    else if (stBuf[0])
        snprintf(midBuf, sizeof(midBuf), "%s", stBuf);
    if (midBuf[0])
    {
        u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
        u8g2Fonts.setFontMode(1);
        u8g2Fonts.setForegroundColor(0);
        u8g2Fonts.setCursor((296 - u8g2Fonts.getUTF8Width(midBuf)) / 2, 126);
        u8g2Fonts.print(midBuf);
    }
    Serial.printf("[生日][时钟2] 登记%d人 最近:%s(%d天) | 节气:%s(%d天) | 本次显示:%s\n",
                  nbday,
                  bWho ? bWho->name : "-", bDays,
                  stOk ? st.name : "-", stOk ? st.daysUntil : -1,
                  showBday ? "生日" : (stOk ? "节气" : "空"));

    // ==================== 刷新决策（与 appHome 同门控） ====================
    bool force_pre = force_full_update;
    int cnt_pre = part_refresh_count;
    bool want_full = (force_pre || cnt_pre >= epd_part_max);
    uint32_t t0 = millis();
    if (want_full)
    {
        display.display(false);
        force_full_update = false;
        part_refresh_count = 0;
        home2ShowBday = !home2ShowBday; // 需求 2026-11-13：每次全刷后，底栏"节气/生日"行切换
    }
    else
    {
        display.display(true);
        part_refresh_count++;
    }
    Serial.printf("[EPD] wake=%d force=%d cnt=%d/%d -> %s %lums\n",
                  (int)esp_sleep_get_wakeup_cause(), (int)force_pre, cnt_pre, epd_part_max,
                  want_full ? "FULL" : "PART", (unsigned long)(millis() - t0));
}

class AppHome2 : public AppBase
{
public:
    AppHome2()
    {
        name = "home2";
        title = "精美时钟2";
        description = "卡片式精美时钟：温湿度、3D 时间、节气/生日倒计时";
        image = home2_bits;
        wakeupIO[0] = PIN_BUTTONC;
        wakeupIO[1] = PIN_BUTTONL;
        wakeupIO[2] = PIN_BUTTONR;
        // exit/deepsleep 均不注册（同 appHome：exit 被深睡 fallback 误调是
        // "每分钟必全刷"的历史陷阱，见 2026-11-04 工作日志）
    }
    void setup();
};

static AppHome2 appHome2;

void AppHome2::setup()
{
    // 室内温湿度走 AHT20：load_append 不占用 peripherals_requested，
    // 传感器缺失时不会被 AppManager 隐藏；渲染端有 NaN 保护
    peripherals.load_append(PERIPHERALS_AHT20_BIT);

    pretty2_render();

    appManager.noDeepSleep = false;
    appManager.nextWakeup = 61 - hal.timeinfo.tm_sec; // 每分钟醒一次刷分钟位
}
