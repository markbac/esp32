/**
 * @file keyboard.h
 * @brief Full-screen on-screen keyboard for short text (Wi-Fi names, passwords).
 *
 * Layouts: lower case, upper case (SHIFT, one character), symbols (123).
 * Passwords are shown as dots until SHOW is tapped. CANCEL / OK finish.
 * While open, the owning page reports fullscreen() so the tab bar is hidden.
 */
#pragma once
#include <Arduino.h>

namespace Keyboard {

/** Called when the keyboard closes: ok = OK pressed, text = what was typed. */
using Done = void (*)(bool ok, const char *text);

/** Open with a title (e.g. "Password for MyNet"), initial text and length limit. */
void open(const char *title, const char *initial, size_t maxLen, bool password, Done done);

bool active();
void draw();             ///< draws over the whole screen (Ui::CW x Ui::CH = screen)
void tap(int x, int y);

}  // namespace Keyboard
