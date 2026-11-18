# Sharing the radio

The ESP32-C5 has one radio front end. Wi-Fi (the probe's own link, scans and the promiscuous monitor), Bluetooth LE and 802.15.4 all take turns on it. The ESP-IDF coexistence scheme arbitrates by time and priority. Left to themselves they starve each other: a running scan ruined a speed test, and continuous 802.15.4 listening took the probe off the network. One module, Radio policy, decides every loop what each of them may do.

## Radio modes

[[CAPTION:Table]] What each radio mode allows

| Mode | Wi-Fi monitor | Background Wi-Fi scans | 802.15.4 | Price |
|---|---|---|---|---|
| Both (default) | on | every 3 min, every 20 s on NETWORKS | on demand, low priority, sniffer in bursts | Wi-Fi slower while sniffing |
| Wi-Fi | on | as Both | never; ZIGBEE tab hidden; API returns 409 | no Zigbee at all |
| Zigbee | off; DEVICES tab hidden | off | high priority, sniffer continuous | probe mostly unreachable while sniffing |

Bluetooth scanning is a separate setting. Speed tests always get the radio to themselves.

## The policy

```mermaid title="Radio.update(), every loop"
flowchart TD
  in([mode + page demand]) --> m{mode}
  m -- Wi-Fi --> zoff[stop any sniff<br/>802.15.4 unused]
  m -- Both --> zlow[802.15.4 low priority<br/>sniffer in bursts]
  m -- Zigbee --> zhigh[802.15.4 high priority<br/>sniffer continuous]
  zoff & zlow & zhigh --> mon{speed test<br/>or Zigbee mode?}
  mon -- yes --> monoff[air monitor off]
  mon -- no --> monon[air monitor on]
  monoff & monon --> sc{speed test, CHANNELS, Zigbee scan,<br/>hopping or Zigbee mode?}
  sc -- yes --> scp[Wi-Fi scans paused]
  sc -- no --> scr[Wi-Fi scans run<br/>fast on NETWORKS]
  scp & scr --> bt{Bluetooth setting}
  bt -- off --> btoff[no Bluetooth scans]
  bt -- on --> btp{speed test or Zigbee scan?}
  btp -- yes --> btpause[paused]
  btp -- no --> btmode[continuous on BT tab<br/>6 s a minute otherwise]
```

## Timing

The sniffer in Both mode listens for 400 ms, then leaves 150 ms for Wi-Fi. Bluetooth scans use a 30 ms window every 60 ms, and almost all of it while the find view is open.

```wavedrom title="Duty cycles"
{ "signal": [
  { "name": "802.15.4 sniffer, Both",   "wave": "1...01...01...01...0" },
  { "name": "802.15.4 sniffer, Zigbee", "wave": "1..................." },
  {},
  { "name": "BLE scan window, list",    "wave": "10101010101010101010" },
  { "name": "BLE scan window, finding", "wave": "1..................." }
],
  "head": { "text": "Sniffer ticks are about 110 ms; BLE ticks 30 ms (window 30 of 60 ms)" }
}
```

A channel scan visits the 16 channels in about 5 s. On each it measures the energy four times, sends one beacon request and listens for 180 ms.

```mermaid title="Zigbee channel scan, per channel"
gantt
  dateFormat x
  axisFormat %L ms
  section Channel 11
  Energy 4 x 20 ms   :e11, 0, 80
  Beacon request     :b11, after e11, 5
  Listen             :l11, after b11, 180
  section Channel 12
  Energy 4 x 20 ms   :e12, after l11, 80
  Beacon request     :b12, after e12, 5
  Listen             :l12, after b12, 180
  section ...
  Channels 13 to 26  :after l12, 3700
```

## Measured effect

Every number here was measured on the probe with ping from the PC and the probe's own speed test.

```vega-lite title="Ping loss to the probe"
{
  "$schema": "https://vega.github.io/schema/vega-lite/v5.json",
  "width": 460, "height": 170,
  "data": {"values": [
    {"case": "Power saving on, monitor + BLE", "loss": 55},
    {"case": "Power saving off", "loss": 0},
    {"case": "Power saving off, BT tab scanning", "loss": 0},
    {"case": "Sniffing, Both mode (bursts)", "loss": 40},
    {"case": "Sniffing, Zigbee mode", "loss": 62}
  ]},
  "mark": {"type": "bar", "cornerRadiusEnd": 3},
  "encoding": {
    "y": {"field": "case", "type": "nominal", "sort": null, "title": null},
    "x": {"field": "loss", "type": "quantitative", "title": "Pings lost (%)", "scale": {"domain": [0, 100]}},
    "color": {"condition": {"test": "datum.loss > 20", "value": "#d9534f"}, "value": "#5cb85c"}
  }
}
```

- **Power saving is off** for good, see [ADR-004](#adr-004-no-wi-fi-power-saving).
- **Speed tests**: 12 to 14 Mbit/s with two streams and nothing else on the radio; 0.1 Mbit/s when a Wi-Fi scan ran during the test, which is why the policy stops scans first.
- **Sniffer capture**: about 5 frames/s on a busy Zigbee channel in Both mode, 6.5 in Zigbee mode.

## Hopping

HOP ALL CHANNELS leaves the network to listen on every channel, so devices and probe requests on other channels show up. It costs the API for as long as it runs, so it takes a second tap, and stops by itself.

```mermaid title="Hop mode"
stateDiagram-v2
  [*] --> Joined
  Joined --> Armed : tap HOP ALL
  Armed --> Joined : 4 s pass
  Armed --> Hopping : tap again
  state Hopping {
    [*] --> Channel
    Channel --> Channel : 220 ms on 2.4 GHz,\n150 ms on 5 GHz,\nnext of 38 channels
  }
  Hopping --> Rejoining : STOP, or 3 min
  Rejoining --> Joined : got IP (about 13 s)
```

## The 802.15.4 disable trap

On this chip and framework, `esp_ieee802154_disable()` while Wi-Fi runs leaves Wi-Fi deaf: scans find nothing and the link drops. The state survives soft resets and an NVS erase, until a power cycle. Enabling 802.15.4 again heals it. So the firmware enables it once and only ever puts it to sleep.

```mermaid title="What was observed"
stateDiagram-v2
  [*] --> Healthy : power on
  Healthy --> Deaf : esp_ieee802154_disable()\nwith Wi-Fi running
  Deaf --> Deaf : soft reset, NVS erase,\nflash a bare scan sketch
  Deaf --> Healthy : power cycle
  Deaf --> Healthy : esp_ieee802154_enable()
  note right of Deaf : Wi-Fi scans find 0 networks,\n802.15.4 still hears Zigbee
```
