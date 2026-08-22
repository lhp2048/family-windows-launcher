#pragma once

#include <string>
#include <vector>
#include <windows.h>

namespace family_shell {
namespace ui {

// |chip_screen|: 「窗口」芯片的屏幕矩形（用于左锚面板）。
void ToggleWindowSwitcher(HWND strip_hwnd, const RECT& chip_screen);
void HideWindowSwitcher();
bool IsWindowSwitcherOpen();

// Bring |hwnd| to the foreground (same technique as the switcher).
void ActivateHwnd(HWND hwnd);

// Alt-Tab-style windows for an app path (exact id, WindowsApps family, or AUMID).
std::vector<HWND> EnumWindowsForAppPath(const std::wstring& path);

// Open switcher UI filtered to |path|. No-op if none.
void ShowAppWindowPicker(HWND strip_hwnd, const RECT& anchor_screen,
                         const std::wstring& path);

}  // namespace ui
}  // namespace family_shell
