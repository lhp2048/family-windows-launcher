#pragma once

#include "family_shell/config.h"
#include "ui/app_toast.h"

#include <string>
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
  bool taskbar_show_running_apps;
  TaskbarTrayConfig taskbar_tray;
};

struct SettingsWindowCallbacks {
  void (*load_state)(SettingsState* out);
  void (*on_apply)(const SettingsState& state);
  void (*on_restore_desktop)();
  void (*on_add_shortcut)();
  void (*on_exit_app)();
  void (*on_closed)();
  void (*on_app_usage)();
  // Password gate (advanced tab / close-app). |title| is the prompt caption.
  bool (*on_require_auth)(const wchar_t* title);
};

void SetSettingsWindowCallbacks(const SettingsWindowCallbacks& cb);
void ShowSettingsWindow();
void CloseSettingsWindow();
HWND SettingsWindowHwnd();

bool ShowSettingsToast(const std::wstring& text, AppToastKind kind);

}  // namespace ui
}  // namespace family_shell
