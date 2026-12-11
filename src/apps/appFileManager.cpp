// ============================================================================
//  appFileManager.cpp —— 文件管理器（移植自网友版 LiClock-self-use，2026-11-05，精简适配）
//
//  保留功能：浏览选文件(复用本仓库 GUI::fileDialog，返回 "/sd/..." / "/littlefs/..."
//  全路径) → 文件信息(大小+日期) / 打开(txt→电子书、buz→蜂鸣播放、lbm→单色图预览、
//  bin→16进制查看器) / 删除(文件、整目录) / 跨文件系统复制(TF↔LittleFS) / 存储空间统计。
//
//  与原版差异（对应本仓库缺失件，功能裁量如实说明）：
//   1) 去掉 新建/重命名 —— 依赖原版 GUI::englishInput 屏幕输入法，本仓库无此控件；
//   2) 去掉 MD5 显示、BMP/JPG 预览 —— 依赖 get_file_md5_char / drawBMP / TJpg，均缺；
//   3) "切换文件系统"与"返回"合并为"返回选择文件"（本仓库 fileDialog 每次自带文件系统选择）；
//   4) 16进制查看器去掉"跳转HEX偏移量"（缺 GUI::msgbox_hex），保留跳页/十进制偏移跳转；
//   5) set() 去掉（本仓库可见性由 buildAppList 集中查 nvs）；
//   6) hal.copy 本仓库无返回值，以"目标文件 size 与源一致"判成功；
//   7) 目录删除走 POSIX rm_rf（本仓库 LittleFS/SD 均已注册 VFS，全前缀路径直接可用）。
// ============================================================================
#include "AppManager.h"

#define FM_LINES_PER_PAGE 9                                 // hex 查看器每页行数
#define FM_BYTES_PER_LINE 8
#define FM_BYTES_PER_PAGE (FM_LINES_PER_PAGE * FM_BYTES_PER_LINE)

#define errorFM(fmt, ...) Serial.printf("[文件管理][ERR] " fmt "\n", ##__VA_ARGS__)

static const uint8_t wenjian_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfc, 0xff, 0x01, 0x00,
    0xfe, 0xff, 0x03, 0x00, 0x06, 0x00, 0xff, 0x3f, 0xfe, 0xff, 0xff, 0x7f,
    0xfe, 0xff, 0x01, 0x60, 0x06, 0x00, 0x00, 0x60, 0x06, 0x00, 0x00, 0x60,
    0x06, 0x00, 0x00, 0x60, 0x06, 0x00, 0x00, 0x60, 0x06, 0xff, 0xff, 0x60,
    0x86, 0xff, 0xff, 0x61, 0x86, 0x01, 0x80, 0x61, 0x86, 0x01, 0x80, 0x61,
    0x86, 0x01, 0x80, 0x61, 0x86, 0xf9, 0x8f, 0x61, 0x86, 0xf9, 0x9f, 0x61,
    0x86, 0x19, 0x98, 0x61, 0x86, 0x19, 0x98, 0x61, 0x86, 0x19, 0x98, 0x61,
    0x86, 0x19, 0x98, 0x61, 0xfe, 0xf9, 0x9f, 0x7f, 0xfc, 0xfd, 0xdf, 0x3f,
    0x80, 0x0f, 0xf8, 0x00, 0x00, 0x07, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static char fullPath[300];
static String fm_filename; // 当前选中文件全路径（带 /sd 或 /littlefs 前缀）

// "/sd/a/b" 去前缀 "/sd" → "/a/b"（原版同名函数）
static const char *remove_path_prefix(const char *path, const char *prefix)
{
    size_t prefix_len = strlen(prefix);
    if (strncmp(path, prefix, prefix_len) == 0)
        return path + prefix_len;
    return path;
}

class Appwenjian : public AppBase
{
private:
    void displayPage(File &file, int page);
    void openbin();

public:
    Appwenjian()
    {
        name = "wenjian";
        title = "文件管理";
        description = "文件管理器";
        image = wenjian_bits;
        peripherals_requested = PERIPHERALS_SD_BIT;
        _showInList = true;
    }
    int getFileSize(const char *filePath);           // 顺便填 only_filename/lastWriteTime
    const char *getFileName(const char *filePath);
    const char *combinePath(const char *directory, const char *fileName);
    const char *getDirectoryPath(const char *filePath); // new[]，调用方 free
    const char *get_houzhui(const char *filename);
    void openfile();
    void deleteEntry(bool isDir);
    void copyEntry(int used_kb, int total_kb);
    String only_filename;
    time_t lastWriteTime = 0;
    void setup();
};
static Appwenjian appWenjian;

/* ---------------- 16 进制查看器 ---------------- */
void Appwenjian::displayPage(File &file, int page)
{
    uint32_t startByte = page * FM_BYTES_PER_PAGE;
    uint32_t datOffset = startByte;
    int a = 0;
    bool eof = false;
    display.clearScreen();
    u8g2Fonts.setCursor(0, 10);
    file.seek(startByte);
    for (int line = 0; line < FM_LINES_PER_PAGE && !eof; line++)
    {
        u8g2Fonts.print(datOffset, HEX);
        datOffset += FM_BYTES_PER_LINE;
        u8g2Fonts.setCursor(62, u8g2Fonts.getCursorY());
        for (int byte = 0; byte < FM_BYTES_PER_LINE; byte++)
        {
            if (!file.available())
            {
                eof = true;
                break;
            }
            uint8_t data = file.read();
            if (data < 16)
                u8g2Fonts.printf("0%X", data);
            else
                u8g2Fonts.printf("%X", data);
            u8g2Fonts.setCursor(62 + 17 * (a + 1), u8g2Fonts.getCursorY());
            a++;
        }
        a = 0;
        u8g2Fonts.setCursor(0, u8g2Fonts.getCursorY() + 14);
    }
    display.display(true);
}

void Appwenjian::openbin()
{
    File file = hal.open(fm_filename.c_str());
    if (!file)
    {
        GUI::msgbox("提示", "无法打开文件");
        return;
    }
    int currentPage = 0;
    int totalPages = (file.size() + FM_BYTES_PER_PAGE - 1) / FM_BYTES_PER_PAGE;
    if (totalPages == 0)
        totalPages = 1;
    bool quit = false;
    displayPage(file, currentPage);
    unsigned long wait_time = millis();
    while (!quit)
    {
        if (BTN_READ(PIN_BUTTONR) == 1)
        {
            while (BTN_READ(PIN_BUTTONR) == 1)
                delay(20);
            if (currentPage < totalPages - 1)
                displayPage(file, ++currentPage);
            wait_time = millis();
        }
        if (BTN_READ(PIN_BUTTONL) == 1)
        {
            while (BTN_READ(PIN_BUTTONL) == 1)
                delay(20);
            if (currentPage > 0)
                displayPage(file, --currentPage);
            wait_time = millis();
        }
        if (BTN_READ(PIN_BUTTONC) == 1)
        {
            while (BTN_READ(PIN_BUTTONC) == 1)
                delay(20);
            static const menu_item appMenu_main[] = {
                {NULL, "< 继续查看"},
                {NULL, "退出阅读器"},
                {NULL, "跳转页"},
                {NULL, "跳转至偏移量"},
                {NULL, NULL},
            };
            char menuTitle[48];
            sprintf(menuTitle, "当前页：%d/%d", currentPage + 1, totalPages);
            int res = GUI::menu(menuTitle, appMenu_main);
            if (res == 1)
                quit = true;
            else if (res == 2 || res == 3)
            {
                int digits = 0;
                int limit = (res == 2) ? totalPages : (int)file.size();
                for (int t = limit; t > 0; t /= 10)
                    digits++;
                int v = GUI::msgbox_number(res == 2 ? "跳转页" : "跳转至偏移量", digits,
                                           res == 2 ? currentPage + 1 : currentPage * FM_BYTES_PER_PAGE);
                if (res == 2)
                {
                    if (v >= 1 && v <= totalPages)
                        currentPage = v - 1;
                }
                else
                {
                    if (v >= 0 && v < (int)file.size())
                        currentPage = v / FM_BYTES_PER_PAGE;
                }
                displayPage(file, currentPage);
            }
            wait_time = millis();
        }
        delay(50);
        if (millis() - wait_time > 30000)
            hal.wait_input();
    }
    file.close();
}

/* ---------------- 路径工具 ---------------- */
int Appwenjian::getFileSize(const char *filePath)
{
    File file = hal.open(filePath);
    if (!file)
    {
        errorFM("无法打开文件%s", filePath);
        return 0;
    }
    lastWriteTime = file.getLastWrite();
    int fileSize = file.size();
    file.close();
    String filenameOnly = String(getFileName(filePath));
    if (u8g2Fonts.getUTF8Width(filePath) > 200)
    {
        String shortPath = filenameOnly;
        if (u8g2Fonts.getUTF8Width(shortPath.c_str()) > 200)
            shortPath = shortPath.substring(0, 24) + "...";
        only_filename = shortPath;
    }
    else
        only_filename = String(filePath);
    return fileSize;
}

const char *Appwenjian::getFileName(const char *filePath)
{
    const char *lastSlash = strrchr(filePath, '/');
    return lastSlash ? lastSlash + 1 : filePath;
}

const char *Appwenjian::combinePath(const char *directory, const char *fileName)
{
    strcpy(fullPath, directory);
    if (directory[strlen(directory) - 1] != '/')
        strcat(fullPath, "/");
    strcat(fullPath, fileName);
    return fullPath;
}

const char *Appwenjian::getDirectoryPath(const char *filePath)
{
    const char *lastSlash = strrchr(filePath, '/');
    if (lastSlash != nullptr)
    {
        size_t dirLength = lastSlash - filePath;
        char *dirPath = new char[dirLength + 1];
        strncpy(dirPath, filePath, dirLength);
        dirPath[dirLength] = '\0';
        return dirPath;
    }
    return "";
}

const char *Appwenjian::get_houzhui(const char *filename)
{
    const char *dot = strrchr(filename, '.');
    if (!dot || dot == filename)
        return nullptr;
    return dot + 1;
}

/* ---------------- 打开：按后缀分派 ---------------- */
void Appwenjian::openfile()
{
    const char *houzhui = get_houzhui(fm_filename.c_str());
    if (houzhui && strcasecmp(houzhui, "txt") == 0)
    {
        hal.pref.putBytes(SETTINGS_PARAM_LAST_EBOOK, fm_filename.c_str(), strlen(fm_filename.c_str()));
        appManager.gotoApp("ebook");
    }
    else if (houzhui && strcasecmp(houzhui, "buz") == 0)
    {
        buzzer.playFile(fm_filename.c_str());
        display.display(false);
        while (BTN_READ(PIN_BUTTONL) == 0 && BTN_READ(PIN_BUTTONR) == 0 &&
               BTN_READ(PIN_BUTTONC) == 0 && buzzer.hasNote())
            delay(100);
        if (buzzer.hasNote())
            buzzer.forceStop();
        while (BTN_READ(PIN_BUTTONL) == 1 || BTN_READ(PIN_BUTTONR) == 1 || BTN_READ(PIN_BUTTONC) == 1)
            delay(20);
        GUI::msgbox("提示", "播放已停止");
    }
    else if (houzhui && strcasecmp(houzhui, "bin") == 0)
    {
        openbin();
    }
    else if (houzhui && strcasecmp(houzhui, "lbm") == 0)
    {
        FILE *fp = fopen(getRealPath(fm_filename.c_str()), "rb");
        if (!fp)
        {
            GUI::msgbox("提示", "无法打开文件");
            return;
        }
        uint16_t w = 0, h = 0;
        fread(&w, 2, 1, fp);
        fread(&h, 2, 1, fp);
        fclose(fp);
        display.fillScreen(GxEPD_WHITE);
        GUI::drawLBM((296 - w) / 2, (128 - h) / 2, fm_filename.c_str(), GxEPD_BLACK);
        display.display();
        hal.wait_input();
    }
    else
    {
        GUI::msgbox("提示", "该类型文件暂不支持在本机打开\n(bin=16进制 txt=电子书 buz=蜂鸣 lbm=图片)");
    }
}

/* ---------------- 删除 ---------------- */
void Appwenjian::deleteEntry(bool isDir)
{
    if (!isDir)
    {
        String warn = strncmp(fm_filename.c_str(), "/littlefs/System", 16) == 0
                          ? "当前位于System目录，请谨慎操作！\n确定删除该文件吗"
                          : "确定要删除该文件吗";
        if (!GUI::msgbox_yn("提示", warn.c_str()))
            return;
        if (hal.remove(fm_filename.c_str()))
        {
            char info[200];
            sprintf(info, "成功删除%s", fm_filename.c_str());
            GUI::msgbox("提示", info);
        }
        else
        {
            char info[200];
            sprintf(info, "无法删除%s", fm_filename.c_str());
            GUI::msgbox("提示", info);
        }
        return;
    }
    // 目录删除：目标=当前文件所在目录
    const char *dir = getDirectoryPath(fm_filename.c_str());
    String dirKeep = String(dir);
    if (dirKeep == "/" || dirKeep.length() < 5 || dirKeep.endsWith("/littlefs") || dirKeep.endsWith("/sd"))
    {
        delete[] dir;
        GUI::msgbox("提示", "不允许删除文件系统根目录");
        return;
    }
    char ask[220];
    sprintf(ask, "将删除整个目录及其中所有文件：\n%s\n不可恢复，确定继续吗", dirKeep.c_str());
    if (!GUI::msgbox_yn("警告", ask))
    {
        delete[] dir;
        return;
    }
    hal.rm_rf(dirKeep.c_str()); // 本仓库 LittleFS/SD 均已注册 VFS，全前缀路径可直接走 POSIX
    delete[] dir;
    GUI::msgbox("提示", "目录删除操作完成");
}

/* ---------------- 跨文件系统复制 ---------------- */
void Appwenjian::copyEntry(int used_kb, int total_kb)
{
    bool fromSD = strncmp(fm_filename.c_str(), "/sd/", 4) == 0;
    String rel = remove_path_prefix(fm_filename.c_str(), fromSD ? "/sd" : "/littlefs"); // "/a/b.bin"
    String targetPrefix = fromSD ? "/littlefs" : "/sd";
    String targetFull = targetPrefix + rel;

    if (fromSD)
    {
        int free_kb = total_kb - used_kb;
        File src = hal.open(fm_filename.c_str());
        if (!src)
        {
            errorFM("源文件无法打开");
            GUI::msgbox("提示", "源文件无法打开");
            return;
        }
        float filesize = (float)src.size() / 1024.0;
        if (filesize > free_kb)
        {
            src.close();
            GUI::msgbox("警告", "LittleFS 剩余空间不足，已取消复制!");
            return;
        }
        // 目标目录不存在则逐级创建
        String dir = rel.substring(0, rel.lastIndexOf('/'));
        dir = dir.substring(0, dir.lastIndexOf('/'));
        if (dir.length() && !LittleFS.exists(dir))
            LittleFS.mkdir(dir);
        File dst = LittleFS.open(targetFull.c_str(), "w");
        if (!dst)
        {
            src.close();
            GUI::msgbox("提示", "目标位置无法创建文件");
            return;
        }
        unsigned long begin = millis();
        hal.copy(dst, src);
        bool ok = (dst.size() == src.size());
        dst.close();
        src.close();
        if (!ok)
        {
            LittleFS.remove(rel.c_str());
            GUI::msgbox("提示", "复制失败!");
            return;
        }
        float usetime = (millis() - begin) / 1000.0;
        char buf[300];
        sprintf(buf, "TF→LittleFS 复制完成\n%s\n耗时:%.1fS 速度:%.2fKB/S", targetFull.c_str(), usetime,
                filesize / (usetime > 0.01 ? usetime : 0.01));
        GUI::msgbox("提示", buf);
    }
    else
    {
        peripherals.load_append(PERIPHERALS_SD_BIT);
        if (peripherals.checkAvailable(PERIPHERALS_SD_BIT) != 0)
        {
            GUI::msgbox("提示", "未检测到 TF 卡");
            return;
        }
        String dir = rel.substring(0, rel.lastIndexOf('/'));
        if (dir.length() && !SD.exists(dir))
            SD.mkdir(dir);
        File src = hal.open(fm_filename.c_str());
        File dst = SD.open(targetFull.substring(3).c_str(), "w"); // "/littlefs.." → LittleFS, "/sd/..." → SD 根相对
        if (!src || !dst)
        {
            if (src)
                src.close();
            if (dst)
                dst.close();
            GUI::msgbox("提示", "无法打开源或目标文件（TF卡就绪?）");
            return;
        }
        float filesize = (float)src.size() / 1024.0;
        unsigned long begin = millis();
        hal.copy(dst, src);
        bool ok = (dst.size() == src.size());
        dst.close();
        src.close();
        if (!ok)
        {
            SD.remove(targetFull.substring(3).c_str());
            GUI::msgbox("提示", "复制失败!");
            return;
        }
        float usetime = (millis() - begin) / 1000.0;
        char buf[300];
        sprintf(buf, "LittleFS→TF 复制完成\n%s\n耗时:%.1fS 速度:%.2fKB/S", targetFull.c_str(), usetime,
                filesize / (usetime > 0.01 ? usetime : 0.01));
        GUI::msgbox("提示", buf);
    }
}

/* ---------------- 主流程 ---------------- */
void Appwenjian::setup()
{
    int used = 0, total = 0, sizeBytes = 0;
    char char_buf[64]; // 空间信息，动态菜单项

pick_again:
    const char *picked = GUI::fileDialog("文件管理");
    if (picked == NULL)
        goto pick_again; // 原版同款：取消选择则回到选择页（退出走文件菜单里的"退出"）
    fm_filename = String(picked);

    total = LittleFS.totalBytes() / 1024;
    used = LittleFS.usedBytes() / 1024;
    sprintf(char_buf, "LittleFS:%d/%dkB", used, total);

file_info:
    sizeBytes = getFileSize(fm_filename.c_str());
    char info_buf[160];
    {
        struct tm *ft = localtime(&lastWriteTime);
        if (sizeBytes <= 1024)
            sprintf(info_buf, "%dB %d.%02d.%02d %02d:%02d", sizeBytes, ft->tm_year + 1900, ft->tm_mon + 1,
                    ft->tm_mday, ft->tm_hour, ft->tm_min);
        else if (sizeBytes <= 1048576)
            sprintf(info_buf, "%.1fKB %d.%02d.%02d %02d:%02d", (float)sizeBytes / 1024, ft->tm_year + 1900,
                    ft->tm_mon + 1, ft->tm_mday, ft->tm_hour, ft->tm_min);
        else
            sprintf(info_buf, "%.2fMB %d.%02d.%02d %02d:%02d", (float)sizeBytes / 1048576, ft->tm_year + 1900,
                    ft->tm_mon + 1, ft->tm_mday, ft->tm_hour, ft->tm_min);
    }

    while (1)
    {
        const menu_item appMenu_main[] = {
            {NULL, "< 返回选择文件"},
            {NULL, "打开"},
            {NULL, "删除文件"},
            {NULL, "删除所在目录"},
            {NULL, "复制到另一文件系统"},
            {NULL, "以hex打开"},
            {NULL, info_buf},   // 文件信息
            {NULL, char_buf},   // 空间信息
            {NULL, "退出"},
            {NULL, NULL},
        };
        int res = GUI::menu(only_filename.c_str(), appMenu_main);
        switch (res)
        {
        case 0:
            goto pick_again;
        case 1:
            openfile();
            break;
        case 2:
            deleteEntry(false);
            goto file_info; // 可能已删掉当前文件，但回信息页再让用户自行返回
        case 3:
            deleteEntry(true);
            goto pick_again;
        case 4:
            copyEntry(used, total);
            used = LittleFS.usedBytes() / 1024;
            sprintf(char_buf, "LittleFS:%d/%dkB", used, total);
            break;
        case 5:
            openbin();
            break;
        case 8:
            appManager.goBack();
            return;
        default:
            break;
        }
    }
}
