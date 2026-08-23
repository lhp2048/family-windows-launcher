#include "ui/taskbar_model.h"

#include <algorithm>
#include <map>

#include "family_shell/usage_control.h"
#include "ui/window_switcher.h"

namespace family_shell {
namespace ui {
namespace {

bool g_show_running_apps = false;
std::vector<TaskSlot> g_slots;
// Session order for unpinned running apps (app_id); stable across rebuilds.
std::vector<std::string> g_running_order;

bool SlotIsActive(const TaskSlot& slot, HWND fg) {
  if (!fg) {
    return false;
  }
  for (HWND hwnd : slot.hwnds) {
    if (hwnd == fg) {
      return true;
    }
  }
  return false;
}

bool PinCoversGroup(const std::wstring& pin_path, const AltTabAppGroup& group) {
  if (pin_path.empty() || group.app_id.empty()) {
    return false;
  }
  if (family_shell::NormalizeUsageAppId(pin_path) == group.app_id) {
    return true;
  }
  const auto hwnds = EnumWindowsForAppPath(pin_path);
  for (HWND hwnd : hwnds) {
    for (HWND gh : group.hwnds) {
      if (hwnd == gh) {
        return true;
      }
    }
  }
  return false;
}

bool IsPinnedGroup(const AltTabAppGroup& group, const TaskStripCallbacks& cb) {
  if (!cb.pin_count || !cb.pin_at) {
    return false;
  }
  const size_t n = cb.pin_count();
  for (size_t i = 0; i < n; ++i) {
    std::wstring pin_path;
    if (!cb.pin_at(i, nullptr, &pin_path)) {
      continue;
    }
    if (PinCoversGroup(pin_path, group)) {
      return true;
    }
  }
  return false;
}

using RunningGroupMap = std::map<std::string, AltTabAppGroup>;

RunningGroupMap CollectUnpinnedRunningGroups(const TaskStripCallbacks& cb) {
  RunningGroupMap live;
  for (const AltTabAppGroup& group : CollectAltTabAppGroups()) {
    if (group.app_id.empty() || group.path.empty() || group.hwnds.empty()) {
      continue;
    }
    if (IsPinnedGroup(group, cb)) {
      continue;
    }
    live[group.app_id] = group;
  }
  return live;
}

void SyncRunningOrder(const RunningGroupMap& live) {
  g_running_order.erase(
      std::remove_if(g_running_order.begin(), g_running_order.end(),
                     [&live](const std::string& id) { return live.find(id) == live.end(); }),
      g_running_order.end());

  for (const auto& entry : live) {
    const std::string& id = entry.first;
    if (std::find(g_running_order.begin(), g_running_order.end(), id) ==
        g_running_order.end()) {
      g_running_order.push_back(id);
    }
  }
}

TaskSlot MakeRunningSlot(const AltTabAppGroup& group, HWND fg) {
  TaskSlot slot;
  slot.kind = TaskSlot::Kind::Running;
  slot.path = group.path;
  slot.title = group.title;
  slot.hwnds = group.hwnds;
  slot.running = true;
  slot.active = SlotIsActive(slot, fg);
  slot.pinned = false;
  slot.pin_index = -1;
  return slot;
}

}  // namespace

void SetTaskbarModelShowRunningApps(bool show) {
  if (g_show_running_apps && !show) {
    g_running_order.clear();
  }
  g_show_running_apps = show;
}

bool GetTaskbarModelShowRunningApps() {
  return g_show_running_apps;
}

const std::vector<TaskSlot>& GetTaskbarSlots() {
  return g_slots;
}

void UpdateTaskbarForeground() {
  HWND fg = GetForegroundWindow();
  for (TaskSlot& slot : g_slots) {
    slot.active = SlotIsActive(slot, fg);
  }
}

void RebuildTaskbarModel(const TaskStripCallbacks& cb) {
  std::vector<TaskSlot> next;
  HWND fg = GetForegroundWindow();

  if (cb.pin_count && cb.pin_at) {
    const size_t pin_n = cb.pin_count();
    for (size_t i = 0; i < pin_n; ++i) {
      std::wstring title;
      std::wstring path;
      if (!cb.pin_at(i, &title, &path) || path.empty()) {
        continue;
      }
      TaskSlot slot;
      slot.kind = TaskSlot::Kind::Pinned;
      slot.path = path;
      slot.title = title;
      slot.hwnds = EnumWindowsForAppPath(path);
      slot.running = !slot.hwnds.empty();
      slot.active = SlotIsActive(slot, fg);
      slot.pinned = true;
      slot.pin_index = static_cast<int>(i);
      next.push_back(std::move(slot));
    }
  }

  if (g_show_running_apps) {
    const RunningGroupMap live = CollectUnpinnedRunningGroups(cb);
    SyncRunningOrder(live);
    for (const std::string& id : g_running_order) {
      const auto it = live.find(id);
      if (it == live.end()) {
        continue;
      }
      next.push_back(MakeRunningSlot(it->second, fg));
    }
  } else {
    g_running_order.clear();
  }

  g_slots.swap(next);
}

}  // namespace ui
}  // namespace family_shell
