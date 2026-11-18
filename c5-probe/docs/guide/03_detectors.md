# Detectors

The probe watches for patterns that attacks leave in the air. It cannot see everything, and some patterns have innocent causes, so each alert says what it saw.

[[CAPTION:Table]] Alerts and what to do

| Alert | What it means | What to do |
|---|---|---|
| **Deauth flood** (red) | Many forged "disconnect" frames: someone may be knocking devices off Wi-Fi | Note the time and source; turn on protected management frames (PMF: required) on the router |
| **Your access point disconnected devices** (blue) | Your mesh moved devices to a better unit or band | Nothing, unless it happens all the time |
| **Access point disconnected devices** (amber) | Another network's access point did the same | Usually nothing |
| **Evil twin** (red) | Your network name on another access point with weaker security | Find it (its channel and BSSID are in the alert); never join an open copy of your network |
| **Karma** (red) | One access point answers for many network names, to catch devices that search for old networks | Find it; remove old networks from your devices |
| **Beacon flood** (amber) | Many new access points appeared at once | Look at NETWORKS for fake names |
| **Tracker near you** (amber) | A Bluetooth tracker has been near for 20 minutes or more | Open BT, TRACKERS, tap it and use the finder |

```mermaid title="From alert to action"
flowchart LR
  banner{{Banner on any page}} -- tap --> list[ALERTS]
  list --> red{Red?}
  red -- yes --> detail[Read source, channel,<br/>target and time]
  detail --> where[NETWORKS or DEVICES:<br/>find the access point or device]
  red -- no --> info[Amber or blue:<br/>usually explained by your own network]
  where --> fix[Fix: PMF required,<br/>forget old networks,<br/>find the tracker]
```

## What the probe can and cannot see

- **One channel at a time**: while joined it listens on your network's channel. HOP ALL CHANNELS visits the others for up to 3 minutes.
- **Headers only**: Wi-Fi payloads are encrypted and never read.
- **Protected disconnects** (PMF) cannot be forged, so they never count towards a flood.
- **Trackers**: Android phones advertise Google Find My too, so a "tracker" can be a phone. An AirTag near its owner changes its address every 15 minutes, so "near for N minutes" can restart.
- **Zigbee and Thread payloads** are encrypted at the network layer; the probe shows who talks, not what they say.
