#include <A_Config.h>
#include <math.h> // sqrtf：人形图标肩部穹顶扫描线
#include "AppManager.h"
// =========================================================================
// appBilibili —— B站粉丝/消息显示器（2026-11-26 重写登录与显示）
//
// 旧版两处致命问题：
//  1) 登录走 passport.bilibili.com/qrcode/getLoginUrl|getLoginInfo 老接口，
//     B站已废弃：扫码后永远轮询不到 status:true → 180s 超时 continue 无限
//     重建二维码，用户观感即"卡死在二维码页"（本次事故日志一致）。
//     现改用现行 web 扫码接口：
//       generate: GET /x/passport-login/web/qrcode/generate → data.url/qrcode_key
//       poll:     GET /x/passport-login/web/qrcode/poll?qrcode_key=...
//                 data.code: 0 成功(Set-Cookie 带 SESSDATA/bili_jct/DedeUserID)
//                            86101 未扫码 / 86038 已扫码待确认 / 86090 已确认
//                            86105 过期
//  2) 登录期间 vTaskDelay 不喂 App 守护心跳（心跳只认 delay() 宏路径），
//     180s 轮询 > 120s 心跳超时 → 守护把 App 判死。现在等待全部走 delay()。
//
// 交互约定：登录页短按 L 随时退出；二维码 150s 有效，最多重建 2 轮；
// 状态/倒计时仅局刷右侧文字窗，二维码整页只在重建时全刷一次。
// =========================================================================
#define BILI_W 296
#define BILI_H 128
#define BILI_QR_LIFE_MS 150000UL // 单码有效期（官方 180s，留 30s 余量）
#define BILI_QR_ROUNDS 2         // 最多重建轮数
#define BILI_POLL_MS 2000        // 轮询间隔（官方建议 ≥2s）

class AppBilibili : public AppBase
{
private:
    /* data */
public:
    AppBilibili()
    {
        name = "bilibili";
        title = "B站粉丝";
        description = "B站粉丝/消息显示器：扫码登录，5分钟自动刷新";
        image = NULL;
    }
    void setup();
};
static AppBilibili app;

static String UID;
static String NICK; // 登录昵称：nav 验票响应 data.uname 顺路取（2026-11-26 数据页顶栏展示）
static DynamicJsonDocument doc(4096);
static String Response;
static String Cookies;
// 2026-11-30：B站 web 设备指纹 buvid3/buvid4（"一次失败后永久取不到码"的
// 服务端侧防御，详见 ensureBaseCookies 注释）。独立于登录票，全请求附带。
static String BaseCookies;

///////////////////////////////////////////////////////
// 从 cookie 串（KEY=VAL;KEY=VAL）中取 UID
static void updateUID()
{
    int i = Cookies.indexOf("DedeUserID=");
    if (i < 0)
    {
        UID = "";
        return;
    }
    i += 11;
    int semi = Cookies.indexOf(';', i);
    UID = (semi < 0) ? Cookies.substring(i) : Cookies.substring(i, semi);
}

static String HTTPGET(const char *url)
{
    HTTPClient http;
    String payload = "";
    for (uint8_t i = 0; i < 10; ++i)
    {
        if (WiFi.status() != WL_CONNECTED)
            return "";
        if (http.begin(url))
        {
            http.addHeader("Content-Type", "application/x-www-form-urlencoded");
            http.addHeader("Referer", "https://www.bilibili.com");
            // 2026-11-30：默认 UA 是 "ESP32HTTPClient"，B站对"裸设备UA+无指纹
            // cookie"的 passport 请求做风控，命中后可疑名单会持续拒 generate
            // （本次"一次失败后永远获取二维码失败"的服务端侧嫌疑）。换浏览器
            // UA，并把登录票与 buvid 指纹合并带上。
            http.addHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
            String ck = Cookies;
            if (BaseCookies != "")
            {
                if (ck != "")
                    ck += ";";
                ck += BaseCookies;
            }
            if (ck != "")
                http.addHeader("Cookie", ck);
            if (http.GET() == HTTP_CODE_OK)
            {
                payload = http.getString();
                http.end();
                return payload;
            }
            http.end();
        }
        delay(100); // delay 宏路径 = 顺带喂 App 守护心跳（勿改回 vTaskDelay）
    }
    return payload;
}

// B站 web 端设备指纹：官方 web 登录页在请求二维码前先从 finger/spi 领
// buvid3/buvid4，随后所有 passport 请求都带着它。我们此前裸奔——一旦某次
// 异常重试被风控打上可疑标记，generate 会持续被拒（表现为"一次失败后永远
// 获取二维码失败"）。领一次用一轮开机，失败不阻塞（best-effort）。
static void ensureBaseCookies()
{
    if (BaseCookies != "")
        return;
    String body = HTTPGET("https://api.bilibili.com/x/frontend/finger/spi");
    if (body == "")
        return;
    ArduinoJson::deserializeJson(doc, body);
    if ((doc["code"] | -1) != 0)
        return;
    String b3 = doc["data"]["b_3"] | (const char *)"";
    String b4 = doc["data"]["b_4"] | (const char *)"";
    if (b3 == "")
        return;
    BaseCookies = "buvid3=" + b3;
    if (b4 != "")
        BaseCookies += ";buvid4=" + b4;
    Serial.printf("[B站] 设备指纹已领取 buvid3=%s...\n", b3.substring(0, 8).c_str());
}

static bool checkCookies()
{
    // 注意：/x/relation/followers 已上 wbi 签名风控（无签名返回 -403/-352），
    // 老固件年代可用、现在必挂 → 2026-11-26 换 /x/web-interface/nav 验票：
    // 无需 wbi，code==0 且 data.isLogin==true 即 Cookie 有效。
    if (UID == "")
        return false;
    Response = HTTPGET("https://api.bilibili.com/x/web-interface/nav");
    if (Response == "")
        return false;
    ArduinoJson::deserializeJson(doc, Response);
    bool ok = (doc["code"] == 0) && (doc["data"]["isLogin"] == true);
    if (ok && doc["data"]["uname"].is<const char *>())
        NICK = doc["data"]["uname"].as<String>();
    Serial.printf("[B站] nav 验票: code=%d isLogin=%s nick=%s\n",
                  (int)(doc["code"] | -1), doc["data"]["isLogin"].as<bool>() ? "true" : "false",
                  NICK.c_str());
    return ok;
}

/////////////////////////////////////////////////////////
// 1bpp 几何图标库（2026-11-26 方案A重绘）：全部用 GFX 基元拼绘，零图片资源
// 坐标均为包围盒左上角。fillArc 角度方向各版本实现不一，人形肩部 dome
// 用扫描线手画，行为完全确定。
static void bil_iconTV(int x, int y) // bilibili 小电视，24x20
{
    display.drawRoundRect(x, y + 5, 24, 15, 4, GxEPD_BLACK); // 机身
    display.drawLine(x + 8, y + 5, x + 4, y, GxEPD_BLACK);        // 左天线
    display.drawLine(x + 16, y + 5, x + 20, y, GxEPD_BLACK);      // 右天线
    display.fillRect(x + 8, y + 9, 2, 5, GxEPD_BLACK);       // 左眼
    display.fillRect(x + 14, y + 9, 2, 5, GxEPD_BLACK);      // 右眼
}
static void bil_iconPerson(int x, int y) // 人形，19x25
{
    display.fillCircle(x + 9, y + 6, 5, GxEPD_BLACK); // 头
    const int r = 9;                                  // 肩部半圆穹顶
    display.drawFastHLine(x + 9 - r, y + 24, 2 * r + 1, GxEPD_BLACK);
    for (int k = 1; k <= r; k++)
    {
        int hw = (int)sqrtf((float)(r * r - k * k));
        display.drawFastHLine(x + 9 - hw, y + 24 - k, 2 * hw + 1, GxEPD_BLACK);
    }
}
static void bil_iconHeart(int x, int y) // 点赞·心形，16x16
{
    display.fillCircle(x + 4, y + 4, 4, GxEPD_BLACK);
    display.fillCircle(x + 11, y + 4, 4, GxEPD_BLACK);
    display.fillTriangle(x, y + 6, x + 15, y + 6, x + 8, y + 15, GxEPD_BLACK);
}
static void bil_iconBubble(int x, int y) // 回复·气泡，16x18
{
    display.drawRoundRect(x, y, 16, 12, 4, GxEPD_BLACK);
    display.fillTriangle(x + 2, y + 11, x + 8, y + 11, x + 3, y + 17, GxEPD_BLACK);
    display.fillRect(x + 3, y + 5, 2, 2, GxEPD_BLACK);
    display.fillRect(x + 7, y + 5, 2, 2, GxEPD_BLACK);
    display.fillRect(x + 11, y + 5, 2, 2, GxEPD_BLACK);
}
static void bil_iconMail(int x, int y) // 私信·信封，16x14
{
    display.drawRect(x, y + 2, 16, 11, GxEPD_BLACK);
    display.drawLine(x, y + 2, x + 8, y + 8, GxEPD_BLACK);
    display.drawLine(x + 15, y + 2, x + 8, y + 8, GxEPD_BLACK);
}
// 数值紧凑化：-1（拉取失败）→ "--"；≥1万 → 取整万（"12万"/"138万"）。
// 不用 %.1f：实测胶囊内文字区仅 ~63px，"123.5万"=69px 会顶穿边框；
// 取整后最长 4 字模（≤30px+标签24+空格）恒装得下，百万级也不破版。
static void bil_vfmt(int v, char *out, size_t n)
{
    if (v < 0)
        snprintf(out, n, "--");
    else if (v >= 10000)
        snprintf(out, n, "%d万", v / 10000);
    else
        snprintf(out, n, "%d", v);
}
// 按像素宽截断 UTF-8（超宽加 ".."），须在目标 u8g2 字体下调用（昵称防溢出）
static String bil_fit(const String &s, int maxW)
{
    if ((int)u8g2Fonts.getUTF8Width(s.c_str()) <= maxW)
        return s;
    String out;
    int w = (int)u8g2Fonts.getUTF8Width("..");
    size_t i = 0;
    while (i < s.length())
    {
        unsigned char c = s[i];
        size_t step = 1;
        if ((c & 0xE0) == 0xC0) step = 2;
        else if ((c & 0xF0) == 0xE0) step = 3;
        else if ((c & 0xF8) == 0xF0) step = 4;
        String ch = s.substring(i, i + step);
        int cw = (int)u8g2Fonts.getUTF8Width(ch.c_str());
        if (w + cw > maxW)
            break;
        w += cw;
        out += ch;
        i += step;
    }
    return out + "..";
}

// 切换账号双闸门（2026-11-26 用户规格）：
//   闸门1 密码 = 连续短按中键 6 次（两次间隔 >1.5s 自动清零防误触，
//          12s 内未凑满 6 次 = 取消）；
//   闸门2 确认 = 密码通过后长按中键 ≥1 秒（短按L / 60s 无操作 = 取消）。
// 密码阶段不触碰任何凭据，取消/超时零副作用。局部刷对话框：
// push/pop 缓冲保留旧画面，退出时对话框区域一次局刷恢复数据页。
static bool bil_unlockAndConfirm()
{
    const int bx = 38, by = 28, bw = 220, bh = 72;
    char pbuf[24];
    bool result = false, pwOk = false;
    int cnt = 0;
    uint8_t lastIdx = display.current_buffer_idx;
    // 对话框期间摘掉 AppManager 全局长按（2026-11-26）：GOTOAPP 在 setup 前就
    // attachLocalEvent，OneButton 一直在后台 tick——不摘的话"长按中键1秒确认"
    // 会同时触发全局长按（回时钟），切完账号直接弹回时钟页。收尾处重新挂回。
    hal.detachAllButtonEvents();
    display.setFullWindow(); // 项目铁律：绘制不裁剪
    display.swapBuffer(2);
    display.copyBuffer(2, lastIdx); // 备份数据页画面
    display.fillRoundRect(bx, by, bw, bh, 5, GxEPD_WHITE);
    display.drawRoundRect(bx, by, bw, bh, 5, GxEPD_BLACK);
    display.drawFastHLine(bx, by + 14, bw, GxEPD_BLACK);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    {
        const char *t = "切换账号验证";
        u8g2Fonts.setCursor(bx + (bw - u8g2Fonts.getUTF8Width(t)) / 2, by + 12);
        u8g2Fonts.print(t);
    }
    u8g2Fonts.setCursor(bx + 8, by + 32);
    u8g2Fonts.print("密码：连续短按中键 6 次");
    u8g2Fonts.setCursor(bx + 8, by + 48);
    u8g2Fonts.print("间隔须小于1.5秒");
    snprintf(pbuf, sizeof(pbuf), "已输入 0/6（短按L退出）");
    u8g2Fonts.setCursor(bx + 8, by + 64);
    u8g2Fonts.print(pbuf);
    display.displayWindow(bx, by, bw, bh);
    // ---- 闸门1：密码 ----
    uint32_t tEnter = millis(), lastPress = 0;
    while (!pwOk && millis() - tEnter < 12000)
    {
        if (BTN_READ(PIN_BUTTONL) == 1)
            break;
        if (cnt > 0 && millis() - lastPress > 1500)
        {
            cnt = 0; // 间隔超时清零（防别人慢慢蹭满6次）
            display.fillRect(bx + 2, by + 52, bw - 4, 18, GxEPD_WHITE);
            u8g2Fonts.setCursor(bx + 8, by + 64);
            u8g2Fonts.print("间隔超时，重新计数");
            display.displayWindow(bx, by, bw, bh);
        }
        if (BTN_READ(PIN_BUTTONC) == 1)
        {
            delay(60); // 去抖
            if (BTN_READ(PIN_BUTTONC) == 1)
            {
                while (BTN_READ(PIN_BUTTONC) == 1)
                    delay(10); // 等松手（第6次也在此吃掉，不会溜进长按阶段）
                cnt++;
                lastPress = millis();
                snprintf(pbuf, sizeof(pbuf), "已输入 %d/6", cnt);
                display.fillRect(bx + 2, by + 52, bw - 4, 18, GxEPD_WHITE);
                u8g2Fonts.setCursor(bx + 8, by + 64);
                u8g2Fonts.print(pbuf);
                display.displayWindow(bx, by, bw, bh);
                if (cnt >= 6)
                    pwOk = true;
            }
        }
        delay(10);
    }
    if (pwOk)
    {
        // ---- 闸门2：长按中键确认 ----
        display.fillRect(bx + 2, by + 16, bw - 4, bh - 18, GxEPD_WHITE);
        u8g2Fonts.setCursor(bx + 8, by + 32);
        u8g2Fonts.print("密码正确");
        u8g2Fonts.setCursor(bx + 8, by + 48);
        u8g2Fonts.print("长按中键 1 秒确认切换");
        u8g2Fonts.setCursor(bx + 8, by + 64);
        u8g2Fonts.print("短按L或60秒不动 = 取消");
        display.displayWindow(bx, by, bw, bh);
        uint32_t tc = millis(), held = 0;
        while (millis() - tc < 60000)
        {
            if (BTN_READ(PIN_BUTTONL) == 1)
                break;
            if (BTN_READ(PIN_BUTTONC) == 1)
            {
                if (held == 0)
                    held = millis();
                else if (millis() - held >= 1000)
                {
                    result = true;
                    break;
                }
            }
            else
                held = 0;
            delay(10);
        }
    }
    display.swapBuffer(lastIdx); // 恢复数据页缓冲并一次局刷抹掉对话框
    display.displayWindow(bx, by, bw, bh);
    appManager.attachLocalEvent(); // 恢复全局长按（App内中键=回时钟 / L=返回）
    return result;
}

/////////////////////////////////////////////////////////
// 登录页绘制（296x128）：左二维码，右状态文字列
// 文字列 x 起点随二维码宽度自适应（v6 size41~v10 size57，scale=2）
#define BILI_QR_X 6
#define BILI_QR_SCALE 2
static int bil_textX(uint8_t qrSize)
{
    return BILI_QR_X + qrSize * BILI_QR_SCALE + 14;
}
static void bil_drawQR(QRCode &qr) // 本库 qrcode_getModule 收非 const 指针
{
    int y0 = (BILI_H - qr.size * BILI_QR_SCALE) / 2;
    for (uint8_t y = 0; y < qr.size; y++)
        for (uint8_t x = 0; x < qr.size; x++)
            display.fillRect(BILI_QR_X + BILI_QR_SCALE * x, y0 + BILI_QR_SCALE * y,
                             BILI_QR_SCALE, BILI_QR_SCALE,
                             qrcode_getModule(&qr, x, y) ? GxEPD_BLACK : GxEPD_WHITE);
}
static void bil_drawLines(const char *status, uint16_t left)
{
    int x = bil_textX(41); // 文字列位置按 v6 二维码固定，重建后整页重绘不受影响
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);
    bil_iconTV(x, 8); // 品牌行：小电视 + bilibili 扫码登录
    u8g2Fonts.setCursor(x + 30, 24);
    u8g2Fonts.print("bilibili 扫码登录");
    u8g2Fonts.setCursor(x, 46);
    u8g2Fonts.print("用B站App扫码");
    u8g2Fonts.setCursor(x, 72);
    u8g2Fonts.printf("状态：%s", status);
    u8g2Fonts.setCursor(x, 94);
    u8g2Fonts.printf("剩余 %us", left);
    u8g2Fonts.setCursor(x, 116);
    u8g2Fonts.print("短按L退出登录");
}
static void bil_drawLoginFull(QRCode &qr, const char *status, uint16_t left)
{
    display.setFullWindow(); // 项目铁律：整页绘制前复位窗口，防局刷窗口残留裁剪
    display.clearScreen();
    bil_drawQR(qr);
    bil_drawLines(status, left);
    display.display(true);
}
// 状态+倒计时局刷窗（只动右列中部，二维码不闪）
static void bil_drawStatusWin(const char *status, uint16_t left)
{
    int x = bil_textX(41);
    uint16_t w = BILI_W - x - 4;
    display.setFullWindow(); // 绘制不裁剪，仅局刷窗口由 displayWindow 决定
    display.fillRect(x, 60, w, 48, GxEPD_WHITE);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312); // msgbox 可能换过字体，局刷前钉死
    u8g2Fonts.setCursor(x, 72);
    u8g2Fonts.printf("状态：%s", status);
    u8g2Fonts.setCursor(x, 94);
    u8g2Fonts.printf("剩余 %us", left);
    display.displayWindow(x, 60, w, 48);
}

// 取票通道：本核心 HTTPClient 的 header(name) 同名只留最后一条（源码
// handleHeaderResponse 覆盖式写入，注释自认多值需改库），B站的 SESSDATA/
// bili_jct/DedeUserID 分三条 Set-Cookie 下发 → 必丢两条（实测 dc=0 sess=0）。
// 正解：挂内建 cookie jar（本核心 CookieJar = std::vector<Cookie>，
// handleHeaderResponse 对每条 Set-Cookie 全量入 jar），从 jar 按名取值。
static int httpGETWithCookies(const String &url, String &sess, String &jct, String &uidVal)
{
    HTTPClient http;
    if (!http.begin(url))
        return -1;
    CookieJar jar;
    http.setCookieJar(&jar);
    http.addHeader("Referer", "https://www.bilibili.com");
    http.addHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    if (BaseCookies != "")
        http.addHeader("Cookie", BaseCookies); // 登录票走 jar，指纹票单独带
    int code = http.GET();
    String body = (code == HTTP_CODE_OK) ? http.getString() : "";
    for (auto &c : jar) // 响应结束，jar 里是本次全部 Set-Cookie
    {
        if (c.name == "SESSDATA" && sess == "")
            sess = c.value;
        else if (c.name == "bili_jct" && jct == "")
            jct = c.value;
        else if (c.name == "DedeUserID" && uidVal == "")
            uidVal = c.value;
    }
    http.end();
    if (code != HTTP_CODE_OK)
        return -1;
    // data.code 在 body 里
    ArduinoJson::deserializeJson(doc, body);
    int dc = doc["data"]["code"] | -999;
    Serial.printf("[B站] poll: dc=%d sess=%d jct=%d uid=%d jar=%d\n",
                  dc, (int)sess.length(), (int)jct.length(), (int)uidVal.length(), (int)jar.size());
    return dc;
}

// 获取二维码：true=成功，url 为扫码内容，key 为轮询凭据
// 2026-11-30 加固"一次失败后永久获取二维码失败"（用户实测）：
//  a) 先领 buvid 指纹 + 浏览器 UA（HTTPGET 统一附带）→ 化解 passport 风控拉黑；
//  b) "WiFi 已连接但数据面死"的假连接 → 空响应时断开-重连-等IP 自愈一轮；
//  c) 失败打全诊断（WiFi 态/IP/heap），串口一眼分辨网络层 vs 服务端拒绝。
static bool qrGenerate(String &url, String &key)
{
    ensureBaseCookies();
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        String body = HTTPGET("https://passport.bilibili.com/x/passport-login/web/qrcode/generate");
        if (body != "")
        {
            ArduinoJson::deserializeJson(doc, body);
            if (doc["code"] == 0)
            {
                url = doc["data"]["url"].as<String>();
                key = doc["data"]["qrcode_key"].as<String>();
                if (url != "" && key != "")
                    return true;
            }
            else
            {
                Serial.print("[B站] generate 被拒: ");
                Serial.println(body); // 风控/限频的响应体原样出串口
            }
        }
        else
        {
            Serial.printf("[B站] generate 空响应 WiFi=%d IP=%s heap=%u\n",
                          (int)WiFi.status(), WiFi.localIP().toString().c_str(),
                          (unsigned)ESP.getFreeHeap());
        }
        if (attempt == 0)
        {
            if (WiFi.status() == WL_CONNECTED)
            {
                // 假连接自愈：重新挂网并等 IP 就绪（delay 宏路径=喂心跳）
                Serial.println("[B站] generate 失败，重连 WiFi 后重试");
                WiFi.disconnect();
                delay(300);
                WiFi.reconnect();
                uint32_t t0 = millis();
                while ((WiFi.status() != WL_CONNECTED || (uint32_t)WiFi.localIP() == 0) &&
                       millis() - t0 < 8000)
                    delay(100);
            }
            delay(2000); // 服务端限频场景留喘息
        }
    }
    return false;
}

// 登录主流程。返回 true=登录成功且 Cookie 已验证并存盘
static bool login()
{
    char statusBuf[48] = "等待扫码";
    for (int round = 0; round < BILI_QR_ROUNDS; ++round)
    {
        String url, key;
        if (!qrGenerate(url, key))
        {
            GUI::msgbox("错误", "获取二维码失败");
            return false;
        }
        // 生成码图：从 v6 起逐版尝试（库无自动版，超容返回 -1）
        QRCode qr;
        uint8_t qrData[qrcode_getBufferSize(10)];
        int8_t qrOk = -1;
        for (uint8_t v = 6; v <= 10 && qrOk != 0; ++v)
            qrOk = qrcode_initText(&qr, qrData, v, 0, url.c_str());
        if (qrOk != 0)
        {
            GUI::msgbox("错误", "二维码生成失败");
            return false;
        }
        strcpy(statusBuf, "等待扫码");
        bil_drawLoginFull(qr, statusBuf, BILI_QR_LIFE_MS / 1000);

        uint32_t start = millis();
        int httpFails = 0;
        bool expired = false;
        char lastDrawn[48] = "";
        uint32_t lastBucket = 0xFFFFFFFF;
        while (millis() - start < BILI_QR_LIFE_MS)
        {
            if (BTN_READ(PIN_BUTTONL) == 1)
            {
                Serial.println("[B站] 用户取消登录");
                return false;
            }
            // 轮询间隔：分片 delay（保心跳 + 及时响应取消）
            uint32_t t0 = millis();
            while (millis() - t0 < BILI_POLL_MS)
            {
                if (BTN_READ(PIN_BUTTONL) == 1)
                    return false;
                delay(50);
            }
            String sess, jct, uidVal;
            int dc = httpGETWithCookies("https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key=" + key,
                                        sess, jct, uidVal);
            const char *st = statusBuf;
            if (dc == -999 || dc == -1) // http/解析失败
            {
                st = "网络异常";
                if (++httpFails >= 5)
                {
                    GUI::msgbox("错误", "网络持续失败");
                    return false;
                }
            }
            else
            {
                httpFails = 0;
                switch (dc)
                {
                case 0: // 成功，cookies 应在本次响应头
                    if (sess == "" || uidVal == "")
                    {
                        // 兜底：部分端点成功票走 data.url 刷新响应下发，补拿一次
                        // （doc 此刻仍是 poll 响应，先取出 url 再发新请求）
                        String refresh = doc["data"]["url"].as<String>();
                        if (refresh != "")
                        {
                            Serial.println("[B站] poll 未带票，走 data.url 刷新补拿");
                            httpGETWithCookies(refresh, sess, jct, uidVal);
                        }
                    }
                    if (sess == "" || uidVal == "")
                    {
                        GUI::msgbox("失败", "未取到登录凭据");
                        return false;
                    }
                    Cookies = "DedeUserID=" + uidVal + ";SESSDATA=" + sess;
                    if (jct != "")
                        Cookies += ";bili_jct=" + jct;
                    updateUID();
                    if (checkCookies())
                    {
                        hal.pref.putString("cookies", Cookies);
                        GUI::msgbox("成功", "登录成功");
                        return true;
                    }
                    GUI::msgbox("失败", "Cookie 验证失败");
                    return false;
                case 86101:
                    st = "等待扫码";
                    break;
                case 86038:
                    st = "已扫码待确认";
                    break;
                case 86090:
                    st = "已确认 凭证中";
                    // 官方文档：确认后需访问响应携带的 data.url 触发刷新，
                    // 再下一轮 poll 才会返回 0 + Set-Cookie（web 页面即此行为）。
                    // doc 全局此刻仍是本次 poll 响应，直接取。
                    {
                        String refresh = doc["data"]["url"].as<String>();
                        if (refresh != "")
                            HTTPGET(refresh.c_str());
                    }
                    break;
                case 86105:
                    expired = true;
                    break;
                default:
                    st = "等待扫码";
                    break;
                }
            }
            if (expired)
                break;
            strcpy(statusBuf, st);
            // 状态变化必刷一次；倒计时每 10s 一档局刷，避免频繁闪屏
            uint32_t left = (BILI_QR_LIFE_MS - (millis() - start)) / 1000;
            uint32_t bucket = left / 10;
            if (strcmp(lastDrawn, statusBuf) != 0 || lastBucket != bucket)
            {
                strcpy(lastDrawn, statusBuf);
                lastBucket = bucket;
                bil_drawStatusWin(statusBuf, left);
            }
        }
        if (!expired)
            continue;
        Serial.printf("[B站] 第%d轮二维码超时，重建\n", round + 1);
        strcpy(statusBuf, "已过期 重建中");
        bil_drawStatusWin(statusBuf, 0);
    }
    GUI::msgbox("超时", "二维码多次过期，已退出");
    return false;
}

// 数据页：大字号粉丝数 + 点赞/回复/私信
static void updateInfo()
{
    display.setFullWindow();
    display.clearScreen();

    int like = -1, reply = -1, msg = -1, fans = -1;
    bool fansOK = false;

    Response = HTTPGET("https://api.bilibili.com/x/msgfeed/unread");
    if (Response != "")
    {
        ArduinoJson::deserializeJson(doc, Response);
        if (doc["code"] == 0)
        {
            like = doc["data"]["like"] | 0;
            reply = doc["data"]["reply"] | 0;
        }
    }
    Response = HTTPGET("https://api.vc.bilibili.com/session_svr/v1/session_svr/single_unread");
    if (Response != "")
    {
        ArduinoJson::deserializeJson(doc, Response);
        if (doc["code"] == 0)
            msg = (doc["data"]["unfollow_unread"] | 0) + (doc["data"]["follow_unread"] | 0);
    }
    Response = HTTPGET(("https://api.bilibili.com/x/relation/stat?jsonp=jsonp&vmid=" + UID).c_str());
    if (Response != "")
    {
        ArduinoJson::deserializeJson(doc, Response);
        if (doc["code"] == 0)
        {
            fans = doc["data"]["follower"] | 0;
            fansOK = true;
        }
    }

    // ================= 方案A「顶栏卡片式」重绘（2026-11-26）=================
    // 顶栏胶囊：小电视 + 登录昵称 | 更新时间
    // 中部：人形图标 + FreeSans18pt 超大粉丝数（上小标，右返回提示）
    // 底部三胶囊：心形点赞 | 气泡回复 | 信封私信
    display.setTextColor(GxEPD_BLACK);
    u8g2Fonts.setFont(u8g2_font_wqy12_t_gb2312);

    // ---- 顶栏（2,2,292,26 r6）：小电视 + 昵称 | 更新时间 ----
    display.drawRoundRect(2, 2, BILI_W - 4, 26, 6, GxEPD_BLACK);
    bil_iconTV(9, 5);
    char tbuf[24];
    // tm_hour 直接就是北京时间（hal.cpp setenv TZ=CST-8 + localtime_r），老代码
    // 的 (tm_hour+8)%24 是历史遗留，会多加 8 小时（实测 13:15 显示成 21:15）。
    snprintf(tbuf, sizeof(tbuf), "%02d:%02d 更新", hal.timeinfo.tm_hour, hal.timeinfo.tm_min);
    int tw = (int)u8g2Fonts.getUTF8Width(tbuf);
    String nick = (NICK != "") ? NICK : ("UID " + UID);
    nick = bil_fit(nick, BILI_W - 8 - tw - 8 - 40); // 昵称区=图标后~时间前
    u8g2Fonts.setCursor(40, 20);
    u8g2Fonts.print(nick);
    u8g2Fonts.setCursor(BILI_W - 8 - tw, 20);
    u8g2Fonts.print(tbuf);

    // ---- 中部（y30..94）：小标 + 人形 + 超大粉丝数；操作提示两行右对齐 ----
    u8g2Fonts.setCursor(38, 48);
    u8g2Fonts.print("粉丝 FOLLOWERS");
    // 两条提示分两行（2026-11-26 用户反馈挤一行太拥挤），右对齐落在数字
    // 右侧空白区（7 位大数最宽也仅画到 x≈169，右列 218+ 恒不重叠）。
    const char *hint1 = "中键6下换号";
    const char *hint2 = "长按L返回";
    u8g2Fonts.setCursor(BILI_W - 8 - (int)u8g2Fonts.getUTF8Width(hint1), 64);
    u8g2Fonts.print(hint1);
    u8g2Fonts.setCursor(BILI_W - 8 - (int)u8g2Fonts.getUTF8Width(hint2), 80);
    u8g2Fonts.print(hint2);
    bil_iconPerson(12, 60);
    display.setFont(&FreeSans18pt7b);
    display.setCursor(36, 85); // 基线92→85：原数字底沿距胶囊顶框仅4px贴脸，上移留11px
    if (fansOK)
        display.printf("%d", fans);
    else
        display.print("--");

    // ---- 底部三胶囊（y96，宽92，间距6）：点赞/回复/私信 ----
    static const char *chipLabel[3] = {"点赞", "回复", "私信"};
    int chipVal[3] = {like, reply, msg};
    for (int i = 0; i < 3; i++)
    {
        int cx = 4 + i * 98;
        display.drawRoundRect(cx, 96, 92, 27, 9, GxEPD_BLACK);
        if (i == 0)
            bil_iconHeart(cx + 7, 102);
        else if (i == 1)
            bil_iconBubble(cx + 7, 101);
        else
            bil_iconMail(cx + 7, 103);
        char vbuf[16];
        bil_vfmt(chipVal[i], vbuf, sizeof(vbuf));
        u8g2Fonts.setCursor(cx + 28, 114);
        u8g2Fonts.printf("%s %s", chipLabel[i], vbuf);
    }
    display.display();

    if (!fansOK)
        GUI::msgbox("错误", "获取粉丝数失败");
}

void AppBilibili::setup()
{
    Cookies = hal.pref.getString("cookies", "");
    updateUID();
    // 2026-11-26：软连接 + 10s 等背景重连，禁止弹配网页。
    // 旧代码走默认 force=true：5 分钟闹钟唤醒重启后重连偶发瞬时失败（射频
    // 校准/DHCP 迟滞），一次失败即弹"无法连接到WiFi"配网页——而配网页 60s
    // 超时期间 IDF 背景 auto-reconnect 通常已悄悄连成，App 又自行回到数据
    // 页（"没配网它自己回来了"）。全程都是瞬时失败的假象，不该劫持 UI。
    // 同 appPcMonitor"软连接：失败不弹配网界面"先例。
    hal.autoConnectWiFi(false);
    for (int i = 0; i < 20 && !WiFi.isConnected(); i++)
        delay(500); // 等 IDF 背景 auto-reconnect 收尾（delay 宏路径喂心跳）
    if (!WiFi.isConnected())
    {
        GUI::msgbox("提示", "WiFi连接失败，回时钟稍后再试");
        appManager.goBack();
        return;
    }
    if (UID == "" || checkCookies() == false)
    {
        if (login() == false)
        {
            WiFi.disconnect(true);
            appManager.goBack();
            return;
        }
    }
    appManager.nextWakeup = 300; // 先立闹钟再拉数据，失败也不至于走 powerOff 路径
    // 2026-11-26 切换账号：手动唤醒（按键/冷启动）在数据页画完后进入双闸门
    // 验证（密码=中键连续短按6下 + 长按中键1秒确认）；TIMER 后台刷新不驻留
    // （画完即睡，零额外耗电，墨水屏自锁保画面，按键唤醒后自然可交互）。
    const bool userWake = (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER);
    for (;;)
    {
        updateInfo();
        if (!userWake)
            break;
        // 双闸门（2026-11-26 用户规格）：密码=中键连续短按6下，再长按中键1秒
        // 确认；两关全在对话框内完成，密码通过前绝不触碰凭据/弹二维码。
        if (!bil_unlockAndConfirm())
            break; // 密码失败/L取消/超时：原票原画面，零副作用退出
        // 已过双闸门：备份旧票 → 清空 → 扫码；扫码阶段取消仍有回滚，原账号不丢
        String oldCookies = Cookies, oldNick = NICK;
        Cookies = "";
        UID = "";
        NICK = "";
        hal.pref.putString("cookies", "");
        if (!login())
        {
            if (oldCookies != "")
            {
                Cookies = oldCookies;
                NICK = oldNick;
                hal.pref.putString("cookies", oldCookies);
                updateUID();
                GUI::msgbox("已取消", "保留原账号");
                updateInfo();
            }
            break;
        }
        // login 成功：新票+昵称已就位（login 内 checkCookies 存 NVS），循环重画数据页
    }
    WiFi.disconnect();
}
