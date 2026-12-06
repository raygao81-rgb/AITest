// WiFi：搜索附近的 WiFi，列表里点一个，用屏幕软键盘输入密码后连接。
//
// 列表屏：扫描结果（名称、锁/开放、信号格数、是否已保存）、可上下滑动；底部「扫描」「手动输入」
// 输入屏：名称框、密码框（可显示/隐藏）、软键盘（字母 / 数字 / 符号 三层，固定循环切换）
//
// 网络部分完全复用 xiaozhi 的 esp-wifi-connect 组件：
//   - 凭据用 SsidManager 存 NVS（namespace "wifi"），下次开机自动重连
//   - 连接用 WifiManager::StopStation() + StartStation()，小智自己的网络事件回调照常触发，
//     所以连上以后对话通道会自动恢复，不需要碰小智的核心代码
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include <esp_log.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <ssid_manager.h>
#include <wifi_manager.h>

#include "mini_apps.h"

#define TAG "WifiApp"

namespace {

struct Net {
    std::string ssid;   // raw bytes as broadcast (<= 32)
    int rssi = -100;
    bool secured = true;
    uint8_t channel = 0;
};

enum KeyAction { K_CHAR, K_SHIFT, K_BS, K_LAYER, K_SPACE, K_OK };

struct KeyDef {
    char label[8];
    int units;
    KeyAction action;
    char ch;
};

enum View { V_LIST, V_ENTRY };
enum CState { C_IDLE, C_CONNECTING, C_OK, C_FAIL };

constexpr size_t kMaxField = 64;
constexpr int kMaxNets = 20;
constexpr int64_t kConnectTimeoutMs = 15000;
constexpr int64_t kResultLingerMs = 1500;

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

// --- keyboard layers -------------------------------------------------------
void AppendChars(std::vector<KeyDef>& row, const char* s) {
    for (; *s != '\0'; ++s) {
        KeyDef k = {{*s, 0}, 1, K_CHAR, *s};
        row.push_back(k);
    }
}

KeyDef Special(const char* label, int units, KeyAction action) {
    KeyDef k = {};
    snprintf(k.label, sizeof(k.label), "%s", label);
    k.units = units;
    k.action = action;
    return k;
}

std::vector<std::vector<KeyDef>> MakeLayer(int layer) {
    std::vector<std::vector<KeyDef>> rows;
    if (layer == 0) {
        std::vector<KeyDef> r0, r1, r2, r3;
        AppendChars(r0, "qwertyuiop");
        AppendChars(r1, "asdfghjkl");
        r2.push_back(Special("↑", 1, K_SHIFT));
        AppendChars(r2, "zxcvbnm");
        r2.push_back(Special("删除", 2, K_BS));
        r3.push_back(Special("123", 2, K_LAYER));
        AppendChars(r3, ",");
        r3.push_back(Special("空格", 4, K_SPACE));
        AppendChars(r3, ".");
        r3.push_back(Special("确定", 2, K_OK));
        rows = {r0, r1, r2, r3};
    } else if (layer == 1) {
        std::vector<KeyDef> r0, r1, r2, r3;
        AppendChars(r0, "1234567890");
        AppendChars(r1, "-/:;()$&@\"");
        AppendChars(r2, "#+=.,?!'");
        r2.push_back(Special("删除", 2, K_BS));
        r3.push_back(Special("ABC", 2, K_LAYER));
        AppendChars(r3, "_");
        r3.push_back(Special("空格", 4, K_SPACE));
        AppendChars(r3, "-");
        r3.push_back(Special("确定", 2, K_OK));
        rows = {r0, r1, r2, r3};
    } else {
        std::vector<KeyDef> r0, r1, r2, r3;
        AppendChars(r0, "[]{}%*<>`~");
        AppendChars(r1, "^\\|!?,@");
        AppendChars(r2, "#$&()'\"");
        r2.push_back(Special("删除", 2, K_BS));
        r3.push_back(Special("ABC", 2, K_LAYER));
        r3.push_back(Special("空格", 6, K_SPACE));
        r3.push_back(Special("确定", 2, K_OK));
        rows = {r0, r1, r2, r3};
    }
    return rows;
}

const KeyDef* FindKey(const std::vector<std::vector<KeyDef>>& layer, char ch) {
    for (const auto& row : layer) {
        for (const auto& k : row) {
            if (k.action == K_CHAR && k.ch == ch) {
                return &k;
            }
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- app
class WifiApp : public MiniApp {
public:
    WifiApp() {
        self_ = this;
        for (int i = 0; i < 3; i++) {
            layers_[i] = MakeLayer(i);
        }
    }

    const char* name() const override { return "wifi"; }

    void Build(lv_obj_t* parent) override {
        root_ = parent;
        // widgets of the previous visit are gone
        list_ = nullptr;
        status_ = nullptr;
        kb_ = nullptr;
        ssid_label_ = pass_label_ = msg_label_ = nullptr;
        ssid_box_ = pass_box_ = show_btn_ = nullptr;
        // (Re)entering the app always starts on the network list, even if it was left on the
        // entry screen (the keyboard is only built by OpenEntry paths).
        BuildList();
    }

    // ---- list screen -----------------------------------------------------
    void BuildList() {
        view_ = V_LIST;
        const int32_t w = ui::ScreenWidth();
        ui::MakeTitleBar(root_, "WiFi", OnBack, this);
        status_ = ui::MakeLabel(root_, "", ui::text20, ui::kDim);
        lv_obj_set_width(status_, w - 48);
        lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(status_, 24, 70);

        list_ = ui::MakeContainer(root_, ui::kBg);
        lv_obj_set_style_bg_opa(list_, LV_OPA_TRANSP, 0);
        lv_obj_set_size(list_, w - 48, 272);
        lv_obj_set_pos(list_, 24, 100);
        lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(list_, LV_DIR_VER);
        lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(list_, 6, 0);

        lv_obj_t* scan = ui::MakeButton(root_, "扫描", ui::title28, 208, 60, ui::kCard, OnScan, this);
        lv_obj_set_pos(scan, 24, 386);
        lv_obj_t* manual = ui::MakeButton(root_, "手动输入", ui::title28, 208, 60, ui::kCard, OnManual, this);
        lv_obj_set_pos(manual, 248, 386);

        CollectRows();
        RebuildRows();
        UpdateStatus();
        if (nets_.empty() && !scanning_.load()) {
            StartScan();
        }
    }

    void CollectRows() {
        std::lock_guard<std::mutex> lock(nets_mu_);
        rows_.clear();
        for (const auto& n : nets_) {
            RowItem r;
            r.ssid = n.ssid;
            r.rssi = n.rssi;
            r.secured = n.secured;
            r.saved = FindSaved(n.ssid) >= 0;
            rows_.push_back(r);
        }
        // saved networks that are not in range right now
        for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
            bool seen = false;
            for (const auto& r : rows_) {
                if (r.ssid == item.ssid) {
                    seen = true;
                }
            }
            if (!seen) {
                RowItem r;
                r.ssid = item.ssid;
                r.saved = true;
                rows_.push_back(r);
            }
        }
    }

    void RebuildRows() {
        if (list_ == nullptr) {
            return;
        }
        lv_obj_clean(list_);
        const int32_t w = ui::ScreenWidth();
        int shown = 0;
        for (size_t i = 0; i < rows_.size() && shown < kMaxNets + 10; i++, shown++) {
            const RowItem& r = rows_[i];
            lv_obj_t* row = ui::MakeButton(list_, nullptr, nullptr, w - 48, 54, ui::kCard, OnRow,
                                           reinterpret_cast<void*>(static_cast<intptr_t>(i)));
            lv_obj_t* name = ui::MakeLabel(row, "", ui::text20, ui::kText);
            lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_width(name, 236);
            lv_obj_set_pos(name, 14, 16);
            ui::SetText(name, ui::Sanitize(r.ssid, ui::text20));

            std::string tag;
            uint32_t tag_color = ui::kDim;
            if (r.saved) {
                tag = "已保存";
            } else if (!r.secured) {
                tag = "开放";
                tag_color = ui::kGood;
            }
            if (!tag.empty()) {
                lv_obj_t* tl = ui::MakeLabel(row, "", ui::text20, tag_color);
                lv_obj_set_width(tl, 64);
                lv_obj_set_pos(tl, 250, 16);
                ui::SetText(tl, tag);
            }
            if (r.rssi > -100) {
                DrawBars(row, r.rssi);
            }
            if (r.saved) {
                lv_obj_t* forget = ui::MakeButton(row, "忘记", ui::text20, 68, 38, ui::kKey, OnForget,
                                                  reinterpret_cast<void*>(static_cast<intptr_t>(i)));
                lv_obj_set_pos(forget, 326, 8);
            }
        }
        if (rows_.empty()) {
            lv_obj_t* empty = ui::MakeLabel(list_, "", ui::text20, ui::kDim);
            lv_obj_set_width(empty, w - 48);
            lv_obj_set_style_text_align(empty, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(empty, 0, 90);
            ui::SetText(empty, scanning_.load() ? "正在搜索…" : "没有找到网络");
        }
        ui::MakeEventsBubble(list_);
    }

    void DrawBars(lv_obj_t* row, int rssi) {
        const int level = rssi >= -60 ? 4 : rssi >= -70 ? 3 : rssi >= -80 ? 2 : 1;
        const int base_x = 418;
        const int base_y = 43;
        for (int i = 0; i < 4; i++) {
            const int h = 6 + i * 4;
            lv_obj_t* bar = ui::MakeContainer(row, (i < level) ? ui::kText : ui::kBorder);
            lv_obj_set_size(bar, 4, h);
            lv_obj_set_pos(bar, base_x - (3 - i) * 7, base_y - h);
        }
    }

    std::string StatusText() {
        auto& wifi = WifiManager::GetInstance();
        if (!notice_.empty() && NowMs() < notice_until_) {
            return notice_;
        }
        if (cstate_ == C_CONNECTING) {
            return "正在连接…";
        }
        if (scanning_.load()) {
            return "正在搜索…";
        }
        if (wifi.IsConnected()) {
            return "已连接: " + ui::Sanitize(wifi.GetSsid(), ui::text20);
        }
        std::lock_guard<std::mutex> lock(nets_mu_);
        if (nets_.empty()) {
            return "没有找到网络";
        }
        char buf[48];
        snprintf(buf, sizeof(buf), "找到 %d 个网络", static_cast<int>(nets_.size()));
        return buf;
    }

    void UpdateStatus() {
        if (status_ != nullptr) {
            ui::SetText(status_, StatusText());
        }
    }

    void StartScan() {
        if (scanning_.exchange(true)) {
            return;
        }
        scan_done_ = false;
        UpdateStatus();
        if (list_ != nullptr) {
            RebuildRows();
        }
        xTaskCreate(ScanTask, "apps_wifi_scan", 6144, this, 3, nullptr);
    }

    static void ScanTask(void* arg) {
        auto* self = static_cast<WifiApp*>(arg);
        std::vector<Net> result = self->RunScan();
        {
            std::lock_guard<std::mutex> lock(self->nets_mu_);
            self->nets_ = result;
        }
        self->scan_done_ = true;
        self->scanning_.store(false);
        vTaskDelete(nullptr);
    }

    // Runs in its own task (never with the LVGL lock held). The station is stopped while scanning
    // so that its scan-done handler cannot consume our results.
    std::vector<Net> RunScan() {
        auto& wifi = WifiManager::GetInstance();
        const bool config_mode = wifi.IsConfigMode();
        wifi.StopStation();
        if (config_mode) {
            esp_wifi_set_mode(WIFI_MODE_APSTA);
        } else {
            esp_wifi_set_mode(WIFI_MODE_STA);
        }
        esp_wifi_start();
        vTaskDelay(pdMS_TO_TICKS(60));
        wifi_scan_config_t cfg = {};
        cfg.show_hidden = true;
        cfg.scan_time.active.min = 40;
        cfg.scan_time.active.max = 80;
        cfg.scan_time.passive = 120;
        std::map<std::string, Net> merged;
        for (int attempt = 0; attempt < 2; attempt++) {
            esp_err_t err = esp_wifi_scan_start(&cfg, true);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "scan start failed: %s", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(300));
                continue;
            }
            uint16_t ap_num = 0;
            esp_wifi_scan_get_ap_num(&ap_num);
            std::vector<wifi_ap_record_t> recs(ap_num);
            uint16_t n = static_cast<uint16_t>(recs.size());
            if (n > 0) {
                esp_wifi_scan_get_ap_records(&n, recs.data());
            }
            esp_wifi_clear_ap_list();
            for (uint16_t i = 0; i < n; i++) {
                Net net;
                net.ssid.assign(reinterpret_cast<const char*>(recs[i].ssid), strnlen(reinterpret_cast<const char*>(recs[i].ssid), 32));
                if (net.ssid.empty()) {
                    continue;
                }
                net.rssi = recs[i].rssi;
                net.secured = recs[i].authmode != WIFI_AUTH_OPEN;
                net.channel = recs[i].primary;
                auto it = merged.find(net.ssid);
                if (it == merged.end() || it->second.rssi < net.rssi) {
                    merged[net.ssid] = net;
                }
            }
            if (!merged.empty()) {
                break;
            }
        }
        if (config_mode) {
            esp_wifi_set_mode(WIFI_MODE_AP);
        } else {
            esp_wifi_stop();
            wifi.StartStation();
        }
        std::vector<Net> out;
        for (auto& kv : merged) {
            out.push_back(kv.second);
        }
        std::sort(out.begin(), out.end(), [](const Net& a, const Net& b) { return a.rssi > b.rssi; });
        if (out.size() > kMaxNets) {
            out.resize(kMaxNets);
        }
        ESP_LOGI(TAG, "scan finished: %d networks", static_cast<int>(out.size()));
        return out;
    }

    int FindSaved(const std::string& ssid) {
        const auto& list = SsidManager::GetInstance().GetSsidList();
        for (size_t i = 0; i < list.size(); i++) {
            if (list[i].ssid == ssid) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void Forget(const std::string& ssid) {
        const int idx = FindSaved(ssid);
        if (idx < 0) {
            ESP_LOGW(TAG, "forget: %s is not saved", ssid.c_str());
            return;
        }
        SsidManager::GetInstance().RemoveSsid(idx);
        auto& wifi = WifiManager::GetInstance();
        if (wifi.IsConnected() && wifi.GetSsid() == ssid) {
            wifi.StopStation();
            wifi.StartStation();
        }
        ESP_LOGI(TAG, "forgot %s", ssid.c_str());
        notice_ = "已删除";
        notice_until_ = NowMs() + 2000;
        if (view_ == V_LIST) {
            CollectRows();
            RebuildRows();
        }
    }

    // ---- entry screen ----------------------------------------------------
    void OpenNetwork(int idx) {
        std::lock_guard<std::mutex> lock(nets_mu_);
        if (idx < 0 || idx >= static_cast<int>(nets_.size())) {
            return;
        }
        const Net& n = nets_[idx];
        ssid_ = n.ssid;
        channel_ = n.channel;
        secured_ = n.secured;
        const int saved = FindSaved(n.ssid);
        pass_ = (saved >= 0) ? SsidManager::GetInstance().GetSsidList()[saved].password : "";
        from_list_ = true;
        OpenEntry();
    }

    void ManualEntry() {
        ssid_.clear();
        pass_.clear();
        channel_ = 0;
        secured_ = false;
        from_list_ = false;
        OpenEntry();
    }

    void OpenEntry() {
        view_ = V_ENTRY;
        editing_pass_ = from_list_ && !ssid_.empty();
        layer_ = 0;
        shift_ = false;
        cstate_ = C_IDLE;
        SetMsg(from_list_ ? (pass_.empty() ? "" : "已保存") : "", ui::kDim);
        if (root_ != nullptr && MiniAppHost::Instance().current() == this) {
            // we are on screen: rebuild in place
            lv_obj_clean(root_);
            list_ = nullptr;
            status_ = nullptr;
            BuildEntry();
            ui::MakeEventsBubble(root_);
        }
    }

    void BackToList() {
        view_ = V_LIST;
        if (cstate_ == C_CONNECTING) {
            // keep the connection attempt running, just show the list
        }
        if (root_ != nullptr && MiniAppHost::Instance().current() == this) {
            lv_obj_clean(root_);
            ssid_label_ = pass_label_ = msg_label_ = nullptr;
            ssid_box_ = pass_box_ = show_btn_ = nullptr;
            kb_ = nullptr;
            BuildList();
            ui::MakeEventsBubble(root_);
        }
    }

    void BuildEntry() {
        const int32_t w = ui::ScreenWidth();
        ui::MakeTitleBar(root_, "WiFi", OnBackEntry, this);
        lv_obj_t* l1 = ui::MakeLabel(root_, "名称", ui::text20, ui::kDim);
        lv_obj_set_pos(l1, 24, 86);
        ssid_box_ = ui::MakeButton(root_, nullptr, nullptr, w - 48 - 64, 48, ui::kField, OnFieldSsid, this);
        lv_obj_set_style_radius(ssid_box_, 12, 0);
        lv_obj_set_pos(ssid_box_, 88, 72);
        ssid_label_ = ui::MakeLabel(ssid_box_, "", ui::key22, ui::kText);
        lv_obj_set_pos(ssid_label_, 12, 10);
        lv_obj_set_width(ssid_label_, w - 48 - 64 - 24);

        lv_obj_t* l2 = ui::MakeLabel(root_, "密码", ui::text20, ui::kDim);
        lv_obj_set_pos(l2, 24, 142);
        pass_box_ = ui::MakeButton(root_, nullptr, nullptr, 264, 48, ui::kField, OnFieldPass, this);
        lv_obj_set_style_radius(pass_box_, 12, 0);
        lv_obj_set_pos(pass_box_, 88, 128);
        pass_label_ = ui::MakeLabel(pass_box_, "", ui::key22, ui::kText);
        lv_obj_set_pos(pass_label_, 12, 10);
        lv_obj_set_width(pass_label_, 240);
        show_btn_ = ui::MakeButton(root_, "显示", ui::text20, 92, 44, ui::kCard, OnShow, this);
        lv_obj_set_pos(show_btn_, 364, 130);

        msg_label_ = ui::MakeLabel(root_, "", ui::text20, ui::kDim);
        lv_obj_set_width(msg_label_, w - 48);
        lv_obj_set_style_text_align(msg_label_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(msg_label_, 24, 180);

        kb_ = ui::MakeContainer(root_, ui::kBg);
        lv_obj_set_style_bg_opa(kb_, LV_OPA_TRANSP, 0);
        lv_obj_set_size(kb_, w - 48, 222);
        lv_obj_set_pos(kb_, 24, 210);

        lv_obj_t* hint = ui::MakeLabel(root_, "按 KEY 键退出", ui::text20, ui::kDim);
        lv_obj_set_width(hint, w - 48);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(hint, 24, 444);

        BuildKeyboard();
        RefreshFields();
    }

    void BuildKeyboard() {
        if (kb_ == nullptr) {
            return;
        }
        lv_obj_clean(kb_);
        keys_.clear();
        shift_btn_ = nullptr;
        const auto& rows = layers_[layer_];
        const int32_t area_w = lv_obj_get_style_width(kb_, LV_PART_MAIN);  // style value: coords may lag behind right after creation
        const int gap = 6;
        const int key_h = 48;
        int max_units = 1;
        for (const auto& row : rows) {
            int u = 0;
            for (const auto& k : row) {
                u += k.units;
            }
            max_units = std::max(max_units, u);
        }
        const int unit = (area_w - (max_units - 1) * gap) / max_units;
        int y = 0;
        for (const auto& row : rows) {
            int total = 0;
            int units = 0;
            for (const auto& k : row) {
                units += k.units;
            }
            total = units * unit + (static_cast<int>(row.size()) - 1) * gap;
            int x = (area_w - total) / 2;
            for (const auto& k : row) {
                const int kw = k.units * unit + (k.units - 1) * gap;
                const int index = static_cast<int>(keys_.size());
                keys_.push_back(k);
                lv_obj_t* b = ui::MakeButton(kb_, k.label, ui::key22, kw, key_h, ui::kKey, OnKey, reinterpret_cast<void*>(static_cast<intptr_t>(index)));
                lv_obj_set_style_radius(b, 10, 0);
                lv_obj_set_pos(b, x, y);
                if (k.action == K_SHIFT) {
                    shift_btn_ = b;
                }
                x += kw + gap;
            }
            y += key_h + gap;
        }
        UpdateShiftVisual();
    }

    void UpdateShiftVisual() {
        if (shift_btn_ != nullptr) {
            lv_obj_set_style_bg_color(shift_btn_, lv_color_hex(shift_ ? ui::kAccent : ui::kKey), 0);
        }
    }

    void SetMsg(const std::string& text, uint32_t color) {
        msg_ = text;
        msg_color_ = color;
        if (msg_label_ != nullptr) {
            ui::SetText(msg_label_, text);
            ui::SetTextColor(msg_label_, color);
        }
    }

    std::string& Field() {
        return editing_pass_ ? pass_ : ssid_;
    }

    std::string DisplayPass() {
        if (show_pass_) {
            return pass_;
        }
        return std::string(pass_.size(), '*');
    }

    void RefreshFields() {
        if (ssid_label_ == nullptr) {
            return;
        }
        ui::SetTextTail(ssid_label_, ui::Sanitize(ssid_, ui::key22), lv_obj_get_style_width(ssid_label_, LV_PART_MAIN));
        ui::SetTextTail(pass_label_, ui::Sanitize(DisplayPass(), ui::key22), lv_obj_get_style_width(pass_label_, LV_PART_MAIN));
        if (ssid_box_ != nullptr && pass_box_ != nullptr) {
            const bool pass_active = editing_pass_;
            lv_obj_set_style_border_width(ssid_box_, pass_active ? 0 : 2, 0);
            lv_obj_set_style_border_color(ssid_box_, lv_color_hex(ui::kAccent), 0);
            lv_obj_set_style_border_opa(ssid_box_, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(pass_box_, pass_active ? 2 : 0, 0);
            lv_obj_set_style_border_color(pass_box_, lv_color_hex(ui::kAccent), 0);
            lv_obj_set_style_border_opa(pass_box_, LV_OPA_COVER, 0);
        }
        if (show_btn_ != nullptr) {
            lv_obj_t* l = lv_obj_get_child(show_btn_, 0);
            ui::SetText(l, show_pass_ ? "隐藏" : "显示");
        }
    }

    // ---- editing (shared by touch and serial) ---------------------------
    void OnKeyAction(KeyAction action, char ch) {
        auto& f = Field();
        switch (action) {
            case K_CHAR: {
                char c = ch;
                if (layer_ == 0 && shift_) {
                    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    shift_ = false;
                    UpdateShiftVisual();
                }
                if (f.size() < kMaxField) {
                    f.push_back(c);
                }
                break;
            }
            case K_SHIFT:
                shift_ = !shift_;
                UpdateShiftVisual();
                break;
            case K_BS:
                if (!f.empty()) {
                    f.pop_back();
                }
                break;
            case K_LAYER:
                layer_ = (layer_ + 1) % 3;
                shift_ = false;
                BuildKeyboard();
                break;
            case K_SPACE:
                if (f.size() < kMaxField) {
                    f.push_back(' ');
                }
                break;
            case K_OK:
                if (!editing_pass_) {
                    editing_pass_ = true;
                } else {
                    Connect();
                }
                break;
        }
        RefreshFields();
    }

    // Simulates a press on key `index` of the current layer (same path as a touch).
    void TapKey(int index) {
        if (index < 0 || index >= static_cast<int>(keys_.size())) {
            return;
        }
        const KeyDef k = keys_[index];  // copy: K_LAYER rebuilds keys_
        OnKeyAction(k.action, k.ch);
    }

    void TapAction(KeyAction action, char ch = 0) {
        OnKeyAction(action, ch);
    }

    void SetLayer(int layer) {
        layer = ((layer % 3) + 3) % 3;
        if (layer_ != layer) {
            layer_ = layer;
            shift_ = false;
            BuildKeyboard();
        }
    }

    // Types `text` by pressing the soft keys one character at a time. Returns false if a
    // character cannot be typed (non-ASCII).
    bool TypeString(const std::string& text) {
        if (view_ != V_ENTRY) {
            ManualEntry();
        }
        bool ok = true;
        for (char ch : text) {
            unsigned char u = static_cast<unsigned char>(ch);
            if (u < 0x20 || u > 0x7E) {
                ok = false;
                continue;
            }
            if (std::isalpha(u)) {
                SetLayer(0);
                const bool upper = std::isupper(u) != 0;
                if (upper != shift_) {
                    TapAction(K_SHIFT);
                }
                TapAction(K_CHAR, static_cast<char>(std::tolower(u)));
            } else if (u == ' ') {
                TapAction(K_SPACE);
            } else {
                const KeyDef* found = FindKey(layers_[1], ch);
                int layer = 1;
                if (found == nullptr) {
                    found = FindKey(layers_[2], ch);
                    layer = 2;
                }
                if (found == nullptr) {
                    ok = false;
                    continue;
                }
                SetLayer(layer);
                TapAction(K_CHAR, ch);
            }
        }
        RefreshFields();
        return ok;
    }

    // ---- connecting -------------------------------------------------------
    bool Connect() {
        if (ssid_.empty()) {
            SetMsg("名称不能为空", ui::kErr);
            return false;
        }
        if (secured_ && pass_.empty()) {
            SetMsg("密码不能为空", ui::kErr);
            return false;
        }
        auto& sm = SsidManager::GetInstance();
        had_old_ = false;
        for (const auto& item : sm.GetSsidList()) {
            if (item.ssid == ssid_) {
                old_ = item;
                had_old_ = true;
            }
        }
        sm.AddSsid(ssid_, pass_, channel_);
        pending_ssid_ = ssid_;
        cstate_ = C_CONNECTING;
        c_start_ms_ = NowMs();
        auto& wifi = WifiManager::GetInstance();
        wifi.StopStation();
        wifi.StartStation();
        SetMsg("正在连接…", ui::kAccent);
        ESP_LOGI(TAG, "connecting to %s", ssid_.c_str());
        return true;
    }

    void ConnectFailed() {
        auto& sm = SsidManager::GetInstance();
        if (had_old_) {
            sm.AddSsid(old_.ssid, old_.password, old_.channel);
        } else {
            const auto& list = sm.GetSsidList();
            if (!list.empty() && list.front().ssid == pending_ssid_) {
                sm.RemoveSsid(0);
            }
        }
        auto& wifi = WifiManager::GetInstance();
        wifi.StopStation();
        wifi.StartStation();
        cstate_ = C_FAIL;
        done_at_ms_ = NowMs();
        SetMsg("连接失败，请检查密码", ui::kErr);
        ESP_LOGW(TAG, "connect to %s failed", pending_ssid_.c_str());
    }

    void Tick() override {
        const int64_t now = NowMs();
        if (view_ == V_LIST) {
            if (scan_done_.exchange(false)) {
                CollectRows();
                RebuildRows();
            }
            UpdateStatus();
            if (!notice_.empty() && now > notice_until_) {
                notice_.clear();
            }
        }
        if (cstate_ == C_CONNECTING) {
            auto& wifi = WifiManager::GetInstance();
            if (wifi.IsConnected() && wifi.GetSsid() == pending_ssid_) {
                cstate_ = C_OK;
                done_at_ms_ = now;
                SetMsg("连接成功", ui::kGood);
                ESP_LOGI(TAG, "connected to %s (%s)", pending_ssid_.c_str(), wifi.GetIpAddress().c_str());
            } else if (now - c_start_ms_ > kConnectTimeoutMs) {
                ConnectFailed();
            }
        } else if ((cstate_ == C_OK || cstate_ == C_FAIL) && view_ == V_ENTRY && now - done_at_ms_ > kResultLingerMs) {
            if (cstate_ == C_OK) {
                BackToList();
            } else {
                cstate_ = C_IDLE;  // stay on the entry screen so the password can be corrected
            }
        }
    }

    // ---- serial ----------------------------------------------------------
    bool Command(const std::string& line) override {
        std::string word;
        std::string rest;
        mini::SplitCommand(line, word, rest);
        auto& wifi = WifiManager::GetInstance();
        if (word == "scan") {
            if (view_ != V_LIST) {
                BackToList();
            }
            StartScan();
            printf("[WIFI] scanning\n");
            return true;
        }
        if (word == "list") {
            std::lock_guard<std::mutex> lock(nets_mu_);
            for (size_t i = 0; i < nets_.size(); i++) {
                printf("[WIFI] %2d %-32s rssi=%d %s ch=%u%s\n", static_cast<int>(i), nets_[i].ssid.c_str(), nets_[i].rssi,
                       nets_[i].secured ? "secured" : "open", nets_[i].channel, FindSaved(nets_[i].ssid) >= 0 ? " saved" : "");
            }
            printf("[WIFI] %d networks, connected=%d ssid=%s ip=%s\n", static_cast<int>(nets_.size()), wifi.IsConnected() ? 1 : 0,
                   wifi.GetSsid().c_str(), wifi.GetIpAddress().c_str());
            return true;
        }
        if (word == "open") {
            OpenNetwork(atoi(rest.c_str()));
            printf("[WIFI] entry ssid='%s' pass_len=%d editing=%s\n", ssid_.c_str(), static_cast<int>(pass_.size()), editing_pass_ ? "pass" : "ssid");
            return true;
        }
        if (word == "manual") {
            ManualEntry();
            printf("[WIFI] manual entry\n");
            return true;
        }
        if (word == "fld") {
            EnsureEntry();
            if (rest == "ssid") {
                editing_pass_ = false;
            } else if (rest == "pass" || rest == "password") {
                editing_pass_ = true;
            }
            RefreshFields();
            printf("[WIFI] editing %s\n", editing_pass_ ? "pass" : "ssid");
            return true;
        }
        if (word == "type") {
            EnsureEntry();
            const bool ok = TypeString(rest);
            printf("[WIFI] typed ssid='%s' pass_len=%d%s\n", ssid_.c_str(), static_cast<int>(pass_.size()), ok ? "" : " (some chars skipped)");
            return true;
        }
        if (word == "key") {
            EnsureEntry();
            if (rest == "shift") {
                TapAction(K_SHIFT);
            } else if (rest == "bs") {
                TapAction(K_BS);
            } else if (rest == "layer" || rest == "alt") {
                TapAction(K_LAYER);
            } else if (rest == "space") {
                TapAction(K_SPACE);
            } else if (rest == "ok" || rest == "enter") {
                TapAction(K_OK);
            } else {
                printf("[WIFI] usage: key shift|bs|layer|space|ok\n");
            }
            printf("[WIFI] ssid='%s' pass_len=%d layer=%d shift=%d\n", ssid_.c_str(), static_cast<int>(pass_.size()), layer_, shift_ ? 1 : 0);
            return true;
        }
        if (word == "show") {
            EnsureEntry();
            show_pass_ = true;
            RefreshFields();
            return true;
        }
        if (word == "hide") {
            EnsureEntry();
            show_pass_ = false;
            RefreshFields();
            return true;
        }
        if (word == "connect") {
            EnsureEntry();
            const bool ok = Connect();
            printf("[WIFI] connect %s\n", ok ? "started" : "rejected");
            return true;
        }
        if (word == "forget") {
            std::string ssid = rest;
            if (!ssid.empty() && std::isdigit(static_cast<unsigned char>(ssid[0])) && ssid.find(' ') == std::string::npos) {
                const int idx = atoi(ssid.c_str());
                if (idx >= 0 && idx < static_cast<int>(rows_.size())) {
                    ssid = rows_[idx].ssid;
                }
            }
            Forget(ssid);
            printf("[WIFI] forget '%s' done\n", ssid.c_str());
            return true;
        }
        if (word == "saved") {
            const auto& list = SsidManager::GetInstance().GetSsidList();
            for (size_t i = 0; i < list.size(); i++) {
                printf("[WIFI] saved %d: %s\n", static_cast<int>(i), list[i].ssid.c_str());
            }
            printf("[WIFI] %d saved\n", static_cast<int>(list.size()));
            return true;
        }
        if (word == "state") {
            printf("[WIFI] view=%s cstate=%d layer=%d shift=%d ssid='%s' pass_len=%d nets=%d scanning=%d connected=%d\n",
                   view_ == V_LIST ? "list" : "entry", static_cast<int>(cstate_), layer_, shift_ ? 1 : 0, ssid_.c_str(),
                   static_cast<int>(pass_.size()), static_cast<int>(nets_.size()), scanning_.load() ? 1 : 0,
                   wifi.IsConnected() ? 1 : 0);
            return true;
        }
        if (word == "back") {
            if (view_ == V_ENTRY) {
                BackToList();
            } else {
                MiniAppHost::Instance().BackToLauncher();
            }
            return true;
        }
        if (word == "home") {
            MiniAppHost::Instance().BackToLauncher();
            return true;
        }
        return false;
    }

    void EnsureEntry() {
        if (view_ != V_ENTRY) {
            ManualEntry();
        }
    }

    void SelfTest(int& pass, int& fail) override {
        ManualEntry();
        mini::Check(view_ == V_ENTRY, "manual entry opens the input screen", pass, fail);
        mini::Check(ssid_.empty() && pass_.empty(), "fields start empty", pass, fail);
        mini::Check(!editing_pass_ && layer_ == 0 && !shift_, "editing the name on the letter layer", pass, fail);
        const bool typed = TypeString("My_WiFi 5!");
        mini::Check(typed && ssid_ == "My_WiFi 5!", "typed 'My_WiFi 5!' into the name field", pass, fail);
        Command("fld pass");
        mini::Check(editing_pass_, "'fld pass' switches to the password field", pass, fail);
        TypeString("p@ss:123");
        mini::Check(pass_ == "p@ss:123", "typed 'p@ss:123' into the password field", pass, fail);
        TapAction(K_BS);
        mini::Check(pass_ == "p@ss:12", "backspace removes the last character", pass, fail);
        SetLayer(0);
        TapAction(K_SHIFT);
        TapAction(K_CHAR, 'a');
        mini::Check(pass_ == "p@ss:12A" && !shift_, "shift applies to one letter only", pass, fail);
        TapAction(K_CHAR, 'b');
        mini::Check(pass_.back() == 'b', "next letter is lowercase again", pass, fail);
        const int l0 = layer_;
        TapAction(K_LAYER);
        TapAction(K_LAYER);
        TapAction(K_LAYER);
        mini::Check(layer_ == l0, "layer key cycles letters -> digits -> symbols -> letters", pass, fail);
        std::string all;
        for (int l = 0; l < 3; l++) {
            for (const auto& row : layers_[l]) {
                for (const auto& k : row) {
                    if (k.action == K_CHAR) {
                        all.push_back(k.ch);
                    }
                }
            }
        }
        for (char c = 'a'; c <= 'z'; c++) {
            all.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
        all.push_back(' ');
        int missing = 0;
        for (int c = 0x21; c < 0x7F; c++) {
            if (all.find(static_cast<char>(c)) == std::string::npos) {
                missing++;
            }
        }
        mini::Check(missing == 0, "keyboard covers all 95 printable ASCII characters", pass, fail);
        mini::Check(!TypeString("中"), "non-ASCII characters are rejected by the keyboard", pass, fail);
        // long input is capped (types into whichever field is active at this point)
        std::string long_text(80, 'x');
        TypeString(long_text);
        const std::string& active = editing_pass_ ? pass_ : ssid_;
        mini::Check(active.size() == kMaxField, "input is capped at 64 characters", pass, fail);
        ssid_.clear();
        pass_.clear();
        ManualEntry();
        mini::Check(!Connect(), "connect with an empty name is rejected", pass, fail);
        mini::Check(msg_ == "名称不能为空", "empty-name message shown", pass, fail);
        ssid_ = "open-net";
        secured_ = true;
        mini::Check(!Connect(), "connect with an empty password for a secured network is rejected", pass, fail);
        mini::Check(msg_ == "密码不能为空", "empty-password message shown", pass, fail);
        mini::Check(ui::Sanitize(std::string("a\x01\xff" "b", 4), ui::text20) == "a??b", "undisplayable bytes become '?'", pass, fail);
        BackToList();
        mini::Check(view_ == V_LIST, "'back' returns to the network list", pass, fail);
        StartScan();
        for (int i = 0; i < 200 && scanning_.load(); i++) {
            Tick();
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        Tick();
        mini::Check(!scanning_.load(), "scan finishes", pass, fail);
        {
            std::lock_guard<std::mutex> lock(nets_mu_);
            mini::Check(!nets_.empty(), "scan finds at least one network (needs a live AP)", pass, fail);
            if (!nets_.empty()) {
                for (size_t i = 1; i < nets_.size(); i++) {
                    if (nets_[i - 1].rssi < nets_[i].rssi) {
                        mini::Check(false, "networks sorted by signal", pass, fail);
                        break;
                    }
                }
            }
        }
        BackToList();
        mini::Check(FindSaved("no-such-ssid-for-test") == -1, "FindSaved misses an unknown name", pass, fail);
    }

private:
    struct RowItem {
        std::string ssid;
        int rssi = -100;
        bool secured = true;
        bool saved = false;
    };
    using SavedItem = SsidItem;  // what SsidManager hands back

    // The button's user_data carries its index, so the app pointer goes through this singleton.
    static inline WifiApp* self_ = nullptr;

    // ---- LVGL callbacks ---------------------------------------------------
    static void OnBack(lv_event_t* e) {
        MiniAppHost::Instance().BackToLauncher();
    }
    static void OnBackEntry(lv_event_t* e) {
        self_->BackToList();
    }
    static void OnScan(lv_event_t* e) {
        self_->StartScan();
    }
    static void OnManual(lv_event_t* e) {
        self_->ManualEntry();
    }
    static void OnRow(lv_event_t* e) {
        self_->OnRowClicked(IndexOf(e));
    }
    static void OnForget(lv_event_t* e) {
        self_->OnForgetClicked(IndexOf(e));
    }
    static void OnFieldSsid(lv_event_t* e) {
        self_->editing_pass_ = false;
        self_->RefreshFields();
    }
    static void OnFieldPass(lv_event_t* e) {
        self_->editing_pass_ = true;
        self_->RefreshFields();
    }
    static void OnShow(lv_event_t* e) {
        self_->show_pass_ = !self_->show_pass_;
        self_->RefreshFields();
    }
    static int IndexOf(lv_event_t* e) {
        return static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    }
    static void OnKey(lv_event_t* e) {
        self_->TapKey(IndexOf(e));
    }

    void OnRowClicked(int idx) {
        if (idx < 0 || idx >= static_cast<int>(rows_.size())) {
            return;
        }
        const RowItem r = rows_[idx];
        int net_idx = -1;
        {
            std::lock_guard<std::mutex> lock(nets_mu_);
            for (size_t i = 0; i < nets_.size(); i++) {
                if (nets_[i].ssid == r.ssid) {
                    net_idx = static_cast<int>(i);
                    break;
                }
            }
        }
        if (net_idx >= 0) {
            OpenNetwork(net_idx);
            return;
        }
        // saved but out of range: open with what we know
        const int saved = FindSaved(r.ssid);
        ssid_ = r.ssid;
        pass_ = (saved >= 0) ? SsidManager::GetInstance().GetSsidList()[saved].password : "";
        channel_ = 0;
        secured_ = true;
        from_list_ = true;
        OpenEntry();
    }

    void OnForgetClicked(int idx) {
        if (idx < 0 || idx >= static_cast<int>(rows_.size())) {
            return;
        }
        Forget(rows_[idx].ssid);
    }

    // ---- state ------------------------------------------------------------
    std::vector<std::vector<KeyDef>> layers_[3];
    std::vector<KeyDef> keys_;   // current layer, flattened

    lv_obj_t* root_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* kb_ = nullptr;
    lv_obj_t* shift_btn_ = nullptr;
    lv_obj_t* ssid_box_ = nullptr;
    lv_obj_t* pass_box_ = nullptr;
    lv_obj_t* ssid_label_ = nullptr;
    lv_obj_t* pass_label_ = nullptr;
    lv_obj_t* show_btn_ = nullptr;
    lv_obj_t* msg_label_ = nullptr;

    std::mutex nets_mu_;
    std::vector<Net> nets_;
    std::vector<RowItem> rows_;
    std::atomic<bool> scanning_{false};
    std::atomic<bool> scan_done_{false};
    std::string notice_;
    int64_t notice_until_ = 0;

    View view_ = V_LIST;
    std::string ssid_;
    std::string pass_;
    bool editing_pass_ = true;
    bool show_pass_ = false;
    bool shift_ = false;
    int layer_ = 0;
    bool from_list_ = false;
    bool secured_ = false;
    uint8_t channel_ = 0;
    std::string msg_;
    uint32_t msg_color_ = ui::kDim;

    CState cstate_ = C_IDLE;
    int64_t c_start_ms_ = 0;
    int64_t done_at_ms_ = 0;
    std::string pending_ssid_;
    bool had_old_ = false;
    SavedItem old_;
};

}  // namespace

MiniApp* CreateWifiApp() {
    return new WifiApp();
}
