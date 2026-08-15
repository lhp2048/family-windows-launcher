# Family Shell → auralite::ui Migration Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Move Family Shell window UI from AuraLite **2.x Views** (`view::`) to AuraLite **master** `auralite::ui`, per `docs/superpowers/specs/2026-08-15-family-shell-auralite-ui-migration.md`.

**Architecture:** Keep `wWinMain` + single `MessageLoopForUI`. Replace each `view::WidgetWin` surface with `auralite::ui::Window` + Node tree + Signal/Bind. Core stays AuraLite-free. Temporary dual-link `AuraLite.UI` (new) + `AuraLite.UILegacy` (Views) until last Views window is gone.

**Tech Stack:** MSVC C++20 (App), AuraLite master `AuraLite::UI` / `UILegacy`, existing FamilyShell.Core.

**Baseline branch:** `2.x`  
**Work branch:** `migrate/auralite-ui` (from `2.x`)

---

## File map

| Path | Role |
|------|------|
| `3rd-party/AuraLite` (submodule → `master`) | AtExit/`Application::Run` fix; new UI libs |
| `src/FamilyShell.App/FamilyShell.App.vcxproj` | C++20; link new UI (+ UILegacy while dual) |
| `src/FamilyShell.App/ui/*` | Per-window rewrite |
| `src/FamilyShell.App/main.cpp` | Single AtExit; bridge callbacks |

---

### Task 0: Branch + AuraLite AtExit coexistence + empty window

**Files:**
- Modify: AuraLite `auralite/ui/application.cpp` (or equivalent) on `master`
- Modify: `.gitmodules`, submodule SHA, `FamilyShell.App.vcxproj`
- Create: optional `ui/auralite_smoke.*` or temporary Show in main behind flag

- [ ] Create `migrate/auralite-ui` from `2.x`
- [ ] Checkout AuraLite `master`; fix `Application::Run` to skip static `AtExitManager` if one already exists
- [ ] Rebuild `AuraLite.UI` + `AuraLite.UILegacy` + Base (Debug|x64)
- [ ] Point submodule at fixed master commit; update `.gitmodules` `branch = master`
- [ ] App: `LanguageStandard` → C++20; link `AuraLite.UI.lib` (new) + `AuraLite.UILegacy.lib` (Views) + Base + D2D deps per `ui_gallery`
- [ ] On existing MessageLoop, Create/Show one empty `auralite::ui::Window` (smoke)
- [ ] Verify Debug|x64 build; smoke: Shell starts + empty window shows without AtExit crash
- [ ] Commit

### Task 1: Alert / Password → auralite::ui

- [x] Port `alert_box` then `password_prompt` to `auralite::ui::Window`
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

- [ ] Port task strip + context menu actions; deferred chip activate
- [ ] Verify strip + apps/settings from chips
- [ ] Commit

### Task 5: Remove Views

- [ ] Drop UILegacy link and all `view_framework` includes
- [ ] Drop ResourceBundle/GDI+ only if unused
- [ ] Full smoke checklist from migration spec §9
- [ ] Commit

---

## Self-review

1. Spec coverage: Tasks 0–5 map to migration §5 steps 0–6.  
2. Placeholder scan: none.  
3. Type consistency: `auralite::ui::Window` throughout.
