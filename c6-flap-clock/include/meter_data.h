// The figures on the energy page: reading Wattson's /api/meter.json, how old they are,
// and how to show them. No Arduino code, so test/test_meter.cpp runs on a PC.
#pragma once
#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct MeterData {
  // NAN or 0 = not known.
  float watts = NAN, elecKwh = NAN, elecGbp = NAN, gasKwh = NAN, gasGbp = NAN;
  uint32_t wattsAt = 0, elecAt = 0, gasAt = 0;  // Unix seconds
  bool costEstimated = false;
};

// Older than this, a figure is greyed out.
static constexpr uint32_t WATTS_OLD_S = 5 * 60, ELEC_OLD_S = 60 * 60, GAS_OLD_S = 3 * 60 * 60;

// False if it isn't a meter reply; `out` is then left alone.
inline bool meterParse(const char *json, MeterData &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonObject e = doc["elec"], g = doc["gas"];
  if (e.isNull() || g.isNull()) return false;
  auto num = [](JsonVariant v) { return v.is<float>() ? v.as<float>() : NAN; };
  MeterData d;
  d.watts = num(e["w"]);
  d.wattsAt = e["w_at"] | 0u;
  d.elecKwh = num(e["kwh"]);
  d.elecGbp = num(e["gbp"]);
  d.elecAt = e["at"] | 0u;
  d.costEstimated = e["est"] | false;
  d.gasKwh = num(g["kwh"]);
  d.gasGbp = num(g["gbp"]);
  d.gasAt = g["at"] | 0u;
  out = d;
  return true;
}

inline bool meterOld(uint32_t at, uint32_t now, uint32_t limit) { return at == 0 || (now > at && now - at > limit); }

// Totals belong to a day: once the local day has changed they are yesterday's.
inline void meterDropYesterday(MeterData &d, uint32_t midnight) {
  if (d.elecAt < midnight) d.elecKwh = d.elecGbp = NAN;
  if (d.gasAt < midnight) d.gasKwh = d.gasGbp = NAN;
}

// Five characters for the flaps, right-aligned; blank if not known.
inline void wattsText(float w, char out[6]) {
  if (isnan(w)) {
    strcpy(out, "     ");
    return;
  }
  long v = lroundf(fmaxf(0, fminf(w, 99999)));
  snprintf(out, 6, "%5ld", v);
}

inline void kwhText(float v, char *out, size_t n) {
  if (isnan(v)) snprintf(out, n, "--");
  else snprintf(out, n, v < 100 ? "%.1f kWh" : "%.0f kWh", v);
}

inline void costText(float v, bool estimated, char *out, size_t n) {
  if (isnan(v)) snprintf(out, n, "--");
  else snprintf(out, n, "%s\xC2\xA3%.2f", estimated ? "~" : "", v);
}

inline void ageText(uint32_t at, uint32_t now, char *out, size_t n) {
  uint32_t mins = now > at ? (now - at) / 60 : 0;
  if (mins < 60) snprintf(out, n, "%u min old", (unsigned)mins);
  else if (mins < 48 * 60) snprintf(out, n, "%u h old", (unsigned)(mins / 60));
  else snprintf(out, n, "%u days old", (unsigned)(mins / 1440));
}

enum PowerLevel : uint8_t { POWER_LOW, POWER_MEDIUM, POWER_HIGH };
inline PowerLevel powerLevel(float w) { return w < 1000 ? POWER_LOW : w <= 3000 ? POWER_MEDIUM : POWER_HIGH; }

static constexpr float BAR_FULL_W = 5000;
inline int barPixels(float w, int width) {
  if (isnan(w) || w <= 0) return 0;
  return w >= BAR_FULL_W ? width : (int)(w / BAR_FULL_W * width);
}
