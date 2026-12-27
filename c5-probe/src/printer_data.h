/**
 * @file printer_data.h
 * @brief The 3D printer without hardware: LumaBoard's /api/printer, and when and how to show it.
 *
 * No Arduino code, so test/test_desk.cpp runs on a PC.
 */
#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "light_state.h"

namespace Desk {

enum class Job : uint8_t { Offline, Idle, Preparing, Printing, Paused, Finished, Stopped };

struct Tray {
  char type[10];
  bool hasColour, active, empty;
  uint8_t r, g, b;
};

struct Printer {
  static constexpr int MAX_TRAYS = 4;
  static constexpr uint32_t FINISHED_S = 3600;  ///< how long a finished job stays on HOME
  bool found = false;                           ///< LumaBoard knows a printer
  Job job = Job::Offline;
  bool attention = false;                       ///< stopped by a fault: somebody has to look
  char name[64] = "", stage[40] = "", problem[200] = "", speed[12] = "";
  // -1 = not known
  int progress = -1, minsLeft = -1, layer = -1, layers = -1;
  int nozzle = -1, nozzleTarget = -1, bed = -1, bedTarget = -1;
  uint32_t doneAt = 0;  ///< Unix time it will be, or was, done; 0 = not known
  int nTrays = 0;
  Tray trays[MAX_TRAYS] = {};
  LightState light;
  bool dismissed = false;  ///< the finished job on HOME was tapped away

  bool active() const { return job == Job::Preparing || job == Job::Printing || job == Job::Paused; }
  /** Is there something to show on HOME? now = Unix time, 0 if the clock isn't set. */
  bool onHome(uint32_t now) const {
    if (!found) return false;
    if (active()) return true;
    if (job != Job::Finished && job != Job::Stopped) return false;
    return !dismissed && doneAt && now && now < doneAt + FINISHED_S;
  }
};

/** Copies what the screen fonts can draw: plain ASCII. */
inline void plainText(const char *s, char *out, size_t n) {
  size_t k = 0;
  for (; *s && k + 1 < n; s++)
    if (*s >= 32 && *s < 127) out[k++] = *s;
  out[k] = 0;
}

/** Reads /api/printer. False, changing nothing, if it is an error or not that reply. */
inline bool parsePrinter(const char *json, Printer &p, uint32_t nowMs) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc["configured"].is<bool>() || !doc["error"].isNull()) return false;
  p.found = doc["found"] | false;
  if (!p.found) return true;
  static const struct { const char *word; Job job; } JOBS[] = {
      {"idle", Job::Idle},     {"preparing", Job::Preparing}, {"printing", Job::Printing},
      {"paused", Job::Paused}, {"finished", Job::Finished},   {"stopped", Job::Stopped}};
  p.job = Job::Offline;
  const char *state = doc["state"] | "";
  for (const auto &j : JOBS)
    if (!strcmp(state, j.word)) p.job = j.job;
  if (p.active()) p.dismissed = false;  // a new job
  p.attention = doc["attention"] | false;
  plainText(doc["name"] | "", p.name, sizeof p.name);
  plainText(doc["stage"] | "", p.stage, sizeof p.stage);
  plainText(doc["problem"] | "", p.problem, sizeof p.problem);
  plainText(doc["speed"] | "", p.speed, sizeof p.speed);
  p.progress = doc["progress"] | -1;
  if (p.progress > 100) p.progress = 100;
  p.minsLeft = doc["minsLeft"] | -1;
  p.layer = doc["layer"] | -1;
  p.layers = doc["layers"] | -1;
  p.nozzle = doc["nozzle"] | -1;
  p.nozzleTarget = doc["nozzleTarget"] | -1;
  p.bed = doc["bed"] | -1;
  p.bedTarget = doc["bedTarget"] | -1;
  p.doneAt = doc["doneAt"] | 0u;
  p.nTrays = 0;
  for (JsonObject t : doc["trays"].as<JsonArray>()) {
    if (p.nTrays == Printer::MAX_TRAYS) break;
    Tray &o = p.trays[p.nTrays++];
    unsigned r = 0, g = 0, b = 0;
    plainText(t["type"] | "", o.type, sizeof o.type);
    o.hasColour = sscanf(t["color"] | "", "#%2x%2x%2x", &r, &g, &b) == 3;
    o.r = r, o.g = g, o.b = b;
    o.active = t["active"] | false;
    o.empty = t["empty"] | false;
  }
  p.light.report(doc["light"]["ok"] | false, doc["light"]["on"] | false, nowMs);
  return true;
}

/** "1 h 18 left", "12 min left"; "" if not known. */
inline void leftText(int mins, char *out, size_t n) {
  if (mins < 0) out[0] = 0;
  else if (mins == 0) snprintf(out, n, "Almost done");
  else if (mins < 60) snprintf(out, n, "%d min left", mins);
  else snprintf(out, n, "%d h %02d left", mins / 60, mins % 60);
}

}  // namespace Desk
