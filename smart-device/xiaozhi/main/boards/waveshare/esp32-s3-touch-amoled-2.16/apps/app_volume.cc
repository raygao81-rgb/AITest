// 音量：屏幕显示当前音量（大数字 + 滑条），点「−」「+」每次加减 10，点或拖动滑条直接定位。
// 音量直接走 xiaozhi 的 AudioCodec::SetOutputVolume()，它会同时写进 NVS（output_volume），
// 所以 AI 那边调音量、这里调音量看到的是同一个值，重启后也保持。
#include <cstdio>
#include <cstdlib>

#include <esp_log.h>

#include "audio_codec.h"
#include "board.h"
#include "mini_apps.h"

namespace {

class VolumeApp : public MiniApp {
public:
    const char* name() const override { return "volume"; }

    void Build(lv_obj_t* parent) override {
        lv_obj_t* bar = ui::MakeTitleBar(parent, "音量", OnBack, this);
        (void)bar;

        const int32_t w = ui::ScreenWidth();
        number_ = ui::MakeLabel(parent, "", ui::num72, ui::kText);
        lv_obj_set_width(number_, w - 48);
        lv_obj_set_style_text_align(number_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(number_, 24, 88);

        slider_ = lv_slider_create(parent);
        lv_obj_set_size(slider_, w - 96, 18);
        lv_obj_set_pos(slider_, 48, 186);
        lv_obj_set_style_bg_color(slider_, lv_color_hex(ui::kField), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(slider_, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(slider_, 9, LV_PART_MAIN);
        lv_obj_set_style_bg_color(slider_, lv_color_hex(ui::kAccent), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(slider_, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(slider_, 9, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(slider_, lv_color_hex(ui::kText), LV_PART_KNOB);
        lv_obj_set_style_pad_all(slider_, 9, LV_PART_KNOB);
        lv_obj_set_style_radius(slider_, LV_RADIUS_CIRCLE, LV_PART_KNOB);
        lv_slider_set_range(slider_, 0, 100);
        lv_obj_add_event_cb(slider_, OnSlider, LV_EVENT_VALUE_CHANGED, this);

        minus_ = ui::MakeButton(parent, "-", ui::num72, 112, 112, ui::kCard, OnMinus, this);
        lv_obj_set_pos(minus_, 48, 244);
        plus_ = ui::MakeButton(parent, "+", ui::num72, 112, 112, ui::kCard, OnPlus, this);
        lv_obj_set_pos(plus_, w - 48 - 112, 244);

        lv_obj_t* hint = ui::MakeLabel(parent, "点按钮或拖动滑条调节", ui::text20, ui::kDim);
        lv_obj_set_width(hint, w - 48);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(hint, 24, 396);

        Refresh(true);
    }

    void Tick() override {
        // Somebody else (the AI through its device tools) may have changed the volume.
        auto codec = Board::GetInstance().GetAudioCodec();
        if (codec != nullptr && codec->output_volume() != shown_) {
            Refresh(true);
        }
    }

    bool Command(const std::string& line) override {
        std::string word;
        std::string rest;
        mini::SplitCommand(line, word, rest);
        if (word == "back" || word == "home") {
            MiniAppHost::Instance().BackToLauncher();
            return true;
        }
        if (word == "vol") {
            if (rest.empty()) {
                printf("[VOL] volume=%d\n", GetVolume());
            } else if (rest.rfind("set ", 0) == 0) {
                SetVolume(atoi(rest.c_str() + 4));
                printf("[VOL] volume=%d\n", GetVolume());
            } else if (rest == "+10") {
                SetVolume(GetVolume() + 10);
                printf("[VOL] volume=%d\n", GetVolume());
            } else if (rest == "-10") {
                SetVolume(GetVolume() - 10);
                printf("[VOL] volume=%d\n", GetVolume());
            } else {
                printf("[VOL] usage: vol | vol set <0-100> | vol +10 | vol -10\n");
            }
            return true;
        }
        return false;
    }

    void SelfTest(int& pass, int& fail) override {
        const int original = GetVolume();
        mini::Check(original >= 0 && original <= 100, "volume reads within 0..100", pass, fail);
        SetVolume(30);
        mini::Check(GetVolume() == 30, "volume set to 30", pass, fail);
        Command("vol set 77");
        mini::Check(GetVolume() == 77, "serial 'vol set 77'", pass, fail);
        Command("vol +10");
        mini::Check(GetVolume() == 87, "serial 'vol +10'", pass, fail);
        Command("vol -10");
        mini::Check(GetVolume() == 77, "serial 'vol -10'", pass, fail);
        SetVolume(150);
        mini::Check(GetVolume() == 100, "volume clamps to 100", pass, fail);
        SetVolume(-5);
        mini::Check(GetVolume() == 0, "volume clamps to 0", pass, fail);
        SetVolume(original);
        mini::Check(GetVolume() == original, "volume restored", pass, fail);
    }

    int GetVolume() const {
        auto codec = Board::GetInstance().GetAudioCodec();
        return codec ? codec->output_volume() : -1;
    }

    void SetVolume(int v) {
        if (v < 0) {
            v = 0;
        }
        if (v > 100) {
            v = 100;
        }
        auto codec = Board::GetInstance().GetAudioCodec();
        if (codec != nullptr && v != codec->output_volume()) {
            codec->SetOutputVolume(v);
        }
        Refresh(true);
    }

private:
    void Refresh(bool force) {
        const int v = GetVolume();
        if (!force && v == shown_) {
            return;
        }
        shown_ = v;
        if (slider_ != nullptr) {
            lv_slider_set_value(slider_, v, LV_ANIM_OFF);
        }
        if (number_ != nullptr) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d%%", v);
            ui::SetText(number_, buf);
        }
    }

    static void OnBack(lv_event_t* e) {
        MiniAppHost::Instance().BackToLauncher();
    }
    static void OnMinus(lv_event_t* e) {
        auto* self = static_cast<VolumeApp*>(lv_event_get_user_data(e));
        self->SetVolume(self->GetVolume() - 10);
    }
    static void OnPlus(lv_event_t* e) {
        auto* self = static_cast<VolumeApp*>(lv_event_get_user_data(e));
        self->SetVolume(self->GetVolume() + 10);
    }
    static void OnSlider(lv_event_t* e) {
        auto* self = static_cast<VolumeApp*>(lv_event_get_user_data(e));
        self->SetVolume(lv_slider_get_value(self->slider_));
    }

    lv_obj_t* number_ = nullptr;
    lv_obj_t* slider_ = nullptr;
    lv_obj_t* minus_ = nullptr;
    lv_obj_t* plus_ = nullptr;
    int shown_ = -1;
};

}  // namespace

MiniApp* CreateVolumeApp() {
    return new VolumeApp();
}
