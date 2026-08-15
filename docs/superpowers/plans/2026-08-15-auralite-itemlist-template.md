# ItemList Template + Bind Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** ItemList supports YAML/code row templates with recycled visible instances and `on_bind_item`, while keeping owner-draw.

**Architecture:** Template factory clones row trees into a slot pool; bind on reuse; HitTest prefers focusable row controls.

**Tech Stack:** AuraLite `auralite::ui`, yaml-cpp, D2D

## Global Constraints

- C++20 AuraLite UI; Chinese README note only if API user-facing
- Do not break existing paint-only ItemList path

---

### Task 1: Node name + FindByName

**Files:** `auralite/ui/node.h`, `node.cpp`, `yaml_loader.cpp`

- [ ] Add `set_name` / `name()` / `FindByName`
- [ ] Apply `props["name"]` in `LoadYamlNode` after Build
- [ ] Build `auralite_ui`

### Task 2: ItemList template pool

**Files:** `item_list.h`, `item_list.cpp`, `dsl.h`, `factory.cpp`

- [ ] API: `item_template_factory`, `on_bind_item`, keep paint path
- [ ] Slot pool sync in Layout/Paint; override HitTest
- [ ] YAML `item_template` + `count` wiring via `LoadYamlNode`
- [ ] Build

### Task 3: Gallery

**Files:** `gallery.yaml`, `examples/ui_gallery/main.cpp`, `README.md`

- [ ] YAML template demo; WireInteractive `on_bind_item`
- [ ] Build `ui_gallery`
