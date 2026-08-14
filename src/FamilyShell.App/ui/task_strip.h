#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

struct TaskStripCallbacks {
  void (*on_apps)();
  void (*on_settings)();
  void (*on_terminal)();
  void (*on_explorer)();
  void (*on_task_manager)();
  void (*on_system_settings)();
};

// One-time AuraLite / ResourceBundle bootstrap (safe to call once).
void InitAuraRuntime();
void ShutdownAuraRuntime();

// Show or hide the bottom AuraLite task strip.
void ShowTaskStrip(int screen_w, int screen_h, int strip_h, const TaskStripCallbacks& cb);
void HideTaskStrip();
bool IsTaskStripVisible();
HWND GetTaskStripHwnd();

}  // namespace ui
}  // namespace family_shell
