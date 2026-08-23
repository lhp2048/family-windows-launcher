#include "ui/display_sync.h"

#include <windows.h>

namespace family_shell {
namespace ui {
namespace {

DWORD g_last_change_tick = 0;
constexpr DWORD kStableMs = 600;

}  // namespace

void NotifyDisplayTopologyChanging() {
  g_last_change_tick = GetTickCount();
}

bool IsDisplayTopologyUnstable() {
  if (g_last_change_tick == 0) {
    return false;
  }
  const DWORD now = GetTickCount();
  return (now - g_last_change_tick) < kStableMs;
}

}  // namespace ui
}  // namespace family_shell
