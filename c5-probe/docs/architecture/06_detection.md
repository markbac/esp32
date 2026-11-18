# What the probe reads, and how it detects attacks

The probe reads headers and the unencrypted parts of management frames only. Wi-Fi data payloads are encrypted, and the probe never tries to read them.

## Wi-Fi frames

In promiscuous mode the driver passes every frame heard on the channel to a callback. The air monitor parses the header, decides the frame's type and subtype, and updates its tables under a lock.

```packetdiag title="802.11 MAC header (24 bytes)"
packetdiag {
  colwidth = 8
  node_height = 44
  node_width = 72
  0-1: Frame control
  2-3: Duration
  4-9: Address 1 (receiver)
  10-15: Address 2 (transmitter)
  16-21: Address 3 (BSSID)
  22-23: Sequence
}
```

```packetdiag title="Frame control (16 bits)"
packetdiag {
  colwidth = 16
  node_height = 72
  node_width = 40
  0-1: Ver
  2-3: Type
  4-7: Subtype
  8: To DS [rotate = 270]
  9: From DS [rotate = 270]
  10: More frag [rotate = 270]
  11: Retry [rotate = 270]
  12: Power mgmt [rotate = 270]
  13: More data [rotate = 270]
  14: Protected [rotate = 270]
  15: Order [rotate = 270]
}
```

[[CAPTION:Table]] Frames the air monitor uses

| Type / subtype | Gives |
|---|---|
| Management / beacon (8) | per access point: name or hidden, beacon interval, the RSN and WPA elements (key management, ciphers, PMF), WPS |
| Management / probe response (5) | the real name of a hidden network; names answered (the Karma check) |
| Management / probe request (4) | which device looks for which network names |
| Management / association request (0, 2) | the real name of a hidden network; which device joins which access point |
| Management / deauthentication (12), disassociation (10) | the deauth flood check (unprotected frames only) |
| Data, To DS / From DS | which device talks to which access point, its signal and traffic |

Security comes from the RSN element in beacons. Its capabilities field says whether protected management frames (PMF) are capable (bit 7) or required (bit 6). The cipher and AKM suites are 4 bytes each: an organisation identifier and a type.

```packetdiag title="RSN element with one pairwise cipher and one AKM"
packetdiag {
  colwidth = 8
  node_height = 44
  node_width = 72
  0: ID 48
  1: Length
  2-3: Version 1
  4-7: Group cipher suite
  8-9: Pairwise count
  10-13: Pairwise suite (00-0F-AC:4 CCMP)
  14-15: AKM count
  16-19: AKM suite (00-0F-AC:8 SAE)
  20-21: RSN capabilities
}
```

[[CAPTION:Table]] Key management suites shown on the network detail

| Suite type | Shown as | Means |
|---|---|---|
| 2 | PSK | WPA2-Personal, a shared password |
| 6 | PSK-256 | WPA2-Personal with SHA-256 |
| 8 | SAE | WPA3-Personal |
| 24, 25 | SAE-EXT | WPA3-Personal with larger groups |
| 1, 5 | 802.1X, 802.1X-256 | Enterprise (a login server) |
| 3, 4, 9 | FT-… | fast roaming variants |
| 18 | OWE | Enhanced Open: encrypted, no password |

## IEEE 802.15.4 frames

A channel scan sends one standard beacon request on each channel, the frame any Zigbee device sends when it looks for a network. Coordinators and routers answer with beacons.

```packetdiag title="Beacon request (MAC command, 10 bytes on air)"
packetdiag {
  colwidth = 10
  node_height = 44
  node_width = 56
  0-1: Frame control 0x0803
  2: Seq
  3-4: Dest PAN 0xFFFF
  5-6: Dest addr 0xFFFF
  7: Cmd 0x07
  8-9: FCS
}
```

A beacon's superframe field says whether it comes from the PAN coordinator (bit 14) and whether the network accepts new devices (bit 15, shown as JOIN OPEN). After it, the payload names the network.

```packetdiag title="Zigbee beacon payload (15 bytes)"
packetdiag {
  colwidth = 15
  node_height = 44
  node_width = 48
  0: Protocol 0x00
  1: Stack profile, version
  2: Capacity, depth
  3-10: Extended PAN ID
  11-13: TX offset
  14: Update
}
```

A Thread beacon has protocol 0x03, then a 16-byte network name and the extended PAN ID. Thread secures every MAC frame, so the sniffer marks a device as Thread when its frames are MAC-secured even without a beacon.

## Alerts

[[CAPTION:Table]] What raises an alert

| Alert | Severity | Rule |
|---|---|---|
| Deauth flood | danger | 3 or more broadcast, or 40 or more, unprotected deauthentication or disassociation frames in 5 s |
| Access point disconnecting devices | notice (yours) or warning | 8 to 39 in 5 s: mesh steering, roaming assist or idle time-outs |
| Evil twin | danger | your network name on another access point with weaker security than yours |
| Karma | danger | one access point answering probe requests for 4 or more different names |
| Beacon flood | warning | more than 25 new access points in 5 s, after the first minute |
| Tracker near you | warning | a tracker heard 20 or more times over 20 minutes or more |

```mermaid title="Deauthentication check, every 5 s"
flowchart TD
  f[deauth or disassoc frame] --> p{protected<br/>PMF?}
  p -- yes --> ign[ignored: cannot be forged]
  p -- no --> cnt[count in the 5 s window;<br/>count broadcasts separately]
  cnt --> w{end of window}
  w --> b{broadcasts >= 3<br/>or total >= 40?}
  b -- yes --> danger[ALERT: deauth flood<br/>source, target, reason]
  b -- no --> t{total >= 8?}
  t -- yes --> own{from your own<br/>access point?}
  own -- yes --> notice[NOTICE: your access point<br/>disconnected devices]
  own -- no --> warn[WARNING: access point<br/>disconnected devices]
  t -- no --> quiet[nothing]
```

The first version raised a flood alarm for 13 disconnects in 5 s from the home mesh itself. ASUS AiMesh disconnects devices on purpose to steer them to a better unit or band, so the rule now separates a handful from your own mesh from a real flood.

## Bluetooth classification

[[CAPTION:Table]] How a Bluetooth device is recognised

| From the advertisement | Kind |
|---|---|
| Apple manufacturer data, type 0x12 | Apple Find My (AirTag or a lost Apple device), tracker |
| Apple manufacturer data, type 0x07 | AirPods / Beats |
| Service data 0xFD5A | Samsung SmartTag, tracker |
| Service 0xFEED or 0xFEEC | Tile, tracker |
| Service data 0xFEAA, frame 0x40 / 0x41 | Google Find My, tracker (Android phones send it too) |
| Service 0xFE33 | Chipolo, tracker |
| Service data 0xFE2C | Fast Pair accessory |
| Microsoft / Samsung / Google manufacturer data | Windows / Samsung / Google device |
| Apple type 0x02, then 0x15 | iBeacon |

An AirTag away from its owner keeps its address for hours, which is what makes "near for N minutes" mean something. Near its owner it changes address every 15 minutes. A phone that advertises Google Find My looks like a tracker too, so the alert is a warning, not a danger.
