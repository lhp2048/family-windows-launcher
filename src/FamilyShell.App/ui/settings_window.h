#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

struct SettingsState {
  bool hide_icons;
  bool black_wallpaper;
  bool disable_desktop_context;
  bool autostart;
  bool restore_on_exit;
  bool taskbar_custom;
};

struct SettingsWindowCallbacks {
  void (*load_state)(SettingsState* out);
  void (*on_apply)(const SettingsState& state);
  void (*on_restore_desktop)();
  void (*on_add_shortcut)();
  void (*on_exit_app)();
  void (*on_closed)();
};

void SetSettingsWindowCallbacks(const SettingsWindowCallbacks& cb);
void ShowSettingsWindow();
void CloseSettingsWindow();
HWND SettingsWindowHwnd();

}  // namespace ui
}  // namespace family_shell
