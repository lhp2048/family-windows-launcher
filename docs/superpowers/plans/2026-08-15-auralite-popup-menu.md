# AuraLite PopupHost Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add self-drawn, Theme-aware popup menus via independent `WS_POPUP` windows that host arbitrary YAML/DSL node trees, including nested `Submenu` layers.

**Architecture:** Extend `Window` with a popup create path; `PopupHost` owns a stack of popup windows; content is any `Node` from `ViewFactory`. `Submenu` is a thin trigger row that `Push`es another layer. Legacy `ContextMenu` (`TrackPopupMenu`) stays unchanged.

**Tech Stack:** C++20 `auralite::ui`, Win32 (`WS_POPUP`), yaml-cpp, existing `ViewFactory` / `dsl`, D2D `Canvas`.

**Spec:** `docs/superpowers/specs/2026-08-15-auralite-popup-menu-design.md`

## Global Constraints

- AuraLite UI target `auralite_ui` is **C++20**; follow `auralite/` fluent/`snake_case` style (see `CODING.md` §9).
- Do **not** replace Combo’s `Window::SetPopup`; do **not** delete legacy `ContextMenu`.
- Family Shell migration is **out of scope** this plan (AuraLite + gallery/demo only).
- Esc closes **top layer only**; click outside all popups dismisses **entire stack**.
- Popup background Theme token: **`surface`**.
- No second `Application::Run`; popups share the existing UI message loop.
- Work under `family_win_desktop/3rd-party/AuraLite/` (git submodule / nested repo as already used).

## File map

| File | Role |
|------|------|
| `auralite/ui/window.h` / `window.cpp` | Add `CreatePopup(HWND owner, int w, int h)`; optional paint fill `surface` when root empty; Esc/kill-focus hooks via host |
| `auralite/ui/popup_host.h` / `popup_host.cpp` | Stack: Show / ShowFromYaml / Push / Dismiss / DismissFrom; TLS current host; screen clamp |
| `auralite/ui/submenu.h` / `submenu.cpp` | Trigger row + owned `content_` node; open via host Push |
| `auralite/ui/factory.cpp` | Register `Submenu`; yaml_loader attach `content` |
| `auralite/ui/yaml_loader.cpp` | Like ScrollView: load `content` under Submenu |
| `auralite/ui/dsl.h` | `dsl::Submenu()` |
| `CMakeLists.txt` | Add `popup_host.cpp`, `submenu.cpp` |
| `examples/ui_gallery/main.cpp` (+ optional yaml) | Demo PopupHost instead of / beside legacy ContextMenu |
| `README.md` | Document PopupHost; mark ContextMenu legacy |
| `auralite/ui/context_menu.h` | One-line comment: legacy |

---

### Task 1: `Window::CreatePopup`

**Files:**
- Modify: `auralite/ui/window.h`, `auralite/ui/window.cpp`
- Test: build `auralite_ui`; optional tiny call in existing demo later

**Interfaces:**
- Consumes: existing `Window::Create`, WndProc, Canvas init
- Produces:
  - `bool CreatePopup(HWND owner, int width, int height);` — `WS_POPUP`, `WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE` **or** activate as needed (prefer activate so keys work; use `WS_EX_TOOLWINDOW` without NOACTIVATE if Esc must work)
  - `void set_popup_style_chrome(bool);` **not required** if CreatePopup alone sets styles
  - On paint: if using Theme fill for client when drawing root, ensure `OnPaint` clears with `Theme::Active().surface` (check current clear color — align to `surface` for popup windows only via a `bool popup_mode_` flag set in `CreatePopup`)

- [ ] **Step 1: Add API to `window.h`**

```cpp
  // Borderless owned popup (menus). Does not post WM_QUIT on destroy.
  bool CreatePopup(HWND owner, int width, int height);
  bool is_popup() const { return popup_mode_; }
```

Add private `bool popup_mode_ = false;`.

- [ ] **Step 2: Implement `CreatePopup` in `window.cpp`**

Mirror `Create` but:

```cpp
bool Window::CreatePopup(HWND owner, int w, int h) {
  if (hwnd_) return false;
  (void)Theme::Active();
  HINSTANCE instance = GetModuleHandleW(nullptr);
  if (!EnsureWindowClass(instance)) return false;

  popup_mode_ = true;
  quit_on_close_ = false;

  hwnd_ = CreateWindowExW(
      WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
      kWindowClassName, L"",
      WS_POPUP | WS_CLIPCHILDREN,
      0, 0, w, h,
      owner, nullptr, instance, this);
  // ... same canvas_.Init / theme sink / ImmAssociate as Create ...
}
```

Use **same** window class as normal windows (already registered). Do not use `WS_OVERLAPPEDWINDOW`.

- [ ] **Step 3: Client clear color**

In `OnPaint` (or wherever background is filled), if `popup_mode_` use `Theme::Active().surface`, else keep existing window_bg behavior.

- [ ] **Step 4: Build**

```powershell
cd family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target auralite_ui
```

Expected: success.

- [ ] **Step 5: Commit** (AuraLite repo)

```bash
git add auralite/ui/window.h auralite/ui/window.cpp
git commit -m "feat(ui): Window::CreatePopup for borderless menu hosts"
```

---

### Task 2: `PopupHost` stack (Show / Dismiss / clamp)

**Files:**
- Create: `auralite/ui/popup_host.h`, `auralite/ui/popup_host.cpp`
- Modify: `CMakeLists.txt` (add `popup_host.cpp`)
- Test: hand smoke after Task 4; compile after this task

**Interfaces:**
- Consumes: `Window::CreatePopup`, `SetRoot`, `Measure`/`Layout`, `DestroyWindow`
- Produces:

```cpp
namespace auralite::ui {

class PopupHost {
 public:
  PopupHost();
  ~PopupHost();  // Dismiss()

  PopupHost(const PopupHost&) = delete;
  PopupHost& operator=(const PopupHost&) = delete;

  void Show(HWND owner, POINT screen, std::unique_ptr<Node> root);
  void ShowFromYaml(HWND owner, POINT screen, const std::string& path_or_yaml,
                    const HandlerMap& handlers);
  void Push(const RectF& anchor_screen, std::unique_ptr<Node> root);
  void Dismiss();
  void DismissFrom(size_t level);
  bool is_open() const { return !stack_.empty(); }
  size_t depth() const { return stack_.size(); }

  // TLS: set for duration of Show/Push; Submenu uses Current().
  static PopupHost* Current();

  // Optional: wrap handler to Dismiss after invoke.
  std::function<void()> WrapDismiss(std::function<void()> fn);

 private:
  struct Layer {
    std::unique_ptr<Window> window;
  };
  std::vector<Layer> stack_;
  HWND owner_ = nullptr;

  void PlaceRoot(Window* w, POINT screen, SizeF content);
  void PlaceChild(Window* w, const RectF& anchor_screen, SizeF content);
  SizeF MeasureFit(Node* root);
  void ShowLayer(std::unique_ptr<Node> root, POINT screen_or_ignored,
                 const RectF* anchor_opt);
  bool HitAnyPopup(POINT screen) const;
  void InstallOwnerHook();  // optional WM_DESTROY subclass / poll
};

}  // namespace auralite::ui
```

Helpers (file-local):

```cpp
RectF WorkAreaNear(POINT screen);  // MonitorFromPoint + GetMonitorInfo
POINT ClampTopLeft(POINT desired, SizeF size, const RectF& work);
```

- [ ] **Step 1: Add headers/sources + CMake**

In `CMakeLists.txt` `auralite_ui` sources list, after `context_menu.cpp`:

```cmake
  auralite/ui/popup_host.cpp
```

- [ ] **Step 2: Implement TLS Current**

```cpp
namespace {
thread_local PopupHost* g_current = nullptr;
}
PopupHost* PopupHost::Current() { return g_current; }
```

In `Show` / `Push` after opening: `g_current = this;`. In `Dismiss` when empty: if `g_current == this` then `g_current = nullptr`.

- [ ] **Step 3: Implement MeasureFit + PlaceRoot + PlaceChild**

```cpp
SizeF PopupHost::MeasureFit(Node* root) {
  // Measure with large max; use returned size; enforce min width ~120.
  SizeF s = root->Measure(400.f, 800.f);
  if (s.w < 120.f) s.w = 120.f;
  return s;
}

void PopupHost::PlaceRoot(Window* w, POINT screen, SizeF content) {
  RectF work = WorkAreaNear(screen);
  POINT tl = ClampTopLeft(screen, content, work);
  SetWindowPos(w->hwnd(), HWND_TOPMOST, tl.x, tl.y,
               (int)std::ceil(content.w), (int)std::ceil(content.h),
               SWP_SHOWWINDOW);
}

void PopupHost::PlaceChild(Window* w, const RectF& anchor, SizeF content) {
  RectF work = WorkAreaNear({(LONG)anchor.x, (LONG)anchor.y});
  float x = anchor.x + anchor.w;  // right of item
  if (x + content.w > work.x + work.w) {
    x = anchor.x - content.w;  // flip left
  }
  float y = anchor.y;
  POINT tl = ClampTopLeft({(LONG)x, (LONG)y}, content, work);
  SetWindowPos(...);
}
```

- [ ] **Step 4: Show / Push / Dismiss**

```cpp
void PopupHost::Show(HWND owner, POINT screen, std::unique_ptr<Node> root) {
  Dismiss();
  owner_ = owner;
  g_current = this;
  ShowLayer(std::move(root), screen, nullptr);
}

void PopupHost::Push(const RectF& anchor_screen, std::unique_ptr<Node> root) {
  if (stack_.empty()) return;
  ShowLayer(std::move(root), {}, &anchor_screen);
}

void PopupHost::DismissFrom(size_t level) {
  while (stack_.size() > level) {
    // destroy top window (unique_ptr reset → ~Window destroys HWND)
    stack_.pop_back();
  }
  if (stack_.empty()) {
    owner_ = nullptr;
    if (g_current == this) g_current = nullptr;
  }
}

void PopupHost::Dismiss() { DismissFrom(0); }
```

`ShowLayer`: create `Window`, `CreatePopup(owner_, …)`, `SetRoot`, measure, place, `ShowWindow`.

- [ ] **Step 5: Outside-click + Esc**

Options (pick one and stick to it):

1. Each popup `Window` WndProc: on `WM_KEYDOWN` VK_ESCAPE call `PopupHost::Current()` → if top window is this, `DismissFrom(depth-1)` or pop one.
2. On `WM_ACTIVATE` / `WM_NCACTIVATE` / listen `WM_LBUTTONDOWN` via `SetWindowsHookEx` — prefer simpler: **owner + each popup** handle `WM_KILLFOCUS` carefully (submenu open steals focus — **do not** dismiss on killfocus when focus moves to another layer in stack).

**Required behavior:**

- Hit-test: on mouse down, if `GetMessagePos` screen point not in any `stack_[i].window` client rect → `Dismiss()`.
  Implement by handling in popup WndProc `WM_MOUSEACTIVATE` / or a brief `WH_MOUSE_LL` only while open — **prefer:** parent owner subclasses or each Window checks in `DispatchMouse` when msg is down and hit is null **outside** — for separate HWND, outside clicks go to other windows. Use:

```cpp
// While open, SetCapture is wrong. Use:
// WM_ACTIVATE on popup: if WA_INACTIVE and GetFocus not in stack → Dismiss()
```

Document in code: when activating a deeper popup, parent stays in stack; only dismiss if activation goes to a hwnd **not** in `stack_` and not transient.

Add `Window` friend or callback: `std::function<void()> on_deactivate_outside_;` set by PopupHost.

Esc: in `DispatchKey`, if `popup_mode_` && VK_ESCAPE && `PopupHost::Current()` → `DismissFrom(Current()->depth() - 1)` effectively pop one (`DismissFrom(depth()-1)` when depth>=1).

- [ ] **Step 6: `ShowFromYaml`**

```cpp
void PopupHost::ShowFromYaml(...) {
  ViewFactory f;
  auto root = f.CreateFromYaml(path_or_yaml, handlers);
  if (root) Show(owner, screen, std::move(root));
}
```

- [ ] **Step 7: `WrapDismiss`**

```cpp
std::function<void()> PopupHost::WrapDismiss(std::function<void()> fn) {
  return [this, fn = std::move(fn)] {
    if (fn) fn();
    Dismiss();
  };
}
```

- [ ] **Step 8: Build `auralite_ui`**

Same cmake command as Task 1. Expected: success.

- [ ] **Step 9: Commit**

```bash
git add auralite/ui/popup_host.h auralite/ui/popup_host.cpp CMakeLists.txt auralite/ui/window.*
git commit -m "feat(ui): PopupHost stack for WS_POPUP menus"
```

---

### Task 3: `Submenu` control + YAML/DSL

**Files:**
- Create: `auralite/ui/submenu.h`, `auralite/ui/submenu.cpp`
- Modify: `CMakeLists.txt`, `factory.cpp`, `yaml_loader.cpp`, `dsl.h`
- Test: gallery in Task 4

**Interfaces:**
- Consumes: `PopupHost::Current()`, `Push`, `DismissFrom`
- Produces:

```cpp
class Submenu : public Node {
 public:
  Submenu& text(const std::wstring& t);
  Submenu& content(std::unique_ptr<Node> node);  // takes ownership of submenu tree
  Submenu& open_on_hover(bool v);
  Node* content() const;
  // Measure/Paint/OnMouseEnter/OnMouseLeave/OnMouseUp
};
```

YAML:

```yaml
Submenu:
  text: 更多
  content:
    Column:
      children:
        - Button: { text: 关于, width: hug, on_click: about }
```

- [ ] **Step 1: Implement Submenu paint/measure**

- Height ~32, width = text + chevron `›` + padding.
- Hover wash: `accent_soft` (same as checkbox hover).
- Draw label + `›` at right using Theme text.

- [ ] **Step 2: Open logic**

```cpp
void Submenu::OpenIfNeeded() {
  PopupHost* host = PopupHost::Current();
  if (!host || !content_) return;
  // Clone or move? content_ must stay for re-open — **clone not available**.
  // Spec: store unique_ptr content_; on open, Push a **re-parented** tree:
  // Better: keep `std::unique_ptr<Node> content_template_` and on each open
  // factory rebuild is hard. Simpler: **move content into Push**, keep
  // `std::function<std::unique_ptr<Node>()> content_factory_` OR
  // hold content_ and on Push pass `content_.get()` by **re-Show same tree**:
  // Window SetRoot takes ownership — so Submenu must **release** content each Push
  // and take it back on Dismiss — too hard.
  //
  // Chosen approach: Submenu holds `std::unique_ptr<Node> content_`.
  // On open: if already open at this level skip; else
  //   host->Push(anchor, std::move(content_));
  //   content_owned_by_popup_ = true;
  // On host dismiss of child, Submenu needs content back — **PopupHost::Push
  // should NOT steal permanently**.
  //
  // Final: PopupHost::Push clones via optional callback.
  // Practical v1: Submenu stores content_; Push does
  //   `host->Push(anchor, content_.get())` where Push **non-owning** display
  //   OR duplicate: `set_content` builds tree once; Push wraps in a
  //   `Holder` Node that does not destroy children on popup close.
  //
  // Implement: PopupHost layer stores `std::unique_ptr<Node> root` as now.
  // Submenu keeps a **second** tree built only for display:
  //   On first YAML load, content_ is the tree.
  //   Open: `host->Push(anchor, std::move(content_))` and set flag;
  //   PopupHost on DismissFrom returns roots? Too complex.
  //
  // **Simplest v1 that works:** `Submenu::content` is rebuilt from YAML only
  // once; for code DSL, pass unique_ptr once. On Open, if `content_` null and
  // `detached_` held by host — skip. After child dismissed, PopupHost calls
  // optional `on_layer_closed` to return node — skip for v1.
  //
  // **Use shared ownership:** `std::shared_ptr<Node> content_`.
  // PopupHost::Push accepts shared_ptr OR unique and Submenu keeps shared_ptr
  // copy. Window::SetRoot needs unique_ptr — so:
  //   Push creates a thin `ProxyRoot` that paints/forwards to shared content
  //   without owning destruction of grandchildren incorrectly.
  //
  // **Pragmatic decision for implementers:** 
  // Submenu holds `std::unique_ptr<Node> content_`.
  // On Open: clone not available → **move** to Push; on `DismissFrom` closing
  // that layer, PopupHost **moves root back** via `Submenu::RestoreContent`
  // registered as dismiss callback for that layer. Store `Submenu*` opener
  // on Layer.
}
```

Lock the pragmatic API in code:

```cpp
struct Layer {
  std::unique_ptr<Window> window;
  Submenu* return_to = nullptr;  // if set, on pop move root back to submenu
};
```

When Submenu opens:

```cpp
auto node = std::move(content_);
host->Push(anchor, std::move(node), this);
```

`Push(..., Submenu* return_to)`; on `DismissFrom` destroying that layer, if `return_to` then `return_to->content(std::move(root_from_window))` before destroying window — need to steal root from Window first (`Window` needs `ReleaseRoot()`).

Add to Window:

```cpp
std::unique_ptr<Node> ReleaseRoot();
```

- [ ] **Step 3: yaml_loader**

In `yaml_loader.cpp` next to ScrollView content:

```cpp
void AttachSubmenuContent(Submenu* sm, const YAML::Node& props, ...) {
  if (sm && props["content"]) {
    sm->content(LoadYamlNode(props["content"], factory, handlers));
  }
}
```

Wire from loader type switch when type == Submenu.

- [ ] **Step 4: factory Register**

```cpp
Register("Submenu", [](const YAML::Node& props, const HandlerMap&) {
  auto sm = std::make_unique<Submenu>();
  if (props["text"]) sm->text(Utf8ToWide(...));
  if (props["open_on_hover"]) sm->open_on_hover(props["open_on_hover"].as<bool>());
  ApplyWidthHeight(...);
  return sm;
});
```

- [ ] **Step 5: dsl**

```cpp
class SubmenuBuilder : public detail::BuilderBase<Submenu> {
  SubmenuBuilder& text(const std::wstring& t);
  SubmenuBuilder& content(std::unique_ptr<Node> n);
  SubmenuBuilder& open_on_hover(bool v);
};
inline SubmenuBuilder Submenu() { return {}; }
```

- [ ] **Step 6: Build**

```powershell
cmake --build build --config Debug --target auralite_ui
```

- [ ] **Step 7: Commit**

```bash
git add auralite/ui/submenu.* auralite/ui/popup_host.* auralite/ui/window.* auralite/ui/factory.cpp auralite/ui/yaml_loader.cpp auralite/ui/dsl.h CMakeLists.txt
git commit -m "feat(ui): Submenu control with YAML content + PopupHost return"
```

---

### Task 4: Gallery demo + README

**Files:**
- Modify: `examples/ui_gallery/main.cpp`
- Create (optional): `examples/ui_gallery/popup_menu.yaml`
- Modify: `README.md`, `auralite/ui/context_menu.h` comment
- Test: run `ui_gallery.exe`, right-click → two-level menu

- [ ] **Step 1: Add yaml file** (optional but preferred)

`examples/ui_gallery/popup_menu.yaml` — copy structure from spec §5; wire `on_click` names: `refresh`, `about`, `split_reset`.

- [ ] **Step 2: Replace or dual-path context menu in gallery**

Keep legacy behind a second entry or switch primary to PopupHost:

```cpp
PopupHost popup_host;
root->set_on_context_menu([&](int sx, int sy) {
  HandlerMap handlers;
  handlers["refresh"] = popup_host.WrapDismiss([status] { status->text(L"…"); });
  handlers["about"] = popup_host.WrapDismiss([...]);
  popup_host.ShowFromYaml(window.hwnd(), POINT{sx, sy},
                          "popup_menu.yaml", handlers);
});
```

Ensure yaml is copied next to exe (follow existing gallery theme copy rules in CMake).

- [ ] **Step 3: README**

Under Theme / declarative section add:

- `PopupHost` + `Window::CreatePopup` + `Submenu`
- Esc / outside-click behavior
- `ContextMenu` = legacy TrackPopupMenu

- [ ] **Step 4: Manual test**

```powershell
cmake --build build --config Debug --target ui_gallery
.\bin\x64\Debug\ui_gallery.exe
```

Checklist: open menu; open Submenu; Esc closes submenu then root; click outside closes all; Theme button still works if menu closed.

- [ ] **Step 5: Commit**

```bash
git add examples/ui_gallery README.md auralite/ui/context_menu.h
git commit -m "docs(demo): PopupHost YAML menu in ui_gallery"
```

---

### Task 5: Spec coverage self-check (no code)

- [ ] Confirm each spec §9 completion item is met by Tasks 1–4.
- [ ] Note Shell migration still open (explicit non-goal).

---

## Spec coverage (plan self-review)

| Spec item | Task |
|-----------|------|
| PopupWindow / CreatePopup + surface | 1 |
| PopupHost Show/Push/Dismiss/Esc/outside | 2 |
| ShowFromYaml + WrapDismiss | 2 |
| Submenu + YAML content | 3 |
| DSL Submenu | 3 |
| Gallery demo | 4 |
| README + legacy ContextMenu | 4 |
| No Shell migration | N/A (excluded) |
| No Combo SetPopup change | N/A |

**Type consistency:** `CreatePopup`, `ReleaseRoot`, `PopupHost::Push(..., Submenu* return_to)`, `Submenu::content(unique_ptr)`, TLS `Current()` — used consistently across Tasks 2–3.

---

## Execution handoff

Plan saved to `docs/superpowers/plans/2026-08-15-auralite-popup-menu.md`.

**Two execution options:**

1. **Subagent-Driven (recommended)** — fresh subagent per task, review between tasks  
2. **Inline Execution** — execute tasks in this session with checkpoints  

Which approach?
