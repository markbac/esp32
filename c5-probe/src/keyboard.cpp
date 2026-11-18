/**
 * @file keyboard.cpp
 * @brief On-screen keyboard: layout, drawing and key handling.
 */
#include "keyboard.h"

#include "ui.h"

using namespace Ui;

namespace Keyboard {

namespace {

bool open_ = false, isPassword = false, show = false, shift = false, symbols = false;
char title_[48], buf[72];
size_t maxLen_ = 64;
Done done_ = nullptr;

// Five rows of 10 units. Control characters mark the special keys:
// \x01 shift, \x02 delete, \x03 letters/symbols, \x04 OK; ' ' is the space bar.
const char *const LOWER[5] = {"1234567890", "qwertyuiop", "asdfghjkl-", "\x01zxcvbnm\x02", "\x03, .\x04"};
const char *const UPPER[5] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL_", "\x01ZXCVBNM\x02", "\x03, .\x04"};
const char *const SYMS[5] = {"1234567890", "!@#$%^&*()", "-_=+[]{};:", "\x01\"/\\|<>?\x02", "\x03, .\x04"};
const char *const SYMS2[5] = {"1234567890", "~`$&*()'\"!", "-_=+[]{};:", "\x01#%^@<>?\x02", "\x03, .\x04"};
constexpr char K_SHIFT = 1, K_DEL = 2, K_MODE = 3, K_OK = 4;

float unitsFor(char k) {
  switch (k) {
    case K_SHIFT:
    case K_DEL:
    case K_MODE: return 1.5f;
    case ' ': return 4.0f;
    case K_OK: return 2.5f;
    default: return 1.0f;
  }
}

const char *const *layout() {
  if (symbols) return shift ? SYMS2 : SYMS;
  return shift ? UPPER : LOWER;
}

int rowH() { return landscape() ? 30 : 40; }
int keysTop() { return CH - 5 * rowH() - 2; }

/** Rect of key i in row r (last row's space key spans its own 4 units). */
Rect keyRect(int r, int i) {
  const char *row = layout()[r];
  float unit = (CW - 4) / 10.0f, x = 2;
  for (int k = 0; k < i; k++) x += unitsFor(row[k]) * unit;
  return {(int)x, keysTop() + r * rowH(), (int)(unitsFor(row[i]) * unit), rowH()};
}

Rect cancelRect() { return {CW - 70, 2, 66, 22}; }
Rect showRect() { return {CW - 58, 30, 52, 26}; }

void finish(bool ok) {
  open_ = false;
  if (done_) done_(ok, buf);
}

}  // namespace

void open(const char *title, const char *initial, size_t maxLen, bool password, Done done) {
  strlcpy(title_, title, sizeof title_);
  strlcpy(buf, initial ? initial : "", sizeof buf);
  maxLen_ = min(maxLen, sizeof buf - 1);
  isPassword = password;
  show = !password;
  shift = symbols = false;
  done_ = done;
  open_ = true;
}

bool active() { return open_; }

void draw() {
  char f[64];
  fit(u8g2_font_helvB10_tr, title_, CW - 84, f, sizeof f);
  text(u8g2_font_helvB10_tr, WHITE, 6, 17, f);
  button(cancelRect(), "CANCEL");

  // Text field: the end of the text if it is too long, then a cursor.
  int fieldW = CW - (isPassword ? 70 : 12);
  canvas->drawRoundRect(6, 30, fieldW, 26, 4, ACCENT);
  char shown[72];
  if (show) strlcpy(shown, buf, sizeof shown);
  else {
    size_t n = strlen(buf);
    for (size_t i = 0; i < n; i++) shown[i] = '*';
    shown[n] = 0;
  }
  const char *s = shown;
  while (*s && textW(u8g2_font_helvR10_tr, s) > fieldW - 16) s++;
  text(u8g2_font_helvR10_tr, WHITE, 12, 48, s);
  if ((millis() / 500) % 2) canvas->fillRect(12 + textW(u8g2_font_helvR10_tr, s) + 1, 36, 2, 15, ACCENT);
  if (isPassword) button(showRect(), show ? "HIDE" : "SHOW");
  char count[24];
  snprintf(count, sizeof count, "%u / %u", (unsigned)strlen(buf), (unsigned)maxLen_);
  textR(u8g2_font_5x7_tr, MID, 6 + fieldW, 66, count);

  for (int r = 0; r < 5; r++) {
    const char *row = layout()[r];
    for (int i = 0; row[i]; i++) {
      Rect k = keyRect(r, i);
      char c = row[i], cap[8] = {c, 0};
      bool special = c <= K_OK || c == ' ';
      uint16_t bg = PANEL;
      if (c == K_SHIFT) strcpy(cap, symbols ? (shift ? "#+=" : "1/2") : "SHIFT"), bg = shift ? SELECTED : DARKER;
      if (c == K_DEL) strcpy(cap, "DEL"), bg = DARKER;
      if (c == K_MODE) strcpy(cap, symbols ? "ABC" : "123"), bg = DARKER;
      if (c == K_OK) strcpy(cap, "OK"), bg = ACCENT;
      if (c == ' ') strcpy(cap, "space");
      canvas->fillRoundRect(k.x + 1, k.y + 2, k.w - 2, k.h - 4, 4, bg);
      textC(special ? u8g2_font_helvB08_tr : u8g2_font_helvB10_tr, WHITE, k.x + k.w / 2, k.y + k.h / 2 + 5, cap);
    }
  }
}

void tap(int x, int y) {
  if (cancelRect().hit(x, y)) return finish(false);
  if (isPassword && showRect().hit(x, y)) {
    show = !show;
    return;
  }
  for (int r = 0; r < 5; r++) {
    const char *row = layout()[r];
    for (int i = 0; row[i]; i++) {
      if (!keyRect(r, i).hit(x, y)) continue;
      char c = row[i];
      size_t n = strlen(buf);
      if (c == K_SHIFT) shift = !shift;
      else if (c == K_DEL) {
        if (n) buf[n - 1] = 0;
      } else if (c == K_MODE) {
        symbols = !symbols;
        shift = false;
      } else if (c == K_OK) finish(true);
      else if (n < maxLen_) {
        buf[n] = c;
        buf[n + 1] = 0;
        if (shift && !symbols) shift = false;  // one capital, like a phone keyboard
      }
      return;
    }
  }
}

}  // namespace Keyboard
