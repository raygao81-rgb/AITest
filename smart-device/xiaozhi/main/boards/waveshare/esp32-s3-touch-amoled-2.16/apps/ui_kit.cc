#include "ui_kit.h"

#include "ui_fonts/ui_font_key22.h"
#include "ui_fonts/ui_font_num72.h"
#include "ui_fonts/ui_font_text20.h"
#include "ui_fonts/ui_font_title28.h"

namespace ui {

const lv_font_t* text20 = nullptr;
const lv_font_t* key22 = nullptr;
const lv_font_t* title28 = nullptr;
const lv_font_t* num72 = nullptr;
bool muted = false;

void InitFonts() {
    text20 = &ui_font_text20;
    key22 = &ui_font_key22;
    title28 = &ui_font_title28;
    num72 = &ui_font_num72;
}

// Decodes one UTF-8 sequence at `p`; returns its code point and stores its length in `len`.
// Returns -1 for invalid input.
static int32_t NextCodePoint(const char* p, int remaining, int& len) {
    const auto lead = static_cast<uint8_t>(p[0]);
    if (lead < 0x80) {
        len = 1;
        return lead;
    }
    int n;
    int32_t cp;
    if ((lead & 0xE0) == 0xC0) {
        n = 2;
        cp = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        n = 3;
        cp = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        n = 4;
        cp = lead & 0x07;
    } else {
        return -1;
    }
    if (n > remaining) {
        return -1;
    }
    for (int i = 1; i < n; i++) {
        const auto b = static_cast<uint8_t>(p[i]);
        if ((b & 0xC0) != 0x80) {
            return -1;
        }
        cp = (cp << 6) | (b & 0x3F);
    }
    len = n;
    return cp;
}

static bool AppendUtf8(std::string& out, int32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        return false;
    }
    return true;
}

std::string Sanitize(const std::string& s, const lv_font_t* font) {
    std::string out;
    out.reserve(s.size() + 4);
    int i = 0;
    const int n = static_cast<int>(s.size());
    while (i < n) {
        int len = 0;
        int32_t cp = NextCodePoint(s.data() + i, n - i, len);
        bool ok = cp >= 0x20 && cp != 0x7F;
        if (ok && font != nullptr) {
            lv_font_glyph_dsc_t dsc;
            ok = lv_font_get_glyph_dsc(font, &dsc, cp, 0);
        }
        if (!AppendUtf8(out, ok ? cp : '?')) {
            AppendUtf8(out, '?');
        }
        i += (len > 0 ? len : 1);
    }
    return out;
}

lv_obj_t* MakeContainer(lv_obj_t* parent, uint32_t bg) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_outline_width(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t* MakeLabel(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, text ? text : "");
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_CLIP);
    return l;
}

void SetPressedColor(lv_obj_t* obj, uint32_t color) {
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_STATE_PRESSED);
}

lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, const lv_font_t* font, int32_t w, int32_t h,
                     uint32_t bg, lv_event_cb_t cb, void* user_data) {
    lv_obj_t* b = MakeContainer(parent, bg);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 16, 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    SetPressedColor(b, kKeyDown);
    if (text != nullptr) {
        lv_obj_t* l = MakeLabel(b, text, font, kText);
        lv_obj_center(l);
    }
    if (cb != nullptr) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    }
    return b;
}

void SetText(lv_obj_t* label, const std::string& text) {
    if (muted || label == nullptr) {
        return;
    }
    const char* current = lv_label_get_text(label);
    if (current != nullptr && text == current) {
        return;
    }
    lv_label_set_text(label, text.c_str());
}

// Shows the end of `text` when it is wider than `max_w` pixels (input fields keep the caret end visible).
static lv_point_t g_measure;

void SetTextTail(lv_obj_t* label, const std::string& text, int32_t max_w) {
    if (muted || label == nullptr) {
        return;
    }
    const lv_font_t* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    lv_text_get_size(&g_measure, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (g_measure.x <= max_w) {
        SetText(label, text);
        return;
    }
    std::string t = text;
    while (!t.empty()) {
        // drop one UTF-8 sequence from the front
        size_t i = 1;
        while (i < t.size() && (static_cast<uint8_t>(t[i]) & 0xC0) == 0x80) {
            i++;
        }
        t.erase(0, i);
        lv_text_get_size(&g_measure, t.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (g_measure.x <= max_w) {
            break;
        }
    }
    SetText(label, t);
}

void SetTextColor(lv_obj_t* obj, uint32_t color) {
    if (!muted) {
        lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    }
}

lv_obj_t* MakeTitleBar(lv_obj_t* parent, const char* title, lv_event_cb_t cb, void* user_data) {
    lv_obj_t* bar = MakeContainer(parent, ui::kBg);
    lv_obj_set_size(bar, ScreenWidth(), 64);
    lv_obj_set_style_pad_left(bar, 28, 0);
    lv_obj_set_style_pad_right(bar, 44, 0);
    lv_obj_set_style_pad_top(bar, 18, 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* t = MakeLabel(bar, title, title28, kText);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 8);
    lv_obj_t* back = MakeButton(bar, "返回", text20, 96, 44, kCard, cb, user_data);
    lv_obj_align(back, LV_ALIGN_RIGHT_MID, 0, 8);
    return bar;
}

static void BubbleRec(lv_obj_t* o) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
    const uint32_t n = lv_obj_get_child_cnt(o);
    for (uint32_t i = 0; i < n; i++) {
        BubbleRec(lv_obj_get_child(o, i));
    }
}

void MakeEventsBubble(lv_obj_t* root) {
    BubbleRec(root);
}

int32_t ScreenWidth() {
    return lv_display_get_horizontal_resolution(lv_display_get_default());
}

int32_t ScreenHeight() {
    return lv_display_get_vertical_resolution(lv_display_get_default());
}

}  // namespace ui
