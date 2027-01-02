/**
 * @file app.h
 * @brief The application: tabs, alert banner, page dispatch and the frame loop.
 */
#pragma once
#include <Arduino.h>

struct Page;

namespace App {

/** Set up input handlers and open the first tab. Call after the modules' begin(). */
void begin();

/** Call from loop(): radio policy, events (pairing, alerts) and drawing. */
void poll();

/** Switch to a tab (no-op if it is hidden in the current mode). */
void open(const Page &p);

/** The visible tab. */
const Page &current();

/** True when an alert has come in since ALERTS was last open. */
bool unseenAlerts();

/** Simulated input from the serial console (screen coordinates). */
void tap(int x, int y);
void drag(int dy);
bool hold(int x, int y);
bool press(int x, int y);
void slide(int x, int y);
void release();

/** Show the code that adds this board to ESP Fleet, on HOME. Null or "": stop. */
void joinCode(const char *code);

/** Fill the screen with a message, at once. */
void message(const char *title, const char *text);

}  // namespace App
