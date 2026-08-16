# AuraLite P1 Clip + Dialog + Tooltip Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Column/Row/Tile clip children by default; `Window` grows borderless modal dialogs and hover tooltips.

**Architecture:** `Node::clip_children` + clip in `Node::Paint`. Dialog is still `Window` (`CreateDialogWindow` / `RunModal` / `EndModal`), nested `MessageLoopForUI`. Tooltip text lives on `Node`; the host `Window` owns a click-through layered HWND. Not `PopupHost`.

**Tech Stack:** C++20, Direct2D, Win32, CMake, MSVC, yaml-cpp

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-16-auralite-clip-dialog-tooltip-design.md`

## Global Constraints

- Paths relative to AuraLite root `family_win_desktop/3rd-party/AuraLite/` unless noted
- AuraLite new stack is C++20; DIP only at Window / PopupHost boundary
- API is `CreateDialogWindow` (never `CreateDialog` — Win32 macro)
- Tooltip HWND includes `WS_EX_TRANSPARENT` so it does not steal host hover
- Do not remove `AppsGrid` clip in `apps_window.cpp`
- Commits only when the user asks (skip every Commit step)
- Do not introduce `view::`

## File map

| File | Role |
|------|------|
| `auralite/ui/node.h` / `node.cpp` | `clip_children`, `tooltip`, `ResolveTooltipText`, clip in `Paint` |
| `auralite/ui/column.cpp` / `row.cpp` / `tile.cpp` | default `clip_children(true)` |
| `auralite/ui/yaml_loader.cpp` | YAML `clip` / `tooltip` |
| `auralite/ui/window.h` / `window.cpp` | Dialog + tooltip host |
| `examples/ui_layout_test/main.cpp` | clip + tooltip + YAML tests |
| `examples/dialog_test/main.cpp` | `RunModal` / `EndModal` / HWND |
| `CMakeLists.txt` | `dialog_test` target |
| `examples/ui_gallery/gallery.yaml` + `main.cpp` | hand-test page |
| `family_win_desktop/src/FamilyShell.App/ui/alert_box.cpp` | `CreateDialogWindow` |
| `.../password_prompt.cpp` | same |
| `.../settings_window.cpp` + `.h` | same + `CloseSettingsWindow` |
| `.../modal_loop.cpp` / `.h` | delete |
| `.../FamilyShell.App.vcxproj` | drop `modal_loop.cpp` |
| `.../main.cpp` | `CloseSettingsWindow` instead of `QuitModalLoop` |

---

### Task 1: Default clip on Column/Row/Tile

**Files:**
- Modify: `auralite/ui/node.h`, `auralite/ui/node.cpp`
- Modify: `auralite/ui/column.cpp`, `auralite/ui/row.cpp`, `auralite/ui/tile.cpp`
- Modify: `auralite/ui/yaml_loader.cpp`
- Modify: `examples/ui_layout_test/main.cpp`

**Interfaces:**
- Produces: `Node& clip_children(bool v)`, `bool clip_children() const`, default `false`; Column/Row/Tile constructors set `true`
- YAML: omitted `clip` keeps C++ default; `clip: false` / `true` overrides

- [ ] **Step 1: Write failing tests in `ui_layout_test`**

Add includes:

```cpp
#include "auralite/ui/factory.h"
#include "auralite/ui/tile.h"
#include "auralite/ui/yaml_loader.h"
```

Add tests (keep existing `ExpectNear`; add `Expect`):

```cpp
void Expect(const char* name, bool cond) {
  if (!cond) {
    std::printf("FAIL %s\n", name);
    ++g_failures;
  } else {
    std::printf("ok   %s\n", name);
  }
}

void TestClipDefaults() {
  using namespace auralite::ui;
  Node n;
  Expect("Node clip default false", !n.clip_children());
  Absolute abs;
  Expect("Absolute clip default false", !abs.clip_children());
  Column col;
  Row row;
  Tile tile;
  Expect("Column clip default true", col.clip_children());
  Expect("Row clip default true", row.clip_children());
  Expect("Tile clip default true", tile.clip_children());
  col.clip_children(false);
  Expect("Column clip can disable", !col.clip_children());
}

void TestClipYaml() {
  using namespace auralite::ui;
  ViewFactory factory;
  auto a = LoadYamlString("Column:\n  children: []\n", factory, {});
  Expect("yaml Column clip default true", a && a->clip_children());
  auto b = LoadYamlString("Column:\n  clip: false\n  children: []\n", factory, {});
  Expect("yaml clip false", b && !b->clip_children());
  auto c = LoadYamlString("Absolute:\n  clip: true\n  children: []\n", factory, {});
  Expect("yaml Absolute clip true", c && c->clip_children());
}

void TestHitTestStillClipsToBounds() {
  using namespace auralite::ui;
  Column col;
  col.Layout(RectF{0, 0, 100, 40});
  auto child = std::make_unique<Button>();
  child->Layout(RectF{0, 0, 100, 80});
  Button* p = child.get();
  col.AddChild(std::move(child));
  Expect("hit inside parent", col.HitTest(10, 10) != nullptr);
  Expect("hit outside parent is miss", col.HitTest(10, 50) == nullptr);
  (void)p;
}
```

Call them from `main()` before the failure check.

- [ ] **Step 2: Build and confirm tests fail**

```powershell
cd family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target ui_layout_test
```

Expected: compile error, `clip_children` not a member of `Node`.

- [ ] **Step 3: Implement clip**

In `node.h` public, after `set_visible`:

```cpp
  Node& clip_children(bool v);
  bool clip_children() const { return clip_children_; }
```

Protected member, default false:

```cpp
  bool clip_children_ = false;
```

In `node.cpp`:

```cpp
Node& Node::clip_children(bool v) {
  clip_children_ = v;
  return *this;
}

void Node::Paint(auralite::Canvas& canvas) {
  if (!visible_) {
    return;
  }
  if (bg_) {
    canvas.FillRect(bounds_, *bg_);
  }
  if (clip_children_) {
    canvas.PushAxisAlignedClip(bounds_);
  }
  for (auto& child : children_) {
    if (child && child->visible()) {
      child->Paint(canvas);
    }
  }
  if (clip_children_) {
    canvas.PopAxisAlignedClip();
  }
}
```

Constructors — `Column::Column()` already `fill_width();` add `clip_children(true);`. Same for `Row::Row()`. `Tile::Tile()` after `hug_height();` add `clip_children(true);`.

`yaml_loader.cpp` in `LoadYamlNode`, after `bg` handling:

```cpp
  if (props["clip"]) {
    built->clip_children(props["clip"].as<bool>());
  }
```

- [ ] **Step 4: Re-run `ui_layout_test`**

```powershell
cmake --build build --config Debug --target ui_layout_test
.\build\bin\x64\Debug\ui_layout_test.exe
```

If the exe lives under `bin\x64\Debug` next to other tests, use that path (same folder as `dpi_test.exe`). Expected: `all layout tests passed`.

- [ ] **Step 5: Commit** — skip unless the user asks.

---

### Task 2: Tooltip data + parent-chain resolve

**Files:**
- Modify: `auralite/ui/node.h`, `auralite/ui/node.cpp`, `auralite/ui/yaml_loader.cpp`
- Modify: `examples/ui_layout_test/main.cpp`

**Interfaces:**
- Consumes: Task 1 `clip_children` (do not regress)
- Produces:
  - `Node& tooltip(std::wstring text);`
  - `const std::wstring& tooltip() const;`
  - `const std::wstring* ResolveTooltipText(const Node* hit);` — first non-empty `tooltip_` walking `hit` then `parent_`; else `nullptr`

- [ ] **Step 1: Write failing tests**

```cpp
void TestTooltipResolve() {
  using namespace auralite::ui;
  Node parent;
  parent.tooltip(L"parent");
  auto child = std::make_unique<Node>();
  Node* pchild = child.get();
  parent.AddChild(std::move(child));
  Expect("child empty uses parent",
         ResolveTooltipText(pchild) && *ResolveTooltipText(pchild) == L"parent");
  pchild->tooltip(L"child");
  Expect("child wins",
         ResolveTooltipText(pchild) && *ResolveTooltipText(pchild) == L"child");
  Node bare;
  Expect("no tooltip is null", ResolveTooltipText(&bare) == nullptr);

  ViewFactory factory;
  auto n = LoadYamlString(
      "Button:\n  text: Save\n  tooltip: 保存\n", factory, {});
  Expect("yaml tooltip", n && n->tooltip() == L"保存");
}
```

- [ ] **Step 2: Build — expect missing `tooltip` / `ResolveTooltipText`**

- [ ] **Step 3: Implement**

`node.h` public:

```cpp
  Node& tooltip(std::wstring text);
  const std::wstring& tooltip() const { return tooltip_; }

const std::wstring* ResolveTooltipText(const Node* hit);
```

Member `std::wstring tooltip_;`.

`node.cpp`:

```cpp
Node& Node::tooltip(std::wstring text) {
  tooltip_ = std::move(text);
  return *this;
}

const std::wstring* ResolveTooltipText(const Node* hit) {
  for (const Node* n = hit; n; n = n->parent()) {
    if (!n->tooltip().empty()) {
      return &n->tooltip();
    }
  }
  return nullptr;
}
```

`yaml_loader.cpp` after clip:

```cpp
  if (props["tooltip"]) {
    built->tooltip(Utf8ToWide(props["tooltip"].as<std::string>()));
  }
```

- [ ] **Step 4: Run `ui_layout_test` — all passed**

- [ ] **Step 5: Commit** — skip.

---

### Task 3: Window tooltip HWND

**Files:**
- Modify: `auralite/ui/window.h`, `auralite/ui/window.cpp`

**Interfaces:**
- Consumes: `ResolveTooltipText`, `Node::tooltip`
- Produces: host shows a layered tooltip after 400ms hover; hides on leave / down / wheel / deactivate / dialog

- [ ] **Step 1: No automated HWND test.** Manual later in Task 6. Compile `ui_gallery` after this task to catch errors.

- [ ] **Step 2: Add Window members**

`window.h` private:

```cpp
  static constexpr UINT_PTR kTooltipTimerId = 2;
  static constexpr UINT kTooltipDelayMs = 400;

  void RestartTooltipTimer();
  void HideTooltip();
  void ShowTooltipFor(const Node* hit);
  bool EnsureTooltipWindow();
  void PlaceTooltipWindow(float dip_w, float dip_h);

  std::unique_ptr<Window> tooltip_window_;
  const std::wstring* tooltip_shown_text_ = nullptr;
```

Also call `HideTooltip()` from `ClearHover`, destructor (before `DestroyWindow`), `WM_MOUSELEAVE`, `WM_ACTIVATE` inactive (non-popup), mouse down / wheel in `DispatchMouse`.

- [ ] **Step 3: Implement**

Includes in `window.cpp`: `"auralite/ui/label.h"`, `"auralite/ui/theme.h"`.

Destructor: `HideTooltip(); tooltip_window_.reset();` then existing destroy.

`DispatchMouse` when `hovered_ != hit` on move: after updating `hovered_`, `RestartTooltipTimer();`. On `WM_LBUTTONDOWN` / `RBUTTONDOWN` / `MBUTTONDOWN` / `WM_MOUSEWHEEL`: `HideTooltip();`.

`RestartTooltipTimer`:

```cpp
void Window::RestartTooltipTimer() {
  HideTooltip();
  if (!hwnd_ || popup_mode_ || dialog_mode_) {
    return;
  }
  KillTimer(hwnd_, kTooltipTimerId);
  if (!ResolveTooltipText(hovered_)) {
    return;
  }
  SetTimer(hwnd_, kTooltipTimerId, kTooltipDelayMs, nullptr);
}
```

(`dialog_mode_` is added in Task 4; until then omit that check or add the bool default false now.)

**Add `bool dialog_mode_ = false;` in this task** so Task 4 only flips it. Default false. Tooltip skips dialog hosts and skips `popup_mode_` windows (menus / tooltip HWND itself).

`WM_TIMER`: if `wparam == kTooltipTimerId`, `KillTimer`, `ShowTooltipFor(hovered_)`, return 0. Keep existing anim timer.

`EnsureTooltipWindow`: if `tooltip_window_` has hwnd, true. Else `tooltip_window_ = std::make_unique<Window>();` then duplicate `CreatePopup` path with extra `WS_EX_TRANSPARENT` (do **not** call `CreatePopup` — it lacks TRANSPARENT). `quit_on_close_ = false`, `popup_mode_ = true`, `InitLayered`.

`ShowTooltipFor`:

```cpp
void Window::ShowTooltipFor(const Node* hit) {
  const std::wstring* text = ResolveTooltipText(hit);
  if (!text || !hwnd_) {
    return;
  }
  if (!EnsureTooltipWindow()) {
    return;
  }
  const ThemeTokens& t = Theme::Active();
  auto label = std::make_unique<Label>();
  label->text(*text)
      .font_size(t.font_size_sm)
      .color(t.text)
      .hug_width()
      .hug_height();
  float tw = canvas_.MeasureTextWidth(*text, t.font_size_sm, t.font_ui.c_str());
  const float pad_x = 8.f;
  const float pad_y = 6.f;
  tw = (std::min)(tw + pad_x * 2.f, 320.f);
  const float th = t.font_size_sm + pad_y * 2.f;
  auto root = std::make_unique<Node>();
  root->bg(t.surface);
  root->fixed_width(tw).fixed_height(th);
  root->AddChild(std::move(label));
  tooltip_window_->SetRoot(std::move(root));
  PlaceTooltipWindow(tw, th);
  ShowWindow(tooltip_window_->hwnd(), SW_SHOWNOACTIVATE);
  tooltip_shown_text_ = text;
}
```

Label as child will fill; set label bounds via parent Layout. Simpler: SetRoot the Label, `bg` on a wrapper Node that is `clip_children(true)`. Wrapper `Paint` draws bg then clipped label.

`PlaceTooltipWindow`: `GetCursorPos`, add `PxFromDip(16, dpi_)` to y, size `DipToOuterPx`. `MonitorFromPoint` + `GetMonitorInfoW` `rcWork` clamp. `SetWindowPos` `HWND_TOPMOST`, `SWP_NOACTIVATE`.

`HideTooltip`: KillTimer; if tooltip hwnd, `ShowWindow(SW_HIDE)`; `tooltip_shown_text_ = nullptr`. Do not destroy every time.

If `hovered_` tooltip text changes while shown, `RestartTooltipTimer` already hides.

- [ ] **Step 4: Build `auralite_ui`**

```powershell
cmake --build build --config Debug --target auralite_ui
```

Expected: success.

- [ ] **Step 5: Commit** — skip.

---

### Task 4: `CreateDialogWindow` + `RunModal` / `EndModal`

**Files:**
- Modify: `auralite/ui/window.h`, `auralite/ui/window.cpp`
- Create: `examples/dialog_test/main.cpp`
- Modify: `CMakeLists.txt` (next to `dpi_test`)

**Interfaces:**
- Consumes: `dialog_mode_` from Task 3
- Produces:

```cpp
struct DialogOptions {
  bool topmost = true;
  bool center_on_owner = true;
};

bool CreateDialogWindow(HWND owner, int width, int height,
                        const DialogOptions& opt = {});
bool CreateDialogWindow(HWND owner, const wchar_t* title, int width, int height,
                        const DialogOptions& opt = {});
int  RunModal();
void EndModal(int result);
int  modal_result() const;
bool is_dialog() const;
```

`RunModal` without hwnd or without `MessageLoopForUI::current()` returns `IDABORT` (3). Nested `Quit()` only ends the inner `Run`.

- [ ] **Step 1: Write `examples/dialog_test/main.cpp`**

```cpp
#include <cstdio>
#include <windows.h>

#include "auralite/async/task_lambda.h"
#include "auralite/ui/window.h"
#include "base/at_exit.h"
#include "message_framework/message_loop.h"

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

}  // namespace

int main() {
  using auralite::ui::Window;

  {
    Window w;
    Expect(w.RunModal() == IDABORT, "RunModal no hwnd");
    w.EndModal(IDOK);
    Expect(w.modal_result() == IDOK, "EndModal without Run stores result");
  }

  {
    Window w;
    Expect(w.CreateDialogWindow(nullptr, 200, 120), "CreateDialogWindow");
    HWND hwnd = w.hwnd();
    Expect(hwnd != nullptr, "hwnd");
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    Expect((style & WS_CAPTION) == 0, "no caption");
    Expect((style & WS_POPUP) != 0, "WS_POPUP");
    DestroyWindow(hwnd);
  }

  base::AtExitManager at_exit;
  MessageLoopForUI loop;
  Window dlg;
  Window owner;
  Expect(owner.Create(L"owner", 320, 240), "owner Create");
  EnableWindow(owner.hwnd(), TRUE);
  Expect(dlg.CreateDialogWindow(owner.hwnd(), 200, 120), "dlg create");
  auralite::async::PostFn([&] {
    Expect(!IsWindowEnabled(owner.hwnd()), "owner disabled in modal");
    dlg.EndModal(IDOK);
  });
  Expect(dlg.RunModal() == IDOK, "RunModal returns IDOK");
  Expect(IsWindowEnabled(owner.hwnd()), "owner re-enabled");

  if (g_failures) {
    std::printf("%d failed\n", g_failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
```

CMake after `dpi_test`:

```cmake
  add_executable(dialog_test examples/dialog_test/main.cpp)
  target_link_libraries(dialog_test PRIVATE AuraLite::UI)
  target_compile_definitions(dialog_test PRIVATE
    NOMINMAX UNICODE _UNICODE
    WINVER=0x0A00 _WIN32_WINNT=0x0A00
  )
  if(MSVC)
    target_compile_options(dialog_test PRIVATE /W3 /utf-8 /permissive-)
  endif()
```

- [ ] **Step 2: Build — fail on missing `CreateDialogWindow`**

- [ ] **Step 3: Implement Window dialog API**

`window.h` public: `DialogOptions` + methods above. `modal_result() const { return modal_result_; }` `is_dialog() const { return dialog_mode_; }`

Private:

```cpp
  void PlaceDialogWindow(HWND owner, int width_dip, int height_dip,
                         const DialogOptions& opt);
  void ActivateDialogHwnd();
  void RestoreDialogOwner();

  bool dialog_mode_ = false;
  bool modal_running_ = false;
  HWND dialog_owner_ = nullptr;
  int modal_result_ = IDCANCEL;
  DialogOptions dialog_opt_{};
```

Need `windows.h` for `HWND` — already via `canvas.h` / existing `window.h` (check: `window.h` uses `HWND` in `CreatePopup` so it is included).

No-title overload:

```cpp
bool Window::CreateDialogWindow(HWND owner, int width, int height,
                                const DialogOptions& opt) {
  return CreateDialogWindow(owner, L"", width, height, opt);
}
```

Titled overload: copy `Create()` but:

- `dialog_mode_ = true;`
- `quit_on_close_ = false;`
- `popup_mode_ = false;`
- `dialog_owner_ = owner;`
- `dialog_opt_ = opt;`
- `CreateWindowExW(ex, class, title, WS_POPUP | WS_CLIPCHILDREN, ...)`
  - `ex = 0`; if `opt.topmost` add `WS_EX_TOPMOST`; **no** `WS_EX_TOOLWINDOW`; **no** layered
- `canvas_.Init(hwnd_)` (HWND RT, not layered)
- `PlaceDialogWindow` then return true

`PlaceDialogWindow`: pixel size `DipToOuterPx`. If `center_on_owner && owner && IsWindow(owner)`: `GetWindowRect(owner)` center. Else: cursor monitor `rcWork` center. Clamp to that monitor's `rcWork`. `SetWindowPos` with `HWND_TOPMOST` if topmost else `HWND_TOP`, `SWP_FRAMECHANGED`.

`ActivateDialogHwnd`: copy Family Shell (`AllowSetForegroundWindow`, `ShowWindow(SW_SHOWNORMAL)`, `AttachThreadInput` if needed, `SetForegroundWindow` / `SetActiveWindow` / `SetFocus`).

Anonymous dispatcher in `window.cpp`:

```cpp
class ModalDispatcher : public MessageLoopForUI::Dispatcher {
 public:
  explicit ModalDispatcher(HWND focus) : focus_(focus) {}
  bool Dispatch(const MSG& msg) override {
    if (focus_ && IsWindow(focus_)) {
      const HWND focus = GetFocus();
      if (focus != focus_ && !IsChild(focus_, focus) && !IsImeUiWindow(focus, focus_)) {
        if (GetForegroundWindow() != focus_) {
          SetForegroundWindow(focus_);
        }
        SetActiveWindow(focus_);
        SetFocus(focus_);
      }
    }
    TranslateMessage(&msg);
    DispatchMessage(&msg);
    return true;
  }
 private:
  HWND focus_;
};
```

`IsImeUiWindow(HWND hwnd, HWND dialog)`: class contains `IME` or `MSCTFIME`, or `GetWindow(hwnd, GW_OWNER) == dialog`.

`RunModal`:

```cpp
int Window::RunModal() {
  if (!hwnd_ || !dialog_mode_) {
    return IDABORT;
  }
  MessageLoopForUI* loop = MessageLoopForUI::current();
  if (!loop) {
    return IDABORT;
  }
  HideTooltip();
  modal_result_ = IDCANCEL;
  modal_running_ = true;
  if (dialog_owner_ && IsWindow(dialog_owner_)) {
    EnableWindow(dialog_owner_, FALSE);
  }
  ActivateDialogHwnd();
  ModalDispatcher dispatcher(hwnd_);
  loop->Run(&dispatcher);
  modal_running_ = false;
  RestoreDialogOwner();
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  return modal_result_;
}
```

`RestoreDialogOwner`: if `dialog_owner_ && IsWindow(dialog_owner_)` then `EnableWindow(..., TRUE)`.

`EndModal`:

```cpp
void Window::EndModal(int result) {
  modal_result_ = result;
  HideTooltip();
  if (modal_running_ && MessageLoop::current()) {
    MessageLoop::current()->Quit();
  }
  if (hwnd_ && !modal_running_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}
```

When `modal_running_`, do **not** DestroyWindow inside `EndModal` — `RunModal` destroys after `Run` returns (avoids destroying during `DispatchMessage`). Button click → `EndModal` → `Quit` → `Run` returns → destroy.

`WM_DESTROY`: if `dialog_mode_ && modal_running_` and `MessageLoop::current()`, `Quit()` (Alt+F4). Then existing canvas shutdown. Do not `PostQuitMessage` (`quit_on_close_` is false).

`DispatchKey`: **before** the `if (!focused_) return;`, if `dialog_mode_` and key down `VK_ESCAPE`, `EndModal(IDCANCEL); return;`.

`WM_DPICHANGED`: dialog is not `popup_mode_`, so existing suggested-rect path applies. Do not change.

- [ ] **Step 4: Run `dialog_test`**

```powershell
cmake --build build --config Debug --target dialog_test
.\bin\x64\Debug\dialog_test.exe
```

(Adjust path to wherever `dpi_test.exe` lives.) Expected: `all passed`.

Also run `ui_layout_test`.

- [ ] **Step 5: Commit** — skip.

---

### Task 5: Family Shell migration

**Files:**
- Modify: `family_win_desktop/src/FamilyShell.App/ui/alert_box.cpp`
- Modify: `family_win_desktop/src/FamilyShell.App/ui/password_prompt.cpp`
- Modify: `family_win_desktop/src/FamilyShell.App/ui/settings_window.cpp`
- Modify: `family_win_desktop/src/FamilyShell.App/ui/settings_window.h`
- Modify: `family_win_desktop/src/FamilyShell.App/main.cpp`
- Modify: `family_win_desktop/src/FamilyShell.App/FamilyShell.App.vcxproj`
- Delete: `family_win_desktop/src/FamilyShell.App/ui/modal_loop.cpp`, `modal_loop.h`
- Do **not** touch `AppsGrid::Paint` clip

**Interfaces:**
- Consumes: `CreateDialogWindow`, `RunModal`, `EndModal`
- Produces: `void CloseSettingsWindow();` — `EndModal(IDCANCEL)` on the live settings `Window*`

- [ ] **Step 1: `alert_box.cpp`**

Remove `StyleDialogWindow`, `ActivateDialogHwnd`, `#include "ui/modal_loop.h"`.

Replace create + loop:

```cpp
  auralite::ui::Window window;
  if (!window.CreateDialogWindow(nullptr, L"Family Shell", kAlertW, kAlertH)) {
    return IDCANCEL;
  }
  // ... build root, SetRoot ...
  ok->on_click([&] { window.EndModal(IDOK); });
  // cancel: window.EndModal(IDCANCEL);
  window.SetFocusNode(ok);
  return window.RunModal();
```

Delete local `result` + `QuitModalLoop`. `RunModal` default is `IDCANCEL` if Esc.

- [ ] **Step 2: `password_prompt.cpp`** — same pattern. `finish_ok` writes `*out` then `window.EndModal(IDOK)`. `finish_cancel` → `EndModal(IDCANCEL)`. `return window.RunModal() == IDOK;`. Remove Style/Activate/modal_loop.

- [ ] **Step 3: Settings**

`settings_window.h` add `void CloseSettingsWindow();`

`.cpp`: file-scope `auralite::ui::Window* g_settings_win = nullptr;`

Remove subclass, StyleDialog, Activate, modal_loop include.

`ShowSettingsWindow`:

```cpp
  auralite::ui::Window window;
  if (!window.CreateDialogWindow(nullptr, L"Family Shell", kSetW, kSetH)) {
    return;
  }
  g_settings_win = &window;
  // buttons:
  // 关闭 → window.EndModal(IDCANCEL);
  // 退出应用 still calls g_cb.on_exit_app (which will CloseSettingsWindow)
  window.RunModal();
  g_settings_win = nullptr;
  if (g_cb.on_closed) {
    g_cb.on_closed();
  }
```

```cpp
void CloseSettingsWindow() {
  if (g_settings_win) {
    g_settings_win->EndModal(IDCANCEL);
  }
}
```

- [ ] **Step 4: `main.cpp`**

Remove `#include "ui/modal_loop.h"`. Include `settings_window.h` if not already.

`on_exit_app` after IDOK:

```cpp
      family_shell::ui::CloseSettingsWindow();
      if (g_host && IsWindow(g_host)) {
        PostMessageW(g_host, WM_CLOSE, 0, 0);
      }
```

- [ ] **Step 5: Delete `modal_loop.cpp` / `.h`. Remove the `ClCompile` line from `FamilyShell.App.vcxproj`.**

- [ ] **Step 6: Build FamilyShell.App (Debug x64).** Expected: success. Do not remove AppsGrid clip.

- [ ] **Step 7: Commit** — skip.

---

### Task 6: Gallery page + regression

**Files:**
- Modify: `examples/ui_gallery/gallery.yaml`
- Modify: `examples/ui_gallery/main.cpp` (`BuildFluentGallery` + `WireInteractive`)

YAML and fluent trees must keep `DumpTree` equal — add the same nodes in both.

- [ ] **Step 1: Append to `gallery.yaml` Column children (before the last 右键 Label is OK; add after menu style row):**

```yaml
        - Label: { text: "P1 裁剪 / Tooltip / Dialog", font_size: 13, preferred_height: 18 }
        - Row:
            spacing: 12
            children:
              - Column:
                  width: 140
                  height: 48
                  children:
                    - Label: { text: "clipped", preferred_height: 80, bg: "#c85050" }
              - Column:
                  width: 140
                  height: 48
                  clip: false
                  children:
                    - Label: { text: "visible overflow", preferred_height: 80, bg: "#50a050" }
        - Button: { text: "Open Dialog", width: hug, height: 32, tooltip: "打开无边框对话框" }
```

- [ ] **Step 2: Mirror in `BuildFluentGallery()`** with `.clip_children(false)` on the second Column, `.tooltip(L"打开无边框对话框")` on the Button, same labels/sizes.

- [ ] **Step 3: `WireInteractive` Button branch**

```cpp
    } else if (text == L"Open Dialog") {
      btn->on_click([status, window]() {
        auralite::ui::Window dlg;
        if (!dlg.CreateDialogWindow(window->hwnd(), L"Dialog", 320, 180)) {
          status->text(L"Dialog create failed");
          window->Invalidate();
          return;
        }
        auto root = std::make_unique<auralite::ui::Column>();
        root->padding(20.f).spacing(12.f).fill_width().fill_height();
        auto* lab = new auralite::ui::Label();
        lab->text(L"Esc 或关闭").font_size(14.f);
        root->AddChild(std::unique_ptr<auralite::ui::Label>(lab));
        auto* close = new auralite::ui::Button();
        close->text(L"关闭").fixed_height(32.f).fill_width().on_click([&] {
          dlg.EndModal(IDOK);
        });
        root->AddChild(std::unique_ptr<auralite::ui::Button>(close));
        dlg.SetRoot(std::move(root));
        dlg.RunModal();
        status->text(L"Dialog closed");
        window->Invalidate();
      });
```

Need `#include "auralite/ui/column.h"` (already present).

- [ ] **Step 4: Build and run tests**

```powershell
cd family_win_desktop\3rd-party\AuraLite
cmake --build build --config Debug --target ui_layout_test
cmake --build build --config Debug --target dialog_test
cmake --build build --config Debug --target dpi_test
cmake --build build --config Debug --target theme_test
cmake --build build --config Debug --target reactive_test
cmake --build build --config Debug --target ui_gallery
```

Run the console tests. Expected all passed.

Hand-check `ui_gallery.exe`: clip vs overflow columns; hover Open Dialog ~0.4s tooltip; click dialog, Esc returns.

- [ ] **Step 5: Commit** — skip.

---

## Self-review (spec coverage)

| Spec item | Task |
|-----------|------|
| Column/Row/Tile default clip, Node/Absolute false | 1 |
| `Node::Paint` Push/Pop border box | 1 |
| YAML `clip` | 1 |
| HitTest unchanged | 1 |
| AppsGrid clip kept | 5 (explicit non-edit) |
| `CreateDialogWindow` DIP, no caption, not TOOLWINDOW | 4 |
| Nested MessageLoop, owner disable, Esc | 4 |
| Family Shell migrate, delete modal_loop, CloseSettingsWindow | 5 |
| `Node::tooltip` + YAML + ResolveTooltipText | 2 |
| 400ms layered TRANSPARENT tooltip | 3 |
| Gallery page | 6 |
| `dialog_test` / layout tests | 1, 2, 4, 6 |

No `CreateDialog` identifier. Tooltip not via `PopupHost`.
