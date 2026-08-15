# VirtualList Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Add `auralite::ui::VirtualList` — self-scrolling virtualized list with built-in item kinds (Text / IconText / TwoLine / Checkable) plus `on_paint_item` custom paint escape hatch.

**Architecture:** New Node subclass owns `scroll_y_`, prefix-sum Y cache by per-kind fixed heights, paints only visible indices. Data via callbacks (`item_count` / `item_kind` / `item_text` / …). Does not use outer `ScrollView` for content height. Existing `ListView` unchanged (Combo / small lists).

**Tech Stack:** C++20, `auralite::ui` + D2D `Canvas`, CMake `auralite_ui`, `ui_gallery` demo.

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-15-auralite-virtual-list-design.md`

---

## File map

| File | Action |
|------|--------|
| `3rd-party/AuraLite/auralite/ui/virtual_list.h` | Create |
| `3rd-party/AuraLite/auralite/ui/virtual_list.cpp` | Create |
| `3rd-party/AuraLite/CMakeLists.txt` | Add sources to `auralite_ui` |
| `3rd-party/AuraLite/auralite/ui/dsl.h` | `VirtualListBuilder` |
| `3rd-party/AuraLite/auralite/ui/factory.cpp` | Optional thin YAML (`count` demo only) |
| `3rd-party/AuraLite/examples/ui_gallery/*` | Demo section |
| `3rd-party/AuraLite/README.md` | One-line mention |

---

### Task 1: Skeleton + scroll + Text kind

**Files:**
- Create: `auralite/ui/virtual_list.h`, `virtual_list.cpp`
- Modify: `CMakeLists.txt`

- [ ] Add `VirtualList` with `item_count`, `item_text`, `row_height(Kind)`, `RebuildPrefix()`, `VisibleRange()`, `scroll_y_`, wheel + scrollbar (copy patterns from `scroll_view.cpp`).
- [ ] `Paint`: clip, draw Text rows for visible range; hover/selected backgrounds.
- [ ] `Measure`/`Layout`: viewport sized (fill_width + fixed/fill height), not `N*h`.
- [ ] Build `auralite_ui`.

**Verify:** Temporary gallery or local test: 10k Text items scroll without allocating 10k strings inside the control.

---

### Task 2: Item kinds + checkable + keyboard

**Files:**
- Modify: `virtual_list.h/.cpp`

- [ ] Implement `IconText`, `TwoLine`, `Checkable` default painters; `item_kind` / `item_sub_text` / check get-set callbacks.
- [ ] Mouse: hit row / checkbox; selection + check handlers.
- [ ] Keys: Up/Down/Home/End, Enter, Space; `EnsureVisible`.
- [ ] `Custom` without paint fn → placeholder text.

**Verify:** Mixed kinds in gallery look distinct; checkbox toggles; keyboard moves selection into view.

---

### Task 3: `on_paint_item` + DSL + gallery + README

**Files:**
- Modify: `dsl.h`, `factory.cpp` (optional), `examples/ui_gallery/main.cpp` (+ yaml stub if useful), `README.md`

- [ ] Wire `on_paint_item`; Custom uses only delegate; other kinds: default then optional overlay delegate.
- [ ] `VirtualListBuilder` fluent API.
- [ ] Gallery: ~50_000 items, mixed kinds + few Custom; status label on select/check.
- [ ] README bullet under Mini YAML / controls.

**Verify:** `cmake --build ... --target ui_gallery`; scroll 50k smooth; Custom rows paint; existing Combo ListView unaffected.

---

### Task 4: Spec status + commit (when user asks)

- [ ] Mark design spec `Status: Implemented`.
- [ ] Commit AuraLite changes only if user requests.
