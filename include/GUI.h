#pragma once

typedef struct
{
    const uint8_t *icon; // 12*12图标,XBM格式
    const char *title;   // 标题
} menu_item;

// 2026-11-02 移植自网友版：开关式选择菜单（select_menu 用）
// select=是否显示复选框；key=nvs 键名，传 nullptr 时自动用 sha256(title) 前15字符
typedef struct
{
    bool select;   // 是否显示复选框
    const char *title;   // 标题
    const char *key;
} menu_select;

namespace GUI
{
    extern int last_buffer_idx;
    bool waitLongPress(int btn); // 检查长按，如果是长按则返回true
    void autoIndentDraw(const char *str, int max_x, int start_x = 2);
    void drawWindowsWithTitle(const char *title = NULL, int16_t x = 0, int16_t y = 0, int16_t w = 296, int16_t h = 128);
    void msgbox(const char *title, const char *msg, uint32_t timeout_ms = 0); // timeout_ms>0 时超时自动关闭，防止按键异常导致永久卡死
    bool msgbox_yn(const char *title, const char *msg, const char *yes = NULL, const char *no = NULL, uint32_t timeout_ms = 0); // timeout_ms>0 超时自动取消（返回false），同 msgbox 防卡死设计
    int msgbox_number(const char *title, uint16_t digits, int pre_value); // 注意digits，1表示一位，2表示两位，程序中减一
    int msgbox_time(const char *title, int pre_value);
    int menu(const char *title, const menu_item options[], int16_t ico_w = 8, int16_t ico_h = 8);
    int select_menu(const char *title, const menu_select options[], int default_selected = 0); // 2026-11-02 移植自网友版
    void drawLBM(int16_t x, int16_t y,const char *filename, uint16_t color);
    // fileManager.cpp
    const char *fileDialog(const char *title, bool isApp = false, const char *endsWidth = NULL);
} // namespace GUI
