# AuraLite Theme / Styles Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Global YAML-backed ThemeTokens as default UI chrome; all `auralite::ui` paints read Active tokens with sparse per-control overrides.

**Architecture:** `Theme` facade holds a name→tokens map and Active snapshot; BuiltIn Light/Dark + `themes/*.yaml` merge-register; `SetActive` invalidates registered Windows. Controls use `Theme::Active()` unless a local override field is set.

**Tech Stack:** C++20, yaml-cpp, D2D Canvas `ColorF`, Win32 `Window::Invalidate`

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-15-auralite-theme-design.md`

## Global Constraints

- Paths relative to AuraLite root: `family_win_desktop/3rd-party/AuraLite/`
- C++20; no new third-party deps (yaml-cpp already linked to `auralite_ui`)
- BuiltIn Light colors must match **current** hardcoded look
- Do not introduce per-control CSS class tables
- Commits only when the user asks (skip commit steps unless requested)

## File map

| File | Role |
|------|------|
| `auralite/ui/theme.h` | `ThemeTokens`, `Theme` API |
| `auralite/ui/theme.cpp` | BuiltIns, registry, SetActive, sinks |
| `auralite/ui/theme_yaml.cpp` | Parse `#RRGGBB(AA)`, RegisterFromFile/Dir |
| `CMakeLists.txt` | Add theme sources; copy `themes/` for gallery |
| `auralite/ui/window.cpp` | Register sink; clear with `window_bg` |
| `auralite/ui/yaml_loader.cpp` | Root `theme:` → `SetActive` |
| `examples/ui_gallery/themes/*.yaml` | light/dark sample files |
| All paint `.cpp` under `auralite/ui/` | Replace hardcoded colors/fonts |

---

### Task 1: ThemeTokens + Theme facade + BuiltIns

**Files:**
- Create: `auralite/ui/theme.h`, `auralite/ui/theme.cpp`
- Modify: `CMakeLists.txt` (add `theme.cpp`)

**Interfaces:**
- Produces: `ThemeTokens`, `Theme::Active()`, `RegisterBuiltInLight/Dark`, `SetActive`, `AddInvalidateSink`

- [ ] **Step 1: Add `theme.h`**

```cpp
#pragma once
#include "auralite/canvas.h"  // ColorF
#include <functional>
#include <string>
#include <unordered_map>

namespace auralite::ui {

struct ThemeTokens {
  ColorF window_bg;
  ColorF surface;
  ColorF surface_alt;
  ColorF text;
  ColorF text_muted;
  ColorF text_on_accent;
  ColorF accent;
  ColorF accent_hover;
  ColorF accent_pressed;
  ColorF accent_soft;
  ColorF border;
  ColorF border_focus;
  ColorF divider;
  ColorF selection;
  ColorF scroll_track;
  ColorF scroll_thumb;
  ColorF glyph;
  std::wstring font_ui;
  float font_size = 14.f;
  float font_size_sm = 13.f;
};

class Theme {
 public:
  static const ThemeTokens& Active();
  static const std::string& ActiveName();

  static void RegisterBuiltInLight();
  static void RegisterBuiltInDark();
  static bool Register(std::string name, ThemeTokens tokens);
  static bool SetActive(const std::string& name);

  using InvalidateSink = std::function<void()>;
  static void AddInvalidateSink(InvalidateSink* sink);  // stable address
  static void RemoveInvalidateSink(InvalidateSink* sink);

  // Used by theme_yaml.cpp
  static bool RegisterMerged(std::string name, const ThemeTokens& base,
                             ThemeTokens overlay_partial,
                             /* which fields set: */ const ThemeTokens& /*unused*/);
};

ThemeTokens MakeBuiltInLightTokens();
ThemeTokens MakeBuiltInDarkTokens();

}  // namespace auralite::ui
```

Prefer a simpler merge API in implementation: store full tokens only; YAML parser builds a full `ThemeTokens` by starting from Active or BuiltInLight then overwriting parsed fields (track with `bool` flags or optional). **Implement as:**

```cpp
// In theme.h — keep public API minimal:
static bool Register(std::string name, ThemeTokens tokens);
static bool Has(const std::string& name);
```

YAML task builds complete tokens before `Register`.

- [ ] **Step 2: Implement `theme.cpp`**

- Static map `std::unordered_map<std::string, ThemeTokens>`
- Static `ThemeTokens active_` and `std::string active_name_`
- `RegisterBuiltInLight`: tokens from current UI (e.g. surface `#FFFFFF`, accent `#286EC8` = 40,110,200, window_bg `#F5F8FC`, scroll_track `#DCDCDC`, scroll_thumb `#969696`, font `Microsoft YaHei UI`, sizes 14/13)
- `RegisterBuiltInDark`: readable dark pair (match spec example)
- On first `Active()` if never registered: call `RegisterBuiltInLight()` + `SetActive("light")`
- `SetActive`: copy tokens, call all sinks
- Sinks: `std::vector<InvalidateSink*>` — Window holds a member `Theme::InvalidateSink sink_` lambda calling `Invalidate`

- [ ] **Step 3: Add to CMakeLists `auralite_ui` sources:** `auralite/ui/theme.cpp`

- [ ] **Step 4: Build**

```bat
cmake --build build --config Debug --target auralite_ui -j 8
```

Expected: success

---

### Task 2: YAML theme load + color parse

**Files:**
- Create: `auralite/ui/theme_yaml.h`, `auralite/ui/theme_yaml.cpp`
- Modify: `theme.h` (declare `RegisterFromFile` / `RegisterFromDir` on `Theme` or free functions in `theme_yaml.h`)
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `Theme::Register`, `MakeBuiltInLightTokens`
- Produces: `Theme::RegisterFromFile`, `Theme::RegisterFromDir`, `ParseColorHex`

- [ ] **Step 1: Color parser**

```cpp
// Returns false on invalid; out unchanged on failure
bool ParseColorHex(const std::string& s, ColorF* out);
// Accepts "#RRGGBB" or "#RRGGBBAA" (AA last). Leading '#' required.
```

- [ ] **Step 2: `RegisterFromFile`**

```cpp
bool Theme::RegisterFromFile(const std::string& path) {
  // YAML::LoadFile
  // require name: string
  // start tokens = Has(name) ? map[name] : MakeBuiltInLightTokens()
  // for each colors.* key: ParseColorHex → assign matching field
  // fonts.ui → Utf8ToWide (reuse yaml_loader Utf8ToWide — move to small utf8 util or include yaml_loader.h / duplicate thin helper in theme_yaml to avoid cycles)
  // fonts.size / size_sm → float
  // Theme::Register(name, tokens)
}
```

Map YAML keys exactly as in spec (`window_bg`, `accent_soft`, …).

- [ ] **Step 3: `RegisterFromDir`**

Iterate `*.yaml` / `*.yml` in directory (Win32 `FindFirstFileA` or `std::filesystem`); call `RegisterFromFile` each; return true if ≥1 succeeded.

- [ ] **Step 4: CMake + build `auralite_ui`**

---

### Task 3: Window sink + `window_bg`

**Files:**
- Modify: `auralite/ui/window.h`, `window.cpp`

- [ ] **Step 1:** In `Window` ctor after create path is awkward — register sink in `Create` success and unregister in dtor:

```cpp
// window.h
Theme::InvalidateSink theme_sink_;

// Create() after hwnd ok:
theme_sink_ = [this] { Invalidate(); };
Theme::AddInvalidateSink(&theme_sink_);

// ~Window:
Theme::RemoveInvalidateSink(&theme_sink_);
```

Ensure `Theme::RegisterBuiltInLight()` + `SetActive("light")` once (e.g. first `Window::Create` or `Application` init). Prefer call at start of `Window::Create` if `ActiveName()` empty.

- [ ] **Step 2:** Replace `canvas_.Clear(ColorF::FromRgb(245, 248, 252))` with `Theme::Active().window_bg`

- [ ] **Step 3:** Build `auralite_ui`

---

### Task 4: Scrollbars + list header tokens

**Files:**
- Modify: `vertical_scrollbar.cpp`, `horizontal_scrollbar.cpp`, `list_columns.cpp`

- [ ] **Step 1:** Scrollbar `Paint`:

```cpp
const auto& t = Theme::Active();
canvas.FillRect(track_, t.scroll_track);
canvas.FillRect(thumb_bounds(), t.scroll_thumb);
```

- [ ] **Step 2:** `PaintListHeader`: `surface_alt`, `divider`, `text` (or muted), `font_ui`, `font_size` parameter still passed from caller but font family from theme

- [ ] **Step 3:** Build

---

### Task 5: Form controls migration

**Files:** `button.cpp`, `label.cpp`/`label.h`, `text_field.cpp`, `text_area.cpp`, `checkbox.cpp`, `radio.cpp`, `switch_control.cpp`, `slider.cpp`, `progress_bar.cpp`, `combo.cpp`, `tab.cpp`, `image_button.cpp`, `split_view.cpp`, `image_view.cpp` (placeholder colors if any)

**Pattern for each Paint:**

```cpp
const ThemeTokens& th = Theme::Active();
// border: focused ? th.border_focus : th.border
// text: th.text / th.text_muted
// button bg: pressed ? th.accent_pressed : hovered ? th.accent_hover : th.accent
// DrawText(..., th.font_ui or local font_size_)
```

**Overrides:**

- `Label`: keep `color_` but change default sentinel — use `std::optional<ColorF> color_` or `bool has_color_`; if unset, use `th.text`
- `Button`: optional `std::optional<ColorF> bg_` / hover / pressed; if unset use accent*
- `ListView` (Task 6): existing color fields become overrides (default = unset → theme)

- [ ] **Step 1:** Migrate button + label + text_field + text_area
- [ ] **Step 2:** Migrate checkbox, radio, switch, slider, progress_bar
- [ ] **Step 3:** Migrate combo, tab, image_button, split_view
- [ ] **Step 4:** Build after each step group; fix compile errors

---

### Task 6: Lists / tree / list_view

**Files:** `item_list.cpp`, `virtual_list.cpp`, `tree_view.cpp`, `list_view.cpp`/`list_view.h`

- [ ] **Step 1:** Map roles:
  - row selected bg → `accent`
  - row hover → `accent_soft`
  - surface / border / border_focus / divider / text / text_on_accent / glyph
  - fonts → `font_ui`, `font_size` / `font_size_sm`

- [ ] **Step 2:** `ListView` color members: initialize as “use theme” (e.g. `optional` or alpha=0 sentinel). Paint: if override set use it else token.

- [ ] **Step 3:** Build `auralite_ui`

---

### Task 7: YAML `theme:` + gallery themes + switcher

**Files:**
- Modify: `yaml_loader.cpp` (document root map: if key `theme`, `Theme::SetActive` before/after load)
- Create: `examples/ui_gallery/themes/light.yaml`, `dark.yaml`
- Modify: `CMakeLists.txt` POST_BUILD copy themes dir
- Modify: `examples/ui_gallery/main.cpp` (+ optional `gallery.yaml`)

- [ ] **Step 1:** In `LoadYamlFile` / root object handling:

```cpp
if (root["theme"] && root["theme"].IsScalar()) {
  Theme::SetActive(root["theme"].as<std::string>());
}
```

Also call `Theme::RegisterFromDir` next to exe if exists (gallery `main` before load):

```cpp
Theme::RegisterBuiltInLight();
Theme::RegisterBuiltInDark();
Theme::RegisterFromDir("themes");  // cwd / exe dir — resolve via GetModuleFileName
Theme::SetActive("light");
```

- [ ] **Step 2:** Author `themes/light.yaml` / `dark.yaml` matching BuiltIns (so file overrides work)

- [ ] **Step 3:** CMake:

```cmake
add_custom_command(TARGET ui_gallery POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${AURALITE_ROOT}/examples/ui_gallery/themes"
    "$<TARGET_FILE_DIR:ui_gallery>/themes"
  COMMENT "Copy themes next to ui_gallery")
```

- [ ] **Step 4:** Gallery UI: two buttons or one toggle “Light/Dark” calling `Theme::SetActive` + ensure windows invalidate via sink

- [ ] **Step 5:** Build `ui_gallery`

```bat
cmake --build build --config Debug --target ui_gallery -j 8
```

---

### Task 8: Acceptance sweep + README

**Files:**
- Modify: `README.md` (short Theme section)
- Verify: grep

- [ ] **Step 1: Grep business paints**

```bat
rg "ColorF::FromRgb|Microsoft YaHei UI" auralite/ui --glob "*.cpp"
```

Expected: hits only in `theme.cpp` (BuiltIns) and possibly comments; no paint-path leftovers. Fix stragglers.

- [ ] **Step 2:** Document in README:

```markdown
## Theme
- Global `Theme::Active()` tokens; YAML under `themes/*.yaml`
- `Theme::SetActive("dark")`; controls may override font_size / optional colors
```

- [ ] **Step 3:** Manual: run `ui_gallery`, toggle theme, confirm lists/forms/scrollbars/window bg change; override sample (Label with custom color) stays overridden

---

## Spec coverage check

| Spec item | Task |
|-----------|------|
| ThemeTokens fields | 1 |
| YAML format + merge | 2, 7 |
| SetActive + Invalidate | 1, 3 |
| Global default + control override | 5, 6 |
| Full ui migration | 4–6 |
| Gallery + themes copy | 7 |
| Acceptance / no scattered FromRgb | 8 |

## Execution handoff

Plan saved to `family_win_desktop/docs/superpowers/plans/2026-08-15-auralite-theme.md`.
