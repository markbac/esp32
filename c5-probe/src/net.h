/**
 * @file net.h
 * @brief The probe's own Wi-Fi connection (station mode).
 *
 * Joins the network from Settings on both bands (strongest access point
 * first), keeps it joined (watchdog), rejoins after channel hopping, and
 * answers simple questions about the link for the pages and the API.
 */
#pragma once
#include <Arduino.h>

namespace Net {

/** Start Wi-Fi (station, both bands, no power saving) and join the saved network. */
void begin();

/** Call from loop(): reconnect watchdogs and rejoin after hopping. */
void poll();

/** Save a new network and join it now. */
void join(const char *ssid, const char *password);

/** True when joined and holding an IP address. */
bool connected();

/** Channel of the access point we're joined to, 0 if not joined.
 *  (WiFi.channel() reports the channel being *scanned* during a scan.) */
int channel();

/** "5 GHz" / "2.4 GHz" for the joined channel, "" if not joined. */
const char *band();

/** Short status for screens: "joining MyNet...", "MyNet  5 GHz ch 36", ... */
void statusText(char *out, size_t n);

/** Last disconnect reason (ESP-IDF wifi_err_reason_t), 0 if none. */
int lastReason();

/** How often the radio stopped sending while "connected" and had to rejoin, since start. */
uint32_t rejoins();

/** Test aid: ignore the router's replies until the next rejoin. */
void pretendStuck();

}  // namespace Net
