#include "ui/show_desktop.h"

#include <vector>
#include <windows.h>

#include "ui/apps_window.h"
#include "ui/calendar_popup.h"
#include "ui/settings_window.h"
#include "ui/shell_popup_menu.h"
#include "ui/task_strip.h"
#include "ui/volume_popup.h"
#include "ui/window_switcher.h"

namespace family_shell {
namespace ui {
namespace {

struct SavedWindow {
  HWND hwnd = nullptr;
  WINDOWPLACEMENT placement = {};
  bool topmost = false;
};

std::vector<SavedWindow> g_saved_windows;
HWND g_saved_foreground = nullptr;
bool g_show_desktop_active = false;

bool IsDesktopShellHwnd(HWND hwnd) {
  if (!hwnd) {
    return false;
  }
  wchar_t cls[64] = {};
  if (GetClassNameW(hwnd, cls, 64) <= 0) {
    return false;
  }
  return wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
         wcscmp(cls, L"Shell_TrayWnd") == 0 ||
         wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

bool ShouldHideForShowDesktop(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  if (IsTaskStripHwnd(hwnd) || IsDesktopShellHwnd(hwnd)) {
    return false;
  }
  if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
    return false;
  }
  if (IsShellUiHwnd(hwnd)) {
    return true;
  }
  return IsAltTabCandidate(hwnd);
}

void DismissShellPopups() {
  DismissShellPopupMenu();
  HideVolumePopup();
  HideCalendarPopup();
  HideWindowSwitcher();
}

BOOL CALLBACK EnumCollectProc(HWND hwnd, LPARAM) {
  if (!ShouldHideForShowDesktop(hwnd)) {
    return TRUE;
  }
  WINDOWPLACEMENT wp = {};
  wp.length = sizeof(wp);
  if (!GetWindowPlacement(hwnd, &wp)) {
    return TRUE;
  }
  SavedWindow entry;
  entry.hwnd = hwnd;
  entry.placement = wp;
  entry.topmost =
      (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
  g_saved_windows.push_back(entry);
  return TRUE;
}

void MinimizeCollectedWindows() {
  for (const SavedWindow& w : g_saved_windows) {
    if (IsWindow(w.hwnd)) {
      ShowWindow(w.hwnd, SW_MINIMIZE);
    }
  }
}

void RestoreZOrder(const std::vector<HWND>& hwnds, HWND insert_band) {
  // |hwnds| is top-to-bottom (EnumWindows order). Restore bottom-up so the
  // topmost entry in the band ends up on top.
  for (int i = static_cast<int>(hwnds.size()) - 1; i >= 0; --i) {
    HWND hwnd = hwnds[static_cast<size_t>(i)];
    if (!IsWindow(hwnd)) {
      continue;
    }
    SetWindowPos(hwnd, insert_band, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
  }
}

void RestoreSavedWindows() {
  std::vector<HWND> normal;
  std::vector<HWND> topmost;
  normal.reserve(g_saved_windows.size());
  topmost.reserve(g_saved_windows.size());

  for (const SavedWindow& w : g_saved_windows) {
    if (!IsWindow(w.hwnd)) {
      continue;
    }
    SetWindowPlacement(w.hwnd, const_cast<WINDOWPLACEMENT*>(&w.placement));
    if (w.topmost) {
      topmost.push_back(w.hwnd);
    } else {
      normal.push_back(w.hwnd);
    }
  }

  RestoreZOrder(normal, HWND_TOP);
  RestoreZOrder(topmost, HWND_TOPMOST);

  if (g_saved_foreground && IsWindow(g_saved_foreground)) {
    for (const SavedWindow& w : g_saved_windows) {
      if (w.hwnd == g_saved_foreground) {
        SetForegroundWindow(g_saved_foreground);
        break;
      }
    }
  }

  g_saved_windows.clear();
  g_saved_foreground = nullptr;
  g_show_desktop_active = false;
}

}  // namespace

bool IsShowDesktopActive() {
  return g_show_desktop_active;
}

void ToggleShowDesktop() {
  if (!g_show_desktop_active) {
    DismissShellPopups();
    g_saved_windows.clear();
    g_saved_foreground = GetForegroundWindow();
    EnumWindows(EnumCollectProc, 0);
    MinimizeCollectedWindows();
    g_show_desktop_active = true;
  } else {
    RestoreSavedWindows();
  }
  InvalidateAllTaskStrips();
}

void RestoreShowDesktopIfActive() {
  if (!g_show_desktop_active) {
    return;
  }
  RestoreSavedWindows();
  InvalidateAllTaskStrips();
}

}  // namespace ui
}  // namespace family_shell
