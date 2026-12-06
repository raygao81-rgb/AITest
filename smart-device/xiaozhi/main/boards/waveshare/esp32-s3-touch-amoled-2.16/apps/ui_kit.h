// Shared look-and-feel and small helpers for the mini apps (应用 / 音量 / WiFi) that live on top of
// the xiaozhi chat screen. Board-local on purpose: nothing here is visible to core code.
#pragma once

#include <lvgl.h>

#include <stdint.h>
#include <string>

namespace ui {

// Fonts compiled from Noto Sans SC by smart-device/tools/gen-lvgl-fonts.py (ui_fonts/*.c).
extern const lv_font_t* text20;   // status lines, list rows, small buttons
extern const lv_font_t* key22;    // soft-keyboard keys and input fields
extern const lv_font_t* title28;  // screen titles and launcher tiles
extern const lv_font_t* num72;    // the big volume number
void InitFonts();                 // idempotent; called by MiniAppHost::Attach

// Palette (dark, matches the xiaozhi dark theme).
constexpr uint32_t kBg = 0x101418;
constexpr uint32_t kCard = 0x1B222B;
constexpr uint32_t kKey = 0x27313D;
constexpr uint32_t kKeyDown = 0x5A6C86;
constexpr uint32_t kAccent = 0xFF8A3D;
constexpr uint32_t kText = 0xF2F4F7;
constexpr uint32_t kDim = 0x8A94A0;
constexpr uint32_t kField = 0x0B0F13;
constexpr uint32_t kGood = 0x35C759;
constexpr uint32_t kErr = 0xFF453A;
constexpr uint32_t kBorder = 0x323C48;

// While true, text updates are skipped (used by the serial self-test so that it stays fast).
extern bool muted;

// Replaces characters the font cannot draw (and bytes that are not valid UTF-8) with '?'.
std::string Sanitize(const std::string& s, const lv_font_t* font);

// --- widget factories (all widgets are borderless, non-scrolling and transparent unless noted) ---
lv_obj_t* MakeContainer(lv_obj_t* parent, uint32_t bg);
lv_obj_t* MakeLabel(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color);
// A rounded rectangle that reacts to clicks. `cb` may be nullptr.
lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, const lv_font_t* font, int32_t w, int32_t h,
                     uint32_t bg, lv_event_cb_t cb, void* user_data);
void SetPressedColor(lv_obj_t* obj, uint32_t color);

// Text update that respects `muted` and avoids redundant redraws.
void SetText(lv_obj_t* label, const std::string& text);
// Like SetText, but when the text is wider than `max_w` pixels only its end is shown.
void SetTextTail(lv_obj_t* label, const std::string& text, int32_t max_w);
void SetTextColor(lv_obj_t* obj, uint32_t color);

// Title bar used by every app screen: title on the left, "返回" button on the right.
// `cb` gets LV_EVENT_CLICKED of the back button.
lv_obj_t* MakeTitleBar(lv_obj_t* parent, const char* title, lv_event_cb_t cb, void* user_data);

// Let presses on any descendant reach `root` as a bubbled LV_EVENT_PRESSED (used to keep the
// power-save timer awake while the user is touching the apps).
void MakeEventsBubble(lv_obj_t* root);

// Screen size of the running LVGL display.
int32_t ScreenWidth();
int32_t ScreenHeight();

}  // namespace ui
