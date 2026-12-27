/**
 * @file desk.h
 * @brief Data for the HOME page: office lights, office temperature, network state.
 *
 * One task does all of it, one request at a time, and only while HOME is open,
 * so nothing here disturbs the Wi-Fi measurements on the other pages. LumaBoard
 * (LUMABOARD_URL in secrets.h) passes light changes on to Home Assistant.
 */
#pragma once
#include "desk_data.h"

namespace Desk {

/** Everything the page draws, copied in one go. */
struct Snapshot {
  LightState lights[NUM_LIGHTS];
  Room room;
  bool lost;  ///< LumaBoard hasn't answered lately: light states can't be trusted
  Link net;
  int routerMs;
};

void begin();
void setOpen(bool open);  ///< HOME was opened / left
Snapshot get();
void tapLight(int i);     ///< switch it over, if its state is known
void allOff();

}  // namespace Desk
