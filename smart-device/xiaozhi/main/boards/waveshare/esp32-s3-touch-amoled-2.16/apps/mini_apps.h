// Mini apps (应用主界面 / 音量 / WiFi) drawn on top of the xiaozhi chat screen.
//
// The chat UI keeps running underneath; the overlay is a full-screen LVGL container that is
// created last so it sits above everything and swallows touches while it is shown.
//
//   PWR key (GPIO16)  click  -> open the launcher / close it
//   KEY key (GPIO18)  click  -> close and go back to xiaozhi
//   "返回" button            -> launcher;  launcher "返回小智" -> close
//
// Everything is board-local; core xiaozhi code is untouched.
#pragma once

#include <lvgl.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ui_kit.h"

class Button;
class Display;
class PowerSaveTimer;

// One screen inside the overlay. Built/destroyed by MiniAppHost when the user navigates.
class MiniApp {
public:
    virtual ~MiniApp() = default;
    virtual const char* name() const = 0;
    // Create every widget as a child of `parent` (full-screen, already cleared).
    virtual void Build(lv_obj_t* parent) = 0;
    // Called every ~50 ms while this screen is shown (LVGL lock held).
    virtual void Tick() {}
    // Serial test hook. Returns false when the command is not ours.
    virtual bool Command(const std::string& line) { return false; }
    // Logic checks for the serial `s` command. Runs with the LVGL lock held and ui::muted set.
    virtual void SelfTest(int& pass, int& fail) {}
};

namespace mini {
// Prints one [PASS]/[FAIL] line and updates the counters.
void Check(bool ok, const char* what, int& pass, int& fail);
}  // namespace mini

class MiniAppHost {
public:
    static MiniAppHost& Instance();

    // Must be called from the board display once its LVGL screen exists (SetupUI).
    void Attach(Display* display, PowerSaveTimer* timer);
    // Hardware keys (nullptr = not present on this board).
    void SetKeys(Button* pwr, Button* key);

    bool IsOpen() const { return open_; }
    const char* CurrentName() const;

    void Open();     // launcher
    void Toggle();   // PWR
    void Close();    // back to xiaozhi
    void Show(MiniApp* app);
    void BackToLauncher();

    // Keep the board's power-save timer awake (user is interacting).
    void Wake();

    // Serial line (without newline). Returns true if it was an apps command.
    bool Command(const std::string& line);
    void SelfTest();

    Display* display() const { return display_; }
    lv_obj_t* overlay() const { return overlay_; }

    MiniApp* current() const { return current_; }
    MiniApp* FindApp(const char* name) const;

private:
    MiniAppHost();
    void CommandLine(const std::string& line);
    friend class LauncherApp;

    Display* display_ = nullptr;
    PowerSaveTimer* timer_ = nullptr;
    Button* pwr_key_ = nullptr;
    Button* key_key_ = nullptr;
    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_timer_t* tick_timer_ = nullptr;
    MiniApp* current_ = nullptr;
    MiniApp* launcher_ = nullptr;
    std::unique_ptr<MiniApp> volume_app_;
    std::unique_ptr<MiniApp> wifi_app_;
    bool open_ = false;
    bool self_test_running_ = false;
};

// Serial input that feeds MiniAppHost::Command(). Started once from Attach().
void MiniAppsStartSerialInput();

// Helpers shared by the two apps.
namespace mini {

// True when the string is a bare command word (ignores surrounding spaces).
bool IsCommand(const std::string& line, const char* word);
// "word rest..." -> splits off the first word.
bool SplitCommand(const std::string& line, std::string& word, std::string& rest);

}  // namespace mini
