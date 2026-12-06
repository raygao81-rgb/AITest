#include "ui.h"
#include "app.h"

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 *gfx = new Arduino_CO5300(
  bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 0, 0, 0, 0);
Arduino_Canvas *canvas = new Arduino_Canvas(LCD_WIDTH, LCD_HEIGHT, gfx);
TouchDrvCST92xx touch;
bool touch_ok = false;
bool homePressed = false;
bool uiMuted = false;
static uint32_t lastFlushMs = 0;
static uint32_t lastDrawMs = 0;

bool uiInit() {
  // I2C：触摸屏和音频编解码器共用一条总线
  Wire.begin(IIC_SDA, IIC_SCL);
  touch.setPins(TP_RST, TP_INT);
  touch_ok = touch.begin(Wire, CST92XX_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);
  if (touch_ok) {
    touch.setMaxCoordinates(W, H);
    touch.setSwapXY(true);
    touch.setMirrorXY(true, false);
    Serial.printf("[TOUCH] ok model=%s\n", touch.getModelName());
    // 这条总线上还有音频编解码器 ES8311，两者都支持 400kHz；默认的 100kHz 让每次读触摸都偏慢
    Wire.setClock(400000);
  } else {
    Serial.println("[TOUCH] touch is not online");
  }

  // 屏幕：canvas->begin() 已含总线初始化，只需调用这一次（不能再调 gfx->begin()）
  bool ok = canvas->begin();
  if (!ok) Serial.println("[DISPLAY] canvas->begin() failed");
  bus->writeC8D8(0x36, 0xA0);
  gfx->setBrightness(200);
  return ok;
}

void flushUi() {
  if (uiMuted) return;
  uint32_t t0 = millis();
  canvas->flush();
  lastFlushMs = millis() - t0;
}

uint32_t lastFlushTime() { return lastFlushMs; }
uint32_t lastDrawTime() { return lastDrawMs; }

// 把画布里的一小块推到屏幕上。CO5300 的刷新窗口要求横向偶数对齐，否则会缺笔画。
void flushUiRect(const UiRect &r) {
  int x0 = constrain(r.x, 0, W), y0 = constrain(r.y, 0, H);
  int x1 = constrain(r.x + r.w, 0, W), y1 = constrain(r.y + r.h, 0, H);
  x0 &= ~1;
  y0 &= ~1;
  x1 = (x1 + 1) & ~1;
  y1 = (y1 + 1) & ~1;
  if (x1 <= x0 || y1 <= y0) return;
  uint16_t *fb = canvas->getFramebuffer();
  gfx->draw16bitRGBBitmap(x0, y0, fb + (int32_t)y0 * W + x0, x1 - x0, y1 - y0);
}

void noteTiming(uint32_t drawMs, uint32_t flushMs) {
  lastDrawMs = drawMs;
  lastFlushMs = flushMs;
}

void redrawRects(const UiRect *rs, int n) {
  if (uiMuted || current == NULL) return;
  uint32_t t0 = millis();
  current->draw();
  lastDrawMs = millis() - t0;
  t0 = millis();
  for (int i = 0; i < n; i++) flushUiRect(rs[i]);
  lastFlushMs = millis() - t0;
}

void redraw() {
  if (uiMuted || current == NULL) return;
  uint32_t t0 = millis();
  current->draw();
  lastDrawMs = millis() - t0;
  flushUi();
}

bool inCircle(int x, int y, int cx, int cy, int r) {
  int dx = x - cx, dy = y - cy;
  return dx * dx + dy * dy <= r * r;
}

// ---------- 文字 ----------
const UiGlyph *findGlyph(const UiGlyphSet *s, uint32_t cp) {
  for (int i = 0; i < s->count; i++) {
    if (s->glyphs[i].unicode == cp) return &s->glyphs[i];
  }
  return NULL;
}

uint32_t nextCodePoint(const char *&p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
  uint32_t cp = c & (0x3F >> extra);
  while (extra-- && (*p & 0xC0) == 0x80) cp = (cp << 6) | (*p++ & 0x3F);
  return cp;
}

int glyphAdvance(const UiGlyphSet *s, uint32_t cp) {
  const UiGlyph *g = findGlyph(s, cp);
  return g ? g->adv : s->ascent / 2;  // 没有的字留一个空位
}

int utf8Width(const UiGlyphSet *s, const char *str) {
  int w = 0;
  const char *p = str;
  while (*p) w += glyphAdvance(s, nextCodePoint(p));
  return w;
}

static void drawGlyphs(const UiGlyphSet *s, const char *str, int pen, int cy, uint16_t color) {
  int top = cy - (s->ascent + s->descent) / 2;
  const char *p = str;
  while (*p) {
    const UiGlyph *g = findGlyph(s, nextCodePoint(p));
    if (g) {
      if (g->bmp) canvas->drawBitmap(pen + g->off_x, top + g->off_y, g->bmp, g->w, g->h, color);
      pen += g->adv;
    } else {
      pen += s->ascent / 2;
    }
  }
}

void drawTextCentered(const UiGlyphSet *s, const char *str, int cx, int cy, uint16_t color) {
  drawGlyphs(s, str, cx - utf8Width(s, str) / 2, cy, color);
}

void drawTextLeft(const UiGlyphSet *s, const char *str, int x, int cy, uint16_t color) {
  drawGlyphs(s, str, x, cy, color);
}

void utf8Fit(const UiGlyphSet *s, const char *str, int maxWidth, char *out, size_t outSize) {
  int w = 0, n = 0;
  const char *p = str;
  while (*p) {
    const char *q = p;
    int cw = glyphAdvance(s, nextCodePoint(p));
    size_t len = p - q;
    if (w + cw > maxWidth || n + len + 1 > outSize) break;
    memcpy(out + n, q, len);
    n += len;
    w += cw;
  }
  out[n] = 0;
}

void utf8FitTail(const UiGlyphSet *s, const char *str, int maxWidth, char *out, size_t outSize) {
  // 先记下每个字的起始位置，再从结尾往前数能放下多少个
  size_t starts[160];
  int m = 0;
  const char *p = str;
  while (*p && m < 160) {
    starts[m++] = p - str;
    nextCodePoint(p);
  }
  size_t total = p - str;
  int w = 0, k = m;
  while (k > 0) {
    const char *q = str + starts[k - 1];
    uint32_t cp = nextCodePoint(q);
    int cw = glyphAdvance(s, cp);
    if (w + cw > maxWidth) break;
    w += cw;
    k--;
  }
  size_t len = total - starts[k];
  if (len + 1 > outSize) len = outSize - 1;
  memcpy(out, str + starts[k], len);
  out[len] = 0;
}

// ---------- 小图标 ----------
void drawChevron(int cx, int cy, int size, uint16_t color) {
  // 用两条 3 像素粗的斜线拼出 "<"
  for (int i = 0; i < 3; i++) {
    canvas->drawLine(cx + size / 2 + i, cy - size / 2, cx - size / 2 + i, cy, color);
    canvas->drawLine(cx - size / 2 + i, cy, cx + size / 2 + i, cy + size / 2, color);
  }
}

void drawBackButton(bool pressed) {
  canvas->fillCircle(BACK_CX, BACK_CY, BACK_R, pressed ? C_BTN_DOWN : C_BTN);
  drawChevron(BACK_CX + 3, BACK_CY, 22, C_TEXT);
}

void drawHomeButton() {
  canvas->fillCircle(HOME_CX, HOME_CY, HOME_R, homePressed ? C_BTN_DOWN : C_BTN);
  uint16_t ink = C_TEXT;
  // 屋顶 + 屋身 + 门
  canvas->fillTriangle(HOME_CX, HOME_CY - 13, HOME_CX - 14, HOME_CY, HOME_CX + 14, HOME_CY, ink);
  canvas->fillRect(HOME_CX - 10, HOME_CY - 1, 20, 13, ink);
  canvas->fillRect(HOME_CX - 2, HOME_CY + 5, 5, 7, homePressed ? C_BTN_DOWN : C_BTN);
}
