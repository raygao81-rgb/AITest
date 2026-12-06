// 04_Launcher：板子的主界面（应用入口）。
// 开机进主界面，上面是每个应用一个方块，点一下打开。
// 每个应用右上角都有一个"房子"按钮，点它回到主界面。
// 目前有两个应用：
//   音量   —— app_volume.cpp（调音量、放提示音）
//   WiFi   —— app_wifi.cpp（搜索 WiFi、软键盘输密码、连接）
// 电脑串口（USB）也能控制，方便不碰屏幕做自动化测试，命令见 printHelp()。
#include <WiFi.h>
#include "app.h"
#include "ui.h"
#include "app_volume.h"
#include "app_wifi.h"

// ---------- 主界面布局 ----------
constexpr int TILE_Y0 = 150, TILE_W = 196, TILE_H = 196;
constexpr int T_VOL_X = 32, T_WIFI_X = 252;
constexpr int TILE_ICON_CY = 228, TILE_LABEL_CY = 318;

class LauncherApp;

void onTouchDown(int x, int y);
void onTouchMove(int x, int y);
void onTouchUp();

// ---------- 小图标（用图形拼的，不用字库） ----------
void drawSpeakerIcon(int cx, int cy, uint16_t ink, uint16_t bg) {
  for (int r = 22; r <= 38; r += 16) {
    for (int d = 0; d < 3; d++) canvas->drawCircle(cx - 2, cy, r - d, ink);  // 声波
  }
  canvas->fillRect(cx - 46, cy - 44, 44, 88, bg);                            // 只留右半边的声波
  canvas->fillRect(cx - 36, cy - 12, 18, 24, ink);                           // 喇叭身
  canvas->fillTriangle(cx - 18, cy - 12, cx - 2, cy - 32, cx - 2, cy + 32, ink);  // 喇叭口
  canvas->fillTriangle(cx - 18, cy - 12, cx - 2, cy + 32, cx - 18, cy + 12, ink);
}

void drawWifiIcon(int cx, int cy, uint16_t ink, uint16_t bg) {
  int oy = cy + 18;
  for (int r = 16; r <= 44; r += 14) {
    for (int d = 0; d < 3; d++) canvas->drawCircle(cx, oy, r - d, ink);  // 三道弧
  }
  canvas->fillRect(cx - 50, oy + 1, 100, 50, bg);                          // 只留上半边
  canvas->fillCircle(cx, oy - 4, 6, ink);                                   // 最下面的点
}

// ---------- 主界面 ----------
class LauncherApp : public App {
 public:
  const char *name() override { return "launcher"; }

  void enter() override {
    pressed = 0;
    lastStatus = "-";  // 强制刷一次 WiFi 状态行
    redraw();
  }
  void exit() override { pressed = 0; }

  void draw() override {
    canvas->fillScreen(C_BG);
    drawTextCentered(&ui24, "应用", W / 2, 56, C_TEXT);
    drawTile(T_VOL_X, pressed == 1, "音量", 0);
    drawTile(T_WIFI_X, pressed == 2, "WiFi", 1);
    drawTextCentered(&ui16, "点一下打开应用", W / 2, 404, C_DIM);
    drawTextCentered(&ui16, statusLine().c_str(), W / 2, 436, C_DIM);
  }

  void tick() override {
    // WiFi 状态行变了才重画（最多半秒检查一次）
    uint32_t now = millis();
    if (now - lastCheck < 500) return;
    lastCheck = now;
    String s = statusLine();
    if (s != lastStatus) {
      lastStatus = s;
      redraw();
    }
  }

  void touchDown(int x, int y) override {
    int t = tileAt(x, y);
    if (t != pressed) {
      pressed = t;
      redraw();
    }
  }
  void touchMove(int x, int y) override {
    int t = tileAt(x, y);
    if (t != pressed) {
      pressed = t;
      redraw();
    }
  }
  void touchUp() override {
    int t = pressed;
    pressed = 0;
    if (t == 1) showApp(volumeApp);
    else if (t == 2) showApp(wifiApp);
    else redraw();
  }

  void command(String line) override {
    Serial.println("launcher commands: app volume  app wifi   (h = help)");
  }

  void selfTest() override {
    Serial.println("SELFTEST BEGIN (launcher)");
    passCount = failCount = 0;
    check(touch_ok, "touch controller online");
    int t1x = T_VOL_X + TILE_W / 2, t2x = T_WIFI_X + TILE_W / 2, ty = TILE_Y0 + TILE_H / 2;

    onTouchDown(t1x, ty);
    check(pressed == 1 && current == launcherApp, "holding volume tile highlights it without opening");
    onTouchUp();
    check(current == volumeApp, "tap volume tile opens the volume app");
    onTouchDown(HOME_CX, HOME_CY);
    check(homePressed, "home button highlights while held");
    onTouchUp();
    check(current == launcherApp && !homePressed, "home button returns to launcher");

    onTouchDown(t2x, ty);
    onTouchUp();
    check(current == wifiApp, "tap wifi tile opens the wifi app");
    onTouchDown(HOME_CX, HOME_CY);
    onTouchUp();
    check(current == launcherApp, "home button returns to launcher from wifi app");

    // 手指从方块上滑走再松开：不应该打开应用
    onTouchDown(t1x, ty);
    onTouchMove(t1x, 436);
    check(pressed == 0, "sliding finger off a tile cancels the highlight");
    onTouchUp();
    check(current == launcherApp, "releasing outside a tile opens nothing");

    // 主界面上没有主页按钮：点右上角不应有反应
    onTouchDown(HOME_CX, HOME_CY);
    check(!homePressed, "home button is ignored on the launcher itself");
    onTouchUp();
    check(current == launcherApp, "launcher stays after tapping its top-right corner");
    Serial.printf("SELFTEST END pass=%d fail=%d\n", passCount, failCount);
  }

 private:
  int pressed = 0;  // 手指正按着的方块：1 音量 2 WiFi，0 没有
  String lastStatus = "";
  uint32_t lastCheck = 0;

  static int tileAt(int x, int y) {
    if (y < TILE_Y0 || y > TILE_Y0 + TILE_H) return 0;
    if (x >= T_VOL_X && x <= T_VOL_X + TILE_W) return 1;
    if (x >= T_WIFI_X && x <= T_WIFI_X + TILE_W) return 2;
    return 0;
  }

  static void drawTile(int x, bool pressed, const char *label, int icon) {
    uint16_t bg = pressed ? C_BTN_DOWN : C_BTN;
    uint16_t ink = pressed ? RGB565_BLACK : C_TEXT;
    canvas->fillRoundRect(x, TILE_Y0, TILE_W, TILE_H, 28, bg);
    if (icon == 0) drawSpeakerIcon(x + TILE_W / 2, TILE_ICON_CY, ink, bg);
    else drawWifiIcon(x + TILE_W / 2, TILE_ICON_CY, ink, bg);
    drawTextCentered(&ui24, label, x + TILE_W / 2, TILE_LABEL_CY, ink);
  }

  static String statusLine() {
    if (WiFi.getMode() == 0) return "WiFi 未连接";
    if (WiFi.status() == WL_CONNECTED) return "WiFi 已连接 " + WiFi.SSID();
    return "WiFi 未连接";
  }
};

// ---------- 触摸分发：先看是不是主页按钮，不是再交给当前应用 ----------
void onTouchDown(int x, int y) {
  if (current == NULL) return;
  if (current != launcherApp && inCircle(x, y, HOME_CX, HOME_CY, HOME_R)) {
    homePressed = true;
    redraw();
    return;
  }
  current->touchDown(x, y);
}

void onTouchMove(int x, int y) {
  if (current == NULL) return;
  if (homePressed) {
    if (!inCircle(x, y, HOME_CX, HOME_CY, HOME_R)) {  // 手指滑走了：取消
      homePressed = false;
      redraw();
    }
    return;
  }
  current->touchMove(x, y);
}

void onTouchUp() {
  if (current == NULL) return;
  if (homePressed) {
    homePressed = false;
    showApp(launcherApp);
    return;
  }
  current->touchUp();
}

void pollTouch() {
  static bool touching = false;
  int16_t x[2], y[2];
  uint8_t n = touch.getPoint(x, y, 1);
  if (n > 0) {
    if (!touching) {
      touching = true;
      onTouchDown(x[0], y[0]);
    } else {
      onTouchMove(x[0], y[0]);
    }
  } else if (touching) {
    touching = false;
    onTouchUp();
  }
}

// ---------- 串口命令 ----------
String cmdLine = "";

void printHelp() {
  Serial.println("commands: app volume | wifi   home   p <x> <y>   s   ?   h");
  Serial.println("  app volume / app wifi  open an app (same as tapping its tile)");
  Serial.println("  home                   back to the launcher (same as the house button)");
  Serial.println("  p <x> <y>              inject one touch tap at screen coordinate");
  Serial.println("  s                      run the self test of the current screen");
  Serial.println("  ?                      status of the current screen");
  Serial.println("  h                      help");
  Serial.println("inside an app it also accepts its own commands, e.g. in wifi: scan, nets, open 0, type <text>");
}

void handleCommand(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line == "home") showApp(launcherApp);
  else if (line == "app volume") showApp(volumeApp);
  else if (line == "app wifi") showApp(wifiApp);
  else if (line.startsWith("p ")) {
    int sx = line.indexOf(' ');
    int sy = line.indexOf(' ', sx + 1);
    if (sy > sx) {
      onTouchDown(line.substring(sx + 1, sy).toInt(), line.substring(sy + 1).toInt());
      onTouchUp();
    }
  } else if (line == "s") {
    uiMuted = true;  // 自检时屏幕刷新会拖慢速度，先关掉
    current->selfTest();
    uiMuted = false;
    redraw();
  } else if (line == "h") printHelp();
  else if (line == "?") {
    Serial.printf("[STATUS] app=%s touch=%d wifi=%d flush=%lums heap=%u\n", current->name(), touch_ok,
                  WiFi.status(), (unsigned long)lastFlushTime(), ESP.getFreeHeap());
    current->command(line);
  } else current->command(line);
}

void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      handleCommand(cmdLine);
      cmdLine = "";
    } else {
      cmdLine += c;
    }
  }
}

// ---------- 主流程 ----------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("== 04_Launcher START ==");

  WiFi.mode(WIFI_STA);  // 开机就把 WiFi 打开，主界面右下角能显示连接状态

  uiInit();

  launcherApp = new LauncherApp();
  volumeApp = new VolumeApp();
  wifiApp = new WifiApp();
  showApp(launcherApp);

  printHelp();
  Serial.printf("[SYS] free heap=%u\n", ESP.getFreeHeap());
  Serial.println("== 04_Launcher READY ==");
}

void loop() {
  pollSerial();
  if (touch_ok) pollTouch();
  if (current) current->tick();
  delay(10);
}
