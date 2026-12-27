# The screens

## Finding your way

The probe starts on **HOME**, which fills the screen; **Tools** there opens the rest. Seven tabs sit along the bottom in portrait and down the right in landscape. Every page but HOME is laid out the same way:

1. **Views**: chips across the top choose what the tab shows, such as LINK or NETWORKS.
1. **Header**: the title on the left and live status on the right.
1. **Content**: drag a list to scroll it; tap a row for its details.
1. **Action**: at most one button at the bottom, such as SCAN AGAIN.

A detail view has a BACK button instead of the views. Tapping the open tab again goes back to its first view. A new alert shows a banner over any page (over HOME, only a serious one); tap it to see the alert. After a minute without a touch the probe goes back to HOME, but not while it scans, sniffs, hops, pairs or shows the keyboard; the SPEED view stays for 5 minutes.

```mermaid title="Tabs and their views"
mindmap
  root((Probe))
    HOME
      Printer page
    WI-FI
      LINK
      NETWORKS
        Access point detail
      CHANNELS
      SPEED
    DEVICES
      CLIENTS
        Device detail
      PROBES
      HOP ALL CHANNELS
    ZIGBEE
      SCAN
      SNIFF
    BT
      ALL
      TRACKERS
      NAMED
      Find view
    ALERTS
    SETUP
      PROBE
      WI-FI
      RADIO
      SCREEN
      ABOUT
```

A dot on a tab means something is happening there:

- red on ALERTS: an alert you have not seen;
- amber on SETUP: a pairing code waits;
- orange on ZIGBEE: it scans or sniffs;
- blue on DEVICES: it hops.

## HOME

[[CAPTION:Table]] What HOME shows

| Part | Shows |
|---|---|
| Top | Whether the router and the internet answer, and the router's ping; the room's temperature and humidity (grey when over 30 minutes old); the time |
| Lights | A button each, amber when on. It changes as you tap it, and goes back if the light did not follow. A red "Offline" means that light is off the network; "No answer" means LumaBoard or Home Assistant can't be reached. Hold a button for the light's settings |
| All off | Switches off every light on the page that is on |
| Bottom | The latest alert you have not seen (tap it for ALERTS), and Tools |

Lights and temperature come from [LumaBoard](https://markbac.github.io/lumaboard/): set `LUMABOARD_URL` in `include/secrets.h`, and list the lights in LumaBoard's `lights.entities` and the thermometer in `lights.room`. Which lights have a button is in `src/desk_data.h`. HOME only uses the network while it is open.

### Lamp settings

Hold a light's button for half a second. Its page shows only what that light can do:

- **Brightness** and **White** (warm to cool): slide or tap. The lamp changes when you lift your finger.
- **Eight colours**. The one in use has a white ring; touch the White bar to go back to white.
- **On/Off**. Choosing a brightness, colour or effect also turns the lamp on.
- **Effects**, for the floor lamp: twelve favourites. Tap the one that is running to go back to white.

Lamps can take a few seconds to follow. The favourites and the lamp that has them are in `src/lamp_data.h`; their names must be ones Home Assistant lists for the lamp. A lamp that Home Assistant keeps showing as on after it goes offline needs its `status` sensor in LumaBoard's `lights.entities`.

### The 3D printer

With a Bambu Lab printer in Home Assistant (through the [Bambu Lab integration](https://github.com/greghesp/ha-bambulab)) and LumaBoard's `printer.enabled` on, HOME also shows the printer:

- **During a job**, a panel with its name, percentage, time left, finish time and layer. The light buttons shrink to make room.
- **After a job**, when it finished, until you tap the panel or an hour passes.
- **When something is wrong**, a red panel saying what, and the screen lights up if it was dimmed.
- **Otherwise**, a **P1S** button beside Tools, grey when the printer is off.

Tap the panel or the button for the printer page: temperatures, speed, filaments (a blue ring marks the one in use) and a button for the printer's light. The page stays open during a job. Details turn grey with "No news for ... min" when they stop coming in.

Pausing and stopping are not offered: the printer refuses them from other software while it is signed in to Bambu's cloud. Use Bambu Handy or the printer.

## WI-FI

[[CAPTION:Table]] WI-FI views

| View | Shows |
|---|---|
| LINK | Your network, band, channel and Wi-Fi standard; signal in dBm with a word (good, fair, poor) and the last two minutes; live ping to the router |
| NETWORKS | Every access point, strongest first, with channel, band, security and the number of devices on it. Filter: ALL, 2.4 GHz, 5 GHz, MINE. Your network is marked blue, the unit you are joined to green |
| CHANNELS | How many networks use each channel on both bands, and the quietest 2.4 GHz channel |
| SPEED | Ping to the router and the internet with jitter and loss, DNS time, and a download speed. It runs when you open it, and again if you come back after 30 s |

Tap an access point in NETWORKS for everything known about it. That is its BSSID, channel and width, 802.11 standards, security, key management, ciphers, protected management frames, WPS, country, devices, and its signal at every scan. A hidden network shows its real name once a device joins it.

> **Note:** the probe's radio has one antenna and one stream, so SPEED compares rooms; it does not measure your broadband. Use MeshLens on the wired PC for that.

## DEVICES

| View | Shows |
|---|---|
| CLIENTS | Every device seen sending to or receiving from an access point: its address, network, channel, signal and traffic. "private" marks a randomised address; "mesh unit" marks your own mesh units talking to each other |
| PROBES | Devices searching for networks, with the names they ask for |

**HOP ALL CHANNELS** leaves your Wi-Fi for up to three minutes to listen on every channel, which finds devices that are not on your channel. It asks for a second tap first, because MeshLens cannot reach the probe meanwhile.

## ZIGBEE

**SCAN** measures each 802.15.4 channel (11 to 26), asks for beacons and lists the Zigbee and Thread networks that answer. The chart shades the channels your Wi-Fi overlaps, and the header gives the best channel: the quietest one clear of your Wi-Fi and of other networks. JOIN OPEN means a network is accepting new devices right now.

**SNIFF** listens on one channel and lists the devices talking on it: their short or long address, network, role (coordinator, router) and traffic. Pick the channel with the arrows, then LISTEN. In Both mode Wi-Fi is slower while it listens.

## BT

Bluetooth devices nearby, strongest first, in ALL, TRACKERS or NAMED. Tap one to **find** it. The big number is its signal and the bar fills as you get closer. WARMER or COLDER compares the last 3 seconds with the 5 before, and the graph shows the last minute.

## ALERTS

Everything the detectors raised, newest first: red for attack-like patterns, amber for things worth a look, blue for information. See [Detectors](#detectors).

## SETUP

| View | Holds |
|---|---|
| PROBE | The MeshLens pairing code while one waits, adoption and placement, the probe's name and address, FORGET MESHLENS |
| WI-FI | The network the probe joins and its status; choose another from the list, or a hidden one by name |
| RADIO | The radio mode (Both, Wi-Fi, Zigbee) and Bluetooth scanning on or off |
| SCREEN | Brightness, whether the screen dims (always on, 1 or 5 minutes), orientation (auto, portrait, landscape) |
| ABOUT | Firmware, board, name and address, battery, temperature and humidity, uptime, memory |
