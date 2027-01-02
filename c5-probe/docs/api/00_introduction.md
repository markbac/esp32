---
title: MeshLens C5 probe API
subtitle: Reference for MeshLens and other clients
author: Mark Bacon
version: "0.2"
status: Draft
document_number: C5-API-001
description: The JSON API of the MeshLens C5 probe - discovery, adoption, and every endpoint - generated from its OpenAPI 3.1 description.
keywords: [ESP32-C5, MeshLens, API, OpenAPI]
---

# Introduction

The probe serves a REST-style JSON API over HTTP on port 80. It is described in OpenAPI 3.1 in `docs/api/openapi.yaml`, and the reference that follows is generated from that file, which is also checked with Redocly on every build.

## Model

- **Request and response only.** The probe scans on its own schedule; a `GET` returns the latest results and `age_s` says how old they are. There is no push channel yet.
- **Every response** carries `probe` (its id), `time` (ISO 8601 UTC, empty until the clock is set) and `placement` when set. Errors are `{"error": "..."}` with a 4xx status.
- **Send JSON** with `Content-Type: application/json`. Form fields work too.
- **Paths are not versioned yet.**

## Discovery

```mermaid title="Finding probes"
sequenceDiagram
  participant P as Probe
  participant N as Home network
  participant ML as MeshLens
  loop every 30 s
    P->>N: UDP broadcast to port 47800<br/>{"type":"hndprobe","id","ip","port":80,"adopted"}
  end
  P->>N: mDNS _hndprobe._tcp, c5-display.local<br/>TXT id, chip, bands, fw, adopted
  ML->>N: browse _hndprobe._tcp, listen on 47800
  ML->>P: GET /api/info
  P-->>ML: identity, link, capabilities, mode
```

## Authentication

Before adoption every endpoint is open. Adoption shows a code on the probe's screen, so only someone who can see the probe can adopt it:

```mermaid title="Adoption and authenticated calls"
sequenceDiagram
  autonumber
  participant ML as MeshLens
  participant P as Probe
  ML->>P: POST /api/adopt
  P-->>ML: 200 {code_shown: true, expires_s: 300}
  Note over P: SETUP > PROBE shows the 6-digit code
  ML->>P: POST /api/adopt/confirm {"code":"123456"}
  P-->>ML: 200 {token}
  ML->>P: GET /api/air.json<br/>Authorization: Bearer token
  P-->>ML: 200 {...}
  ML->>P: GET /api/air.json (no token)
  P-->>ML: 401 token required
```

After adoption, everything except `/api/info` and `/api/adopt*` needs `Authorization: Bearer <token>`. FORGET MESHLENS on the probe clears the token and the placement.

## Radio mode and the API

[[CAPTION:Table]] Effect of the radio mode on the API

| Mode | Effect |
|---|---|
| Both | everything available; while the Zigbee sniffer runs, calls are slower |
| Wi-Fi | `POST /api/zigbee` and `/api/zigbee/sniff` return 409 |
| Zigbee | `/api/air.json` stops filling (monitor off); while sniffing, the probe is mostly unreachable |

## Typical polling

```mermaid title="A MeshLens polling cycle"
sequenceDiagram
  participant ML as MeshLens
  participant P as Probe
  loop every minute
    ML->>P: GET /api/wifi.json
    ML->>P: GET /api/air.json
    ML->>P: GET /api/alerts.json
    ML->>P: GET /api/ble.json
    ML->>P: GET /api/env
  end
  opt Zigbee survey
    ML->>P: POST /api/zigbee
    Note over P: about 5 s
    ML->>P: GET /api/zigbee.json
  end
```
