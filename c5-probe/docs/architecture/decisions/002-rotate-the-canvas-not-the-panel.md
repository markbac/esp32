---
title: "ADR-002: Rotate the canvas, not the panel"
status: Accepted
date: 2026-11-18
---

# ADR-002: Rotate the canvas, not the panel

## Context

The probe works in portrait and landscape, either way up. The ST7789 can rotate in hardware (MADCTL), but then the frame buffer layout, the screen dumps and the touch mapping all change with it.

## Decision

Keep the panel and the frame buffer in native portrait order and rotate only the drawing: `GFXcanvas16::setRotation()`. Input maps touches through the inverse of the same rotation. Screen dumps carry the rotation, and the screenshot tool turns the picture.

## Consequences

- One push routine, one buffer layout and one dump format for every orientation.
- Pages lay themselves out from `Ui::CW` and `Ui::CH`, so portrait and landscape layouts live in the same code.
- Which accelerometer axis means "up" is a table of four entries, easy to correct.
