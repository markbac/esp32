/**
 * @file desk.h
 * @brief Data for the HOME, lamp and printer pages: office lights, office temperature, network state, 3D printer.
 *
 * One task does all of it, one request at a time, and only while one of them is open,
 * so nothing here disturbs the Wi-Fi measurements on the other pages. LumaBoard
 * (LUMABOARD_URL in secrets.h) passes light changes on to Home Assistant.
 */
#pragma once
#include "desk_data.h"
#include "lamp_data.h"
#include "printer_data.h"

namespace Desk {

/** Everything the page draws, copied in one go. */
struct Snapshot {
  LightState lights[NUM_LIGHTS];
  Room room;
  bool lost;  ///< LumaBoard hasn't answered lately: light states can't be trusted
  Link net;
  int routerMs;
  int lampIndex;   ///< which light the lamp pages are about
  LampState lamp;  ///< its settings
  Printer printer;
  uint32_t printerAgeS;  ///< since the last good reply about the printer
  bool printerLost;      ///< that is too long ago to call it current
};

void begin();
enum class Open : uint8_t { No, Home, Lamp, Printer };
void setOpen(Open page);  ///< which page wants data
Snapshot get();
void tapLight(int i);     ///< switch it over, if its state is known
void allOff();
void chooseLamp(int i);   ///< before opening its page
void adjustLamp(const LampAsk &a);  ///< change the chosen lamp; this also turns it on
void tapPrinterLight();
void dismissPrint();      ///< take a finished job off HOME
bool printing();          ///< a job is under way, as far as is known
bool needsAttention();    ///< the printer stopped for a fault

}  // namespace Desk
