# Calendar Popup Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** Click task-strip clock → dark month calendar popup with lunar/solar terms.

**Architecture:** New `calendar_popup` TOPMOST MxUI window (same pattern as `window_switcher`), right-anchored above clock rect; `task_strip` caches clock screen rect and toggles on hit.

**Tech Stack:** Win32 + MxUI (`mx::ui::Window` / `UserControl`), existing `lunar_util`.

## Global Constraints

- C++11; Chinese UI copy; dark theme; reuse `lunar_util` (no duplicate lunar tables).

## Files

| File | Role |
|------|------|
| `ui/lunar_util.h|cpp` | Add `FormatLunarCellLabel` (term > 初一月份 > 日名) |
| `ui/calendar_popup.h|cpp` | Toggle/Hide/IsOpen + panel paint/hit |
| `ui/task_strip.cpp` | Clock hit + Toggle; hide on strip hide |
| `FamilyShell.App.vcxproj` | Compile `calendar_popup.cpp` |

## Tasks

- [x] T1: `FormatLunarCellLabel` in lunar_util
- [x] T2: `calendar_popup` window + month grid UI
- [x] T3: Wire `task_strip` clock click; build verify
