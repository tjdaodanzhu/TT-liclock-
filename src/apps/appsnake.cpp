// ============================================================================
//  appsnake.cpp —— 贪吃蛇（移植自网友版 LiClock-self-use，2026-11-05）
//
//  移植适配（与原版差异，行为保持一致）：
//   1) 转向输入：原版 attachInterrupt(FALLING) 直接改全局方向 —— 本固件按键
//      为高电平有效且 OneButton 已占用按键中断，改为游戏循环内轮询 + 上升沿
//      + 200ms 去抖（R 顺时针 / L 逆时针，与原版一致）。
//   2) 等待按键：原版 hal.wait_input() 走 lightsleep，本固件已移植为轮询版
//      （HAL::wait_input）。
//   3) 反残影全刷：原版每 ~200ms 一次全屏刷新，改为 ~30s 一次（每步移动仍是
//      display(true) 局刷，白底整帧重绘无残影）。
//   4) 最高分：/dat/snakehighscore.txt（LittleFS），原版一致。
//
//  玩法：左/右键转向，中键呼出菜单（退出）。撞墙/咬到自己即结束并比分。
// ============================================================================
#include "AppManager.h"

static const uint8_t snakeSize = 4; // 蛇身单位尺寸
static const uint8_t screenWidth = 288 / snakeSize;
static const uint8_t screenHeight = 103 / snakeSize;

static const uint8_t wallOffsetX = 0;  // 墙距离屏幕左右边缘的距离
static const uint8_t wallOffsetY = 21; // 墙距离屏幕上边缘的距离

struct Point
{
    int8_t x;
    int8_t y;
};

enum Direction
{
    UP,
    DOWN,
    LEFT,
    RIGHT
};

static Point snakeshuzu[screenWidth * screenHeight]; // 蛇身数组
static uint8_t snakeLength;
static Point food;                    // 食物坐标
static int score = 0;                 // 分数
static int highscore = 0;             // 最高分
static Direction snakeDirection = RIGHT;
static unsigned long moveInterval = 100;
static unsigned long lastMove = 0;
static unsigned long lastChangeTime = 0; // 转向去抖（原版同款 200ms）
static bool lastLState = false;
static bool lastRState = false;
static bool snakeEnd = false; // 原版全局名 end，避让本仓库同名习惯

static const uint8_t snake_bits[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xf8, 0x0f, 0x00, 0x00, 0xfc, 0x1f, 0x00, 0x00, 0xfe, 0x1f, 0x00,
    0x00, 0xe6, 0x1f, 0x00, 0x00, 0xe6, 0x1f, 0x00, 0x00, 0xfe, 0x9f, 0x0f,
    0x00, 0x00, 0x9f, 0x1f, 0x00, 0x00, 0x9f, 0x1f, 0xf0, 0xff, 0x9f, 0x1f,
    0xf8, 0xff, 0x9f, 0x1f, 0xf8, 0xff, 0x9f, 0x1f, 0xf8, 0xff, 0xcf, 0x1f,
    0xf8, 0x03, 0xe0, 0x1f, 0xf8, 0xf3, 0xff, 0x1f, 0xf8, 0xf9, 0xff, 0x1f,
    0xf8, 0xf9, 0xff, 0x1f, 0xf8, 0xf9, 0xff, 0x0f, 0xf8, 0xf9, 0x00, 0x00,
    0xf0, 0xf9, 0x3f, 0x00, 0xe0, 0xf9, 0x7f, 0x00, 0x00, 0xf8, 0x67, 0x00,
    0x00, 0xf8, 0x67, 0x00, 0x00, 0xf8, 0x7f, 0x00, 0x00, 0xf8, 0x3f, 0x00,
    0x00, 0xf0, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

class Appsnake : public AppBase
{
private:
public:
    Appsnake()
    {
        name = "snake";
        title = "贪吃蛇";
        description = "墨水屏贪吃蛇";
        image = snake_bits;
        noDefaultEvent = true;
        _showInList = true;
    }
    void spawnFood();
    bool isSnakeAt(int16_t x, int16_t y);
    void resetGame();
    void drawGame();
    void moveSnake();
    void gameOver(const char *msg);
    void eatFood();
    void loadHighscore();
    void saveHighscore();
    void menu();
    void pollInput();
    void setup();
};
static Appsnake appSnake;

void Appsnake::spawnFood()
{
    do
    {
        food.x = random(screenWidth);
        food.y = random(screenHeight);
    } while (isSnakeAt(food.x, food.y));
}

bool Appsnake::isSnakeAt(int16_t x, int16_t y)
{
    for (uint8_t i = 0; i < snakeLength; i++)
    {
        if (snakeshuzu[i].x == x && snakeshuzu[i].y == y)
            return true;
    }
    return false;
}

void Appsnake::resetGame()
{
    snakeLength = 5;
    for (uint16_t i = 0; i < screenWidth * screenHeight; i++)
    {
        snakeshuzu[i].x = -1;
        snakeshuzu[i].y = -1;
    }
    snakeshuzu[0].x = 10;
    snakeshuzu[0].y = 10;
    for (uint8_t i = 1; i < snakeLength; i++)
    {
        snakeshuzu[i].x = snakeshuzu[i - 1].x - 1;
        snakeshuzu[i].y = snakeshuzu[i - 1].y;
    }
    score = 0;
    snakeDirection = RIGHT;
    drawGame();
}

void Appsnake::drawGame()
{
    display.fillScreen(GxEPD_WHITE);
    for (uint8_t i = 0; i < snakeLength; i++)
        display.fillRect(snakeshuzu[i].x * snakeSize + wallOffsetX, snakeshuzu[i].y * snakeSize + wallOffsetY,
                         snakeSize, snakeSize, GxEPD_BLACK);
    display.fillRect(food.x * snakeSize + wallOffsetX, food.y * snakeSize + wallOffsetY,
                     snakeSize, snakeSize, GxEPD_BLACK);

    u8g2Fonts.setCursor(5, 15);
    u8g2Fonts.print("得分:");
    u8g2Fonts.setCursor(35, 15);
    u8g2Fonts.print(score);
    u8g2Fonts.setCursor(228, 15);
    u8g2Fonts.print("最高:");
    u8g2Fonts.setCursor(270, 15);
    u8g2Fonts.print(highscore);
    u8g2Fonts.setCursor(109, 15);
    u8g2Fonts.print("LiClock-贪吃蛇");
    display.drawRoundRect(4, 21, 288, 102, 2, GxEPD_BLACK);

    display.display(true); // 局刷
}

void Appsnake::pollInput()
{
    // 上升沿 + 全局 200ms 去抖（对应原版中断版语义）
    bool l = BTN_READ(PIN_BUTTONL) == 1;
    bool r = BTN_READ(PIN_BUTTONR) == 1;
    if ((l && !lastLState || r && !lastRState) && millis() - lastChangeTime > 200)
    {
        lastChangeTime = millis();
        if (r) // 顺时针
        {
            if (snakeDirection == UP) snakeDirection = RIGHT;
            else if (snakeDirection == RIGHT) snakeDirection = DOWN;
            else if (snakeDirection == DOWN) snakeDirection = LEFT;
            else snakeDirection = UP;
        }
        if (l) // 逆时针
        {
            if (snakeDirection == UP) snakeDirection = LEFT;
            else if (snakeDirection == LEFT) snakeDirection = DOWN;
            else if (snakeDirection == DOWN) snakeDirection = RIGHT;
            else snakeDirection = UP;
        }
    }
    lastLState = l;
    lastRState = r;
}

void Appsnake::moveSnake()
{
    Point head = snakeshuzu[0];
    for (uint8_t i = snakeLength - 1; i > 0; i--)
    {
        snakeshuzu[i].x = snakeshuzu[i - 1].x;
        snakeshuzu[i].y = snakeshuzu[i - 1].y;
    }
    switch (snakeDirection)
    {
    case UP: head.y--; break;
    case DOWN: head.y++; break;
    case LEFT: head.x--; break;
    case RIGHT: head.x++; break;
    }
    if (head.x < 0 || head.x >= screenWidth || head.y < 0 || head.y >= screenHeight)
    {
        gameOver("怎么玩的，别往墙上撞啊!");
        return;
    }
    for (int i = 1; i < snakeLength; i++)
    {
        if (head.x == snakeshuzu[i].x && head.y == snakeshuzu[i].y)
        {
            gameOver("吃食物啊，吃自己干嘛!");
            return;
        }
    }
    snakeshuzu[0] = head;
    if (snakeshuzu[0].x == food.x && snakeshuzu[0].y == food.y)
        eatFood();
    drawGame();
}

// 原版 zhuangqiang/chiziij 两函数仅文案不同，合并
void Appsnake::gameOver(const char *msg)
{
    display.fillScreen(GxEPD_WHITE);
    u8g2Fonts.setCursor(80, 59);
    u8g2Fonts.print(msg);
    if (score > highscore)
    {
        highscore = score;
        saveHighscore();
        u8g2Fonts.setCursor(61, 75);
        u8g2Fonts.print("但是恭喜获得新纪录：最高分");
        u8g2Fonts.setCursor(218, 75);
        u8g2Fonts.print(highscore);
    }
    display.display(true);
    hal.wait_input();
    resetGame();
}

void Appsnake::eatFood()
{
    snakeLength++;
    score += 1;
    for (uint8_t i = snakeLength - 1; i > 0; i--)
    {
        snakeshuzu[i].x = snakeshuzu[i - 1].x;
        snakeshuzu[i].y = snakeshuzu[i - 1].y;
    }
    snakeshuzu[0].x = food.x;
    snakeshuzu[0].y = food.y;
    spawnFood();
}

void Appsnake::loadHighscore()
{
    if (LittleFS.exists("/dat") == false)
        LittleFS.mkdir("/dat");
    File file = LittleFS.open("/dat/snakehighscore.txt", "r");
    if (file)
    {
        highscore = file.parseInt();
        file.close();
    }
}

void Appsnake::saveHighscore()
{
    File file = LittleFS.open("/dat/snakehighscore.txt", "w");
    if (file)
    {
        file.print(highscore);
        file.close();
    }
}

void Appsnake::menu()
{
    static const menu_item appMenu_main[] = {
        {NULL, "返回"},
        {NULL, "退出"},
        {NULL, NULL},
    };
    int res = GUI::menu("菜单", appMenu_main);
    if (res == 1)
        snakeEnd = true;
    while (BTN_READ(PIN_BUTTONC) == 1)
        delay(20);
}

void Appsnake::setup()
{
    u8g2Fonts.setFontDirection(0);
    u8g2Fonts.setForegroundColor(GxEPD_BLACK);
    u8g2Fonts.setBackgroundColor(GxEPD_WHITE);
    randomSeed(micros());
    loadHighscore();

    display.fillScreen(GxEPD_WHITE);
    u8g2Fonts.setCursor(88, 96);
    u8g2Fonts.print("按任意按键开始游戏");
    u8g2Fonts.setCursor(88, 112);
    u8g2Fonts.print("左/右=转向 中键=菜单退出");
    display.display();
    hal.wait_input();

    display.fillScreen(GxEPD_WHITE);
    snakeEnd = false;
    spawnFood();
    resetGame();

    unsigned long fullFlush = millis();
    while (snakeEnd == false)
    {
        pollInput();
        if (BTN_READ(PIN_BUTTONC) == 1)
            menu();
        // 反残影：约 30s 一次全刷（原版 200ms 一次，太伤屏）
        if (millis() - fullFlush > 30000)
        {
            fullFlush = millis();
            display.display();
        }
        if (millis() - lastMove > moveInterval)
        {
            lastMove = millis();
            moveSnake();
        }
        delay(10);
    }
    saveHighscore();
    appManager.goBack();
}
