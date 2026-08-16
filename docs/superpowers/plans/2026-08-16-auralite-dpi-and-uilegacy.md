# AuraLite P0 DPI + Freeze UILegacy Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `auralite::ui` uses DIP internally with Per-Monitor V2 live rescale; default CMake no longer builds Views (`UILegacy`).

**Architecture:** `PxFromDip`/`DipFromPx` at the Window/PopupHost boundary; Canvas render-target DPI equals window DPI; Node tree stays in DIP. Split `AURALITE_BUILD_BASE` (ON) from `AURALITE_BUILD_UILEGACY` (OFF).

**Tech Stack:** C++20, Direct2D, Win32 `WM_DPICHANGED`, CMake, MSVC

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-16-auralite-dpi-and-uilegacy-design.md`

## Global Constraints

- Paths relative to AuraLite root: `family_win_desktop/3rd-party/AuraLite/` unless noted
- Controls do not multiply by DPI; conversion only at Window / PopupHost / Submenu anchor
- Canvas does **not** call `GetDpiForWindow` (compiled as `auralite_d2d` with Win7 `WINVER`); Window (`auralite_ui`, `0x0A00`) owns DPI and calls `Canvas::SetDpi`
- `dpi <= 0` treated as 96
- Window outer pixel size uses `ceil`
- Commits only when the user asks (skip commit steps)
- Do not delete `view_framework` sources

## File map

| File | Role |
|------|------|
| `auralite/canvas.h` | `kDipDpi`, `PxFromDip`, `DipFromPx`, `Canvas::dpi_`, `SetDpi` |
| `auralite/canvas_d2d.cpp` | RT created/resized with `dpi_`, not 96 |
| `auralite/ui/window.h` / `window.cpp` | DIP Create/ClientRect/mouse/IME; `WM_DPICHANGED` |
| `auralite/ui/popup_host.cpp` | Place sizes in pixels |
| `auralite/ui/submenu.cpp` | `AnchorScreenRect` DIP → client px → screen |
| `CMakeLists.txt` | `dpi_test`; split BASE/UILEGACY; link `shcore` |
| `examples/dpi_test/main.cpp` | Console math tests |
| `README.md` / `CODING.md` | Ban `view::`; option names |
| `family_win_desktop/src/FamilyShell.App/FamilyShell.App.vcxproj` | Comment: do not link UILegacy |

---

### Task 1: DIP math + `dpi_test`

**Files:**
- Modify: `auralite/canvas.h`
- Create: `examples/dpi_test/main.cpp`
- Modify: `CMakeLists.txt` (add `dpi_test` next to `theme_test`)

**Interfaces:**
- Produces: `auralite::kDipDpi`, `PxFromDip(float, float)`, `DipFromPx(float, float)` (inline in `canvas.h`)

- [ ] **Step 1: Write failing `dpi_test`**

Create `examples/dpi_test/main.cpp`:

```cpp
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "auralite/canvas.h"

namespace {

int g_failures = 0;

void Expect(bool cond, const char* name) {
  if (!cond) {
    std::printf("FAIL %s\n", name);
    ++g_failures;
  } else {
    std::printf("ok   %s\n", name);
  }
}

void ExpectNear(float got, float want, const char* name, float eps = 0.01f) {
  if (std::fabs(got - want) > eps) {
    std::printf("FAIL %s: got=%.4f want=%.4f\n", name, got, want);
    ++g_failures;
  } else {
    std::printf("ok   %s\n", name);
  }
}

}  // namespace

int main() {
  using auralite::DipFromPx;
  using auralite::PxFromDip;
  const float dpis[] = {96.f, 120.f, 144.f, 192.f};
  for (float dpi : dpis) {
    ExpectNear(PxFromDip(96.f, dpi), dpi, "96dip -> dpi px");
    ExpectNear(DipFromPx(dpi, dpi), 96.f, "dpi px -> 96dip");
    ExpectNear(DipFromPx(PxFromDip(800.f, dpi), dpi), 800.f, "roundtrip 800");
  }
  ExpectNear(PxFromDip(96.f, 0.f), 96.f, "dpi 0 treated as 96");
  ExpectNear(PxFromDip(96.f, -1.f), 96.f, "dpi neg treated as 96");
  Expect(std::ceil(PxFromDip(800.f, 144.f)) == 1200.0, "ceil 800dip @144 = 1200");
  if (g_failures) {
    std::printf("%d failed\n", g_failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
```

Add to `CMakeLists.txt` inside `AURALITE_BUILD_UI_DEMOS`, after `theme_test`:

```cmake
  add_executable(dpi_test examples/dpi_test/main.cpp)
  target_link_libraries(dpi_test PRIVATE AuraLite::UI)
  target_compile_definitions(dpi_test PRIVATE
    NOMINMAX UNICODE _UNICODE
    WINVER=0x0A00 _WIN32_WINNT=0x0A00
  )
  if(MSVC)
    target_compile_options(dpi_test PRIVATE /W3 /utf-8 /permissive-)
  endif()
```

- [ ] **Step 2: Build `dpi_test` and confirm it fails to compile** (`PxFromDip` missing)

```powershell
cd family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target dpi_test
```

Expected: compile error, undeclared `PxFromDip`.

- [ ] **Step 3: Add inline math to `canvas.h`**

Replace `kUiDpi` with:

```cpp
constexpr float kDipDpi = 96.f;

inline float EffectiveDpi(float dpi) {
  return dpi > 0.f ? dpi : kDipDpi;
}

inline float PxFromDip(float dip, float dpi) {
  return dip * EffectiveDpi(dpi) / kDipDpi;
}

inline float DipFromPx(float px, float dpi) {
  return px * kDipDpi / EffectiveDpi(dpi);
}
```

Inside `class Canvas`, replace the `kUiDpi` comment/member with:

```cpp
  float dpi() const { return dpi_; }
  void SetDpi(float dpi);

  // DIP baseline (96). Render-target DPI is |dpi_|, set by the host Window.
```

Add private `float dpi_ = kDipDpi;`

Keep a deprecated alias so any stray compile sees it:

```cpp
  static constexpr float kUiDpi = kDipDpi;  // deprecated name; DIP baseline only
```

Actually: spec says rename, do not keep using it in CreateDeviceResources. Alias on Canvas is optional; prefer free `kDipDpi` only. Remove `Canvas::kUiDpi`.

- [ ] **Step 4: Rebuild `dpi_test` and run**

```powershell
cmake --build build --config Debug --target dpi_test
.\bin\x64\Debug\dpi_test.exe
```

Expected: `all passed`

- [ ] **Step 5: Skip commit**

---

### Task 2: Canvas render-target uses `dpi_`

**Files:**
- Modify: `auralite/canvas.h` (declare `SetDpi`)
- Modify: `auralite/canvas_d2d.cpp`

**Interfaces:**
- Consumes: `dpi_`, `kDipDpi`
- Produces: `Canvas::SetDpi(float)` updates `dpi_` and existing RT; `CreateDeviceResources` / `Resize` pass `dpi_` into D2D, never hardcoded 96

- [ ] **Step 1: Implement `SetDpi` and replace all `kUiDpi` in `canvas_d2d.cpp`**

```cpp
void Canvas::SetDpi(float dpi) {
  dpi_ = EffectiveDpi(dpi);
  if (render_target_) {
    render_target_->SetDpi(dpi_, dpi_);
  }
}
```

In `CreateDeviceResources` and `Resize`, use `dpi_` for `RenderTargetProperties` and `SetDpi`. Replace the old pixel-space comment with:

```cpp
  // Layout/hit-test/paint are DIP. RT DPI is dpi_ (physical pixel buffer
  // size still comes from GetClientRect).
```

- [ ] **Step 2: Build `auralite_d2d`**

```powershell
cmake --build build --config Debug --target auralite_d2d
```

Expected: success. No `kUiDpi` left in `canvas_d2d.cpp`.

- [ ] **Step 3: Skip commit**

---

### Task 3: Window DIP boundary + `WM_DPICHANGED`

**Files:**
- Modify: `auralite/ui/window.h`, `auralite/ui/window.cpp`
- Modify: `CMakeLists.txt` (`target_link_libraries(auralite_ui ... shcore)`)

**Interfaces:**
- Consumes: `PxFromDip`, `DipFromPx`, `Canvas::SetDpi`
- Produces: `Window::dpi()`, `Create`/`CreatePopup` DIP args, DIP mouse/client, `WM_DPICHANGED`

- [ ] **Step 1: Add helpers in `window.cpp` anonymous namespace**

```cpp
#include <shellscalingapi.h>

float QueryMonitorDpiNearCursor() {
  POINT pt = {};
  GetCursorPos(&pt);
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  if (mon && SUCCEEDED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy)) &&
      dx > 0) {
    return static_cast<float>(dx);
  }
  return auralite::kDipDpi;
}

float QueryHwndDpi(HWND hwnd) {
  if (!hwnd) {
    return auralite::kDipDpi;
  }
  const UINT d = GetDpiForWindow(hwnd);
  return d > 0 ? static_cast<float>(d) : auralite::kDipDpi;
}

int DipToOuterPx(float dip, float dpi) {
  return static_cast<int>(std::ceil(auralite::PxFromDip(dip, dpi)));
}
```

Link `shcore` on `auralite_ui` PUBLIC or PRIVATE.

- [ ] **Step 2: `window.h` — add `float dpi() const` and `float dpi_ = kDipDpi`; add `void ApplyDpiChange(UINT dpi, const RECT* suggested)` private**

- [ ] **Step 3: `Create` / `CreatePopup` convert DIP → outer pixels; after success set `dpi_ = QueryHwndDpi(hwnd_)` and `canvas_.SetDpi(dpi_)`**

`Create` currently passes `w,h` straight to `CreateWindowEx`. Change:

```cpp
  dpi_ = QueryMonitorDpiNearCursor();
  const int pw = DipToOuterPx(static_cast<float>(w), dpi_);
  const int ph = DipToOuterPx(static_cast<float>(h), dpi_);
  hwnd_ = CreateWindowExW(..., pw, ph, ...);
  dpi_ = QueryHwndDpi(hwnd_);
  canvas_.SetDpi(dpi_);
```

Same for `CreatePopup`.

- [ ] **Step 4: `ClientRectF` returns DIP; `DispatchMouse` converts x/y to DIP; `UpdateImeCandidatePos` converts bounds to px**

```cpp
RectF Window::ClientRectF() const {
  RECT rc = {};
  GetClientRect(hwnd_, &rc);
  return RectF{0.f, 0.f,
               DipFromPx(static_cast<float>(rc.right), dpi_),
               DipFromPx(static_cast<float>(rc.bottom), dpi_)};
}
```

Mouse: after reading physical `ev.x/ev.y`, `ev.x = DipFromPx(ev.x, dpi_); ev.y = DipFromPx(ev.y, dpi_);`

IME:

```cpp
  form.ptCurrentPos.x = static_cast<LONG>(PxFromDip(b.x + 10.f, dpi_));
  form.ptCurrentPos.y = static_cast<LONG>(PxFromDip(b.y + b.h, dpi_));
```

- [ ] **Step 5: Handle `WM_DPICHANGED` in `HandleMessage` before default**

```cpp
    case WM_DPICHANGED: {
      const UINT new_dpi = LOWORD(wparam);
      const RECT* rec = reinterpret_cast<const RECT*>(lparam);
      ApplyDpiChange(new_dpi, rec);
      return 0;
    }
```

```cpp
void Window::ApplyDpiChange(UINT new_dpi, const RECT* suggested) {
  dpi_ = new_dpi > 0 ? static_cast<float>(new_dpi) : kDipDpi;
  canvas_.SetDpi(dpi_);
  if (!popup_mode_ && suggested) {
    SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                 suggested->right - suggested->left,
                 suggested->bottom - suggested->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  } else if (popup_mode_ && root_) {
    const SizeF dip = root_->Measure(400.f, 800.f);
    SetWindowPos(hwnd_, nullptr, 0, 0, DipToOuterPx(dip.w, dpi_),
                 DipToOuterPx(dip.h, dpi_),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  RECT rc = {};
  GetClientRect(hwnd_, &rc);
  canvas_.Resize(static_cast<UINT>(rc.right), static_cast<UINT>(rc.bottom));
  RequestLayout();
  Invalidate();
}
```

- [ ] **Step 6: Build `auralite_ui`**

```powershell
cmake --build build --config Debug --target auralite_ui
```

Expected: success.

- [ ] **Step 7: Skip commit**

---

### Task 4: PopupHost + Submenu anchors

**Files:**
- Modify: `auralite/ui/popup_host.cpp`
- Modify: `auralite/ui/submenu.cpp`

**Interfaces:**
- Consumes: `Window::dpi()`, `PxFromDip`
- Produces: `SetWindowPos` cx/cy in pixels; `AnchorScreenRect` in screen pixels

- [ ] **Step 1: `PlaceRoot` / `PlaceChild` / `ShowLayer`**

`ShowLayer` currently `CreatePopup(owner_, cw, ch)` with DIP `MeasureFit` values — that becomes correct once CreatePopup expects DIP. **Keep passing DIP into CreatePopup.**

`PlaceRoot`/`PlaceChild` `SetWindowPos` width/height must be pixels:

```cpp
  const float dpi = w->dpi();
  const int pw = static_cast<int>(std::ceil(PxFromDip(content.w, dpi)));
  const int ph = static_cast<int>(std::ceil(PxFromDip(content.h, dpi)));
```

`kBottomLeftAtPoint`: `desired.y -= ph;` (pixels, not `content.h`).

- [ ] **Step 2: `Submenu::AnchorScreenRect`**

```cpp
RectF Submenu::AnchorScreenRect() const {
  Window* w = host_window();
  if (!w || !w->hwnd()) {
    return bounds_;
  }
  const float dpi = w->dpi();
  POINT tl{static_cast<LONG>(PxFromDip(bounds_.x, dpi)),
           static_cast<LONG>(PxFromDip(bounds_.y, dpi))};
  ClientToScreen(w->hwnd(), &tl);
  return RectF{static_cast<float>(tl.x), static_cast<float>(tl.y),
               PxFromDip(bounds_.w, dpi), PxFromDip(bounds_.h, dpi)};
}
```

- [ ] **Step 3: Build `auralite_ui`**

Expected: success.

- [ ] **Step 4: Skip commit**

---

### Task 5: Freeze UILegacy (CMake + docs)

**Files:**
- Modify: `CMakeLists.txt`
- Modify: `README.md`, `CODING.md`
- Modify: `family_win_desktop/src/FamilyShell.App/FamilyShell.App.vcxproj`

**Interfaces:**
- Produces: `AURALITE_BUILD_BASE` default ON; `AURALITE_BUILD_UILEGACY` default OFF; `AURALITE_BUILD_LEGACY` alias; `auralite_ui` requires BASE only

- [ ] **Step 1: Replace the single `AURALITE_BUILD_LEGACY` block**

```cmake
option(AURALITE_BUILD_BASE "Build AuraLite.Base (MessageLoop)" ON)
option(AURALITE_BUILD_UILEGACY "Build AuraLite.UILegacy (Chromium Views)" OFF)
if(DEFINED AURALITE_BUILD_LEGACY)
  if(AURALITE_BUILD_LEGACY)
    set(AURALITE_BUILD_BASE ON CACHE BOOL "" FORCE)
    set(AURALITE_BUILD_UILEGACY ON CACHE BOOL "" FORCE)
  else()
    set(AURALITE_BUILD_UILEGACY OFF CACHE BOOL "" FORCE)
  endif()
endif()
```

- Wrap `AuraLite.Base` in `if(AURALITE_BUILD_BASE)`
- Wrap `AuraLite.UILegacy` in `if(AURALITE_BUILD_UILEGACY)` (still needs Base)
- `auralite_ui`: `if(NOT AURALITE_BUILD_BASE) message(FATAL_ERROR ...)` else `target_link_libraries(auralite_ui PUBLIC AuraLite::Base)`
- `test_view` / `test_dwrite` / `test_wic_bitmap`: require `AURALITE_BUILD_UILEGACY`
- `test_base`: require `AURALITE_BUILD_BASE`

Existing cache may have `AURALITE_BUILD_LEGACY=ON`. After edit, default configure without `-D` should leave UILEGACY OFF **unless** cache still has LEGACY ON. Document: reconfigure with `-DAURALITE_BUILD_UILEGACY=OFF` if Views still builds. To make default stick on existing `build/`, set UILEGACY OFF in the option default; if `AURALITE_BUILD_LEGACY` is already in cache as ON, alias will force UILEGACY ON. Add in CMake: only apply alias when `AURALITE_BUILD_LEGACY` is **passed this configure** — `if(DEFINED CACHE{AURALITE_BUILD_LEGACY})` would still fire.

Safer alias: apply only if the user sets the **CMake variable at configure time**. Simplest approach matching spec:

If `AURALITE_BUILD_LEGACY` is ON (including old cache), UILEGACY ON. To freeze existing build dirs, the implementer re-runs:

```powershell
cmake -S . -B build -DAURALITE_BUILD_UILEGACY=OFF -DAURALITE_BUILD_LEGACY=OFF
```

Spec: `LEGACY=OFF` means UILEGACY OFF, BASE stays ON. Implement that.

- [ ] **Step 2: README** — new options table; “new code must not use `view::` or link `AuraLite.UILegacy`”; remove “`-DAURALITE_BUILD_LEGACY=OFF` closes old libs” as the way to disable MessageLoop.

- [ ] **Step 3: CODING.md** checklist: “未把 `view::` 引入新功能 / Family Shell”

- [ ] **Step 4: FamilyShell.App.vcxproj** Link comment above AdditionalDependencies:

```xml
<!-- Do not add AuraLite.UILegacy.lib. New UI is AuraLite.UI.lib (auralite::ui). -->
```

- [ ] **Step 5: Skip commit**

---

### Task 6: Verify

- [ ] **Step 1: Build and run tests**

```powershell
cd family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target dpi_test ui_layout_test theme_test reactive_test auralite_ui
.\bin\x64\Debug\dpi_test.exe
.\bin\x64\Debug\ui_layout_test.exe
.\bin\x64\Debug\theme_test.exe
.\bin\x64\Debug\reactive_test.exe
```

Expected: all `all passed` / ok; `test_view` not required (UILegacy off).

- [ ] **Step 2: Confirm no `kUiDpi` in `canvas_d2d.cpp` / `window.cpp`**

- [ ] **Step 3: Skip commit**

Hand-test `ui_gallery` at 100%/150% is for the user after this lands.

---

## Spec coverage

| Spec item | Task |
|-----------|------|
| PxFromDip / DipFromPx / dpi_test | 1 |
| Canvas SetDpi / RT dpi | 2 |
| Window Create DIP, ClientRect, mouse, IME, WM_DPICHANGED | 3 |
| PopupHost pixel place, Submenu anchor | 4 |
| CMake BASE/UILEGACY, docs, vcxproj | 5 |
| Regression tests | 6 |
