# AuraLite Controls Batch 2 Implementation Plan

> **For agentic workers:** Implement task-by-task; steps use checkbox syntax.

**Goal:** Add ImageView, ScrollView (vertical), RadioButton, and Switch to AuraLite.UI.

**Architecture:** Pure Views self-draw controls matching Label/Checkbox patterns. ScrollView clips contents via child bounds offset + View clip; thin vertical scrollbar. Radio uses group_id sibling exclusivity. Switch reuses checkbox listener pattern with pill UI.

**Tech Stack:** C++14, AuraLite view_framework, GDI+ canvas.

## Global Constraints

- C++14 / Win7+ / AURALITE_STATIC / no ATL required
- Place under `view_framework/controls/`
- Smoke in `test_view`

---

### Task 1: ImageView
- [ ] `image_view.h` / `image_view.cpp`
- [ ] Align + optional scale-to-fit

### Task 2: ScrollView
- [ ] `scroll_view.h` / `scroll_view.cpp`
- [ ] Vertical only: SetContents, wheel, scrollbar thumb drag

### Task 3: RadioButton + Switch
- [ ] `radio_button.h/.cpp`, `switch.h/.cpp` (or `toggle_switch` to avoid keyword)

### Task 4: Wire + demo
- [ ] AuraLite.UI.vcxproj, test_view, README
- [ ] Build Debug|x64
