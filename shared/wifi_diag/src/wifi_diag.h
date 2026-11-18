// Wi-Fi diagnostics for small ESP32 screens, shared by the C6 clock and the C5 board.
//
// Four pages, each drawn to fit whatever canvas it is given (tested at 320x172,
// laid out to grow on taller screens):
//
//   Connection  signal strength and 2-minute history, router ping, access point
//   Networks    every network in range, strongest first, own network highlighted
//   Channels    how crowded each channel is, and the least crowded of 1/6/11
//   Tests       router and internet ping (latency, jitter, loss), DNS, download speed
//
// Usage:
//   loop():      WifiDiag::poll();                 // always (cheap)
//   on a page:   WifiDiag::enter(page);            // once when the page opens
//                WifiDiag::draw(page, gfx, u8f, w, h, timeLeft);   // e.g. every 500 ms
//   back home:   WifiDiag::leave();                // stops pings and scans
//
// Scanning only happens while Networks or Channels is open, the router ping only
// while Connection is open, and tests run once when Tests is opened (in their own
// task, so the screen keeps updating).

#pragma once
#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>

namespace WifiDiag {

enum Page : uint8_t { CONNECTION, NETWORKS, CHANNELS, TESTS, PAGE_COUNT };

void poll();
void enter(Page p);
void leave();
// timeLeft: 0..1 fraction of the idle timeout left, drawn as a thin bar (negative = none).
void draw(Page p, Adafruit_GFX &g, U8G2_FOR_ADAFRUIT_GFX &u, int w, int h, float timeLeft);

// Page dots at the bottom (default on). Off when the app has its own navigation.
void setPageDots(bool on);

// Serial debug commands: 'p' = 50 router pings with power saving on, then off, results
// logged. Blocks the caller for about 15 s.
void debugCommand(char c);

}  // namespace WifiDiag
