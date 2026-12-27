# Settings

Settings are saved as soon as they change and kept when the probe is switched off.

## The probe's Wi-Fi network

```mermaid title="Choosing a network on the probe"
flowchart TD
  a[SETUP] --> b[WI-FI view]
  b --> c{Network in the list?}
  c -- yes --> d[Tap it]
  c -- "no (hidden)" --> e[Other network...<br/>type its name]
  d --> f{Open network?}
  f -- yes --> j[Join]
  f -- no --> g[Keyboard: type the password<br/>SHOW to check it]
  e --> g
  g -- OK --> j
  g -- CANCEL --> b
  j --> k{Status line}
  k -- "MyNet  5 GHz ch 36" --> ok([Joined])
  k -- "wrong password?" --> g
  k -- "not found" --> b
```

The keyboard has letters, capitals (SHIFT for one capital), and two pages of symbols (123, then 1/2). The password is shown as stars until you tap SHOW.

The network can also be set over USB, for example by MeshLens when it prepares a probe: send `net` with the name and the password separated by a tab. See [Serial console](#serial-console).

## Radio modes

The probe has one radio for Wi-Fi, Bluetooth and Zigbee, so they take turns. The mode decides who comes first.

```mermaid title="Which radio mode?"
flowchart TD
  q1{Do you need<br/>Zigbee or Thread?} -- no --> wifi[Wi-Fi mode:<br/>best Wi-Fi monitoring,<br/>ZIGBEE tab hidden]
  q1 -- yes --> q2{Must MeshLens reach the probe<br/>while it sniffs Zigbee?}
  q2 -- "yes, mostly" --> both[Both mode:<br/>sniffer listens in bursts,<br/>Wi-Fi slower meanwhile]
  q2 -- "no, Zigbee matters most" --> zb[Zigbee mode:<br/>continuous sniffing,<br/>DEVICES tab hidden]
```

[[CAPTION:Table]] Radio modes

| Mode | Tabs | While the Zigbee sniffer runs |
|---|---|---|
| Both | all seven | about 40 % of pings to the probe are lost |
| Wi-Fi | no ZIGBEE | – |
| Zigbee | no DEVICES | the probe is mostly unreachable over Wi-Fi |

**Bluetooth scanning** is separate: off hides the BT tab and stops all Bluetooth scanning. On, it scans for 6 seconds a minute in the background, and continuously while BT is open.

## Screen

- **Brightness**: minus and plus in steps of 10 %.
- **Screen**: always on (the default), or dim after 1 or 5 minutes untouched. Picking the probe up wakes it, and the first touch on a dim screen only wakes it.
- **Orientation**: auto follows the motion sensor; portrait and landscape lock it.
