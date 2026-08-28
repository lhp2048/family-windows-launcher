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

// Taskbar pin: single-window toggle — restore/show if hidden, minimize if
// already foreground, otherwise activate.
void ToggleAppWindowFromTaskbar(HWND hwnd);

// Alt-Tab-style windows for an app path (exact id, WindowsApps family, or AUMID).
std::vector<HWND> EnumWindowsForAppPath(const std::wstring& path);

// Shared window classification for switcher / show-desktop.
bool IsAltTabCandidate(HWND hwnd);
bool IsShellUiHwnd(HWND hwnd);

// Post WM_CLOSE to each window returned by EnumWindowsForAppPath.
void CloseWindowsForAppPath(const std::wstring& path);

// Live query from main (usage policy). Null = never blocked.
using UsagePathBlockedFn = bool (*)(const std::wstring& path);
void SetUsagePathBlockedQuery(UsagePathBlockedFn fn);
bool IsPathUsageBlocked(const std::wstring& path);
bool IsHwndUsageBlocked(HWND hwnd);

struct AltTabAppGroup {
  std::string app_id;
  std::wstring path;
  std::wstring title;
  std::vector<HWND> hwnds;
};

// Alt-Tab candidates grouped by usage app id (session first-seen order).
std::vector<AltTabAppGroup> CollectAltTabAppGroups();

enum class SwitcherPlacement {
  NearAnchor,     // Above taskbar chip / pin (default).
  CenterOnScreen  // Center on monitor work area (e.g. from apps panel).
};

// Open switcher UI filtered to |path|. No-op if none.
void ShowAppWindowPicker(HWND strip_hwnd, const RECT& anchor_screen,
                         const std::wstring& path,
                         SwitcherPlacement placement = SwitcherPlacement::NearAnchor);

}  // namespace ui
}  // namespace family_shell
