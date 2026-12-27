/**
 * @file ui.cpp
 * @brief Implementation of the shared drawing helpers.
 */
#include "ui.h"

#include "board.h"

namespace Ui {

GFXcanvas16 *canvas = nullptr;
U8G2_FOR_ADAFRUIT_GFX u8f;
int rotation = 0;
int SW = Board::W, SH = Board::H;
int CW = Board::W, CH = Board::H - TAB_H;

void layout(bool fullscreen) {
  if (fullscreen) CW = SW, CH = SH;
  else if (landscape()) CW = SW - TAB_W, CH = SH;
  else CW = SW, CH = SH - TAB_H;
}

// ---------------------------------------------------------------- text
void text(const uint8_t *font, uint16_t col, int x, int y, const char *s) {
  u8f.setFont(font);
  u8f.setFontMode(1);  // setFont() goes back to an opaque background
  u8f.setForegroundColor(col);
  u8f.setCursor(x, y);
  u8f.print(s);
}
int textW(const uint8_t *font, const char *s) {
  u8f.setFont(font);
  return u8f.getUTF8Width(s);
}
void textR(const uint8_t *font, uint16_t col, int xr, int y, const char *s) { text(font, col, xr - textW(font, s), y, s); }
void textC(const uint8_t *font, uint16_t col, int xc, int y, const char *s) {
  text(font, col, xc - textW(font, s) / 2, y, s);
}
void fit(const uint8_t *font, const char *s, int maxW, char *out, size_t n) {
  strlcpy(out, s, n);
  if (textW(font, out) <= maxW) return;
  for (int len = strlen(out); len > 0; len--) {
    out[len] = 0;
    char tmp[96];
    snprintf(tmp, sizeof tmp, "%s..", out);
    if (textW(font, tmp) <= maxW) {
      strlcpy(out, tmp, n);
      return;
    }
  }
}
int wrap(const uint8_t *font, const char *s, int x, int y, int w, int lineH, uint16_t col, int maxLines) {
  char line[96];
  int lines = 0;
  while (*s && lines < maxLines) {
    int take = strlen(s);
    while (take > 0) {
      strlcpy(line, s, min(take + 1, (int)sizeof line));
      if (textW(font, line) <= w) break;
      int sp = take - 1;
      while (sp > 0 && s[sp] != ' ') sp--;
      take = sp > 0 ? sp : take - 1;
    }
    text(font, col, x, y + lines * lineH, line);
    lines++;
    s += take;
    while (*s == ' ') s++;
  }
  return lines;
}
void ago(uint32_t ms, char *out, size_t n) {
  uint32_t s = (millis() - ms) / 1000;
  if (s < 2) snprintf(out, n, "now");
  else if (s < 60) snprintf(out, n, "%lus ago", (unsigned long)s);
  else if (s < 3600) snprintf(out, n, "%lum ago", (unsigned long)(s / 60));
  else snprintf(out, n, "%luh ago", (unsigned long)(s / 3600));
}
void macText(const uint8_t *m, char *out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

// ---------------------------------------------------------------- page chrome
Rect chipRect(int i, int n, int y) {
  int gap = 4, w = (CW - 12 - gap * (n - 1)) / n;
  return {6 + i * (w + gap), y, w, NAV_H};
}
Rect navRect(int i, int n) { return chipRect(i, n, NAV_Y); }
void subnav(const char *const *names, int n, int on) {
  const uint8_t *f = fontFor(names, n, navRect(0, n).w - 6);  // one font for the whole row
  for (int i = 0; i < n; i++) button(navRect(i, n), names[i], i == on, true, f);
}
const uint8_t *fontFor(const char *const *labels, int n, int w) {
  for (const uint8_t *f : {u8g2_font_helvB08_tr, u8g2_font_helvR08_tr}) {
    bool ok = true;
    for (int i = 0; i < n && ok; i++) ok = textW(f, labels[i]) <= w;
    if (ok) return f;
  }
  return u8g2_font_5x7_tr;
}
void header(int y, const char *title, const char *right) {
  char t[48];
  fit(u8g2_font_helvB10_tr, title, CW - 24, t, sizeof t);
  text(u8g2_font_helvB10_tr, WHITE, 6, y + 15, t);
  if (right && right[0]) {
    int room = CW - 12 - textW(u8g2_font_helvB10_tr, t) - 8;
    const uint8_t *f = textW(u8g2_font_helvR08_tr, right) <= room ? u8g2_font_helvR08_tr : u8g2_font_5x7_tr;
    char r[64];
    fit(f, right, max(room, 20), r, sizeof r);
    textR(f, GREY, CW - 6, y + 14, r);
  }
  canvas->drawFastHLine(6, y + 20, CW - 12, DARK);
}
void chrome(const char *const *nav, int nNav, int navOn, const char *title, const char *right) {
  bool hasNav = nNav > 0;
  canvas->fillRect(0, 0, CW, bodyY(hasNav) - 2, BLACK);
  if (hasNav) subnav(nav, nNav, navOn);
  header(headerY(hasNav), title, right);
}

// ---------------------------------------------------------------- widgets
void button(const Rect &r, const char *label, bool on, bool enabled, const uint8_t *font) {
  canvas->fillRoundRect(r.x, r.y, r.w, r.h, 6, on ? ACCENT : PANEL);
  canvas->drawRoundRect(r.x, r.y, r.w, r.h, 6, on ? ACCENT : DARK);
  // Bold if it fits, then regular, then the small font, then shortened.
  const uint8_t *f = font;
  if (!f) {
    const char *one[] = {label};
    f = fontFor(one, 1, r.w - 6);
  }
  char fitted[40];
  fit(f, label, r.w - 6, fitted, sizeof fitted);
  u8f.setFont(f);
  int asc = u8f.getFontAscent();
  textC(f, enabled ? WHITE : MID, r.x + r.w / 2, r.y + (r.h + asc) / 2, fitted);
}
Rect bottomButton() { return {6, CH - 34, CW - 12, 28}; }
void scrollBar(int top, int viewH, int contentH, int scroll) {
  int maxScroll = contentH - viewH;
  if (maxScroll <= 0) return;
  int th = max(20, viewH * viewH / contentH);
  int ty = top + (viewH - th) * scroll / maxScroll;
  canvas->fillRect(CW - 3, ty, 2, th, MID);
}
uint16_t rssiCol(int r) { return r >= -60 ? GOOD : r >= -72 ? AMBER : BAD; }
void bars(int x, int y, int rssi) {
  int lit = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -72 ? 2 : rssi >= -82 ? 1 : 0;
  for (int i = 0; i < 4; i++) {
    int bh = 4 + i * 3;
    canvas->fillRect(x + i * 4, y - bh, 3, bh, i < lit ? rssiCol(rssi) : DARK);
  }
}
void sparkline(const int8_t *hist, int n, int maxN, int gx, int gy, int gw, int gh, bool dots, bool markMissing) {
  auto toY = [&](int r) { return gy + gh - 2 - (constrain(r, -95, -30) + 95) * (gh - 4) / 65; };
  int px = -1, py = -1;
  for (int i = 0; i < n; i++) {
    int x = gx + (maxN > 1 ? i * (gw - 1) / (maxN - 1) : 0);
    if (hist[i] == -128) {
      if (markMissing) {
        canvas->drawFastVLine(x, gy + gh - 4, 3, BAD);
        px = -1;
      }
      continue;
    }
    int yy = toY(hist[i]);
    uint16_t col = rssiCol(hist[i]);
    if (px >= 0) canvas->drawLine(px, py, x, yy, col);
    if (dots) canvas->fillCircle(x, yy, 2, col);
    else canvas->drawPixel(x, yy, col);
    px = x;
    py = yy;
  }
}
int row(int y, const char *k, const char *v, uint16_t col, int valX, int clipTop, int clipBottom) {
  if (y - 10 >= clipTop && y + 2 <= clipBottom) {
    text(u8g2_font_helvR08_tr, GREY, 8, y, k);
    char f[96];
    fit(u8g2_font_helvB08_tr, v, CW - valX - 8, f, sizeof f);
    text(u8g2_font_helvB08_tr, col, valX, y, f);
  }
  return y + 15;
}
void empty(int y, const char *line1, const char *line2) {
  textC(u8g2_font_helvR10_tr, GREY, CW / 2, y + 40, line1);
  if (line2) textC(u8g2_font_helvR08_tr, MID, CW / 2, y + 58, line2);
}

// ---------------------------------------------------------------- icons
static void arc(int cx, int cy, int r, uint16_t col) {  // upper quarter-circle pair, for the Wi-Fi icon
  for (int a = -50; a <= 50; a += 4) {
    float t = a * PI / 180;
    canvas->fillRect(cx + (int)(r * sinf(t)), cy - (int)(r * cosf(t)), 2, 2, col);
  }
}
void icon(Icon i, int cx, int cy, uint16_t c) {
  switch (i) {
    case Icon::Home:  // house
      canvas->drawLine(cx - 9, cy, cx, cy - 8, c);
      canvas->drawLine(cx, cy - 8, cx + 9, cy, c);
      canvas->drawRect(cx - 6, cy, 13, 8, c);
      canvas->fillRect(cx - 1, cy + 3, 3, 5, c);
      break;
    case Icon::WiFi:
      canvas->fillCircle(cx, cy + 6, 2, c);
      arc(cx, cy + 6, 6, c);
      arc(cx, cy + 6, 11, c);
      break;
    case Icon::Devices:  // laptop + phone
      canvas->drawRect(cx - 9, cy - 5, 12, 9, c);
      canvas->drawFastHLine(cx - 11, cy + 5, 16, c);
      canvas->drawRoundRect(cx + 4, cy - 6, 6, 12, 2, c);
      break;
    case Icon::Zigbee:  // hexagon with a Z
      for (int k = 0; k < 6; k++) {
        float a1 = (k * 60 + 30) * PI / 180, a2 = ((k + 1) * 60 + 30) * PI / 180;
        canvas->drawLine(cx + 9 * cosf(a1), cy + 9 * sinf(a1), cx + 9 * cosf(a2), cy + 9 * sinf(a2), c);
      }
      canvas->drawFastHLine(cx - 4, cy - 4, 8, c);
      canvas->drawLine(cx + 3, cy - 4, cx - 4, cy + 4, c);
      canvas->drawFastHLine(cx - 4, cy + 4, 8, c);
      break;
    case Icon::Bluetooth:  // the rune
      canvas->drawFastVLine(cx, cy - 8, 17, c);
      canvas->drawLine(cx, cy - 8, cx + 5, cy - 4, c);
      canvas->drawLine(cx + 5, cy - 4, cx - 5, cy + 4, c);
      canvas->drawLine(cx, cy + 8, cx + 5, cy + 4, c);
      canvas->drawLine(cx + 5, cy + 4, cx - 5, cy - 4, c);
      break;
    case Icon::Alerts:  // warning triangle
      canvas->drawTriangle(cx, cy - 8, cx - 9, cy + 7, cx + 9, cy + 7, c);
      canvas->drawFastVLine(cx, cy - 3, 6, c);
      canvas->drawPixel(cx, cy + 5, c);
      break;
    case Icon::Setup:  // gear
      canvas->drawCircle(cx, cy, 5, c);
      canvas->drawCircle(cx, cy, 2, c);
      for (int k = 0; k < 8; k++) {
        float a = k * 45 * PI / 180;
        canvas->fillRect(cx + (int)(7 * cosf(a)) - 1, cy + (int)(7 * sinf(a)) - 1, 3, 3, c);
      }
      break;
  }
}

// ---------------------------------------------------------------- SubCanvas
void SubCanvas::drawPixel(int16_t x, int16_t y, uint16_t c) {
  if (x < 0 || y < 0 || x >= _width || y >= _height) return;
  canvas->drawPixel(ox + x, oy + y, c);
}
void SubCanvas::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
  int x0 = max<int>(x, 0), y0 = max<int>(y, 0), x1 = min<int>(x + w, _width), y1 = min<int>(y + h, _height);
  if (x1 > x0 && y1 > y0) canvas->fillRect(ox + x0, oy + y0, x1 - x0, y1 - y0, c);
}
void SubCanvas::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) { fillRect(x, y, w, 1, c); }
void SubCanvas::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) { fillRect(x, y, 1, h, c); }

}  // namespace Ui
