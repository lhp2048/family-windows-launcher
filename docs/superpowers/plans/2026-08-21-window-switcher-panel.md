# Window Switcher Panel Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** Task-strip「窗口」chip opens a left-anchored 3-column thumbnail panel of Alt+Tab-style windows.

**Architecture:** New `window_switcher` module owns a modeless `mx::ui::Window` + `UserControl` grid; DWM thumbnails target that HWND. Task strip adds chip index 2 and toggles the panel.

**Tech Stack:** Win32, Dwmapi, MxUI 4.x (`mx::ui`)

## Global Constraints

- C++20, MxUI `mx::` / DIP units for Create sizes
- Card ~180×148 DIP, 3 columns, hug height then scroll
- Exclude Shell strip / switcher / dialog-owner / apps HWNDs

---

### Task 1: window_switcher module

- [ ] Add `ui/window_switcher.h` + `.cpp` with Show/Hide/Toggle/IsOpen
- [ ] Enumerate Alt+Tab windows; empty state label
- [ ] Layout grid + scroll; DWM register/update/unregister
- [ ] Activate on click; Esc closes
- [ ] Add to vcxproj

### Task 2: task strip chip

- [ ] `kChipWindows = 2`, icon, tooltip
- [ ] Toggle switcher from chip; pass strip HWND + chip screen rect for anchoring

### Task 3: verify

- [ ] Build Debug|x64
- [ ] Manual: open panel, scroll if many windows, click activates
