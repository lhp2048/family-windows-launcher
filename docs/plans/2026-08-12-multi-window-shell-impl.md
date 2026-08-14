# Multi-Window Shell Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** Replace fullscreen bottom launcher with Apps window + optional custom TaskStrip (settings left, placeholder center, two-line clock right).

**Architecture:** Win32 top-level windows; `taskbarMode` system|custom drives TaskStrip create/destroy and system taskbar visibility. No HWND_BOTTOM fullscreen host.

**Tech Stack:** C++17, Win32, existing FamilyShell.Core

**Spec:** `family_win_desktop/docs/specs/2026-08-12-multi-window-shell-design.md`

## Global Constraints

- No independent clock window; clock only on custom TaskStrip right (HH:mm:ss / yyyy-MM-dd)
- Custom TaskStrip v1: no window enumeration — placeholder only
- Settings entry: TaskStrip left; tray when system mode
- Default `taskbarMode = "system"`
- Chinese UI strings; `/utf-8` already on App project

## File map

| File | Change |
|------|--------|
| `config.h` / `json_util.cpp` | Add `taskbarMode` string |
| `desktop_shell_service.cpp` | Sync `hideTaskbar` from mode on apply |
| `FamilyShell.App/main.cpp` | Rewrite UI host: Apps + TaskStrip + tray |
| `win32_desktop.cpp` | Keep hide APIs; stop calling pin-from-App |

## Tasks

### Task 1: Config `taskbarMode`

- [ ] Add `std::wstring taskbarMode = L"system"` to `AppConfig`
- [ ] Parse/serialize in `json_util.cpp`
- [ ] In `applyFromConfig` (or App before apply): `hideTaskbar = (taskbarMode == L"custom")`
- [ ] Build Core

### Task 2: Apps window (no fullscreen)

- [ ] Remove fullscreen `FamilyShellMain` bottom-pin path
- [ ] Create centered Apps popup with shortcuts + paint
- [ ] Message-only or Apps-owned tray; menu: open apps / settings / restore / exit
- [ ] Keep password + settings flow working
- [ ] Build & smoke run (system mode)

### Task 3: TaskStrip (custom mode)

- [ ] Bottom TOPMOST bar: left Settings button, center placeholder, right two-line clock (1s timer)
- [ ] Create/destroy with mode; hide/show system taskbar via existing API
- [ ] Settings UI: taskbar mode selector (system/custom); remove redundant hide-taskbar checkbox or bind it
- [ ] Build & verify both modes

### Task 4: Cleanup

- [ ] Delete unused KeepMainAtBottom call sites / debug log if noisy
- [ ] Default `hideTaskbar = false` in config.h to match system default
- [ ] Final build
