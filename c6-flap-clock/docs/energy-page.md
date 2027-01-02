# Energy page: design and plan (26 Dec 2026)

**Goal:** a glanceable gas and electricity page on the split-flap clock. The clock, its look, the picture turning
over with the board all stay.

## Decided
- Taps go clock -> energy -> lights; energy and lights go back to the clock after a minute without a touch.
- No Wi-Fi pages or Wi-Fi messages (removed 26 Dec 2026 at the user's request).
- Live watts on flaps with a bar: green under 1 kW, amber 1 to 3 kW, red above. Full scale 5 kW.
- Today's kWh and cost for both fuels, standing charges included. Gas has no live figure.
- Old figures go grey and show their age.
- A cost worked out from late readings is marked `~`: a Home Mini outage arrives as one lump at the wrong price.

## Approaches
1. **Small feed from Wattson (chosen).** No Home Assistant token on the board; other displays can use it.
2. Straight from Home Assistant. No server change, but the board would hold a token that controls the house.

Totals are the Octopus integration's, passed on by Wattson, not Wattson's own.

## Feed: GET /api/meter.json (Wattson, refreshed every minute)
    {"elec": {"w": 1176, "w_at": 1798284241, "kwh": 11.36, "gbp": 4.52, "at": 1798284241, "est": true},
     "gas":  {"kwh": 0.12, "gbp": 0.30, "at": 1798283792}}
Times are Unix seconds. A figure that is missing, or is yesterday's, is null.

## Plan
1. Wattson `src/wattson/meterfeed.py` + `tests/test_meterfeed.py`, called from the wait loop in `main.py`; PR.
2. Board `include/meter_data.h` (parsing, ages, colours; tested on the PC) and the page in `src/main.cpp`.
3. Flash, test against the new feed run locally, then point at Wattson.

## Must cope with
Midnight (yesterday's total), sensors unavailable, Wattson or Wi-Fi down, over 9,999 W with the car charging,
and the feed not deployed yet (404).

## Lights page (26 Dec 2026)
Big buttons for the lights in `include/lights_page.h` (up to 6), and All off. The top strip, or a minute without a
touch, goes back to the clock. It uses LumaBoard's `/api/lights` and `/api/lights/set`, which only switch lights on
LumaBoard's own list (Settings > Lights, at most 6, also shown on LumaStrip; the first three are LumaKeys' buttons).
To add a light: put it in LumaBoard's list, add a line to `LIGHTS[]`, `pio run`, flash.
