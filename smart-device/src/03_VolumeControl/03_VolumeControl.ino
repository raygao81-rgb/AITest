// 03_VolumeControl：音量调节应用。
// - 屏幕显示当前音量（大数字 + 滑动条），点「−」「+」按钮每次加减 10，点或拖动滑条直接定位。
// - 每次调整后播放一声提示音（音高随音量升高），用来听效果。
// - 音量存在芯片内置的 ES8311 音频编解码器里（0~100），断电后记住上次的位置。
// - 电脑串口（USB）也能控制，方便不用手碰屏幕做自动化测试，命令见 printHelp()。
//
// 屏幕部分沿用 02_DogAvatar 的做法：整屏画布画好再 flush（CO5300 直接画小内容会缺笔画）。
// 音频部分沿用微雪官方示例 07_ES8311（es8311.c/.h 原样拷贝自官方示例）。
#include <Arduino.h>
#include <Wire.h>
#include <ESP_I2S.h>
#include <Preferences.h>
#include "Arduino_GFX_Library.h"
#include "TouchDrvCSTXXX.hpp"
#include "pin_config.h"
#include "es8311.h"
#include "ui_glyphs.h"

// ---------- 引脚（与微雪官方示例一致） ----------
#define I2C_NUM 0
#define I2S_MCK_IO 42
#define I2S_BCK_IO 9
#define I2S_DI_IO 10
#define I2S_WS_IO 45
#define I2S_DO_IO 8

// ---------- 音频参数 ----------
#define SAMPLE_RATE 16000
#define STEP 10
#define DEFAULT_VOLUME 50

// ---------- 颜色（RGB565） ----------
#define C_BG RGB565_BLACK
#define C_TRACK 0x2104      // 深灰蓝
#define C_ACCENT 0xFD20     // 橙色
#define C_BTN 0x3186        // 按钮底色
#define C_BTN_DOWN 0x52AA   // 按下高亮
#define C_TEXT RGB565_WHITE
#define C_DIM 0x8410        // 次要文字灰

// ---------- 布局（480x480，四角有大圆角，内容留在安全区内） ----------
const int W = LCD_WIDTH, H = LCD_HEIGHT;
const int SL_X0 = 84, SL_X1 = 396, SL_Y = 288, SL_H = 16;  // 滑条轨道
const int KNOB_R = 20;
const int BTN_Y0 = 344, BTN_Y1 = 412;
const int BTN_MINUS_X0 = 64, BTN_MINUS_X1 = 212;
const int BTN_PLUS_X0 = 268, BTN_PLUS_X1 = 416;

// ---------- 对象 ----------
Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 *gfx = new Arduino_CO5300(
  bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 0, 0, 0, 0);
Arduino_Canvas *canvas = new Arduino_Canvas(LCD_WIDTH, LCD_HEIGHT, gfx);
TouchDrvCST92xx touch;
I2SClass i2s;
Preferences prefs;
es8311_handle_t codec = NULL;

int volume = DEFAULT_VOLUME;   // 0~100
bool touch_ok = false;
bool codec_ok = false;
uint32_t last_flush_ms = 0;
uint32_t last_persist_ms = 0;
bool volume_dirty = false;     // 有改动尚未写入断电记忆
uint32_t last_change_ms = 0;   // 上次改动音量的时间

// 串口命令行
String cmdLine = "";
static int passCount = 0, failCount = 0;

// ---------- 小工具 ----------
void printHelp() {
  Serial.println("commands: +  -  <0-100>  ?  t  p <x> <y>  s  h");
  Serial.println("  + / -      volume up/down by 10");
  Serial.println("  <n>        set volume, e.g. 35");
  Serial.println("  ?          report volume");
  Serial.println("  t          play test tone");
  Serial.println("  p <x> <y>  inject one touch press at screen coordinate (for UI test)");
  Serial.println("  s          run self test");
  Serial.println("  h          help");
}

void check(bool ok, const char *what) {
  if (ok) {
    passCount++;
    Serial.printf("[PASS] %s\n", what);
  } else {
    failCount++;
    Serial.printf("[FAIL] %s\n", what);
  }
}

// ---------- 文字绘制 ----------
// Arduino_GFX 不带中文字库（需要额外装 U8g2，离线装不上），所以用 tools/text-to-bitmap.py
// 把本程序用到的字提前画成 1bit 点阵，放在 ui_glyphs.c/.h（思源黑体 Noto Sans SC，开源字体）。
const UiGlyph *findGlyph(const UiGlyphSet *s, uint32_t cp) {
  for (int i = 0; i < s->count; i++) {
    if (s->glyphs[i].unicode == cp) return &s->glyphs[i];
  }
  return NULL;
}

// 从 UTF-8 字符串取一个码点，指针向后移动
uint32_t nextCodePoint(const char *&p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
  uint32_t cp = c & (0x3F >> extra);
  while (extra-- && (*p & 0xC0) == 0x80) cp = (cp << 6) | (*p++ & 0x3F);
  return cp;
}

int utf8Width(const UiGlyphSet *s, const char *str) {
  int w = 0;
  const char *p = str;
  while (*p) {
    const UiGlyph *g = findGlyph(s, nextCodePoint(p));
    w += g ? g->adv : s->ascent / 2;
  }
  return w;
}

// 以 (cx, cy) 为中心画一行字
void drawTextCentered(const UiGlyphSet *s, const char *str, int cx, int cy, uint16_t color) {
  int pen = cx - utf8Width(s, str) / 2;
  int top = cy - (s->ascent + s->descent) / 2;
  const char *p = str;
  while (*p) {
    const UiGlyph *g = findGlyph(s, nextCodePoint(p));
    if (g) {
      if (g->bmp) canvas->drawBitmap(pen + g->off_x, top + g->off_y, g->bmp, g->w, g->h, color);
      pen += g->adv;
    } else {
      pen += s->ascent / 2;  // 没有的字（空格等）留一个空位
    }
  }
}

// ---------- 音频 ----------
bool audioInit() {
  pinMode(PA, OUTPUT);
  digitalWrite(PA, HIGH);  // 打开功放

  i2s.setPins(I2S_BCK_IO, I2S_WS_IO, I2S_DO_IO, I2S_DI_IO, I2S_MCK_IO);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
    Serial.println("[AUDIO] i2s.begin failed");
    return false;
  }

  codec = es8311_create(I2C_NUM, ES8311_ADDRRES_0);
  if (codec == NULL) {
    Serial.println("[AUDIO] es8311_create failed");
    return false;
  }
  const es8311_clock_config_t clk = {
    .mclk_inverted = false,
    .sclk_inverted = false,
    .mclk_from_mclk_pin = true,
    .mclk_frequency = SAMPLE_RATE * 256,
    .sample_frequency = SAMPLE_RATE
  };
  esp_err_t err = es8311_init(codec, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16);
  if (err != ESP_OK) {
    Serial.printf("[AUDIO] es8311_init failed: 0x%x\n", err);
    return false;
  }
  return true;
}

// 读回编解码器里的音量
int codecGetVolume() {
  int v = -1;
  if (codec && es8311_voice_volume_get(codec, &v) != ESP_OK) {
    v = -1;
  }
  return v;
}

// 生成并播放一声正弦提示音，返回实际写入的字节数
size_t playTone(int freq, int ms) {
  static int16_t *buf = NULL;
  static size_t buf_frames = 0;
  size_t frames = (size_t)SAMPLE_RATE * ms / 1000;
  if (frames > buf_frames) {
    free(buf);
    buf_frames = frames;
    buf = (int16_t *)malloc(buf_frames * 2 * sizeof(int16_t));
  }
  if (buf == NULL) {
    Serial.println("[TONE] no memory");
    return 0;
  }
  const int fade = SAMPLE_RATE / 100;  // 10ms 淡入淡出，避免爆音
  const int16_t amp = 12000;
  for (size_t i = 0; i < frames; i++) {
    float env = 1.0f;
    if (i < fade) env = (float)i / fade;
    else if (i > frames - fade) env = (float)(frames - i) / fade;
    int16_t s = (int16_t)(amp * env * sinf(2.0f * PI * freq * i / SAMPLE_RATE));
    buf[i * 2] = s;  // 左声道
    buf[i * 2 + 1] = s;  // 右声道
  }
  size_t wrote = i2s.write((uint8_t *)buf, frames * 2 * sizeof(int16_t));
  Serial.printf("[TONE] freq=%d ms=%d wrote=%u/%u\n", freq, ms,
                (unsigned)wrote, (unsigned)(frames * 2 * sizeof(int16_t)));
  return wrote;
}

void beep() {
  playTone(440 + volume * 4, 120);
}

// ---------- 界面 ----------
void drawVolume() {
  canvas->fillScreen(C_BG);
  drawTextCentered(&ui24, "音量", W / 2, 60, C_TEXT);

  // 大数字
  String num = String(volume);
  drawTextCentered(&ui96, num.c_str(), W / 2 - 24, 164, volume == 0 ? C_DIM : C_TEXT);
  drawTextCentered(&ui96, "%", W / 2 + 128, 176, volume == 0 ? C_DIM : C_TEXT);
  if (volume == 0) {
    drawTextCentered(&ui16, "静音", W / 2, 236, C_DIM);
  }

  // 滑条
  canvas->fillRoundRect(SL_X0, SL_Y, SL_X1 - SL_X0, SL_H, SL_H / 2, C_TRACK);
  int fillw = (int)((int32_t)(SL_X1 - SL_X0) * volume / 100);
  if (fillw > SL_H) {
    canvas->fillRoundRect(SL_X0, SL_Y, fillw, SL_H, SL_H / 2, C_ACCENT);
  }
  int kx = SL_X0 + (int)((int32_t)(SL_X1 - SL_X0) * volume / 100);
  kx = constrain(kx, SL_X0, SL_X1);
  canvas->fillCircle(kx, SL_Y + SL_H / 2, KNOB_R, RGB565_WHITE);
  canvas->fillCircle(kx, SL_Y + SL_H / 2, KNOB_R - 6, C_ACCENT);

  // 按钮
  canvas->fillRoundRect(BTN_MINUS_X0, BTN_Y0, BTN_MINUS_X1 - BTN_MINUS_X0, BTN_Y1 - BTN_Y0, 22, C_BTN);
  canvas->fillRoundRect(BTN_PLUS_X0, BTN_Y0, BTN_PLUS_X1 - BTN_PLUS_X0, BTN_Y1 - BTN_Y0, 22, C_BTN);
  int by = (BTN_Y0 + BTN_Y1) / 2;
  canvas->fillRect(BTN_MINUS_X0 + 44, by - 6, (BTN_MINUS_X1 - BTN_MINUS_X0) - 88, 12, RGB565_WHITE);
  canvas->fillRect(BTN_PLUS_X0 + 44, by - 6, (BTN_PLUS_X1 - BTN_PLUS_X0) - 88, 12, RGB565_WHITE);
  int bcx = (BTN_PLUS_X0 + BTN_PLUS_X1) / 2;
  canvas->fillRect(bcx - 6, BTN_Y0 + 14, 12, (BTN_Y1 - BTN_Y0) - 28, RGB565_WHITE);

  drawTextCentered(&ui16, "点按钮或滑条调音量", W / 2, 440, C_DIM);
}

void flushUi() {
  uint32_t t0 = millis();
  canvas->flush();
  last_flush_ms = millis() - t0;
}

// ---------- 音量逻辑 ----------
int setVolume(int v, bool withBeep) {
  v = constrain(v, 0, 100);
  volume = v;
  int got = -1;
  if (codec) {
    es8311_voice_volume_set(codec, v, NULL);
    got = codecGetVolume();
  }
  volume_dirty = true;
  last_change_ms = millis();
  drawVolume();
  flushUi();
  if (withBeep) beep();
  Serial.printf("[VOL] set=%d codec=%d flush=%lums\n", v, got, (unsigned long)last_flush_ms);
  return got;
}

void persistVolume() {
  if (volume_dirty) {
    prefs.putInt("volume", volume);
    volume_dirty = false;
    last_persist_ms = millis();
    Serial.printf("[NVS] saved volume=%d\n", prefs.getInt("volume", -1));
  }
}

// ---------- 触摸逻辑（串口 p 命令也会走这里，便于自动测试） ----------
enum Zone { Z_NONE = 0, Z_MINUS, Z_PLUS, Z_SLIDER };

int zoneOf(int x, int y) {
  if (x >= BTN_MINUS_X0 && x <= BTN_MINUS_X1 && y >= BTN_Y0 && y <= BTN_Y1) return Z_MINUS;
  if (x >= BTN_PLUS_X0 && x <= BTN_PLUS_X1 && y >= BTN_Y0 && y <= BTN_Y1) return Z_PLUS;
  if (x >= SL_X0 - KNOB_R && x <= SL_X1 + KNOB_R && y >= SL_Y - KNOB_R - 8 && y <= SL_Y + SL_H + KNOB_R + 8) return Z_SLIDER;
  return Z_NONE;
}

int volumeFromX(int x) {
  return (int)((int32_t)(x - SL_X0) * 100 / (SL_X1 - SL_X0));
}

void onTouchDown(int x, int y) {
  int z = zoneOf(x, y);
  Serial.printf("[TOUCH] down x=%d y=%d zone=%d\n", x, y, z);
  if (z == Z_MINUS) setVolume(volume - STEP, false);
  else if (z == Z_PLUS) setVolume(volume + STEP, false);
  else if (z == Z_SLIDER) setVolume(volumeFromX(x), false);
}

void onTouchMove(int x, int y) {
  if (zoneOf(x, y) == Z_SLIDER) {
    int v = constrain(volumeFromX(x), 0, 100);
    if (v != volume) setVolume(v, false);
  }
}

void onTouchUp() {
  Serial.printf("[TOUCH] up volume=%d\n", volume);
  persistVolume();
  beep();
}

void pollTouch() {
  static bool touching = false;
  static uint32_t downMs = 0, lastRepeat = 0;
  static int heldZone = Z_NONE;
  int16_t x[2], y[2];
  uint8_t n = touch.getPoint(x, y, 1);
  if (n > 0) {
    if (!touching) {
      touching = true;
      downMs = millis();
      lastRepeat = downMs + 700;  // 长按 0.7 秒后开始连发
      heldZone = zoneOf(x[0], y[0]);
      onTouchDown(x[0], y[0]);
    } else {
      onTouchMove(x[0], y[0]);
      // 按住「−」「+」不放：持续加减
      if ((heldZone == Z_MINUS || heldZone == Z_PLUS) && zoneOf(x[0], y[0]) == heldZone &&
          millis() >= lastRepeat) {
        setVolume(heldZone == Z_MINUS ? volume - STEP : volume + STEP, false);
        lastRepeat = millis() + 160;
      }
    }
  } else if (touching) {
    touching = false;
    heldZone = Z_NONE;
    onTouchUp();
  }
}

// ---------- 自检 ----------
void selfTest() {
  Serial.println("SELFTEST BEGIN");
  passCount = failCount = 0;
  int saved = volume;

  check(codec != NULL, "codec handle exists");
  check(codecGetVolume() >= 0, "codec volume readable");
  check(touch_ok, "touch controller online");
  if (touch_ok) {
    Serial.printf("       touch model=%s points=%u\n", touch.getModelName(), touch.getSupportTouchPoint());
  }

  // 1. 设置后能原样读回
  const int probes[] = {0, 1, 7, 10, 25, 33, 50, 66, 75, 90, 99, 100};
  int okCnt = 0;
  for (int v : probes) {
    setVolume(v, false);
    if (codecGetVolume() == v) okCnt++;
    else Serial.printf("       mismatch v=%d codec=%d\n", v, codecGetVolume());
  }
  check(okCnt == (int)(sizeof(probes) / sizeof(probes[0])), "set/get round trip on 12 values");

  // 2. 越界会被夹到 0~100
  setVolume(-5, false);
  bool lowOk = volume == 0 && codecGetVolume() == 0;
  setVolume(150, false);
  check(lowOk && volume == 100 && codecGetVolume() == 100, "clamped to 0..100");

  // 3. 提示音能完整写入 I2S
  setVolume(30, false);
  size_t expect = (size_t)SAMPLE_RATE * 120 / 1000 * 2 * sizeof(int16_t);
  check(playTone(880, 120) == expect, "tone written to I2S completely");

  // 4. 界面逻辑（用串口注入触摸，不需要真的碰屏幕）
  setVolume(50, false);
  onTouchDown((BTN_MINUS_X0 + BTN_MINUS_X1) / 2, (BTN_Y0 + BTN_Y1) / 2);
  onTouchUp();
  check(volume == 40, "minus button: 50 -> 40");
  onTouchDown((BTN_PLUS_X0 + BTN_PLUS_X1) / 2, (BTN_Y0 + BTN_Y1) / 2);
  onTouchUp();
  check(volume == 50, "plus button: 40 -> 50");

  setVolume(50, false);
  onTouchDown((SL_X0 + SL_X1) / 2, SL_Y + SL_H / 2);
  onTouchUp();
  check(volume == 50, "slider middle -> 50");
  onTouchDown(SL_X0, SL_Y + SL_H / 2);
  onTouchUp();
  check(volume == 0, "slider left end -> 0");
  onTouchDown(SL_X1, SL_Y + SL_H / 2);
  onTouchUp();
  check(volume == 100, "slider right end -> 100");
  onTouchDown(470, SL_Y);
  onTouchUp();
  check(volume == 100, "slider past right end stays 100");
  onTouchDown(10, SL_Y);
  onTouchUp();
  check(volume == 0, "slider past left end stays 0");

  setVolume(100, false);
  onTouchDown((BTN_PLUS_X0 + BTN_PLUS_X1) / 2, (BTN_Y0 + BTN_Y1) / 2);
  onTouchUp();
  check(volume == 100, "plus at 100 stays 100");
  onTouchDown(240, 120);
  onTouchUp();
  check(volume == 100, "tap on empty area changes nothing");

  // 5. 断电记忆
  persistVolume();
  check(prefs.getInt("volume", -1) == volume, "volume saved to NVS");

  setVolume(saved, false);
  persistVolume();
  Serial.printf("SELFTEST END pass=%d fail=%d (volume restored to %d)\n", passCount, failCount, volume);
}

// ---------- 串口命令 ----------
void handleCommand(String line) {
  line.trim();
  if (line.length() == 0) return;
  char c0 = line.charAt(0);
  if (c0 == '+') setVolume(volume + STEP, true);
  else if (c0 == '-') setVolume(volume - STEP, true);
  else if (c0 == '?') Serial.printf("[VOL] volume=%d codec=%d dirty=%d touch=%d flush=%lums\n",
                                      volume, codecGetVolume(), volume_dirty, touch_ok, (unsigned long)last_flush_ms);
  else if (c0 == 't') beep();
  else if (c0 == 'h') printHelp();
  else if (c0 == 's') selfTest();
  else if (c0 == 'p') {
    int sx = line.indexOf(' ');
    int sy = line.indexOf(' ', sx + 1);
    if (sx > 0 && sy > sx) {
      int x = line.substring(sx + 1, sy).toInt();
      int y = line.substring(sy + 1).toInt();
      onTouchDown(x, y);
      onTouchUp();
    } else {
      Serial.println("usage: p <x> <y>");
    }
  } else if (isDigit(c0)) {
    int v = line.toInt();
    if (v >= 0 && v <= 100) {
      setVolume(v, true);
      persistVolume();
    } else {
      Serial.println("volume must be 0..100");
    }
  } else {
    Serial.println("unknown command, h for help");
  }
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
  Serial.println("== 03_VolumeControl START ==");

  // 断电记忆
  prefs.begin("vol", false);
  volume = prefs.getInt("volume", DEFAULT_VOLUME);
  volume = constrain(volume, 0, 100);
  Serial.printf("[NVS] restored volume=%d\n", volume);

  // I2C：触摸屏和音频编解码器共用一条总线
  Wire.begin(IIC_SDA, IIC_SCL);
  touch.setPins(TP_RST, TP_INT);
  touch_ok = touch.begin(Wire, CST92XX_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);
  if (touch_ok) {
    touch.setMaxCoordinates(W, H);
    touch.setSwapXY(true);
    touch.setMirrorXY(true, false);
    Serial.printf("[TOUCH] ok model=%s\n", touch.getModelName());
  } else {
    Serial.println("[TOUCH] touch is not online");
  }

  // 屏幕：canvas->begin() 已含总线初始化，只需调用这一次（不能再调 gfx->begin()）
  if (!canvas->begin()) {
    Serial.println("[DISPLAY] canvas->begin() failed");
  }
  bus->writeC8D8(0x36, 0xA0);

  codec_ok = audioInit();
  Serial.printf("[AUDIO] %s\n", codec_ok ? "ok" : "failed");
  setVolume(volume, false);
  persistVolume();

  gfx->setBrightness(200);
  printHelp();
  Serial.println("== 03_VolumeControl READY ==");
}

void loop() {
  pollSerial();
  if (touch_ok) pollTouch();
  // 2 秒没有新改动就落盘一次，避免拖动滑条时频繁写闪存
  if (volume_dirty && millis() - last_change_ms > 2000) persistVolume();
  delay(15);
}
