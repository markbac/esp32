/**
 * @file    update.h
 * @brief   Firmware updates over Wi-Fi: POST /update, with a key only this panel has.
 *
 * @details The panel makes a random key on its first start and keeps it in its
 *          settings memory (NVS). scripts/update_panel.py collects it over USB,
 *          so nothing secret is built into the firmware or typed by anyone.
 *
 *          New firmware runs on trial. It is kept after 30 s of Wi-Fi; if it
 *          crashes, or has no Wi-Fi for 2 minutes, the old version comes back.
 */
#pragma once

#include <WebServer.h>

namespace Update7 {

/** @brief Load or make the key, then add /update. Call after Wi-Fi has started (better random numbers). */
void registerRoutes(WebServer &server, void (*onStart)());

/** @brief True if the request being handled carries this panel's key. */
bool permitted();

/** @brief Answer "pair" on USB serial with this panel's id and key. Call from loop(). */
void pollPairing();

/** @brief This panel's id: its Wi-Fi address without colons. */
String id();

/** @brief Keep or undo firmware on trial. Call once a second. */
void poll(bool wifi);

/** @brief "on trial" or "kept", for /api/panel.json. */
const char *state();

}  // namespace Update7
