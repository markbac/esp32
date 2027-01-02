/**
 * @file    update.h
 * @brief   Firmware updates over Wi-Fi: POST /update, with a password.
 *
 * @details New firmware runs on trial. It is kept after 30 s of Wi-Fi; if it
 *          crashes, or has no Wi-Fi for 2 minutes, the old version comes back.
 */
#pragma once

#include <WebServer.h>

namespace Update7 {

/** @brief Add /update. An empty @p password turns updates off. */
void registerRoutes(WebServer &server, const char *password, void (*onStart)());

/** @brief Keep or undo firmware on trial. Call once a second. */
void poll(bool wifi);

/** @brief "on trial" or "kept", for /api/panel.json. */
const char *state();

}  // namespace Update7
