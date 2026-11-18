/**
 * @file probe.h
 * @brief MeshLens probe identity, discovery, adoption and HTTP API.
 *
 * Discovery (homenetworkdiag docs/04-esp32-probes.md): mDNS `_hndprobe._tcp`
 * (TXT: id, chip, bands, fw, adopted) and a JSON UDP broadcast to port 47800
 * every 30 s.
 *
 * The HTTP API is REST-style JSON on port 80, described in docs/api/openapi.yaml
 * (OpenAPI 3.1). It is request / response only (no push yet). Once adopted,
 * everything except /api/info and /api/adopt* needs
 * `Authorization: Bearer <token>`.
 */
#pragma once
#include <Arduino.h>

namespace Probe {

static constexpr const char *FIRMWARE = "c5-probe 0.2.0";  ///< name and version
static constexpr uint16_t BEACON_PORT = 47800;             ///< UDP discovery broadcast

void begin();                ///< after Wi-Fi is started: identity, routes, server
void poll();                 ///< call from loop(): HTTP, mDNS, beacon, pairing timeout

const char *id();            ///< e.g. "c5-df2a68" (from the MAC)
bool adopted();
const char *pairingCode();   ///< non-empty while a pairing is waiting (shown on SETUP > PROBE)
uint32_t pairingLeftMs();
const char *room();          ///< placement set by MeshLens ("" if none)
const char *spot();
void forget();               ///< drop adoption and placement (from the screen)
uint32_t apiRequests();

/** Sensor values for the API, updated by Sensors. */
struct Env {
  float tempC = NAN, rh = NAN, battV = NAN;
  float ax = 0, ay = 0, az = 0;
  bool moving = false;
};
extern Env env;

}  // namespace Probe
