// 04_Launcher 公共界面部分：屏幕、触摸、颜色、文字绘制、主页按钮。
// 所有的"应用"（音量、WiFi……）都共用这里的东西，各自只管画自己的内容。
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "Arduino_GFX_Library.h"
#include "TouchDrvCSTXXX.hpp"
#include "pin_config.h"
#include "ui_glyphs.h"

constexpr int W = LCD_WIDTH;
constexpr int H = LCD_HEIGHT;

// ---------- 颜色（RGB565） ----------
#define C_BG RGB565_BLACK
#define C_TRACK 0x2104   // 深灰蓝（滑条轨道）
#define C_ACCENT 0xFD20  // 橙色（强调、选中）
#define C_BTN 0x3186     // 按钮 / 键盘按键底色
#define C_BTN_DOWN 0x7BCF  // 按下时的高亮
#define C_TEXT RGB565_WHITE
#define C_DIM 0x8410     // 次要文字灰
#define C_FIELD 0x18E3   // 输入框底色
#define C_ERR 0xF800     // 红
#define C_GOOD 0x07E0    // 绿

// ---------- 通用按钮位置（每个应用的右上角都有"回主页"按钮） ----------
constexpr int HOME_CX = 436, HOME_CY = 46, HOME_R = 24;  // 主页按钮（房子图标）
constexpr int BACK_CX = 46, BACK_CY = 46, BACK_R = 24;   // 左上角"返回上一屏"按钮

extern Arduino_DataBus *bus;
extern Arduino_CO5300 *gfx;
extern Arduino_Canvas *canvas;
extern TouchDrvCST92xx touch;
extern bool touch_ok;
extern bool homePressed;  // 手指正按在主页按钮上
extern bool uiMuted;      // true 时不刷新屏幕（自检时用，省时间）

bool uiInit();            // 触摸 + 屏幕初始化，返回屏幕是否正常
void flushUi();           // 把画布推到屏幕上
uint32_t lastFlushTime(); // 上一次刷新用了多少毫秒
uint32_t lastDrawTime();  // 上一次重画（不含刷新）用了多少毫秒
void redraw();            // 当前应用整体重画一遍并刷新

// 屏幕上一块矩形区域
struct UiRect {
  int x, y, w, h;
};
// 当前应用整体重画一遍，但只把这几块推到屏幕上（整屏刷新约 60 毫秒，打字时只用它刷新变了的键和输入框）
void redrawRects(const UiRect *rs, int n);
// 只把画布里的一小块推到屏幕上（内容要由调用方先画好）
void flushUiRect(const UiRect &r);
// 应用自己做了局部重画 + 刷新后，把耗时记下来（? 和 bench 命令会显示）
void noteTiming(uint32_t drawMs, uint32_t flushMs);

bool inCircle(int x, int y, int cx, int cy, int r);

// ---------- 文字 ----------
// Arduino_GFX 不带中文字库（需要额外装 U8g2，离线装不上），所以用 tools/text-to-bitmap.py
// 把要用的字提前画成 1bit 点阵，放在 ui_glyphs.c/.h（思源黑体 Noto Sans SC，开源字体）。
const UiGlyph *findGlyph(const UiGlyphSet *s, uint32_t cp);
uint32_t nextCodePoint(const char *&p);  // 从 UTF-8 字符串取一个码点，指针向后移动
int glyphAdvance(const UiGlyphSet *s, uint32_t cp);
int utf8Width(const UiGlyphSet *s, const char *str);
// 以 (cx, cy) 为中心画一行字；drawTextLeft 的 cy 是行高的中线
void drawTextCentered(const UiGlyphSet *s, const char *str, int cx, int cy, uint16_t color);
void drawTextLeft(const UiGlyphSet *s, const char *str, int x, int cy, uint16_t color);
// 把 str 开头能放进 maxWidth 像素的部分拷到 out（放不下的字不画）
void utf8Fit(const UiGlyphSet *s, const char *str, int maxWidth, char *out, size_t outSize);
// 同上，但保留结尾（输入框里文字太长时显示最后一段）
void utf8FitTail(const UiGlyphSet *s, const char *str, int maxWidth, char *out, size_t outSize);

// ---------- 小图标（用图形拼的，不用字库） ----------
void drawHomeButton();                       // 主页按钮，按下状态看全局 homePressed
void drawBackButton(bool pressed);           // "‹" 返回按钮
void drawChevron(int cx, int cy, int size, uint16_t color);
