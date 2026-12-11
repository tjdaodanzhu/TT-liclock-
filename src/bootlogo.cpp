// ============================================================================
//  bootlogo.cpp —— 从 LittleFS /boot.lbm 加载并显示开机图片
//  格式说明见 include/bootlogo.h
// ============================================================================
#include <A_Config.h>
#include <bootlogo.h>

#define BOOTLOGO_PATH "/boot.lbm"

// 读文件头并分配位图缓冲区（调用方负责 free）
static bool bootlogo_read(uint16_t *w, uint16_t *h, uint8_t **data)
{
    if (!LittleFS.exists(BOOTLOGO_PATH))
        return false;

    File f = LittleFS.open(BOOTLOGO_PATH, "r");
    if (!f)
        return false;

    uint16_t ww = 0, hh = 0;
    if (f.read((uint8_t *)&ww, 2) != 2 || f.read((uint8_t *)&hh, 2) != 2)
    {
        f.close();
        return false;
    }
    if (ww == 0 || hh == 0 || ww > SCREEN_WIDTH || hh > SCREEN_HEIGHT)
    {
        Serial.printf("[开机图] 尺寸不支持: %ux%u\n", ww, hh);
        f.close();
        return false;
    }

    size_t stride = (ww + 7) / 8;
    size_t sz = stride * hh;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf)
    {
        f.close();
        return false;
    }
    if (f.read(buf, sz) != sz)
    {
        Serial.println("[开机图] 文件长度不足，忽略");
        free(buf);
        f.close();
        return false;
    }
    f.close();
    *w = ww;
    *h = hh;
    *data = buf;
    return true;
}

bool bootlogo_draw()
{
    uint16_t w = 0, h = 0;
    uint8_t *buf = NULL;
    if (!bootlogo_read(&w, &h, &buf))
        return false;
    display.drawXBitmap((SCREEN_WIDTH - w) / 2, (SCREEN_HEIGHT - h) / 2, buf, w, h, GxEPD_BLACK);
    free(buf);
    return true;
}

bool bootlogo_show(uint16_t holdMs)
{
    if (!bootlogo_draw())
        return false;
    display.display(false); // 开机图用全刷，保证干净
    if (holdMs)
        delay(holdMs);
    return true;
}
