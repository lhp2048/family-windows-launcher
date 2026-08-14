#include "family_shell/win32_desktop.h"

#include <windows.h>

#include <vector>

namespace family_shell {
namespace {

struct DesktopState {
  bool iconsHidden = false;
  bool taskbarHidden = false;
  bool contextDisabled = false;
  bool hadNoViewContextMenu = false;
  DWORD previousNoViewContextMenu = 0;
  bool previousNoViewContextMenuExists = false;
  HWND pinnedHwnd = nullptr;
};

DesktopState& State() {
  static DesktopState s;
  return s;
}

HWND FindDesktopListView() {
  HWND progman = FindWindowW(L"Progman", nullptr);
  HWND defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
  if (!defView) {
    HWND worker = nullptr;
    do {
      worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr);
      if (worker) {
        defView = FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
      }
    } while (worker && !defView);
  }
  if (!defView) {
    return nullptr;
  }
  return FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
}

BOOL CALLBACK EnumSecondaryTray(HWND hwnd, LPARAM lParam) {
  wchar_t cls[64] = {};
  GetClassNameW(hwnd, cls, 64);
  if (wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
    reinterpret_cast<std::vector<HWND>*>(lParam)->push_back(hwnd);
  }
  return TRUE;
}

void SetTaskbarVisible(bool visible) {
  int cmd = visible ? SW_SHOW : SW_HIDE;
  HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (tray) {
    ShowWindow(tray, cmd);
  }
  std::vector<HWND> secondary;
  EnumWindows(EnumSecondaryTray, reinterpret_cast<LPARAM>(&secondary));
  for (HWND h : secondary) {
    ShowWindow(h, cmd);
  }
}

bool SetNoViewContextMenu(bool disable, DesktopState* state) {
  HKEY key = nullptr;
  const wchar_t* path = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
  DWORD disp = 0;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &key,
                      &disp) != ERROR_SUCCESS) {
    return false;
  }

  if (!state->contextDisabled && disable) {
    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    LONG q = RegQueryValueExW(key, L"NoViewContextMenu", nullptr, &type,
                              reinterpret_cast<BYTE*>(&data), &size);
    state->previousNoViewContextMenuExists = (q == ERROR_SUCCESS);
    state->previousNoViewContextMenu = data;
  }

  bool ok = true;
  if (disable) {
    DWORD one = 1;
    ok = RegSetValueExW(key, L"NoViewContextMenu", 0, REG_DWORD, reinterpret_cast<BYTE*>(&one),
                        sizeof(one)) == ERROR_SUCCESS;
  } else {
    if (state->previousNoViewContextMenuExists) {
      ok = RegSetValueExW(key, L"NoViewContextMenu", 0, REG_DWORD,
                          reinterpret_cast<BYTE*>(&state->previousNoViewContextMenu),
                          sizeof(DWORD)) == ERROR_SUCCESS;
    } else {
      LONG d = RegDeleteValueW(key, L"NoViewContextMenu");
      ok = (d == ERROR_SUCCESS || d == ERROR_FILE_NOT_FOUND);
    }
  }
  RegCloseKey(key);
  SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Policy"),
                      SMTO_ABORTIFHUNG, 1000, nullptr);
  return ok;
}

bool PinAsBottomTopLevel(HWND h) {
  // Interactive launcher must stay a top-level window.
  // Parenting to wallpaper WorkerW puts us under SHELLDLL_DefView — clicks never arrive.
  if (GetParent(h) != nullptr) {
    SetParent(h, nullptr);
  }

  // Already the bottom-most top-level window: do not touch Z-order (avoids desktop flash).
  if (IsWindowVisible(h) && GetWindow(h, GW_HWNDNEXT) == nullptr) {
    State().pinnedHwnd = h;
    return true;
  }

  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  RECT rc = {};
  GetWindowRect(h, &rc);
  const bool sizedOk =
      (rc.left == 0 && rc.top == 0 && (rc.right - rc.left) == sx && (rc.bottom - rc.top) == sy);

  UINT flags = SWP_NOACTIVATE | SWP_NOREDRAW;
  if (!IsWindowVisible(h)) {
    flags |= SWP_SHOWWINDOW;
  }
  if (sizedOk) {
    flags |= SWP_NOMOVE | SWP_NOSIZE;
    SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, flags);
  } else {
    SetWindowPos(h, HWND_BOTTOM, 0, 0, sx, sy, flags);
  }
  State().pinnedHwnd = h;
  return true;
}

}  // namespace

bool Win32Desktop::hideDesktopIcons(bool hide) {
  HWND list = FindDesktopListView();
  if (!list) {
    return false;
  }
  ShowWindow(list, hide ? SW_HIDE : SW_SHOW);
  State().iconsHidden = hide;
  return true;
}

bool Win32Desktop::hideTaskbar(bool hide) {
  SetTaskbarVisible(!hide);
  State().taskbarHidden = hide;
  return true;
}

bool Win32Desktop::setBlackWallpaper(bool /*enable*/) {
  return true;
}

bool Win32Desktop::disableDesktopContextMenu(bool disable) {
  bool ok = SetNoViewContextMenu(disable, &State());
  if (ok) {
    State().contextDisabled = disable;
  }
  return ok;
}

bool Win32Desktop::sendWindowToBottom(void* hwnd) {
  if (!hwnd) {
    return false;
  }
  return PinAsBottomTopLevel(reinterpret_cast<HWND>(hwnd));
}

bool Win32Desktop::detachFromDesktopLayer(void* hwnd) {
  if (!hwnd) {
    return false;
  }
  HWND h = reinterpret_cast<HWND>(hwnd);
  if (GetParent(h) != nullptr) {
    SetParent(h, nullptr);
  }
  if (State().pinnedHwnd == h) {
    State().pinnedHwnd = nullptr;
  }
  return true;
}

bool Win32Desktop::reapplyTaskbarHidden() {
  if (!State().taskbarHidden) {
    return true;
  }
  SetTaskbarVisible(false);
  return true;
}

bool Win32Desktop::restoreAll() {
  if (State().iconsHidden) {
    hideDesktopIcons(false);
  }
  if (State().taskbarHidden) {
    hideTaskbar(false);
  }
  if (State().contextDisabled) {
    disableDesktopContextMenu(false);
  }
  return true;
}

}  // namespace family_shell
