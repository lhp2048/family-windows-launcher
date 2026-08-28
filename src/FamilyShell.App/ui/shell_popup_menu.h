#pragma once

#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace family_shell {
namespace ui {

struct ShellPopupItem {
  std::wstring label;
  std::function<void()> on_click;
  bool separator = false;
  bool enabled = true;
};

enum class ShellPopupAlign {
  TopLeft = 0,
  // Point is the bottom-left of the menu (taskbar / tray style).
  BottomLeft = 1,
};

// MxUI PopupHost dark flat menu (replaces TrackPopupMenu).
// |screen_pt| should be cursor/screen coords (e.g. GetCursorPos).
void ShowShellPopupMenu(HWND owner, POINT screen_pt,
                        std::vector<ShellPopupItem> items,
                        ShellPopupAlign align = ShellPopupAlign::TopLeft);
bool IsShellPopupMenuOpen();
void DismissShellPopupMenu();

}  // namespace ui
}  // namespace family_shell
