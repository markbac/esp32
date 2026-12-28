/**
 * @file console.h
 * @brief Serial console (USB, 115200): diagnostics, provisioning and remote control.
 *
 * | Command            | Effect                                                  |
 * |--------------------|---------------------------------------------------------|
 * | `i`                | status line: Wi-Fi, IP, RSSI, rotation, memory, rejoins |
 * | `stuck`            | test: act as if the router went silent, until a rejoin  |
 * | `a`                | accelerometer reading                                   |
 * | `s`                | Wi-Fi scan now                                          |
 * | `z`                | Zigbee channel scan now                                 |
 * | `d`                | dump the screen (see tools/screen.py)                   |
 * | `t X Y`            | tap at screen X,Y                                       |
 * | `h X Y`            | hold at screen coordinates                              |
 * | `m X Y X2`         | put a finger down and slide it sideways to X2           |
 * | `g DY`             | drag by DY pixels                                       |
 * | `r 0..3` / `r a`   | lock rotation / back to automatic                       |
 * | `net SSID<TAB>PASS`| join a network and save it (MeshLens can provision over USB) |
 * | `mode both|wifi|zigbee` | radio mode                                         |
 */
#pragma once

namespace Console {

/** Call from loop(): reads and runs complete lines. */
void poll();

}  // namespace Console
