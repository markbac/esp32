# C5 printer page Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Show the P1S's job on the C5, with a button for its light.

**Architecture:** LumaBoard `printer.py` turns the integration's sensors into `GET /api/printer`. On the
C5, `printer_data.h` holds the logic (tested on a PC), the desk task polls, `page_printer.cpp` draws.

**Tech Stack:** Python (LumaBoard), Arduino C++ on pioarduino, ArduinoJson 7.

**Spec:** `docs/superpowers/specs/2026-12-27-c5-printer-page-design.md`

## Review Focus

- Integration not installed yet, or its sensors `unavailable`: no panel, HOME as before (Tasks 1, 2)
- Paused by the owner is not a problem; paused by a fault is (Task 1)
- An old maintenance notice doesn't turn the panel red (Task 1)
- Remaining time may be reported in hours or minutes (Task 1)
- Long or non-English job names and error texts stay inside their boxes (Tasks 2, 3)

### Task 1: LumaBoard feed

**Files:** create `printer.py`, `tests/test_printer.py`; modify `server.py`, `Dockerfile`, docs

**Produces:** `GET /api/printer` with `configured`, `found`, `state` (offline, idle, preparing, printing,
paused, finished, stopped), `attention`, `problem`, `stage`, `name`, `progress`, `minsLeft`, `doneAt`
(epoch), `layer`, `layers`, `nozzle`, `nozzleTarget`, `bed`, `bedTarget`, `speed`,
`trays[{type,color,active,empty}]`, `light{on,ok}`; `POST /api/printer/light {"on": true}`

- [ ] Failing tests, implement, all tests pass

### Task 2: C5 logic

**Files:** create `c5-probe/src/printer_data.h`; modify `desk_data.h`, `test/test_desk.cpp`

- [ ] Failing tests for parsing, panel visibility, layouts with and without the panel; implement

### Task 3: C5 page

**Files:** create `page_printer.cpp`; modify `desk.*`, `page_home.cpp`, `app.cpp`, `pages.h`, guide, README

- [ ] Test on the board against a stand-in server with made-up jobs, then flash the real address
