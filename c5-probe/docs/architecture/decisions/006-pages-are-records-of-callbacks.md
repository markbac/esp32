---
title: "ADR-006: Pages are records of callbacks"
status: Accepted
date: 2026-11-18
---

# ADR-006: Pages are records of callbacks

## Context

The first firmware had one `main.cpp` with a switch on the tab for drawing, taps, drags and the radio rules. Adding a tab or a mode meant editing many places.

## Decision

Each tab is a `Page`: a label, an icon and callbacks. The callbacks are enter, leave, draw, tap, drag, the radio demand, whether it is available in the current mode, and whether it wants the full screen. The app builds the tab bar from the available pages.

## Consequences

- A page's behaviour lives in one file, and modes hide tabs without special cases.
- Shared drawing comes from the UI kit, so pages look alike: views, header, content, one action.
