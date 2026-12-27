# C5 printer page (Bambu P1S)

Approved 27 December 2026. Follows the HOME page design of the same date.

## What it does

- While a job runs, HOME shows a printer panel (name, percentage, time left, finish time, layer) and
  the light buttons shrink to one row. Tapping the panel opens the printer page.
- Otherwise HOME is as before, plus a P1S button beside Tools: grey when the printer is off.
- After a job the panel says when it finished, until it is tapped or an hour passes.
- A problem turns the panel red, says what is wrong and wakes the screen.
- The printer page adds temperatures, speed, filaments and one button for the printer's light. It
  stays open during a job; otherwise HOME comes back after a minute.
- When LumaBoard stops answering, the last details go grey with their age.

## Not included

Pause, resume, stop and temperatures: Bambu's firmware refuses them from other software while the
printer is signed in to the cloud, and the cloud and Bambu Handy stay.

## Approaches

| Way | Trade-off |
|---|---|
| **Home Assistant's Bambu Lab integration, passed on by LumaBoard (chosen)** | Least to build. A community integration, so a printer update can break it. |
| Own MQTT service | Independent of Home Assistant, more to build and keep working. |
| C5 straight to the printer | No server, but TLS needs memory the C5 lacks, and the access code would be on it. |

## Constraints

- No serial number, access code or address in a repository. LumaBoard finds the printer's sensors by itself.
- LumaBoard may switch the printer's light and nothing else.
- Polled every 5 s, only while HOME or the printer page is open.
