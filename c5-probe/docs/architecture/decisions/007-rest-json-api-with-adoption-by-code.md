---
title: "ADR-007: REST JSON API with adoption by an on-screen code"
status: Accepted
date: 2026-11-18
---

# ADR-007: REST JSON API with adoption by an on-screen code

## Context

MeshLens must find probes without configuration, and only someone who can see a probe should be able to adopt it.

## Decision

Discovery by mDNS (`_hndprobe._tcp`) and a UDP broadcast. A REST-style JSON API on port 80, described in OpenAPI 3.1, request and response only. Adoption shows a 6-digit code on the probe's screen; confirming it returns a bearer token, kept in NVS, that every later call carries.

## Consequences

- MeshLens can generate its client from the description, and the reference documentation is generated from it.
- No push yet: MeshLens polls and reads `age_s`. Server-Sent Events would need the asynchronous web server.
- Plain HTTP on the home network; the token is not encrypted in transit.
- No version in the paths yet: `/api/v1` would be the time to add it, before MeshLens depends on them.
