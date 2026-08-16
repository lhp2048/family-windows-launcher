# AuraLite Popup Transparent BG Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Popup windows present with per-pixel alpha (transparent outside painted content); YAML/DSL `bg` paints optional panel fill on node bounds only; no default Theme `surface` fill on popups.

**Architecture:** Add optional `Node::bg` painted in `Node::Paint`. Switch `CreatePopup` to `WS_EX_LAYERED` and present via D2D → 32bpp premultiplied DIB → `UpdateLayeredWindow`. Normal windows keep HWND render target + `window_bg` clear.

**Tech Stack:** C++20 `auralite::ui`, Win32 layered windows, Direct2D `ID2D1DCRenderTarget`, existing `ParseColorHex`, yaml-cpp.

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-15-auralite-popup-transparent-bg-design.md`

## Global Constraints

- Work under `family_win_desktop/3rd-party/AuraLite/` (nested git repo).
- AuraLite UI is **C++20**; follow `CODING.md` / existing `snake_case` fluent APIs.
- **Do not** change normal `Window::Create` paint path (HWND RT + `window_bg`).
- **Do not** change Combo `Window::SetPopup` to layered this round.
- Popup: **no** default Theme `surface` client fill (supersedes popup-menu plan § Global “Popup background Theme token: surface”).
- Missing `bg` → no panel fill; only control pixels are opaque.
- Family Shell migration **out of scope**.
- Hit-test: transparent pixels still belong to the HWND (no click-through).

## File map

| File | Role |
|------|------|
| `auralite/ui/node.h` / `node.cpp` | `bg()` API; paint fill before children |
| `auralite/ui/yaml_loader.cpp` | Apply `bg` hex on every loaded node |
| `auralite/ui/dsl.h` | `bg` on `BuilderBase` (all builders) |
| `auralite/canvas.h` / `canvas_d2d.cpp` | Layered present: DC RT + DIB + `UpdateLayeredWindow` |
| `auralite/ui/window.cpp` / `window.h` | `WS_EX_LAYERED`; popup clear transparent; call layered present |
| `examples/ui_gallery/popup_menu.yaml` | Optional sample `bg`; document no-`bg` behavior |
| `README.md` | Document popup transparency + `bg` |
| Spec cross-link | Mark popup-menu §4.1 surface line superseded (optional one-line edit) |

---

### Task 1: `Node::bg` + YAML + DSL

**Files:**
- Modify: `auralite/ui/node.h`, `auralite/ui/node.cpp`
- Modify: `auralite/ui/yaml_loader.cpp`
- Modify: `auralite/ui/dsl.h`
- Verify: tiny YAML load snippet via existing gallery build or one-off in `ui_gallery` assert (prefer compile + load check in gallery startup OutputDebugString)

**Interfaces:**
- Consumes: `auralite::ColorF`, `ParseColorHex` from `theme_yaml.h`
- Produces:
  - `Node& bg(const ColorF& c);`
  - `const std::optional<ColorF>& bg() const;` (or `bool has_bg() const` + `ColorF bg_color() const`)
  - YAML prop `bg: "#RRGGBB"` / `"#RRGGBBAA"`
  - DSL: `Column().bg(ColorF::FromRgb(...))` via `BuilderBase`

- [ ] **Step 1: Add API on `Node`**

In `node.h` (public, near visibility):

```cpp
#include <optional>
// canvas ColorF already via types or include auralite/canvas.h if needed

Node& bg(const ColorF& c);
bool has_bg() const { return bg_.has_value(); }
ColorF bg_color() const { return bg_.value_or(ColorF{}); }
```

Private: `std::optional<ColorF> bg_;`

In `node.cpp`:

```cpp
Node& Node::bg(const ColorF& c) {
  bg_ = c;
  return *this;
}

void Node::Paint(auralite::Canvas& canvas) {
  if (!visible_) {
    return;
  }
  if (bg_) {
    canvas.FillRect(bounds_, *bg_);
  }
  for (auto& child : children_) {
    if (child && child->visible()) {
      child->Paint(canvas);
    }
  }
}
```

- [ ] **Step 2: YAML apply in `LoadYamlNode`**

After `name` / before layout anchors in `yaml_loader.cpp`:

```cpp
#include "auralite/ui/theme_yaml.h"

if (props["bg"]) {
  ColorF c;
  if (ParseColorHex(props["bg"].as<std::string>(), &c)) {
    built->bg(c);
  }
}
```

- [ ] **Step 3: DSL on `BuilderBase`**

```cpp
template <typename T>
class BuilderBase {
 public:
  // ...
  Self-pattern is awkward on non-CRTP base; add:

  T* get();
  auto& bg(const ColorF& c) {
    node_->bg(c);
    return static_cast<detail::BuilderBase<T>&>(*this); // BAD for fluent typed return
  }
};
```

Prefer CRTP helper or duplicate thin wrappers. **Recommended:** add to `ChildHost` and also a free pattern on each builder that already subclasses — simplest reliable approach:

```cpp
template <typename Self, typename T>
class ChildHost : public BuilderBase<T> {
 public:
  Self& bg(const ColorF& c) {
    this->get()->bg(c);
    return static_cast<Self&>(*this);
  }
  // existing child()...
};
```

For builders that do **not** use `ChildHost` (Button, Label, …), add `bg` only where needed **or** extend `BuilderBase` with:

```cpp
template <typename T>
class BuilderBase {
 public:
  T& bg(const ColorF& c) {
    node_->bg(c);
    return *node_;
  }
};
```

That breaks fluent `Column().bg().padding()` (returns `T&` not builder). **Use ChildHost::bg for Column/Row/Tile/Absolute** (menu roots). Optionally add `bg` to `ButtonBuilder` later — not required for acceptance (Button already has its own `bg`).

- [ ] **Step 4: Build**

```powershell
cd d:\Users\mx\Desktop\smart-family\family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target auralite_ui ui_gallery -j 8
```

Expected: success.

- [ ] **Step 5: Commit** (AuraLite repo; only if user asked to commit in session — otherwise leave staged note)

```bash
git add auralite/ui/node.h auralite/ui/node.cpp auralite/ui/yaml_loader.cpp auralite/ui/dsl.h
git commit -m "feat(ui): Node bg + YAML/DSL for container panel fill"
```

---

### Task 2: `Canvas` layered present (DIB + DC RT + `UpdateLayeredWindow`)

**Files:**
- Modify: `auralite/canvas.h`, `auralite/canvas_d2d.cpp`

**Interfaces:**
- Consumes: existing `Canvas` draw APIs; Win32 `UpdateLayeredWindow`
- Produces:
  - `bool Init(HWND hwnd, bool layered);` **or** `bool InitLayered(HWND hwnd);` plus keep `Init(HWND)` for normal
  - Internal: when layered, `BeginDraw`/`EndDraw` target `ID2D1DCRenderTarget` bound to a 32bpp top-down DIB; `EndDraw` calls `UpdateLayeredWindow` with `ULW_ALPHA`
  - `void Resize(UINT w, UINT h)` recreates DIB + rebinds
  - `render_target()` may return base `ID2D1RenderTarget*` — update call sites if they assume `ID2D1HwndRenderTarget*` (grep `HwndRenderTarget` / `render_target()`)

**Pixel format:** `DXGI_FORMAT_B8G8R8A8_UNORM` + `D2D1_ALPHA_MODE_PREMULTIPLIED`.

- [ ] **Step 1: Extend `canvas.h`**

```cpp
  bool Init(HWND hwnd);                 // existing: HWND RT
  bool InitLayered(HWND hwnd);          // popup: DC RT + DIB present
  bool is_layered() const { return layered_; }
```

Private members (sketch):

```cpp
  bool layered_ = false;
  HDC dib_dc_ = nullptr;
  HBITMAP dib_bitmap_ = nullptr;
  HBITMAP dib_old_ = nullptr;
  void* dib_bits_ = nullptr;
  UINT dib_w_ = 0;
  UINT dib_h_ = 0;
  ID2D1DCRenderTarget* dc_render_target_ = nullptr;
  // Keep render_target_ as ID2D1RenderTarget* OR store hwnd_rt_ separately.
```

Prefer refactor: store `ID2D1RenderTarget* render_target_` as the active target (both HWND and DC implement it). Change `render_target()` return type to `ID2D1RenderTarget*` if currently `ID2D1HwndRenderTarget*`.

- [ ] **Step 2: Implement DIB helpers in `canvas_d2d.cpp`**

```cpp
bool Canvas::CreateLayeredSurface(UINT w, UINT h) {
  DestroyLayeredSurface();
  w = w ? w : 1;
  h = h ? h : 1;
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = static_cast<LONG>(w);
  bmi.bmiHeader.biHeight = -static_cast<LONG>(h);  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  HDC screen = GetDC(nullptr);
  dib_dc_ = CreateCompatibleDC(screen);
  ReleaseDC(nullptr, screen);
  dib_bitmap_ = CreateDIBSection(dib_dc_, &bmi, DIB_RGB_COLORS, &dib_bits_,
                                 nullptr, 0);
  if (!dib_dc_ || !dib_bitmap_ || !dib_bits_) {
    DestroyLayeredSurface();
    return false;
  }
  dib_old_ = static_cast<HBITMAP>(SelectObject(dib_dc_, dib_bitmap_));
  dib_w_ = w;
  dib_h_ = h;
  return true;
}
```

- [ ] **Step 3: `InitLayered` + device resources**

```cpp
bool Canvas::InitLayered(HWND hwnd) {
  Shutdown();
  hwnd_ = hwnd;
  layered_ = true;
  // create d2d_factory_ / dwrite_ as in Init
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  if (!CreateLayeredSurface(rc.right, rc.bottom)) return false;

  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                        D2D1_ALPHA_MODE_PREMULTIPLIED),
      kUiDpi, kUiDpi);
  Microsoft::WRL::ComPtr would be nice; raw:
  HRESULT hr = d2d_factory_->CreateDCRenderTarget(&props, &dc_render_target_);
  if (FAILED(hr)) return false;
  RECT bind = {0, 0, static_cast<LONG>(dib_w_), static_cast<LONG>(dib_h_)};
  hr = dc_render_target_->BindDC(dib_dc_, &bind);
  // set render_target_ = dc_render_target_; create brush_; SetDpi
  return SUCCEEDED(hr);
}
```

`BeginDraw`: if layered, re-`BindDC` after resize; then `BeginDraw`.

`EndDraw`:

```cpp
  HRESULT hr = render_target_->EndDraw();
  if (layered_ && SUCCEEDED(hr) && hwnd_) {
    POINT pt_src = {0, 0};
    SIZE size = {static_cast<LONG>(dib_w_), static_cast<LONG>(dib_h_)};
    POINT pt_dst = {};
    RECT wr = {};
    GetWindowRect(hwnd_, &wr);
    pt_dst.x = wr.left;
    pt_dst.y = wr.top;
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(hwnd_, nullptr, &pt_dst, &size, dib_dc_, &pt_src, 0,
                        &blend, ULW_ALPHA);
  }
```

Link `msimg32` only if needed — `UpdateLayeredWindow` is `user32`.

- [ ] **Step 4: `Resize` for layered**

Recreate DIB + `BindDC`; keep brush.

- [ ] **Step 5: Text on transparent**

On layered target, after creating RT:

```cpp
render_target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
```

Avoid ClearType fringing on alpha=0.

- [ ] **Step 6: Build `auralite_ui`**

```powershell
cmake --build build --config Debug --target auralite_ui -j 8
```

Expected: success. Fix any `ID2D1HwndRenderTarget*` cast breakages.

- [ ] **Step 7: Commit**

```bash
git add auralite/canvas.h auralite/canvas_d2d.cpp
git commit -m "feat(canvas): layered DIB present via UpdateLayeredWindow"
```

---

### Task 3: Wire `CreatePopup` to layered + transparent clear

**Files:**
- Modify: `auralite/ui/window.cpp` (`CreatePopup`, `OnPaint`)
- Modify: `auralite/ui/window.h` only if new helpers needed

**Interfaces:**
- Consumes: `Canvas::InitLayered`, `Node::bg`
- Produces: popup HWND with `WS_EX_LAYERED`; clear `(0,0,0,0)`; no Theme `surface` full-client fill

- [ ] **Step 1: `CreatePopup` styles + init**

```cpp
  hwnd_ = CreateWindowExW(
      WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED,
      kWindowClassName, L"",
      WS_POPUP | WS_CLIPCHILDREN,
      0, 0, w, h, owner, nullptr, instance, this);
  // ...
  if (!canvas_.InitLayered(hwnd_)) {
    DestroyWindow(hwnd_);
    // reset flags
    return false;
  }
```

Do **not** call `SetLayeredWindowAttributes` (that fights `UpdateLayeredWindow`).

- [ ] **Step 2: `OnPaint` clear**

```cpp
  if (popup_mode_) {
    canvas_.Clear(ColorF(0.f, 0.f, 0.f, 0.f));
  } else {
    canvas_.Clear(Theme::Active().window_bg);
  }
```

Remove the previous `popup_mode_ ? surface : window_bg` branch.

- [ ] **Step 3: Build + smoke**

```powershell
cmake --build build --config Debug --target ui_gallery -j 8
# Run bin\x64\Debug\ui_gallery.exe — open context menu
```

Expected:
- Without YAML `bg`: only buttons / submenu chrome visible; main window shows through gaps.
- Esc / outside click still dismiss.

- [ ] **Step 4: Commit**

```bash
git add auralite/ui/window.cpp auralite/ui/window.h
git commit -m "feat(ui): popup windows use layered transparent clear"
```

---

### Task 4: Gallery YAML + README + spec pointer

**Files:**
- Modify: `examples/ui_gallery/popup_menu.yaml`
- Modify: `README.md` (PopupHost section)
- Optional: one-line note in `docs/superpowers/specs/2026-08-15-auralite-popup-menu-design.md` §4.1 pointing to transparent-bg spec (file lives under `family_win_desktop/docs/...`, edit there)

- [ ] **Step 1: Update `popup_menu.yaml`**

Provide a visible panel example (acceptance #2/#3):

```yaml
Column:
  bg: "#F5F7FAE6"
  padding: [6, 4, 6, 4]
  spacing: 2
  children:
    - Button: { text: "Refresh status", width: hug, on_click: refresh }
    - Button: { text: "About gallery", width: hug, on_click: about }
    - Submenu:
        text: "More"
        content:
          Column:
            bg: "#F5F7FAE6"
            padding: 4
            spacing: 2
            children:
              - Button: { text: "Reset split ratio", width: hug, on_click: split_reset }
```

- [ ] **Step 2: README**

Document:
- Popup uses per-pixel alpha; unpainted areas transparent.
- Optional node `bg: "#RRGGBBAA"` for panel fill.
- Omit `bg` for floating controls only.

- [ ] **Step 3: Manual acceptance checklist**

1. No opaque white full-window slab outside `bg` bounds.
2. Semi-transparent `#…E6` shows gallery behind panel.
3. Submenu second layer same behavior.
4. `login_demo` unchanged (non-layered).
5. Esc / outside dismiss OK.

- [ ] **Step 4: Commit**

```bash
git add examples/ui_gallery/popup_menu.yaml README.md
git commit -m "docs(gallery): popup menu bg + transparent host notes"
```

---

## Spec coverage (self-review)

| Spec item | Task |
|-----------|------|
| YAML `bg` B | Task 1 |
| Per-pixel alpha / UpdateLayeredWindow | Task 2–3 |
| Default no surface fill | Task 3 |
| Main window unchanged | Task 3 (Init path split) |
| Gallery + AA bg | Task 4 |
| Submenu layers | Task 3–4 (same CreatePopup) |
| Non-goals (Shell, color-key, SetPopup) | excluded |
| Hit-test no click-through | noted; no code change |

## Placeholder scan

None intentional; commit steps may be skipped if the user has not requested commits (user rule) — implementer still lands the code changes.
