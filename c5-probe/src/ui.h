/**
 * @file ui.h
 * @brief Drawing helpers, colours, icons and screen geometry shared by every page.
 *
 * Every page follows the same layout, top to bottom:
 *
 *   1. **Sub-navigation** (optional): a row of chips for the page's views,
 *      e.g. WI-FI: LINK | NETWORKS | CHANNELS | SPEED.
 *   2. **Header**: title on the left, live status on the right, a rule under it.
 *   3. **Body**: the content (lists scroll by dragging).
 *   4. **Action button** (optional): one full-width button at the bottom.
 *
 * The tab bar is outside the content area: along the bottom in portrait,
 * down the right-hand side in landscape. CW x CH is the content area.
 */
#pragma once
#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <U8g2_for_Adafruit_GFX.h>

/** RGB888 -> RGB565. */
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
static constexpr uint16_t BLACK = 0, WHITE = 0xFFFF;
static constexpr uint16_t GREY = rgb(150, 150, 150), MID = rgb(100, 100, 100), DARK = rgb(52, 52, 52),
                          DARKER = rgb(26, 26, 26), PANEL = rgb(20, 24, 30), SELECTED = rgb(28, 46, 78);
static constexpr uint16_t GOOD = rgb(80, 200, 120), AMBER = rgb(255, 176, 0), BAD = rgb(240, 80, 70);
static constexpr uint16_t ACCENT = rgb(70, 150, 255), WIFIBAND = rgb(25, 45, 85);
static constexpr uint16_t ZB = rgb(255, 150, 40), THR = rgb(190, 110, 255);

namespace Ui {

// ---------------------------------------------------------------- geometry
extern GFXcanvas16 *canvas;      ///< the frame (rotated as the probe is held)
extern U8G2_FOR_ADAFRUIT_GFX u8f; ///< text renderer bound to the canvas
extern int rotation;             ///< 0 portrait, 1 landscape, 2 / 3 the same upside down
extern int SW, SH;               ///< screen size as drawn
extern int CW, CH;               ///< content area (top-left 0,0), excluding the tab bar

static constexpr int TAB_H = 42;   ///< portrait tab bar height
static constexpr int TAB_W = 54;   ///< landscape tab column width
static constexpr int NAV_Y = 3;    ///< sub-navigation chips
static constexpr int NAV_H = 24;

inline bool landscape() { return rotation & 1; }

/** Recompute CW/CH: with the tab bar, or the whole screen for full-screen views. */
void layout(bool fullscreen);

/** A tap target. */
struct Rect {
  int x, y, w, h;
  bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// ---------------------------------------------------------------- text
void text(const uint8_t *font, uint16_t col, int x, int y, const char *s);
int textW(const uint8_t *font, const char *s);
void textR(const uint8_t *font, uint16_t col, int xr, int y, const char *s);  ///< right-aligned at xr
void textC(const uint8_t *font, uint16_t col, int xc, int y, const char *s);  ///< centred on xc
/** Copy s to out, shortened with ".." to fit maxW pixels. */
void fit(const uint8_t *font, const char *s, int maxW, char *out, size_t n);
/** Word-wrap s into lines of at most w pixels; returns the number of lines drawn. */
int wrap(const uint8_t *font, const char *s, int x, int y, int w, int lineH, uint16_t col, int maxLines);
void ago(uint32_t ms, char *out, size_t n);   ///< "12s ago", "3m ago", "2h ago"
void macText(const uint8_t *m, char *out);    ///< "AA:BB:CC:DD:EE:FF"

// ---------------------------------------------------------------- page chrome
/** y of the header for a page with (or without) sub-navigation. */
inline int headerY(bool hasNav) { return hasNav ? NAV_Y + NAV_H + 3 : 0; }
/** First body line for a page with (or without) sub-navigation. */
inline int bodyY(bool hasNav) { return headerY(hasNav) + 24; }
/** Sub-navigation chip i of n. */
Rect navRect(int i, int n);
/** Draw the sub-navigation (on = selected view). */
void subnav(const char *const *names, int n, int on);
/** Header at y: title left, status right (smaller font if it would collide), rule below. */
void header(int y, const char *title, const char *right);
/** Clear the top of the content (above a scrolled list) and redraw nav + header. */
void chrome(const char *const *nav, int nNav, int navOn, const char *title, const char *right);

// ---------------------------------------------------------------- widgets
/** Rounded button. font = nullptr: bold if it fits, else regular, else small. */
void button(const Rect &r, const char *label, bool on = false, bool enabled = true, const uint8_t *font = nullptr);
/** Largest of bold / regular / small in which every label fits width w. */
const uint8_t *fontFor(const char *const *labels, int n, int w);
Rect bottomButton();                      ///< full-width action button at the bottom
Rect chipRect(int i, int n, int y);       ///< i-th of n equal chips across the content at y
void scrollBar(int top, int viewH, int contentH, int scroll);
uint16_t rssiCol(int rssi);               ///< green / amber / red
void bars(int x, int y, int rssi);        ///< 4-bar signal icon, bottom-left at x,y
/** Signal history (dBm, -128 = missing) as a line graph in gx,gy,gw,gh. */
void sparkline(const int8_t *hist, int n, int maxN, int gx, int gy, int gw, int gh, bool dots, bool markMissing = true);
/** Key / value line; returns the next y. Drawn only inside [clipTop, clipBottom). */
int row(int y, const char *k, const char *v, uint16_t col, int valX, int clipTop, int clipBottom);
/** Empty-state message centred in the body. */
void empty(int y, const char *line1, const char *line2 = nullptr);

// ---------------------------------------------------------------- icons
enum class Icon : uint8_t { Home, WiFi, Devices, Zigbee, Bluetooth, Alerts, Setup };
/** 18x18 tab icon centred on cx, cy. */
void icon(Icon i, int cx, int cy, uint16_t col);

// ---------------------------------------------------------------- offset surface
/**
 * Adafruit_GFX that draws into a sub-rectangle of the canvas, so a page
 * written for its own whole screen (the shared wifi_diag pages) can sit
 * under the sub-navigation. Clips to its area.
 */
class SubCanvas : public Adafruit_GFX {
 public:
  SubCanvas(int x, int y, int w, int h) : Adafruit_GFX(w, h), ox(x), oy(y) {}
  void drawPixel(int16_t x, int16_t y, uint16_t c) override;
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) override;
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) override;
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) override;
  void fillScreen(uint16_t c) override { fillRect(0, 0, _width, _height, c); }
  void writePixel(int16_t x, int16_t y, uint16_t c) override { drawPixel(x, y, c); }
  void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) override { fillRect(x, y, w, h, c); }
  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) override { drawFastHLine(x, y, w, c); }
  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) override { drawFastVLine(x, y, h, c); }

 private:
  int ox, oy;
};

}  // namespace Ui
