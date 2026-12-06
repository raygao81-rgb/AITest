#include "app_volume.h"
#include "ui.h"
#include <ESP_I2S.h>
#include <Preferences.h>

// ---------- 引脚与音频参数（与微雪官方示例 07_ES8311 一致） ----------
#define I2C_NUM 0
#define I2S_MCK_IO 42
#define I2S_BCK_IO 9
#define I2S_DI_IO 10
#define I2S_WS_IO 45
#define I2S_DO_IO 8
#define SAMPLE_RATE 16000
#define STEP 10
#define DEFAULT_VOLUME 50

// ---------- 布局（480x480，内容留在圆角安全区内） ----------
constexpr int SL_X0 = 84, SL_X1 = 396, SL_Y = 288, SL_H = 16;  // 滑条轨道
constexpr int KNOB_R = 20;
constexpr int BTN_Y0 = 344, BTN_Y1 = 412;
constexpr int BTN_MINUS_X0 = 64, BTN_MINUS_X1 = 212;
constexpr int BTN_PLUS_X0 = 268, BTN_PLUS_X1 = 416;

enum Zone { Z_NONE = 0, Z_MINUS, Z_PLUS, Z_SLIDER };

static I2SClass i2s;
static Preferences prefs;
static es8311_handle_t codec = NULL;
static bool audioReady = false;

// 触摸 / 记忆状态
static bool touching = false;
static Zone heldZone = Z_NONE;
static uint32_t downMs = 0, lastRepeat = 0;
static bool volume_dirty = false;
static uint32_t last_change_ms = 0;

static Zone zoneOf(int x, int y) {
  if (x >= BTN_MINUS_X0 && x <= BTN_MINUS_X1 && y >= BTN_Y0 && y <= BTN_Y1) return Z_MINUS;
  if (x >= BTN_PLUS_X0 && x <= BTN_PLUS_X1 && y >= BTN_Y0 && y <= BTN_Y1) return Z_PLUS;
  if (x >= SL_X0 - KNOB_R && x <= SL_X1 + KNOB_R && y >= SL_Y - KNOB_R - 8 && y <= SL_Y + SL_H + KNOB_R + 8) return Z_SLIDER;
  return Z_NONE;
}

static int volumeFromX(int x) {
  return (int)((int32_t)(x - SL_X0) * 100 / (SL_X1 - SL_X0));
}

// ---------- 音频 ----------
bool VolumeApp::audioInit() {
  if (audioReady) return true;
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
  audioReady = true;
  return true;
}

int VolumeApp::codecGetVolume() {
  int v = -1;
  if (codec && es8311_voice_volume_get(codec, &v) != ESP_OK) v = -1;
  return v;
}

size_t VolumeApp::playTone(int freq, int ms) {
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
    buf[i * 2] = s;      // 左声道
    buf[i * 2 + 1] = s;  // 右声道
  }
  size_t wrote = i2s.write((uint8_t *)buf, frames * 2 * sizeof(int16_t));
  Serial.printf("[TONE] freq=%d ms=%d wrote=%u/%u\n", freq, ms,
                (unsigned)wrote, (unsigned)(frames * 2 * sizeof(int16_t)));
  return wrote;
}

void VolumeApp::beep() {
  playTone(440 + volume * 4, 120);
}

// ---------- 生命周期 ----------
void VolumeApp::enter() {
  prefs.begin("vol", false);
  volume = constrain(prefs.getInt("volume", DEFAULT_VOLUME), 0, 100);
  Serial.printf("[NVS] restored volume=%d\n", volume);

  digitalWrite(PA, HIGH);
  codec_ok = audioInit();
  Serial.printf("[AUDIO] %s\n", codec_ok ? "ok" : "failed");
  if (codec_ok) es8311_voice_volume_set(codec, volume, NULL);
  touching = false;
  volume_dirty = false;
  redraw();
}

void VolumeApp::exit() {
  persistVolume();
  if (audioReady) digitalWrite(PA, LOW);  // 关功放，离开后不出声
  prefs.end();
}

void VolumeApp::draw() {
  canvas->fillScreen(C_BG);
  drawTextCentered(&ui24, "音量", W / 2, 60, C_TEXT);

  // 大数字
  char num[6];
  snprintf(num, sizeof(num), "%d", volume);
  drawTextCentered(&ui96, num, W / 2 - 24, 164, volume == 0 ? C_DIM : C_TEXT);
  drawTextCentered(&ui96, "%", W / 2 + 128, 176, volume == 0 ? C_DIM : C_TEXT);
  if (volume == 0) drawTextCentered(&ui16, "静音", W / 2, 236, C_DIM);

  // 滑条
  canvas->fillRoundRect(SL_X0, SL_Y, SL_X1 - SL_X0, SL_H, SL_H / 2, C_TRACK);
  int fillw = (int)((int32_t)(SL_X1 - SL_X0) * volume / 100);
  if (fillw > SL_H) canvas->fillRoundRect(SL_X0, SL_Y, fillw, SL_H, SL_H / 2, C_ACCENT);
  int kx = constrain(SL_X0 + fillw, SL_X0, SL_X1);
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
  drawHomeButton();
}

void VolumeApp::tick() {
  // 按住「−」「+」不放：0.7 秒后开始连发
  if (touching && (heldZone == Z_MINUS || heldZone == Z_PLUS) && millis() >= lastRepeat) {
    setVolume(heldZone == Z_MINUS ? volume - STEP : volume + STEP, false);
    lastRepeat = millis() + 160;
  }
  // 2 秒没有新改动就落盘一次，避免拖动滑条时频繁写闪存
  if (volume_dirty && millis() - last_change_ms > 2000) persistVolume();
}

// ---------- 音量逻辑 ----------
int VolumeApp::setVolume(int v, bool withBeep) {
  v = constrain(v, 0, 100);
  volume = v;
  int got = -1;
  if (codec) {
    es8311_voice_volume_set(codec, v, NULL);
    got = codecGetVolume();
  }
  volume_dirty = true;
  last_change_ms = millis();
  redraw();
  if (withBeep) beep();
  Serial.printf("[VOL] set=%d codec=%d flush=%lums\n", v, got, (unsigned long)lastFlushTime());
  return got;
}

void VolumeApp::persistVolume() {
  if (!volume_dirty) return;
  prefs.putInt("volume", volume);
  volume_dirty = false;
  Serial.printf("[NVS] saved volume=%d\n", prefs.getInt("volume", -1));
}

void VolumeApp::changeFromX(int x) {
  int v = constrain(volumeFromX(x), 0, 100);
  if (v != volume) setVolume(v, false);
}

// ---------- 触摸 ----------
void VolumeApp::touchDown(int x, int y) {
  touching = true;
  downMs = millis();
  lastRepeat = downMs + 700;
  heldZone = zoneOf(x, y);
  Serial.printf("[TOUCH] down x=%d y=%d zone=%d\n", x, y, heldZone);
  if (heldZone == Z_MINUS) setVolume(volume - STEP, false);
  else if (heldZone == Z_PLUS) setVolume(volume + STEP, false);
  else if (heldZone == Z_SLIDER) changeFromX(x);
}

void VolumeApp::touchMove(int x, int y) {
  if (touching && zoneOf(x, y) == Z_SLIDER) changeFromX(x);
}

void VolumeApp::touchUp() {
  touching = false;
  heldZone = Z_NONE;
  Serial.printf("[TOUCH] up volume=%d\n", volume);
  persistVolume();
  beep();
}

// ---------- 自检 ----------
void VolumeApp::selfTest() {
  Serial.println("SELFTEST BEGIN (volume)");
  passCount = failCount = 0;
  int saved = volume;

  check(codec != NULL, "codec handle exists");
  check(codecGetVolume() >= 0, "codec volume readable");
  check(touch_ok, "touch controller online");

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

  // 4. 界面逻辑（直接调用触摸处理函数，不需要真的碰屏幕）
  int mx = (BTN_MINUS_X0 + BTN_MINUS_X1) / 2, px = (BTN_PLUS_X0 + BTN_PLUS_X1) / 2;
  int by = (BTN_Y0 + BTN_Y1) / 2, sy = SL_Y + SL_H / 2;
  setVolume(50, false);
  touchDown(mx, by); touchUp();
  check(volume == 40, "minus button: 50 -> 40");
  touchDown(px, by); touchUp();
  check(volume == 50, "plus button: 40 -> 50");

  setVolume(50, false);
  touchDown((SL_X0 + SL_X1) / 2, sy); touchUp();
  check(volume == 50, "slider middle -> 50");
  touchDown(SL_X0, sy); touchUp();
  check(volume == 0, "slider left end -> 0");
  touchDown(SL_X1, sy); touchUp();
  check(volume == 100, "slider right end -> 100");
  touchDown(470, SL_Y); touchUp();
  check(volume == 100, "slider past right end stays 100");
  touchDown(SL_X0, sy); touchUp();  // 先回到 0，再点滑条左端以外
  touchDown(10, SL_Y); touchUp();
  check(volume == 0, "slider past left end stays 0");

  setVolume(100, false);
  touchDown(px, by); touchUp();
  check(volume == 100, "plus at 100 stays 100");
  touchDown(240, 120); touchUp();
  check(volume == 100, "tap on empty area changes nothing");

  // 5. 断电记忆
  persistVolume();
  check(prefs.getInt("volume", -1) == volume, "volume saved to NVS");

  setVolume(saved, false);
  persistVolume();
  Serial.printf("SELFTEST END pass=%d fail=%d (volume restored to %d)\n", passCount, failCount, volume);
}

// ---------- 串口命令 ----------
void VolumeApp::command(String line) {
  char c0 = line.length() ? line.charAt(0) : 0;
  if (c0 == '+') setVolume(volume + STEP, true);
  else if (c0 == '-') setVolume(volume - STEP, true);
  else if (c0 == '?') Serial.printf("[VOL] volume=%d codec=%d dirty=%d flush=%lums\n",
                                    volume, codecGetVolume(), volume_dirty, (unsigned long)lastFlushTime());
  else if (c0 == 't') beep();
  else if (isDigit(c0)) {
    int v = line.toInt();
    if (v >= 0 && v <= 100) {
      setVolume(v, true);
      persistVolume();
    } else {
      Serial.println("volume must be 0..100");
    }
  } else {
    Serial.println("volume commands: +  -  <0-100>  ?  t   (h = main help)");
  }
}
