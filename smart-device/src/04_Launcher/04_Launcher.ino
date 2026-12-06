// 04_Launcher：板子的主界面（应用入口）。
// 开机进主界面，上面是每个应用一个方块，点一下打开。
// 每个应用右上角都有一个"房子"按钮，点它回到主界面。
// 实体按键：
//   PWR  短按 = 回到主界面（看所有应用的入口）。它接在电源芯片 AXP2101 上，长按几秒是硬件直接断电，程序拦不住。
//   KEY  短按 = 退出当前应用，回主界面。BOOT 键作用相同。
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

// 实体按键引脚（说明见下面的"实体按键"一节）
constexpr int PIN_PWR = 16, PIN_KEY = 18, PIN_BOOT = 0;
bool pwrKeyRead();
void onButtonPress(const char *name);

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

    // 实体按键：没按时读到的是"松开"状态，说明引脚接对了
    check(pwrKeyRead() == false, "PWR key (GPIO16) reads released when not pressed");
    check(digitalRead(PIN_KEY) == HIGH, "KEY (GPIO18) reads released when not pressed");
    check(digitalRead(PIN_BOOT) == HIGH, "BOOT (GPIO0) reads released when not pressed");

    // 模拟按键事件：PWR 和 KEY 都回到主界面
    onTouchDown(t1x, ty);
    onTouchUp();
    check(current == volumeApp, "volume app open before button test");
    onButtonPress("PWR");
    check(current == launcherApp, "PWR press returns from volume app to launcher");
    onTouchDown(t2x, ty);
    onTouchUp();
    check(current == wifiApp, "wifi app open before button test");
    onButtonPress("KEY");
    check(current == launcherApp, "KEY press exits wifi app to launcher");
    onButtonPress("KEY");
    check(current == launcherApp, "KEY press on the launcher changes nothing");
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
  static uint32_t lastIdlePoll = 0;
  uint32_t now = millis();
  // 没有手指时不必每次循环都去读触摸芯片：中断脚为高就是没在按。
  // 留一个 30 毫秒一次的兜底读取，防止中断脚状态和实际不一致。
  if (!touching && !touch.isPressed() && now - lastIdlePoll < 30) return;
  lastIdlePoll = now;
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

// ---------- 实体按键 ----------
// PWR：接电源芯片 AXP2101 的 PWRON，电平同时镜像到 GPIO16（按住为高，松开为低）。
//      短按 = 回主界面；长按几秒由 AXP2101 硬件断电，与程序无关。
// KEY：GPIO18，板上标注为自定义按键，按下为低。BOOT（GPIO0）同样处理，按下为低。
bool pwrKeyRead() { return digitalRead(PIN_PWR) == HIGH; }

struct HardBtn {
  const char *name;
  int pin;
  bool activeLow;
  bool lastRaw = false;  // 上一次读到的原始状态（已按"正在按"换算）
  bool level = false;    // 消抖后的状态
  uint32_t lastChange = 0;
};
HardBtn hardBtns[3] = {
    {"PWR", PIN_PWR, false},
    {"KEY", PIN_KEY, true},
    {"BOOT", PIN_BOOT, true},
};

// 按键被按下时调用（串口命令 btn pwr/key/boot 也走这里，方便测试）
void onButtonPress(const char *name) {
  Serial.printf("[BTN] %s press (current app: %s)\n", name, current ? current->name() : "none");
  if (current == NULL || current == launcherApp) return;  // 已经在主界面：不动
  homePressed = false;
  showApp(launcherApp);
}

void pollButtons() {
  uint32_t now = millis();
  for (HardBtn &b : hardBtns) {
    bool raw = (digitalRead(b.pin) == (b.activeLow ? LOW : HIGH));
    if (raw != b.lastRaw) {  // 状态一变就重新计时，连续 30 毫秒不变才算数（消抖）
      b.lastRaw = raw;
      b.lastChange = now;
    }
    if (now - b.lastChange >= 30 && b.level != b.lastRaw) {
      b.level = b.lastRaw;
      if (b.level) onButtonPress(b.name);
    }
  }
}

// ---------- 串口命令 ----------
String cmdLine = "";

void printHelp() {
  Serial.println("commands: app volume | wifi   home   p <x> <y>   s   ?   h   btn pwr|key|boot");
  Serial.println("  app volume / app wifi  open an app (same as tapping its tile)");
  Serial.println("  home                   back to the launcher (same as the house button)");
  Serial.println("  p <x> <y>              inject one touch tap at screen coordinate");
  Serial.println("  s                      run the self test of the current screen");
  Serial.println("  ?                      status of the current screen");
  Serial.println("  h                      help");
  Serial.println("  btn pwr|key|boot       same as pressing that hardware button");
  Serial.println("inside an app it also accepts its own commands, e.g. in wifi: scan, nets, open 0, type <text>");
}

void handleCommand(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line == "home") showApp(launcherApp);
  else if (line == "app volume") showApp(volumeApp);
  else if (line == "app wifi") showApp(wifiApp);
  else if (line == "btn pwr") onButtonPress("PWR");
  else if (line == "btn key") onButtonPress("KEY");
  else if (line == "btn boot") onButtonPress("BOOT");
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
    Serial.printf("[STATUS] app=%s touch=%d wifi=%d draw=%lums flush=%lums heap=%u\n", current->name(), touch_ok,
                  WiFi.status(), (unsigned long)lastDrawTime(), (unsigned long)lastFlushTime(), ESP.getFreeHeap());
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

  // 实体按键引脚
  pinMode(PIN_PWR, INPUT);         // 由电源芯片输出电平，不用上拉
  pinMode(PIN_KEY, INPUT_PULLUP);  // 按下接地
  pinMode(PIN_BOOT, INPUT_PULLUP);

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
  pollButtons();
  if (touch_ok) pollTouch();
  if (current) current->tick();
  delay(1);  // 原来固定等 10 毫秒，触摸采样偏慢；现在 1 毫秒
}
