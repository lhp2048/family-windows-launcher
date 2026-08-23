#pragma once

#include "ui/task_strip.h"

#include <cstddef>
#include <string>
#include <vector>
#include <windows.h>

namespace family_shell {
namespace ui {

struct TaskSlot {
  enum class Kind { Pinned, Running };

  Kind kind = Kind::Pinned;
  std::wstring path;
  std::wstring title;
  std::vector<HWND> hwnds;
  bool running = false;
  bool active = false;
  bool pinned = false;
  int pin_index = -1;
};

struct TaskbarSlotLayout {
  size_t visible_count = 0;
  size_t overflow_start = 0;
  bool overflow_button = false;
};

void SetTaskbarModelShowRunningApps(bool show);
bool GetTaskbarModelShowRunningApps();

const std::vector<TaskSlot>& GetTaskbarSlots();
void RebuildTaskbarModel(const TaskStripCallbacks& cb);
void UpdateTaskbarForeground();

}  // namespace ui
}  // namespace family_shell
