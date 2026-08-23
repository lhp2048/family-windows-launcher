#pragma once

#include "family_shell/config.h"

#include <cstddef>
#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

struct TaskStripCallbacks {
  void (*on_apps)();
  void (*on_settings)();
  void (*on_app_usage)();
  void (*on_terminal)();
  void (*on_explorer)();
  void (*on_task_manager)();
  void (*on_system_settings)();

  size_t (*pin_count)();
  bool (*pin_at)(size_t index, std::wstring* title, std::wstring* path);
  HICON (*icon_for_pin)(const std::wstring& path, int size);
  // |anchor_screen| is the pin chip rect in screen coords.
  void (*on_pin_activate)(size_t index, const RECT& anchor_screen);
  void (*on_pin_toggle)(size_t index);
  // Move pin |from| so it ends at index |to| (0-based). No-op if equal/OOB.
  void (*on_pin_reorder)(size_t from, size_t to);

  // Unpinned running app slot (when taskbarShowRunningApps is on).
  void (*on_running_app_activate)(const std::wstring& path, const std::wstring& title,
                                  const RECT& anchor_screen);
  void (*on_running_app_toggle_pin)(const std::wstring& path, const std::wstring& title);
};

// One-time AtExit + theme bootstrap (safe to call once).
void InitMxUiRuntime();
void ShutdownMxUiRuntime();

// Show or hide task strips on every monitor (primary = full bar, others = full-width tray).
void ShowTaskStrip(int strip_h, const TaskStripCallbacks& cb);
void HideTaskStrip();
void RefreshTaskStrip();
void InvalidateAllTaskStrips();
void RecoverTaskStripsAfterWake();
void SetTaskbarTrayConfig(const family_shell::TaskbarTrayConfig& config);
const family_shell::TaskbarTrayConfig& GetTaskbarTrayConfig();
void SetTaskbarShowRunningApps(bool show);
bool IsTaskStripVisible();
bool IsTaskStripHwnd(HWND hwnd);
// Primary monitor strip (chips / pins); used for legacy anchors.
HWND GetTaskStripHwnd();

}  // namespace ui
}  // namespace family_shell
