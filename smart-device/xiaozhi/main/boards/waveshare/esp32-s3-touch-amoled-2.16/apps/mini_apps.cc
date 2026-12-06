#include "mini_apps.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "application.h"
#include "board.h"
#include "button.h"
#include "display.h"
#include "power_save_timer.h"

#include "jpg/image_to_jpeg.h"

#include <driver/usb_serial_jtag.h>

#define TAG "MiniApps"

MiniApp* CreateVolumeApp();
MiniApp* CreateWifiApp();

namespace mini {

void Check(bool ok, const char* what, int& pass, int& fail) {
    printf("[APPS] [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (ok) {
        pass++;
    } else {
        fail++;
    }
}

bool IsCommand(const std::string& line, const char* word) {
    size_t b = line.find_first_not_of(' ');
    if (b == std::string::npos) {
        return false;
    }
    size_t e = line.find_last_not_of(' ');
    std::string t = line.substr(b, e - b + 1);
    return t == word;
}

bool SplitCommand(const std::string& line, std::string& word, std::string& rest) {
    size_t b = line.find_first_not_of(' ');
    if (b == std::string::npos) {
        word.clear();
        rest.clear();
        return false;
    }
    size_t sp = line.find(' ', b);
    if (sp == std::string::npos) {
        word = line.substr(b);
        rest.clear();
    } else {
        word = line.substr(b, sp - b);
        size_t r = line.find_first_not_of(' ', sp);
        rest = (r == std::string::npos) ? std::string() : line.substr(r);
    }
    return true;
}

}  // namespace mini

using namespace mini;

// ---------------------------------------------------------------- launcher
class LauncherApp : public MiniApp {
public:
    const char* name() const override { return "launcher"; }

    void Build(lv_obj_t* parent) override {
        const int32_t w = ui::ScreenWidth();
        lv_obj_t* title = ui::MakeLabel(parent, "应用", ui::title28, ui::kText);
        lv_obj_set_pos(title, 28, 26);

        const int32_t tile = 200;
        const int32_t gap = w - 48 - tile * 2;
        lv_obj_t* vol = ui::MakeButton(parent, "音量", ui::title28, tile, tile, ui::kCard, OnTile,
                                       reinterpret_cast<void*>(1));
        lv_obj_set_pos(vol, 24, 96);
        lv_obj_t* wifi = ui::MakeButton(parent, "WiFi", ui::title28, tile, tile, ui::kCard, OnTile,
                                        reinterpret_cast<void*>(2));
        lv_obj_set_pos(wifi, 24 + tile + gap, 96);

        lv_obj_t* hint = ui::MakeLabel(parent, "点 PWR 键或点小智返回", ui::text20, ui::kDim);
        lv_obj_set_width(hint, w - 48);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(hint, 24, 320);

        lv_obj_t* back = ui::MakeButton(parent, "返回小智", ui::title28, w - 48, 84, ui::kAccent, OnBack, this);
        lv_obj_set_pos(back, 24, 366);
    }

    bool Command(const std::string& line) override {
        if (IsCommand(line, "app volume") || IsCommand(line, "app vol")) {
            MiniAppHost::Instance().Show(MiniAppHost::Instance().FindApp("volume"));
            return true;
        }
        if (IsCommand(line, "app wifi")) {
            MiniAppHost::Instance().Show(MiniAppHost::Instance().FindApp("wifi"));
            return true;
        }
        return false;
    }

private:
    static void OnTile(lv_event_t* e) {
        auto& host = MiniAppHost::Instance();
        auto which = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
        host.Show(host.FindApp(which == 1 ? "volume" : "wifi"));
    }
    static void OnBack(lv_event_t* e) {
        MiniAppHost::Instance().Close();
    }
};

// ---------------------------------------------------------------- host
MiniAppHost& MiniAppHost::Instance() {
    static MiniAppHost instance;
    return instance;
}

MiniAppHost::MiniAppHost() {
    volume_app_.reset(CreateVolumeApp());
    wifi_app_.reset(CreateWifiApp());
}

MiniApp* MiniAppHost::FindApp(const char* name) const {
    if (strcmp(name, "launcher") == 0) {
        return launcher_;
    }
    if (strcmp(name, "volume") == 0) {
        return volume_app_.get();
    }
    if (strcmp(name, "wifi") == 0) {
        return wifi_app_.get();
    }
    return nullptr;
}

const char* MiniAppHost::CurrentName() const {
    return current_ ? current_->name() : "(none)";
}

void MiniAppHost::Attach(Display* display, PowerSaveTimer* timer) {
    ui::InitFonts();
    display_ = display;
    timer_ = timer;
    static LauncherApp launcher;
    launcher_ = &launcher;
    {
        DisplayLockGuard lock(display_);
        overlay_ = ui::MakeContainer(lv_screen_active(), ui::kBg);
        lv_obj_set_size(overlay_, ui::ScreenWidth(), ui::ScreenHeight());
        lv_obj_add_flag(overlay_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(overlay_);
        content_ = ui::MakeContainer(overlay_, ui::kBg);
        lv_obj_set_size(content_, ui::ScreenWidth(), ui::ScreenHeight());
        lv_obj_set_pos(content_, 0, 0);
        lv_obj_add_event_cb(overlay_, [](lv_event_t* e) {
            // Any press that bubbles up from a child (or lands on the overlay) keeps the screen awake.
            MiniAppHost::Instance().Wake();
        }, LV_EVENT_PRESSED, this);
        tick_timer_ = lv_timer_create(
            [](lv_timer_t* t) {
                auto* host = static_cast<MiniAppHost*>(lv_timer_get_user_data(t));
                if (host->open_ && host->current_ != nullptr) {
                    host->current_->Tick();
                }
            },
            50, this);
        lv_timer_pause(tick_timer_);
    }
    ESP_LOGI(TAG, "Mini apps attached (overlay %p)", overlay_);
}

void MiniAppHost::SetKeys(Button* pwr, Button* key) {
    pwr_key_ = pwr;
    key_key_ = key;
}

void MiniAppHost::Open() {
    if (overlay_ == nullptr || open_) {
        return;
    }
    DisplayLockGuard lock(display_);
    open_ = true;
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    lv_timer_resume(tick_timer_);
    Show(launcher_);
    Wake();
    ESP_LOGI(TAG, "Open");
}

void MiniAppHost::Close() {
    if (overlay_ == nullptr || !open_) {
        return;
    }
    DisplayLockGuard lock(display_);
    open_ = false;
    lv_timer_pause(tick_timer_);
    lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    if (current_ != nullptr) {
        lv_obj_clean(content_);
        current_ = nullptr;
    }
    Wake();
    ESP_LOGI(TAG, "Close");
}

void MiniAppHost::Toggle() {
    if (open_) {
        Close();
    } else {
        Open();
    }
}

void MiniAppHost::Show(MiniApp* app) {
    if (overlay_ == nullptr || app == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (!open_) {
        open_ = true;
        lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
        lv_timer_resume(tick_timer_);
    }
    if (current_ == app && lv_obj_get_child_cnt(content_) > 0) {
        return;
    }
    lv_obj_clean(content_);
    current_ = app;
    app->Build(content_);
    ui::MakeEventsBubble(content_);
    Wake();
}

void MiniAppHost::BackToLauncher() {
    Show(launcher_);
}

void MiniAppHost::Wake() {
    if (timer_ != nullptr) {
        timer_->WakeUp();
    }
}

void MiniAppHost::SelfTest() {
    int pass = 0;
    int fail = 0;
    DisplayLockGuard lock(display_);
    if (self_test_running_ || overlay_ == nullptr) {
        printf("[APPS] self-test skipped\n");
        return;
    }
    self_test_running_ = true;
    ui::muted = true;
    printf("[APPS] self-test start\n");
    Close();
    mini::Check(!IsOpen(), "apps closed initially", pass, fail);
    Open();
    mini::Check(IsOpen(), "PWR/open shows the launcher", pass, fail);
    mini::Check(current_ == launcher_, "current screen is launcher", pass, fail);
    MiniApp* vol = FindApp("volume");
    MiniApp* wifi = FindApp("wifi");
    mini::Check(vol != nullptr && wifi != nullptr, "volume and wifi apps exist", pass, fail);
    Show(vol);
    mini::Check(current_ == vol, "volume app opened", pass, fail);
    vol->SelfTest(pass, fail);
    BackToLauncher();
    mini::Check(current_ == launcher_, "back button returns to launcher", pass, fail);
    Show(wifi);
    mini::Check(current_ == wifi, "wifi app opened", pass, fail);
    wifi->SelfTest(pass, fail);
    Close();
    mini::Check(!IsOpen(), "KEY/close hides the apps", pass, fail);
    Toggle();
    mini::Check(IsOpen() && current_ == launcher_, "PWR toggle re-opens launcher", pass, fail);
    Toggle();
    mini::Check(!IsOpen(), "PWR toggle closes again", pass, fail);
    ui::muted = false;
    self_test_running_ = false;
    printf("[APPS] self-test done: %d passed, %d failed\n", pass, fail);
}

// ---------------------------------------------------------------- screenshot over serial
// The screen cannot be seen from the PC, so `shot` renders the active LVGL screen (overlay included)
// to a JPEG and prints it base64-encoded between [SHOT] begin/end markers. The lines are paced because
// the USB Serial/JTAG console is a non-blocking ROM output that drops bytes when the host lags.
//
// This does not use Display::SnapshotToJpeg(): that one renders into an uncleared buffer, so when the
// renderer skips rows (seen right after a WiFi reconnect) stale heap content ends up in the picture,
// and its RGB565 byte swap scrambles the colours with this JPEG encoder. Here the buffer is pre-filled
// with magenta, unpainted pixels are counted and reported, and the colours are left as rendered.
static constexpr uint16_t kShotFill = 0xF81F;  // magenta in RGB565

static bool RenderScreenJpeg(std::string& jpeg, uint32_t& unpainted) {
    lv_obj_t* screen = lv_screen_active();
    lv_obj_update_layout(screen);
    const int32_t w = lv_obj_get_width(screen);
    const int32_t h = lv_obj_get_height(screen);
    lv_draw_buf_t* buf = lv_draw_buf_create(static_cast<uint32_t>(w), static_cast<uint32_t>(h),
                                            LV_COLOR_FORMAT_RGB565, 0);
    if (buf == nullptr) {
        return false;
    }
    uint16_t* px = reinterpret_cast<uint16_t*>(buf->data);
    const size_t stride_px = buf->header.stride / 2;
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            px[y * stride_px + x] = kShotFill;
        }
    }
    bool ok = lv_snapshot_take_to_draw_buf(screen, LV_COLOR_FORMAT_RGB565, buf) == LV_RESULT_OK;
    if (ok) {
        unpainted = 0;
        for (int32_t y = 0; y < h; y++) {
            for (int32_t x = 0; x < w; x++) {
                if (px[y * stride_px + x] == kShotFill) {
                    unpainted++;
                }
            }
        }
        jpeg.clear();
        ok = image_to_jpeg_cb(static_cast<uint8_t*>(buf->data), buf->data_size, static_cast<uint16_t>(w),
                              static_cast<uint16_t>(h), V4L2_PIX_FMT_RGB565, 70,
                              [](void* arg, size_t index, const void* data, size_t len) -> size_t {
                                  std::string* output = static_cast<std::string*>(arg);
                                  if (data != nullptr && len > 0) {
                                      output->append(static_cast<const char*>(data), len);
                                  }
                                  return len;
                              },
                              &jpeg);
    }
    lv_draw_buf_destroy(buf);
    return ok;
}

static void DumpScreenshot() {
    auto& host = MiniAppHost::Instance();
    if (host.display() == nullptr) {
        printf("[SHOT] failed: no display\n");
        return;
    }
    std::string jpeg;
    uint32_t unpainted = 0;
    for (int attempt = 1; attempt <= 3; attempt++) {
        jpeg.clear();
        {
            DisplayLockGuard lock(host.display());
            if (!RenderScreenJpeg(jpeg, unpainted)) {
                printf("[SHOT] failed: snapshot\n");
                return;
            }
        }
        if (unpainted == 0 || attempt == 3) {
            break;
        }
        ESP_LOGW(TAG, "snapshot has %u unpainted pixels, retrying", static_cast<unsigned>(unpainted));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    static const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    printf("[SHOT] begin %u unpainted %u\n", static_cast<unsigned>(jpeg.size()), static_cast<unsigned>(unpainted));
    const size_t kChunk = 768;  // multiple of 3 -> 1024 base64 chars per line
    std::string line;
    line.reserve(1100);
    for (size_t pos = 0; pos < jpeg.size(); pos += kChunk) {
        const size_t n = std::min(kChunk, jpeg.size() - pos);
        line = "[SHOT] ";
        for (size_t i = 0; i < n; i += 3) {
            const uint32_t a = static_cast<uint8_t>(jpeg[pos + i]);
            const uint32_t b = (i + 1 < n) ? static_cast<uint8_t>(jpeg[pos + i + 1]) : 0;
            const uint32_t c = (i + 2 < n) ? static_cast<uint8_t>(jpeg[pos + i + 2]) : 0;
            const uint32_t v = (a << 16) | (b << 8) | c;
            line.push_back(kAlphabet[(v >> 18) & 63]);
            line.push_back(kAlphabet[(v >> 12) & 63]);
            line.push_back((i + 1 < n) ? kAlphabet[(v >> 6) & 63] : '=');
            line.push_back((i + 2 < n) ? kAlphabet[v & 63] : '=');
        }
        printf("%s\n", line.c_str());
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    printf("[SHOT] end\n");
}

// Object tree of the app overlay (class, coordinates, flags, label text) - tells what is really on
// screen when no display is attached to the PC.
static void DumpTree(lv_obj_t* o, int depth) {
    std::string flags;
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) flags += " HIDDEN";
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) flags += " clickable";
    const bool is_label = lv_obj_check_type(o, &lv_label_class);  // public type query
    const char* text = is_label ? lv_label_get_text(o) : nullptr;
    printf("[TREE] %*s%s (%d,%d)-(%d,%d)%s%s%s%s\n", depth * 2, "", is_label ? "label" : "obj", (int)lv_obj_get_x(o),
           (int)lv_obj_get_y(o), (int)lv_obj_get_x2(o), (int)lv_obj_get_y2(o), flags.c_str(),
           text ? " text='" : "", text ? text : "", text ? "'" : "");
    const uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n; i++) {
        DumpTree(lv_obj_get_child(o, static_cast<int32_t>(i)), depth + 1);
    }
}

void MiniAppHost::CommandLine(const std::string& line) {
    std::string word;
    std::string rest;
    if (!SplitCommand(line, word, rest)) {
        return;
    }
    if (word == "?" || word == "h" || word == "help") {
        printf("[APPS] commands: open | close | home | app volume | app wifi | btn pwr | btn key | apps | s | ?\n");
        printf("[APPS] volume:  vol | vol set <0-100> | vol +10 | vol -10 | back\n");
        printf("[APPS] wifi:     scan | list | open <n> | manual | fld ssid|pass | type <text> | key shift|bs|layer|space|ok\n");
        printf("[APPS]            show | hide | connect | forget <n> | saved | back | state\n");
        printf("[APPS] shot: JPEG of the current screen, base64 between [SHOT] begin/end\n");
        printf("[APPS] tree: object tree of the app overlay\n");
        return;
    }
    if (word == "shot") {
        DumpScreenshot();
        return;
    }
    if (word == "tree") {
        DisplayLockGuard lock(display_);
        DumpTree(overlay_, 0);
        return;
    }
    if (word == "apps") {
        printf("[APPS] %s, screen=%s\n", open_ ? "open" : "closed", CurrentName());
        return;
    }
    if (word == "open") {
        Open();
        return;
    }
    if (word == "close") {
        Close();
        return;
    }
    if (word == "home") {
        if (open_) {
            Show(launcher_);
        }
        return;
    }
    if (word == "btn") {
        if (rest == "pwr") {
            Toggle();
        } else if (rest == "key") {
            Close();
        } else {
            printf("[APPS] usage: btn pwr|key\n");
        }
        return;
    }
    if (word == "s") {
        SelfTest();
        return;
    }
    if (word == "app") {
        MiniApp* app = FindApp(rest.c_str());
        if (app == nullptr && rest == "launcher") {
            app = launcher_;
        }
        if (app != nullptr) {
            Show(app);
        } else {
            printf("[APPS] unknown app '%s'\n", rest.c_str());
        }
        return;
    }
    if (open_ && current_ != nullptr && current_->Command(line)) {
        return;
    }
    printf("[APPS] unknown command '%s' (try ?)\n", line.c_str());
}

bool MiniAppHost::Command(const std::string& line) {
    // Simple heuristic: everything typed here goes through the apps command line, because xiaozhi
    // itself has no interactive console. Unknown words are reported but still count as handled.
    CommandLine(line);
    return true;
}

// ---------------------------------------------------------------- serial input
// The board talks to the PC over the ESP32-S3 USB port, so the test console reads from there.
static bool SerialOpen() {
    usb_serial_jtag_driver_config_t cfg = {
        .tx_buffer_size = 1024,
        .rx_buffer_size = 1024,
    };
    return usb_serial_jtag_driver_install(&cfg) == ESP_OK;
}

static int SerialRead(char* buf, int len, TickType_t ticks) {
    return usb_serial_jtag_read_bytes(buf, len, ticks);
}

static void SerialTask(void* arg) {
    std::string line;
    char buf[64];
    if (!SerialOpen()) {
        ESP_LOGW(TAG, "serial driver install failed, serial commands disabled");
        vTaskDelete(nullptr);
    }
    ESP_LOGI(TAG, "Serial command input ready (type ? for help)");
    for (;;) {
        const int n = SerialRead(buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            const char c = buf[i];
            if (c == '\r' || c == '\n') {
                if (!line.empty()) {
                    ESP_LOGI(TAG, "cmd: %s", line.c_str());
                    MiniAppHost::Instance().Command(line);
                    line.clear();
                }
            } else if (c == 8 || c == 127) {
                if (!line.empty()) {
                    line.pop_back();
                }
            } else if (c >= 32 && c < 127 && line.size() < 200) {
                line.push_back(c);
            }
        }
    }
}

void MiniAppsStartSerialInput() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) {
        return;
    }
    xTaskCreate(SerialTask, "apps_cmd", 6144, nullptr, 3, nullptr);
}
