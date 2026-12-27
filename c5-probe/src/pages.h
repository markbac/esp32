/**
 * @file pages.h
 * @brief The page interface and the seven pages.
 *
 * Each tab is a Page: a set of callbacks the app calls. Pages own their
 * state (selected view, scroll position, detail view) and draw into the
 * content area (Ui::CW x Ui::CH) using the layout in ui.h.
 *
 * | Tab     | Views (sub-navigation)                  | Hidden when        |
 * |---------|-----------------------------------------|--------------------|
 * | HOME    | - (fills the screen)                    |                    |
 * | WI-FI   | LINK, NETWORKS, CHANNELS, SPEED         |                    |
 * | DEVICES | CLIENTS, PROBES (+ HOP ALL action)      | Zigbee mode        |
 * | ZIGBEE  | SCAN, SNIFF                             | Wi-Fi mode         |
 * | BT      | ALL, TRACKERS, NAMED (+ find view)      | Bluetooth off      |
 * | ALERTS  | -                                       |                    |
 * | SETUP   | PROBE, WI-FI, RADIO, SCREEN, ABOUT      |                    |
 */
#pragma once
#include <Arduino.h>

#include "radio.h"
#include "ui.h"

/** One tab. Unused callbacks may be nullptr. */
struct Page {
  const char *label;                     ///< tab label (short, upper case)
  Ui::Icon icon;                         ///< tab icon
  void (*enter)();                       ///< became the visible tab
  void (*leave)();                       ///< another tab was chosen
  void (*draw)();                        ///< draw the content area
  void (*tap)(int x, int y);             ///< tap inside the content area
  void (*drag)(int dy);                  ///< vertical drag inside the content area
  void (*demand)(Radio::Demand &d);      ///< what this page needs from the radio
  bool (*available)();                   ///< false = tab hidden (mode / settings)
  bool (*fullscreen)();                  ///< true = hide the tab bar (e.g. keyboard)
  bool (*hold)(int x, int y) = nullptr;  ///< finger kept still; true = used, so no tap follows
  bool (*press)(int x, int y) = nullptr;  ///< finger landed; true = on a slider, which gets the next two
  void (*slide)(int x, int y) = nullptr;
  void (*release)() = nullptr;
};

namespace Pages {
extern const Page home, lamp, effects, printer, wifi, devices, zigbee, bluetooth, alerts, setup;

/** Open a specific view (used by the app for banners and pairing). */
void showLamp(int i);  ///< settings of one of the office lights
void showAlerts();
void showPairing();
}  // namespace Pages
