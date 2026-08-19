# Family Shell → mx::ui Migration Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Move Family Shell window UI from MxUI **2.x Views** (`view::`) to MxUI **master** `mx::ui`, per `docs/superpowers/specs/2026-08-15-family-shell-mxui-ui-migration.md`.

**Architecture:** Keep `wWinMain` + single `MessageLoopForUI`. Replace each `view::WidgetWin` surface with `mx::ui::Window` + Node tree + Signal/Bind. Core stays MxUI-free. Temporary dual-link `Mx.UI` (new) + `Mx.UILegacy` (Views) until last Views window is gone.

**Tech Stack:** MSVC C++20 (App), MxUI master `MxUI::UI` / `UILegacy`, existing FamilyShell.Core.

**Baseline branch:** `2.x`  
**Work branch:** `migrate/mxui-ui` (from `2.x`)

---

## File map

| Path | Role |
|------|------|
| `3rd-party/MxUI` (submodule → `master`) | AtExit/`Application::Run` fix; new UI libs |
| `src/FamilyShell.App/FamilyShell.App.vcxproj` | C++20; link new UI (+ UILegacy while dual) |
| `src/FamilyShell.App/ui/*` | Per-window rewrite |
| `src/FamilyShell.App/main.cpp` | Single AtExit; bridge callbacks |

---

### Task 0: Branch + MxUI AtExit coexistence + empty window

**Files:**
- Modify: MxUI `mx/ui/application.cpp` (or equivalent) on `master`
- Modify: `.gitmodules`, submodule SHA, `FamilyShell.App.vcxproj`
- Create: optional `ui/mx_smoke.*` or temporary Show in main behind flag

- [ ] Create `migrate/mxui-ui` from `2.x`
- [ ] Checkout MxUI `master`; fix `Application::Run` to skip static `AtExitManager` if one already exists
- [ ] Rebuild `Mx.UI` + `Mx.UILegacy` + Base (Debug|x64)
- [ ] Point submodule at fixed master commit; update `.gitmodules` `branch = master`
- [ ] App: `LanguageStandard` → C++20; link `Mx.UI.lib` (new) + `Mx.UILegacy.lib` (Views) + Base + D2D deps per `ui_gallery`
- [ ] On existing MessageLoop, Create/Show one empty `mx::ui::Window` (smoke)
- [ ] Verify Debug|x64 build; smoke: Shell starts + empty window shows without AtExit crash
- [ ] Commit

### Task 1: Alert / Password → mx::ui

- [x] Port `alert_box` then `password_prompt` to `mx::ui::Window`
- [x] Keep modal loop on same MessageLoop
- [x] Verify unlock/prompt paths
- [x] Commit

### Task 2: Settings window

- [x] Port settings form with Column + Bind*
- [x] Verify config read/write
- [x] Commit

### Task 3: Apps window

- [x] Port apps list (VirtualList/ItemList); preserve deferred show, auto-hide grace, icon bitmap cache behavior
- [x] Verify open/launch/keyboard/scroll
- [x] Commit

### Task 4: Task strip

- [x] Port task strip + context menu actions; deferred chip activate
- [x] Verify strip + apps/settings from chips
- [x] Commit

### Task 5: Remove Views

- [x] Drop UILegacy link and all `view_framework` includes
- [x] Drop ResourceBundle/GDI+ only if unused
- [x] Full smoke checklist from migration spec §9
- [x] Commit

---

## Self-review

1. Spec coverage: Tasks 0–5 map to migration §5 steps 0–6.  
2. Placeholder scan: none.  
3. Type consistency: `mx::ui::Window` throughout.
