#include "app_wifi.h"
#include <WiFi.h>
#include <Preferences.h>

// ---------- 列表屏布局（480x480，内容留在圆角安全区内） ----------
constexpr int LIST_Y0 = 100, ROW_H = 42, LIST_Y1 = 394;
constexpr int BTN_Y0 = 406, BTN_Y1 = 460;
constexpr int BTN_SCAN_X0 = 24, BTN_SCAN_X1 = 228, BTN_MANUAL_X0 = 252, BTN_MANUAL_X1 = 456;

// ---------- 输入屏布局 ----------
constexpr int F_SSID_Y0 = 84, F_SSID_Y1 = 132, F_PASS_Y0 = 140, F_PASS_Y1 = 188;
constexpr int F_X0 = 24, F_X1 = 340, SHOW_X0 = 352, SHOW_X1 = 456;
constexpr int MSG_CY = 210;                                     // 提示文字的中线
constexpr int KB_Y0 = 228, KEY_H = 52, KEY_GAP = 5, KEY_W = 41, WIDE_W = 56;  // 软键盘

// ---------- 软键盘 ----------
// 三层：0 字母 1 数字和常用符号 2 其它符号。前三行每行一个字符串，第四行固定：切换、逗号、空格、句号、确定
static const char *ROWS[3][3] = {
  {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
  {"1234567890", "@#$&_+-()", "*\"':;!?"},
  {"~`%^*=\\|", "<>{}[]/", "*\"':;!?"},
};
static const char ROW3_CHARS[2] = {',', '.'};

enum KeyAct : uint8_t { K_CHAR, K_SHIFT, K_BS, K_ALT, K_OK };
struct Key {
  int x, w;
  KeyAct act;
  char ch;
};
static Key gKeys[3][4][10];
static int gKeyCount[3][4] = {{0}};
static Preferences prefs;

static int rowY(int r) { return KB_Y0 + r * (KEY_H + KEY_GAP); }

static void addKey(int layer, int r, int &x, int w, KeyAct act, char ch) {
  Key &k = gKeys[layer][r][gKeyCount[layer][r]++];
  k.x = x;
  k.w = w;
  k.act = act;
  k.ch = ch;
  x += w + KEY_GAP;
}

static void buildKeys() {
  for (int l = 0; l < 3; l++) {
    for (int r = 0; r < 3; r++) {
      int n = strlen(ROWS[l][r]);
      int wide = (r == 2) ? 2 * (WIDE_W + KEY_GAP) : 0;
      int total = wide + n * KEY_W + (n - 1) * KEY_GAP;
      int x = (W - total) / 2;
      gKeyCount[l][r] = 0;
      if (r == 2) addKey(l, r, x, WIDE_W, K_SHIFT, 0);
      for (int i = 0; i < n; i++) addKey(l, r, x, KEY_W, K_CHAR, ROWS[l][r][i]);
      if (r == 2) addKey(l, r, x, WIDE_W, K_BS, 0);
    }
    // 第四行：切换键(56) 逗号(41) 空格(241) 句号(41) 确定(56)
    int total = 2 * WIDE_W + 3 * KEY_W + 241 + 4 * KEY_GAP;
    int x = (W - total) / 2;
    gKeyCount[l][3] = 0;
    addKey(l, 3, x, WIDE_W, K_ALT, 0);
    addKey(l, 3, x, KEY_W, K_CHAR, ',');
    addKey(l, 3, x, 241, K_CHAR, ' ');
    addKey(l, 3, x, KEY_W, K_CHAR, '.');
    addKey(l, 3, x, WIDE_W, K_OK, 0);
  }
}

static char keyChar(const Key &k, bool shiftOn) {
  if (k.act == K_CHAR && shiftOn && k.ch >= 'a' && k.ch <= 'z') return k.ch - ('a' - 'A');
  return k.ch;
}

static const char *altLabel(int layer) { return layer == 0 ? "123" : (layer == 1 ? "#+=" : "ABC"); }

static void drawShiftIcon(int cx, int cy, uint16_t ink) {
  canvas->fillTriangle(cx, cy - 10, cx - 9, cy + 1, cx + 9, cy + 1, ink);
  canvas->fillRect(cx - 4, cy + 1, 8, 9, ink);
}

static void drawBsIcon(int cx, int cy, uint16_t ink, uint16_t bg) {
  canvas->fillTriangle(cx - 17, cy, cx - 7, cy - 10, cx - 7, cy + 10, ink);
  canvas->fillRect(cx - 7, cy - 10, 24, 20, ink);
  for (int i = 0; i < 2; i++) {
    canvas->drawLine(cx + 1 + i, cy - 4, cx + 9 + i, cy + 4, bg);
    canvas->drawLine(cx + 9 + i, cy - 4, cx + 1 + i, cy + 4, bg);
  }
}

static void drawLock(int x, int cy) {
  canvas->drawCircle(x + 6, cy - 3, 5, C_DIM);  // 锁梁
  canvas->fillRoundRect(x, cy - 1, 12, 10, 2, C_DIM);  // 锁体盖住锁梁下半截
}

static void drawBars(int x, int cy, int rssi) {
  int n = rssi >= -60 ? 4 : rssi >= -72 ? 3 : rssi >= -82 ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int h = 5 + i * 4;
    canvas->fillRect(x + i * 6, cy + 8 - h, 4, h, i < n ? C_TEXT : C_TRACK);
  }
}

static void drawButton(int x0, int x1, bool pressed, const char *label) {
  canvas->fillRoundRect(x0, BTN_Y0, x1 - x0, BTN_Y1 - BTN_Y0, 20, pressed ? C_BTN_DOWN : C_BTN);
  drawTextCentered(&ui16, label, (x0 + x1) / 2, (BTN_Y0 + BTN_Y1) / 2, C_TEXT);
}

static bool inRect(int x, int y, int x0, int y0, int x1, int y1) {
  return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

// ================= 生命周期 =================
void WifiApp::loadCred() {
  if (!prefsOk) {
    prefsOk = prefs.begin("wifi", false);
    savedSsid = prefs.getString("ssid", "");
    savedPass = prefs.getString("pass", "");
  }
}

void WifiApp::saveCred(const String &ssid, const String &pass) {
  loadCred();
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  savedSsid = ssid;
  savedPass = pass;
}

void WifiApp::clearCred() {
  loadCred();
  prefs.remove("ssid");
  prefs.remove("pass");
  savedSsid = "";
  savedPass = "";
}

void WifiApp::enter() {
  static bool keysBuilt = false;
  if (!keysBuilt) {
    buildKeys();
    keysBuilt = true;
  }
  loadCred();
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  view = V_LIST;
  scroll = 0;
  cstate = C_IDLE;
  msg = "";
  dragging = false;
  btnDown = 0;
  backPressed = false;
  pressedR = pressedI = -1;
  Serial.printf("[WIFI] enter mac=%s saved=%s status=%d\n", WiFi.macAddress().c_str(),
                savedSsid.isEmpty() ? "(none)" : savedSsid.c_str(), WiFi.status());
  redraw();
  if (!scanning && !autoConn) startScan();
}

void WifiApp::exit() {
  dragging = false;
  btnDown = 0;
  backPressed = false;
  pressedR = pressedI = -1;
}

// ================= 扫描 =================
void WifiApp::startScan() {
  if (scanning) return;
  scanning = true;
  WiFi.scanDelete();
  WiFi.scanNetworks(true /*async*/, true /*show_hidden*/);
  Serial.println("[WIFI] scan start");
  redraw();
}

void WifiApp::collectScan(int n) {
  uint32_t started = millis();
  netCount = 0;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;
    int rssi = WiFi.RSSI(i);
    bool secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    int found = -1;
    for (int j = 0; j < netCount; j++) {
      if (nets[j].ssid == ssid) found = j;
    }
    if (found >= 0) {
      if (rssi > nets[found].rssi) nets[found].rssi = rssi;  // 同名网络只留信号最强的
    } else if (netCount < MAX_NETS) {
      nets[netCount].ssid = ssid;
      nets[netCount].rssi = rssi;
      nets[netCount].secured = secured;
      netCount++;
    }
  }
  // 按信号从强到弱排
  for (int i = 1; i < netCount; i++) {
    Net t = nets[i];
    int j = i - 1;
    while (j >= 0 && nets[j].rssi < t.rssi) {
      nets[j + 1] = nets[j];
      j--;
    }
    nets[j + 1] = t;
  }
  WiFi.scanDelete();
  scanning = false;
  clampScroll();
  Serial.printf("[WIFI] scan done found=%d kept=%d\n", n, netCount);
  printNets();
  // 扫到 0 个：多半是 WiFi 芯片正在重连旧网络、没空扫描（串口会有 "sta is connecting" 报错）。
  // 稍后自动重扫，最多两次。
  if (n <= 0 && scanRetries < 2 && view == V_LIST) {
    scanRetries++;
    scanAgainAt = millis() + 2500;
    Serial.println("[WIFI] empty scan, will retry");
  } else {
    scanRetries = 0;
  }
  // 记住了网络但当前没连上：悄悄连一次
  if (!savedSsid.isEmpty() && WiFi.status() != WL_CONNECTED && !autoConn) {
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
    autoConn = true;
    autoConnStart = millis();
    Serial.printf("[WIFI] auto connect to %s\n", savedSsid.c_str());
  }
  redraw();
}

void WifiApp::printNets() {
  if (netCount == 0) Serial.println("       (no networks)");
  for (int i = 0; i < netCount; i++) {
    Serial.printf("       [%2d] %-32s rssi=%4d dBm %s\n", i, nets[i].ssid.c_str(), nets[i].rssi,
                  nets[i].secured ? "secured" : "open");
  }
}

// ================= 连接 =================
void WifiApp::openNetwork(int idx) {
  if (idx < 0 || idx >= netCount) return;
  view = V_ENTRY;
  fromList = true;
  fieldSsid = nets[idx].ssid;
  fieldPass = "";
  activeIsPass = nets[idx].secured;  // 没有密码的网络直接停在名称框，点确定即可
  showPass = false;
  layer = 0;
  shift = false;
  cstate = C_IDLE;
  msg = "";
  msgColor = C_DIM;
  Serial.printf("[WIFI] open [%d] %s\n", idx, fieldSsid.c_str());
  redraw();
}

void WifiApp::manualEntry() {
  view = V_ENTRY;
  fromList = false;
  fieldSsid = "";
  fieldPass = "";
  activeIsPass = false;
  showPass = false;
  layer = 0;
  shift = false;
  cstate = C_IDLE;
  msg = "";
  msgColor = C_DIM;
  Serial.println("[WIFI] manual entry");
  redraw();
}

void WifiApp::backToList() {
  cancelConnecting();
  view = V_LIST;
  msg = "";
  clampScroll();
  redraw();
}

void WifiApp::cancelConnecting() {
  if (cstate == C_CONNECTING) {
    WiFi.disconnect();
    Serial.println("[WIFI] connect cancelled");
  }
  cstate = C_IDLE;
  msg = "";
}

void WifiApp::okPress() {
  if (cstate == C_CONNECTING || cstate == C_OK) return;
  if (fieldSsid.isEmpty()) {
    msg = "请输入名称";
    msgColor = C_ERR;
    return;
  }
  autoConn = false;
  WiFi.disconnect();
  WiFi.begin(fieldSsid.c_str(), fieldPass.c_str());
  cstate = C_CONNECTING;
  cStart = millis();
  msg = "正在连接…";
  msgColor = C_DIM;
  Serial.printf("[WIFI] connect start ssid=%s passlen=%d\n", fieldSsid.c_str(), fieldPass.length());
}

void WifiApp::onConnected() {
  cstate = C_OK;
  cDoneMs = millis();
  msg = "连接成功 " + WiFi.localIP().toString();
  msgColor = C_GOOD;
  if (savedSsid != fieldSsid || savedPass != fieldPass) saveCred(fieldSsid, fieldPass);
  Serial.printf("[WIFI] connected ssid=%s ip=%s (%lu ms)\n", WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str(), (unsigned long)(millis() - cStart));
  redraw();
}

void WifiApp::onConnectFailed() {
  cstate = C_FAIL;
  WiFi.disconnect();
  msg = "连接失败，请检查名称和密码";
  msgColor = C_ERR;
  Serial.printf("[WIFI] connect failed ssid=%s status=%d after %lu ms\n", fieldSsid.c_str(),
                WiFi.status(), (unsigned long)(millis() - cStart));
  redraw();
}

// ================= 每圈 loop =================
String WifiApp::statusText() {
  if (scanning) return "正在搜索…";
  if (WiFi.status() == WL_CONNECTED) return "已连接 " + WiFi.SSID();
  if (autoConn || cstate == C_CONNECTING) return "正在连接…";
  return "未连接";
}

void WifiApp::tick() {
  if (scanning) {
    int n = WiFi.scanComplete();
    if (n != WIFI_SCAN_RUNNING) collectScan(max(n, 0));
  }
  uint32_t now = millis();
  wl_status_t st = WiFi.status();

  if (!scanning && scanAgainAt && (int32_t)(now - scanAgainAt) >= 0) {
    if (autoConn || cstate == C_CONNECTING) scanAgainAt = now + 1500;  // 还在连接中，等它连完再扫
    else {
      scanAgainAt = 0;
      if (view == V_LIST) startScan();
    }
  }

  if (cstate == C_CONNECTING) {
    if (st == WL_CONNECTED) onConnected();
    else if (st == WL_CONNECT_FAILED || now - cStart > CONNECT_TIMEOUT_MS) onConnectFailed();
  } else if (cstate == C_OK && now - cDoneMs > 1500) {
    // 连上后停 1.5 秒让人看到提示，再回到列表
    cstate = C_IDLE;
    msg = "";
    view = V_LIST;
    scroll = 0;
    redraw();
  }

  if (autoConn) {
    if (st == WL_CONNECTED) {
      autoConn = false;
      Serial.println("[WIFI] auto connected");
      if (view == V_LIST) redraw();
    } else if (now - autoConnStart > CONNECT_TIMEOUT_MS) {
      autoConn = false;
      WiFi.disconnect();
      Serial.println("[WIFI] auto connect timeout");
      if (view == V_LIST) redraw();
    }
  }

  if (view == V_ENTRY) {
    bool on = (now / 530) & 1;  // 输入框光标闪烁
    if (on != blinkOn) {
      blinkOn = on;
      redrawKeysHot(-1, -1);  // 光标只在输入框里闪，只重画输入框那一块
    }
  }
}

// ================= 画面 =================
void WifiApp::draw() {
  canvas->fillScreen(C_BG);
  if (view == V_LIST) drawList();
  else drawEntry();
  drawHomeButton();
}

int WifiApp::maxScroll() {
  int total = netCount * ROW_H, vis = LIST_Y1 - LIST_Y0;
  return total > vis ? total - vis : 0;
}

void WifiApp::clampScroll() { scroll = constrain(scroll, 0, maxScroll()); }

void WifiApp::drawList() {
  drawTextLeft(&ui24, "WiFi", 24, 46, C_TEXT);
  bool conn = WiFi.status() == WL_CONNECTED;
  String st = statusText();
  drawTextLeft(&ui16, st.c_str(), 24, 78, conn ? C_ACCENT : C_DIM);

  String cur = WiFi.SSID();
  for (int i = 0; i < netCount; i++) {
    int y = LIST_Y0 + i * ROW_H - scroll;
    if (y < LIST_Y0 || y + ROW_H > LIST_Y1) continue;  // 只画完整露出的行
    int cy = y + ROW_H / 2;
    if (nets[i].secured) drawLock(30, cy);
    char buf[160];
    utf8Fit(&ui16, nets[i].ssid.c_str(), 250, buf, sizeof(buf));
    drawTextLeft(&ui16, buf, 58, cy, C_TEXT);
    if (conn && nets[i].ssid == cur) drawTextLeft(&ui16, "已连接", 322, cy, C_ACCENT);
    drawBars(414, cy, nets[i].rssi);
    canvas->drawFastHLine(24, y + ROW_H, 400, C_TRACK);
  }
  if (netCount == 0 && !scanning) drawTextCentered(&ui16, "没有找到网络", W / 2, 244, C_DIM);

  int vis = LIST_Y1 - LIST_Y0, ms = maxScroll();
  if (ms > 0) {
    canvas->fillRect(462, LIST_Y0, 3, vis, C_TRACK);
    int th = max(30, vis * vis / (netCount * ROW_H));
    int ty = LIST_Y0 + (vis - th) * scroll / ms;
    canvas->fillRect(462, ty, 3, th, C_DIM);
  }

  drawButton(BTN_SCAN_X0, BTN_SCAN_X1, btnDown == 1, "扫描");
  drawButton(BTN_MANUAL_X0, BTN_MANUAL_X1, btnDown == 2, "手动输入");
}

void WifiApp::drawField(int x0, int y0, int x1, int y1, const String &text, bool masked,
                        bool active, const char *placeholder) {
  int w = x1 - x0, h = y1 - y0, cy = (y0 + y1) / 2;
  canvas->fillRoundRect(x0, y0, w, h, 14, C_FIELD);
  uint16_t bc = active ? C_ACCENT : C_BTN;
  canvas->drawRoundRect(x0, y0, w, h, 14, bc);
  canvas->drawRoundRect(x0 + 1, y0 + 1, w - 2, h - 2, 13, bc);
  int avail = w - 36;
  int cursorX = x0 + 18;
  if (text.isEmpty()) {
    drawTextLeft(&ui16, placeholder, x0 + 18, cy, C_DIM);
  } else if (masked) {
    const int step = 17, r = 5;
    int maxN = (avail - 10) / step;
    int n = (int)text.length() < maxN ? (int)text.length() : maxN;
    int x = x0 + 18 + r;
    for (int i = 0; i < n; i++) {
      canvas->fillCircle(x, cy, r, C_TEXT);
      x += step;
    }
    cursorX = (n == maxN) ? x0 + w - 14 : x - r + 5;
  } else {
    char buf[MAX_FIELD * 4 + 1];
    utf8FitTail(&ui22, text.c_str(), avail - 12, buf, sizeof(buf));
    drawTextLeft(&ui22, buf, x0 + 18, cy, C_TEXT);
    cursorX = x0 + 18 + utf8Width(&ui22, buf) + 2;
  }
  if (active && blinkOn) canvas->fillRect(cursorX, cy - 13, 2, 26, C_ACCENT);
}

void WifiApp::drawKey(int r, int i) {
  int y = rowY(r);
  const Key &k = gKeys[layer][r][i];
  bool pr = (pressedR == r && pressedI == i);
  uint16_t bg = C_BTN;
  if (k.act == K_OK) bg = C_ACCENT;
  else if (k.act == K_SHIFT && shift) bg = C_BTN_DOWN;
  else if (pr) bg = C_BTN_DOWN;
  canvas->fillRoundRect(k.x, y, k.w, KEY_H, 10, bg);
  int cx = k.x + k.w / 2, cy = y + KEY_H / 2;
  uint16_t ink = (k.act == K_OK) ? RGB565_BLACK : C_TEXT;
  switch (k.act) {
    case K_CHAR: {
      if (k.ch == ' ') drawTextCentered(&ui16, "空格", cx, cy, C_DIM);
      else {
        char lab[2] = {keyChar(k, layer == 0 && shift), 0};
        drawTextCentered(&ui22, lab, cx, cy, ink);
      }
      break;
    }
    case K_SHIFT: drawShiftIcon(cx, cy, shift ? RGB565_BLACK : C_TEXT); break;
    case K_BS: drawBsIcon(cx, cy, C_TEXT, bg); break;
    case K_ALT: drawTextCentered(&ui16, altLabel(layer), cx, cy, C_TEXT); break;
    case K_OK: drawTextCentered(&ui16, "确定", cx, cy, ink); break;
  }
}

void WifiApp::drawKeyboard() {
  for (int r = 0; r < 4; r++) {
    for (int i = 0; i < gKeyCount[layer][r]; i++) drawKey(r, i);
  }
}

void WifiApp::drawEntry() {
  if (fromList) drawBackButton(backPressed);
  drawTextCentered(&ui24, fromList ? "连接网络" : "手动添加", W / 2, 46, C_TEXT);
  drawField(F_X0, F_SSID_Y0, 456, F_SSID_Y1, fieldSsid, false, !activeIsPass, "网络名称");
  drawField(F_X0, F_PASS_Y0, F_X1, F_PASS_Y1, fieldPass, !showPass, activeIsPass, "密码");

  // 显示 / 隐藏 密码
  canvas->fillRoundRect(SHOW_X0, F_PASS_Y0, SHOW_X1 - SHOW_X0, F_PASS_Y1 - F_PASS_Y0, 14, C_BTN);
  drawTextCentered(&ui16, showPass ? "隐藏" : "显示", (SHOW_X0 + SHOW_X1) / 2, (F_PASS_Y0 + F_PASS_Y1) / 2, C_TEXT);

  if (msg.length() > 0) drawTextLeft(&ui16, msg.c_str(), 24, MSG_CY, msgColor);
  msgOnScreen = msg.length() > 0;
  drawKeyboard();
}

UiRect WifiApp::fieldsRect() {
  return {F_X0 - 4, F_SSID_Y0 - 4, SHOW_X1 - F_X0 + 8, F_PASS_Y1 - F_SSID_Y0 + 8};
}

void WifiApp::redrawKeysHot(int pr, int pi) {
  // 不整屏重画：画面上变了的只有输入框、提示行和这一个键，各自擦掉重画再推到屏幕上。
  if (uiMuted) return;  // 自检时不刷屏
  uint32_t t0 = millis();

  UiRect fr = fieldsRect();  // 打进去的字、光标
  canvas->fillRect(fr.x, fr.y, fr.w, fr.h, C_BG);
  drawField(F_X0, F_SSID_Y0, 456, F_SSID_Y1, fieldSsid, false, !activeIsPass, "网络名称");
  drawField(F_X0, F_PASS_Y0, F_X1, F_PASS_Y1, fieldPass, !showPass, activeIsPass, "密码");
  canvas->fillRoundRect(SHOW_X0, F_PASS_Y0, SHOW_X1 - SHOW_X0, F_PASS_Y1 - F_PASS_Y0, 14, C_BTN);
  drawTextCentered(&ui16, showPass ? "隐藏" : "显示", (SHOW_X0 + SHOW_X1) / 2, (F_PASS_Y0 + F_PASS_Y1) / 2, C_TEXT);

  // 提示行：打字可能清掉"正在连接"之类的提示；屏幕上没有字也没新字时就不用动它
  UiRect mr = {0, MSG_CY - 18, W, 36};
  bool doMsg = msg.length() > 0 || msgOnScreen;
  if (doMsg) {
    canvas->fillRect(mr.x, mr.y, mr.w, mr.h, C_BG);
    if (msg.length() > 0) drawTextLeft(&ui16, msg.c_str(), 24, MSG_CY, msgColor);
    msgOnScreen = msg.length() > 0;
  }

  // 要重画的键：上一个按着的键（消高亮）和现在按着的键（加高亮），通常是同一个或其中一个为空
  const int keys[4][2] = {{pr, pi}, {pressedR, pressedI}, {-1, -1}, {-1, -1}};
  UiRect krs[2];
  int nk = 0;
  for (int c = 0; c < 4; c++) {
    int r = keys[c][0], i = keys[c][1];
    if (r < 0 || r > 3 || i < 0 || i >= gKeyCount[layer][r]) continue;
    const Key &k = gKeys[layer][r][i];
    UiRect kr = {k.x - 2, rowY(r) - 2, k.w + 4, KEY_H + 4};
    bool dup = false;
    for (int q = 0; q < nk; q++) if (krs[q].x == kr.x && krs[q].y == kr.y) dup = true;
    if (dup) continue;
    canvas->fillRect(kr.x, kr.y, kr.w, kr.h, C_BG);
    drawKey(r, i);
    krs[nk++] = kr;
  }
  uint32_t t1 = millis();

  flushUiRect(fr);
  if (doMsg) flushUiRect(mr);
  for (int q = 0; q < nk; q++) flushUiRect(krs[q]);
  noteTiming(t1 - t0, millis() - t1);
}

// ================= 键盘逻辑 =================
String &WifiApp::activeField() { return activeIsPass ? fieldPass : fieldSsid; }

void WifiApp::insertChar(int ch) {
  cancelConnecting();
  String &f = activeField();
  if (f.length() >= MAX_FIELD) return;
  f += (char)ch;
  if (shift && ch >= 'A' && ch <= 'Z') shift = false;  // 大写只管一个字母
}

void WifiApp::backspace() {
  cancelConnecting();
  String &f = activeField();
  if (f.isEmpty()) return;
  // 去掉最后一个 UTF-8 字符（中文占多个字节）
  int n = f.length() - 1;
  while (n > 0 && ((uint8_t)f[n] & 0xC0) == 0x80) n--;
  f = f.substring(0, n);
}

void WifiApp::applyKey(int r, int i) {
  if (r < 0 || r > 3 || i < 0 || i >= gKeyCount[layer][r]) return;
  const Key &k = gKeys[layer][r][i];
  switch (k.act) {
    case K_CHAR: insertChar(keyChar(k, layer == 0 && shift)); break;
    case K_SHIFT: shift = !shift; break;
    case K_BS: backspace(); break;
    case K_ALT:
      // 固定顺序循环：字母(0) → 数字(1) → 符号(2) → 字母。键上写的就是下一层的名字。
      // 不能用"回到上次用过的层"：进过符号层后数字层就再也回不去。
      layer = (layer + 1) % 3;
      shift = false;
      break;
    case K_OK: okPress(); break;
  }
}

void WifiApp::tapKey(int r, int i) {
  if (r < 0 || r > 3 || i < 0 || i >= gKeyCount[layer][r]) return;
  const Key &k = gKeys[layer][r][i];
  touchDown(k.x + k.w / 2, rowY(r) + KEY_H / 2);
  touchUp();
}

bool WifiApp::typeString(const String &text) {
  bool all = true;
  for (unsigned i = 0; i < text.length(); i++) {
    char c = text[i];
    if (c == ' ') { tapKey(3, 2); continue; }
    bool found = false;
    if (c == ',') { tapKey(3, 1); found = true; }
    else if (c == '.') { tapKey(3, 3); found = true; }
    if (found) continue;
    char lc = (c >= 'A' && c <= 'Z') ? c + 32 : c;
    int L = -1, R = -1, I = -1;
    for (int l = 0; l < 3 && L < 0; l++) {
      for (int r = 0; r < 3; r++) {
        const char *p = strchr(ROWS[l][r], lc);
        if (p) { L = l; R = r; I = p - ROWS[l][r]; break; }
      }
    }
    if (L < 0) { all = false; continue; }
    for (int guard = 0; layer != L && guard < 4; guard++) tapKey(3, 0);  // 切到那一层
    if (layer != L) { all = false; continue; }
    if (c >= 'A' && c <= 'Z' && !shift) tapKey(2, 0);  // 先按 shift
    // 第三行最左边是大写键，字符键从下标 1 开始，其余行下标就是字符位置
    tapKey(R, R == 2 ? I + 1 : I);
  }
  return all;
}

// ================= 触摸 =================
void WifiApp::touchDown(int x, int y) {
  Serial.printf("[TOUCH] down x=%d y=%d view=%d\n", x, y, view);
  if (view == V_LIST) {
    if (inRect(x, y, BTN_SCAN_X0, BTN_Y0, BTN_SCAN_X1, BTN_Y1)) btnDown = 1;
    else if (inRect(x, y, BTN_MANUAL_X0, BTN_Y0, BTN_MANUAL_X1, BTN_Y1)) btnDown = 2;
    else if (inRect(x, y, 0, LIST_Y0, W, LIST_Y1)) {
      dragging = true;
      moved = false;
      dragY0 = y;
      scroll0 = scroll;
    }
    redraw();
    return;
  }
  // 输入屏
  if (fromList && inCircle(x, y, BACK_CX, BACK_CY, BACK_R)) {
    backPressed = true;
    redraw();
    return;
  }
  for (int r = 0; r < 4; r++) {
    int y0 = rowY(r);
    for (int i = 0; i < gKeyCount[layer][r]; i++) {
      const Key &k = gKeys[layer][r][i];
      if (y >= y0 && y < y0 + KEY_H && x >= k.x && x < k.x + k.w) {
        int pr = pressedR, pi = pressedI;
        pressedR = r;
        pressedI = i;
        applyKey(r, i);
        // 敲字符 / 退格：画面只有这个键和输入框变了，只刷新这两小块。
        // 整屏刷新一次约 60 毫秒，按下和松开各一次，打字会明显发卡、手快还会丢键。
        if (view == V_ENTRY && (k.act == K_CHAR || k.act == K_BS)) redrawKeysHot(pr, pi);
        else redraw();  // 切层、大写、确定会改动整个键盘或提示，照旧整屏刷新
        return;
      }
    }
  }
  if (inRect(x, y, F_X0, F_SSID_Y0, 456, F_SSID_Y1)) activeIsPass = false;
  else if (inRect(x, y, F_X0, F_PASS_Y0, F_X1, F_PASS_Y1)) activeIsPass = true;
  else if (inRect(x, y, SHOW_X0, F_PASS_Y0, SHOW_X1, F_PASS_Y1)) showPass = !showPass;
  redrawKeysHot(pressedR, pressedI);
}

void WifiApp::touchMove(int x, int y) {
  if (view == V_LIST && dragging) {
    int dy = y - dragY0;
    if (dy < -8 || dy > 8) moved = true;
    int s = scroll0 + dy;
    s = constrain(s, 0, maxScroll());
    if (s != scroll) {
      scroll = s;
      redraw();
    }
  }
}

void WifiApp::touchUp() {
  Serial.printf("[TOUCH] up view=%d\n", view);
  if (view == V_LIST) {
    if (btnDown == 1) startScan();
    else if (btnDown == 2) manualEntry();
    btnDown = 0;
    if (dragging && !moved) {
      int idx = (dragY0 - LIST_Y0 + scroll) / ROW_H;
      if (idx >= 0 && idx < netCount) openNetwork(idx);
    }
    dragging = false;
    if (view == V_LIST) redraw();
    return;
  }
  if (backPressed) {
    backPressed = false;
    backToList();
    return;
  }
  int pr = pressedR, pi = pressedI;
  pressedR = pressedI = -1;
  if (view == V_ENTRY) redrawKeysHot(pr, pi);  // 松开：只有那个键的高亮要消掉
  else redraw();
}

// ================= 串口命令 =================
void WifiApp::printState() {
  Serial.printf("[WIFI] view=%d netCount=%d scanning=%d cstate=%d auto=%d wifiStatus=%d layer=%d shift=%d active=%s ssid=\"%s\" passlen=%d show=%d msg=\"%s\"\n",
                view, netCount, scanning, cstate, autoConn, WiFi.status(), layer, shift,
                activeIsPass ? "pass" : "ssid", fieldSsid.c_str(), fieldPass.length(), showPass, msg.c_str());
}

void WifiApp::command(String line) {
  if (line == "scan") startScan();
  else if (line == "nets") printNets();
  else if (line.startsWith("open ")) openNetwork(line.substring(5).toInt());
  else if (line == "manual") manualEntry();
  else if (line.startsWith("type ")) {
    bool ok = typeString(line.substring(5));
    Serial.printf("[WIFI] typed %d chars via keyboard keys, all found=%d\n", line.substring(5).length(), ok);
    redraw();
  }
  else if (line == "key shift") tapKey(2, 0);
  else if (line == "key bs") tapKey(2, gKeyCount[layer][2] - 1);
  else if (line == "key alt") tapKey(3, 0);
  else if (line == "key space") tapKey(3, 2);
  else if (line == "key ok") tapKey(3, 4);
  else if (line == "bench") {
    // 实测敲一个键要多久（含按键高亮 + 输入框刷新，屏幕真的在刷）
    if (view != V_ENTRY) { Serial.println("[BENCH] open the entry screen first: manual"); }
    else {
      fieldSsid = "";
      activeIsPass = false;
      const int N = 12;
      uint32_t worst = 0, total = 0;
      for (int i = 0; i < N; i++) {
        uint32_t t0 = micros();
        tapKey(1, 0);
        uint32_t dt = micros() - t0;
        if (dt > worst) worst = dt;
        total += dt;
      }
      Serial.printf("[BENCH] %d key taps: avg %lu us, max %lu us, last draw %lums, last flush %lums\n", N,
                    (unsigned long)(total / N), (unsigned long)worst, (unsigned long)lastDrawTime(),
                    (unsigned long)lastFlushTime());

      // 屏幕效果没人看得见时，用像素比对代替：局部重画后的画面 vs 整屏重画的结果。
      // 两者的像素完全一致，说明局部刷新没留残影、没缺笔画。
      uint16_t *fb = canvas->getFramebuffer();
      uint16_t *snap = (uint16_t *)ps_malloc((size_t)W * H * 2);
      if (!snap) {
        Serial.println("[BENCH] no memory for pixel comparison");
      } else {
        const Key &k = gKeys[layer][1][0];
        int kx = k.x + k.w / 2, ky = rowY(1) + KEY_H / 2;
        const int states = 3;
        const char *names[states] = {"after taps (no key held)", "while a key is held (highlighted)", "after release"};
        int diffs[states];
        for (int st = 0; st < states; st++) {
          if (st == 1) touchDown(kx, ky);   // 按住
          else if (st == 2) touchUp();       // 松开
          memcpy(snap, fb, (size_t)W * H * 2);
          draw();                            // 整屏重画到画布（不推到屏幕）
          int diff = 0;
          for (int i = 0; i < W * H; i++) diff += (snap[i] != fb[i]);
          diffs[st] = diff;
        }
        for (int st = 0; st < states; st++)
          Serial.printf("[BENCH] pixel compare %-34s : %d differing pixels\n", names[st], diffs[st]);
        free(snap);
      }
    }
  }
  else if (line == "fld ssid") { activeIsPass = false; redraw(); }
  else if (line == "fld pass") { activeIsPass = true; redraw(); }
  else if (line == "show") { showPass = true; redraw(); }
  else if (line == "hide") { showPass = false; redraw(); }
  else if (line.startsWith("ssid ")) { fieldSsid = line.substring(5); redraw(); }
  else if (line.startsWith("pass ")) { fieldPass = line.substring(5); redraw(); }
  else if (line == "connect") { okPress(); redraw(); }
  else if (line == "forget") { clearCred(); Serial.println("[WIFI] saved network cleared"); }
  else if (line == "list") backToList();
  else Serial.println("wifi commands: scan nets open <n> manual type <text> key shift|bs|alt|space|ok fld ssid|pass show hide connect forget list");
  printState();
}

// ================= 自检 =================
void WifiApp::selfTest() {
  Serial.println("SELFTEST BEGIN (wifi)");
  passCount = failCount = 0;

  bool wasConnected = WiFi.status() == WL_CONNECTED;
  loadCred();
  String keepSsid = savedSsid, keepPass = savedPass;

  // 先把后台事务停下来
  if (scanning) {
    // 等进入应用时发起的后台扫描跑完再发新扫描；强行打断后立刻扫描会直接返回 0 个网络
    uint32_t tw = millis();
    while (WiFi.scanComplete() < 0 && millis() - tw < 10000) delay(20);
    WiFi.scanDelete();
    scanning = false;
  }
  autoConn = false;
  if (cstate == C_CONNECTING) WiFi.disconnect();
  cstate = C_IDLE;

  check(touch_ok, "touch controller online");
  check(WiFi.getMode() == WIFI_MODE_STA, "wifi chip in station mode");
  Serial.printf("       mac=%s\n", WiFi.macAddress().c_str());
  check(gKeyCount[0][0] == 10 && gKeyCount[0][1] == 9 && gKeyCount[0][2] == 9 && gKeyCount[0][3] == 5, "keyboard layout built (10/9/9 + shift+bs, 5)");

  // 1. 同步扫描一次（偶尔会瞬间返回 0，这种情况下等一下再扫一次）
  uint32_t t0 = millis();
  int n = WiFi.scanNetworks(false, true);
  if (n <= 0) {
    Serial.printf("       scan returned %d in %lu ms, retrying\n", n, (unsigned long)(millis() - t0));
    WiFi.scanDelete();
    delay(500);
    n = WiFi.scanNetworks(false, true);
  }
  Serial.printf("       sync scan returned %d in %lu ms\n", n, (unsigned long)(millis() - t0));
  collectScan(max(n, 0));
  check(n > 0, "scan returns networks");
  check(netCount >= 1, "at least one network kept after cleanup");
  bool sorted = true, dup = false;
  for (int i = 1; i < netCount; i++) if (nets[i].rssi > nets[i - 1].rssi) sorted = false;
  for (int i = 0; i < netCount; i++) for (int j = i + 1; j < netCount; j++) if (nets[i].ssid == nets[j].ssid) dup = true;
  check(sorted, "sorted by signal strength (strongest first)");
  check(!dup, "no duplicate names");
  scroll = 99999;
  clampScroll();
  check(scroll == maxScroll() && scroll >= 0, "scroll position clamped to list length");

  // 2. 列表屏：点第一行进入输入屏，返回按钮回到列表
  view = V_LIST;
  scroll = 0;
  if (netCount > 0) {
    touchDown(240, LIST_Y0 + ROW_H / 2);
    touchUp();
    check(view == V_ENTRY && fromList && fieldSsid == nets[0].ssid, "tap first row opens password screen for it");
    check(activeIsPass == nets[0].secured, "secured network starts in password box, open one in name box");
    touchDown(BACK_CX, BACK_CY);
    touchUp();
    check(view == V_LIST, "back button returns to list");
  }
  touchDown(240, 60);  // 标题旁边的空白处（不在列表也不在按钮里）
  touchUp();
  check(view == V_LIST, "tap outside list changes nothing");
  touchDown((BTN_MANUAL_X0 + BTN_MANUAL_X1) / 2, (BTN_Y0 + BTN_Y1) / 2);
  touchUp();
  check(view == V_ENTRY && !fromList && fieldSsid.isEmpty() && !activeIsPass, "manual button opens empty entry screen");

  // 3. 软键盘：所有可打印 ASCII 字符都要能靠"点按键"敲出来。
  // 输入框上限 64 字，所以分三段敲，每段都和期望逐字比对。
  String expect = "";
  for (int c = 33; c < 127; c++) expect += (char)c;
  expect += ' ';
  bool all = true;
  String gotAll = "";
  const int CHUNK = 32;
  for (unsigned start = 0; start < expect.length(); start += CHUNK) {
    String part = expect.substring(start, min((unsigned)(start + CHUNK), expect.length()));
    fieldSsid = "";
    all = typeString(part) && all;
    gotAll += fieldSsid;
  }
  check(all, "typeString found a key for every printable ASCII char");
  check(gotAll == expect, "all 95 printable ASCII chars typed correctly through key hit-testing");
  if (gotAll != expect) {
    int at = 0;
    while (at < (int)gotAll.length() && at < (int)expect.length() && gotAll[at] == expect[at]) at++;
    Serial.printf("       got %d chars, expected %d, first difference at %d\n", gotAll.length(), expect.length(), at);
  }
  fieldSsid = "";

  // 退格清空
  while (!fieldSsid.isEmpty()) tapKey(2, gKeyCount[layer][2] - 1);
  check(fieldSsid.isEmpty(), "backspace key removes characters");

  // 大写键只管一个字母
  while (layer != 0) tapKey(3, 0);
  shift = false;
  tapKey(2, 0);
  tapKey(1, 0);  // a
  tapKey(1, 0);  // a
  check(fieldSsid == "Aa" && !shift, "shift gives one uppercase letter then releases");

  // 切换键固定循环：字母 → 数字 → 符号 → 字母，任何一层都回得去
  while (layer != 0) tapKey(3, 0);
  tapKey(3, 0);
  bool cyc1 = layer == 1;
  tapKey(3, 0);
  bool cyc2 = layer == 2;
  tapKey(3, 0);
  check(cyc1 && cyc2 && layer == 0, "layer key cycles letters -> numbers -> symbols -> letters");
  tapKey(3, 0);
  tapKey(3, 0);  // 数字 → 符号
  check(layer == 2, "symbols layer reachable from numbers");
  tapKey(3, 0);  // 符号 → 字母
  tapKey(3, 0);  // 字母 → 数字
  check(layer == 1, "numbers layer still reachable from letters after visiting symbols");

  // 长度上限
  fieldSsid = "";
  String longText = "";
  for (int i = 0; i < 70; i++) longText += 'a';
  typeString(longText);
  check(fieldSsid.length() == MAX_FIELD, "input stops at 64 characters");

  // 4. 两个输入框、显示/隐藏
  fieldSsid = "";
  fieldPass = "";
  touchDown((F_X0 + F_X1) / 2, (F_PASS_Y0 + F_PASS_Y1) / 2);
  touchUp();
  check(activeIsPass, "tap password box makes it active");
  typeString("pw123");
  check(fieldPass == "pw123" && fieldSsid.isEmpty(), "typing goes into the active box only");
  touchDown((F_X0 + 456) / 2, (F_SSID_Y0 + F_SSID_Y1) / 2);
  touchUp();
  check(!activeIsPass, "tap name box makes it active");
  bool before = showPass;
  touchDown((SHOW_X0 + SHOW_X1) / 2, (F_PASS_Y0 + F_PASS_Y1) / 2);
  touchUp();
  check(showPass != before, "show/hide button toggles");

  // 5. 名称为空时不发起连接
  fieldSsid = "";
  okPress();
  check(cstate == C_IDLE && msg == "请输入名称", "empty name refused with a message");

  // 6. 错误密码：必须失败，不能停在"连接中"
  int secured = -1;
  for (int i = 0; i < netCount; i++) {
    if (nets[i].secured) { secured = i; break; }
  }
  if (secured >= 0) {
    openNetwork(secured);
    fieldPass = "wrong-pass-123456";
    t0 = millis();
    okPress();
    while (cstate == C_CONNECTING && millis() - t0 < CONNECT_TIMEOUT_MS + 5000) {
      tick();
      delay(20);
    }
    Serial.printf("       result cstate=%d wifiStatus=%d after %lu ms\n", cstate, WiFi.status(),
                  (unsigned long)(millis() - t0));
    check(cstate == C_FAIL && WiFi.status() != WL_CONNECTED, "wrong password is rejected");
    check(msg.indexOf("失败") >= 0, "failure message shown");
  } else {
    Serial.println("       (no secured network nearby, wrong-password check skipped)");
  }

  // 7. 断电记忆：存进去能原样读出来，最后恢复成自检前的内容
  saveCred("zz-selftest-ssid", "zz-pass");
  loadCred();
  check(savedSsid == "zz-selftest-ssid" && savedPass == "zz-pass" &&
            prefs.getString("ssid", "") == "zz-selftest-ssid", "saved network round-trips through flash");
  if (keepSsid.isEmpty()) clearCred();
  else saveCred(keepSsid, keepPass);
  loadCred();
  check(savedSsid == keepSsid && savedPass == keepPass, "saved network restored after test");

  // 收尾：回到列表，恢复自检前的连接状态
  fieldSsid = "";
  fieldPass = "";
  cstate = C_IDLE;
  autoConn = false;
  msg = "";
  view = V_LIST;
  scroll = 0;
  Serial.printf("SELFTEST END pass=%d fail=%d\n", passCount, failCount);
  redraw();
  if (wasConnected && !savedSsid.isEmpty()) {
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
    autoConn = true;
    autoConnStart = millis();
  }
}
