/**
 * @file printer_ui.h
 * @brief The 3D printer's panel on HOME, and what it shares with the printer page.
 */
#pragma once
#include "desk.h"
#include "ui.h"

namespace PrinterUi {

constexpr uint16_t LIT = rgb(255, 176, 0), LIT_TEXT = rgb(32, 20, 0);  ///< a light that is on

uint32_t unixNow();  ///< 0 until the clock is set
void panel(const Desk::Rect &r, const Desk::Snapshot &s);

}  // namespace PrinterUi
