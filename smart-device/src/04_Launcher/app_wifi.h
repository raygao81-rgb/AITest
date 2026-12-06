// WiFi 应用：搜索附近的 WiFi，列表里点一个，用屏幕软键盘输入密码后连接。
// 两屏：
//   列表屏：扫描结果（名称、有没有锁、信号格数），可上下滑动；底部「扫描」「手动输入」
//   输入屏：名称框、密码框（可显示/隐藏）、软键盘（字母 / 数字 / 符号 三层）
// 连接成功的名称和密码会记住，下次打开应用自动连。
#pragma once
#include "app.h"
#include "ui.h"

class WifiApp : public App {
 public:
  const char *name() override { return "wifi"; }
  void enter() override;
  void exit() override;
  void draw() override;
  void tick() override;
  void touchDown(int x, int y) override;
  void touchMove(int x, int y) override;
  void touchUp() override;
  void command(String line) override;
  void selfTest() override;

 private:
  void startScan();
  void collectScan(int n);
  void printNets();
  void openNetwork(int idx);
  void manualEntry();
  void backToList();
  void okPress();
  void onConnected();
  void onConnectFailed();
  void cancelConnecting();
  void saveCred(const String &ssid, const String &pass);
  void loadCred();
  void clearCred();
  void applyKey(int r, int i);
  void tapKey(int r, int i);                 // 模拟点一下某个键（走真实的触摸判定）
  bool typeString(const String &text);       // 用软键盘逐个字符敲出 text，全部敲成功返回 true
  void insertChar(int ch);
  void backspace();
  String &activeField();
  int maxScroll();
  void clampScroll();
  String statusText();

  void drawList();
  void drawEntry();
  void drawField(int x0, int y0, int x1, int y1, const String &text, bool masked,
                 bool active, const char *placeholder);
  void drawKeyboard();
  void drawKey(int r, int i);                // 画一个键（含按下高亮）
  static UiRect fieldsRect();               // 两个输入框 + 显示按钮所在的区域
  void redrawKeysHot(int pr, int pi);       // 打字时的快速刷新：只推输入框和变了的一个键
  void printState();

  struct Net {
    String ssid;
    int rssi;
    bool secured;
  };

  enum View { V_LIST, V_ENTRY };
  enum CState { C_IDLE, C_CONNECTING, C_OK, C_FAIL };

  static const int MAX_NETS = 20;
  static const int MAX_FIELD = 64;
  static const uint32_t CONNECT_TIMEOUT_MS = 15000;

  Net nets[MAX_NETS];
  int netCount = 0;

  View view = V_LIST;
  int scroll = 0;
  bool dragging = false, moved = false;
  int dragY0 = 0, scroll0 = 0, btnDown = 0;

  bool scanning = false;
  int scanRetries = 0;          // 连续扫到 0 个网络的次数（最多自动重扫 2 次）
  uint32_t scanAgainAt = 0;     // 非零 = 到这个时间自动再扫一次
  CState cstate = C_IDLE;
  uint32_t cStart = 0, cDoneMs = 0;
  bool autoConn = false;
  uint32_t autoConnStart = 0;

  // 输入屏
  String fieldSsid, fieldPass;
  bool activeIsPass = true;
  bool showPass = false;
  bool fromList = true;
  int layer = 0;      // 0 字母 1 数字 2 符号
  bool shift = false;
  String msg;
  uint16_t msgColor = C_DIM;
  bool blinkOn = true;
  int pressedR = -1, pressedI = -1;
  bool backPressed = false;
  bool msgOnScreen = false;    // 提示行此刻屏幕上有没有字（决定要不要擦）

  // 断电记忆
  bool prefsOk = false;
  String savedSsid, savedPass;
};
