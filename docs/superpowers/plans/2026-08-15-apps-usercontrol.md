# Apps UserControl Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** Add AuraLite `UserControl` and refactor Family Shell apps window to Column + Button header + UserControl grid.

**Architecture:** Library provides empty fill host; Shell subclasses it for adaptive icon grid. Header uses stock Button/Label.

**Tech Stack:** C++20 `auralite::ui`, FamilyShell.App Win32.

## Global Constraints

- AuraLite UI is C++20; Shell App already C++20.
- Do not use VirtualList for app icons.
- Keep `apps_window.h` public API unchanged.

---

### Task 1: UserControl in AuraLite

**Files:**
- Create: `auralite/ui/user_control.h`, `user_control.cpp`
- Modify: `CMakeLists.txt`, `dsl.h`, `factory.cpp` (optional YAML `UserControl`)

- [ ] Add `UserControl` with fill defaults + paint/mouse/key hooks + `wants_mouse_wheel`
- [ ] Wire CMake + DSL `UserControl()`
- [ ] Rebuild `AuraLite::UI` Debug|x64

### Task 2: Apps window refactor

**Files:**
- Modify: `src/FamilyShell.App/ui/apps_window.cpp`

- [ ] Root = Column; header Row with Buttons/Label
- [ ] `AppsGrid : UserControl` owns grid paint/scroll/selection (no header paint)
- [ ] Adaptive `cols` from width; keep cache / context menu / auto-hide
- [ ] Rebuild FamilyShell.App; smoke open apps window

### Task 3: Docs done

- Spec/plan already under `docs/superpowers/`
