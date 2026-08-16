#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>

#include "family_shell/desktop_shell_service.h"
#include "family_shell/start_menu_enumerator.h"
#include "ui/task_strip.h"
#include "ui/apps_window.h"
#include "ui/alert_box.h"
#include "ui/password_prompt.h"
#include "ui/settings_window.h"
#include "ui/shell_popup_menu.h"
#include "message_framework/message_loop.h"

#include <cstdio>
#include <map>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_APPLY_SHELL_UI = WM_APP + 2;
constexpr UINT WM_APPS_SCAN_DONE = WM_APP + 3;
constexpr UINT WM_SHOW_APPS = WM_APP + 4;
constexpr UINT_PTR kTimerShellUi = 3;
constexpr int kTrayId = 1;
constexpr int kAppsTabFav = 0;
constexpr int kAppsTabAll = 1;
int g_stripH = 48;

int MeasureSystemTaskbarHeight() {
  APPBARDATA abd = {};
  abd.cbSize = sizeof(abd);
  if (SHAppBarMessage(ABM_GETTASKBARPOS, &abd)) {
    const int w = abd.rc.right - abd.rc.left;
    const int h = abd.rc.bottom - abd.rc.top;
    const int edge = (h > 0 && h <= w) ? h : w;
    if (edge >= 24 && edge <= 120) {
      return edge;
    }
  }
  HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (tray) {
    RECT rc = {};
    if (GetWindowRect(tray, &rc)) {
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      const int edge = (h > 0 && h <= w) ? h : w;
      if (edge >= 24 && edge <= 120) {
        return edge;
      }
    }
  }
  return 48;
}


family_shell::DesktopShellService g_service;
NOTIFYICONDATAW g_tray = {};
HWND g_host = nullptr;
HWND g_apps = nullptr;
HWND g_taskStrip = nullptr;
HWND g_dialogOwner = nullptr;
int g_dialogOpen = 0;
bool g_authPromptOpen = false;
DWORD g_mainThreadId = 0;
bool g_settingsUnlocked = false;
bool g_appsScanLoading = false;
unsigned g_appsScanGen = 0;
int g_appsTab = kAppsTabFav;
std::wstring g_appsStatus;
std::map<std::wstring, HICON> g_iconCache;
int g_iconCachePx = 0;

void ApplyShellUi();
void ShowSettings(HWND owner);
void ClearIconCache();
void InvalidateAppsScan();
void ApplyScannedShortcuts(const std::vector<family_shell::ShortcutEntry>& scanned);
void StartAppsScan();
void HandleAppsScanDone(unsigned gen, std::vector<family_shell::ShortcutEntry>* items);
bool IsFavoritePath(const std::wstring& path);
void ToggleFavorite(const family_shell::ShortcutEntry& sc);
const std::vector<family_shell::ShortcutEntry>& AppsVisibleList();
void ShowAppsWindow();
void EnsurePasswordSet();

HWND DialogOwner() {
  if (g_dialogOwner && IsWindow(g_dialogOwner)) {
    return g_dialogOwner;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FamilyShellDialogOwner";
    RegisterClassW(&wc);
    registered = true;
  }
  g_dialogOwner =
      CreateWindowExW(0, L"FamilyShellDialogOwner", L"Family Shell", WS_OVERLAPPED, CW_USEDEFAULT,
                      CW_USEDEFAULT, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  return g_dialogOwner;
}

struct DialogSession {
  DialogSession() {
    ++g_dialogOpen;
    ReleaseCapture();
  }
  ~DialogSession() {
    if (g_dialogOpen > 0) {
      --g_dialogOpen;
    }
  }
};

HWND SettingsOrDialogOwner() {
  if (HWND settings = family_shell::ui::SettingsWindowHwnd()) {
    return settings;
  }
  return DialogOwner();
}

int AlertBox(HWND owner, const wchar_t* text, UINT type) {
  DialogSession session;
  return family_shell::ui::ShowAlertBox(owner, text, type);
}

bool PromptPassword(HWND owner, const wchar_t* title, std::wstring* out) {
  if (g_authPromptOpen) {
    return false;
  }
  g_authPromptOpen = true;
  DialogSession session;
  const HWND dlg = owner ? owner : SettingsOrDialogOwner();
  const bool ok = family_shell::ui::ShowPasswordPrompt(dlg, title, out);
  g_authPromptOpen = false;
  return ok;
}

bool RequireAuth(HWND owner, const wchar_t* title) {
  const HWND dlg = owner ? owner : SettingsOrDialogOwner();
  if (!g_service.auth().hasPassword(g_service.config())) {
    AlertBox(dlg, L"请先设置管理密码。", MB_OK | MB_ICONWARNING);
    return false;
  }
  std::wstring pwd;
  if (!PromptPassword(dlg, title, &pwd)) {
    return false;
  }
  if (!g_service.auth().verify(g_service.config(), pwd)) {
    AlertBox(dlg, L"密码错误。", MB_OK | MB_ICONERROR);
    return false;
  }
  return true;
}

void SaveConfig() {
  // 配置未成功加载时禁止写回，防止把 favorites 等用户数据冲成空。
  if (!g_service.configReady()) {
    return;
  }
  std::wstring err;
  g_service.store().save(g_service.store().defaultConfigPath(), g_service.config(), &err);
}

void ApplyAndSave() {
  std::wstring err;
  g_service.applyFromConfig(&err);
  ApplyShellUi();
}

void EnsurePasswordSet() {
  if (g_service.auth().hasPassword(g_service.config())) {
    return;
  }
  std::wstring err;
  if (g_service.auth().setPassword(&g_service.config(), L"1234", &err)) {
    SaveConfig();
  }
}

void AddShortcut(HWND owner) {
  wchar_t file[MAX_PATH] = {};
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner ? owner : DialogOwner();
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter = L"Programs\0*.exe;*.lnk\0All\0*.*\0";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (!GetOpenFileNameW(&ofn)) {
    return;
  }
  family_shell::ShortcutEntry sc;
  sc.path = file;
  const wchar_t* base = wcsrchr(file, L'\\');
  sc.title = base ? (base + 1) : file;
  g_service.config().shortcuts.push_back(sc);
  SaveConfig();
  family_shell::ui::RefreshAppsWindow();
}

void LaunchShortcut(const family_shell::ShortcutEntry& sc) {
  ShellExecuteW(nullptr, L"open", sc.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void ClearIconCache() {
  for (auto& kv : g_iconCache) {
    if (kv.second) {
      DestroyIcon(kv.second);
    }
  }
  g_iconCache.clear();
  g_iconCachePx = 0;
}

HICON LoadIconAtSize(const std::wstring& path, int size) {
  if (path.empty() || size <= 0) {
    return nullptr;
  }

  // Extract at exact draw size; draw with DrawIconEx (no DIB flip / crop).
  HICON icon = nullptr;
  if (SUCCEEDED(SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, static_cast<UINT>(size))) &&
      icon) {
    return icon;
  }
  icon = nullptr;
  UINT iconId = 0;
  if (PrivateExtractIconsW(path.c_str(), 0, size, size, &icon, &iconId, 1, 0) > 0 && icon) {
    return icon;
  }

  SHFILEINFOW sfi = {};
  if (!SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX)) {
    return nullptr;
  }
  IImageList* iml = nullptr;
  // Prefer 48px system list (filled). Avoid SHIL_JUMBO corner-padding.
  if (FAILED(SHGetImageList(SHIL_EXTRALARGE, IID_IImageList, reinterpret_cast<void**>(&iml))) ||
      !iml) {
    if (FAILED(SHGetImageList(SHIL_LARGE, IID_IImageList, reinterpret_cast<void**>(&iml))) || !iml) {
      return nullptr;
    }
  }
  HICON raw = nullptr;
  iml->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &raw);
  iml->Release();
  if (!raw) {
    return nullptr;
  }
  if (size == 48 || size == 32) {
    return raw;
  }
  HICON scaled = static_cast<HICON>(CopyImage(raw, IMAGE_ICON, size, size, 0));
  DestroyIcon(raw);
  return scaled;
}

HICON IconForPath(const std::wstring& path, int size) {
  if (size != g_iconCachePx) {
    ClearIconCache();
    g_iconCachePx = size;
  }
  auto it = g_iconCache.find(path);
  if (it != g_iconCache.end()) {
    return it->second;
  }

  std::wstring iconPath = path;
  const std::wstring target = family_shell::ResolveShortcutTarget(path);
  if (!target.empty()) {
    iconPath = target;
  }

  HICON icon = LoadIconAtSize(iconPath, size);
  if (!icon && iconPath != path) {
    icon = LoadIconAtSize(path, size);
  }
  if (icon) {
    g_iconCache[path] = icon;
  }
  return icon;
}

void ApplyScannedShortcuts(const std::vector<family_shell::ShortcutEntry>& scanned) {
  std::vector<family_shell::ShortcutEntry> all = scanned;
  family_shell::FilterToApplicationShortcuts(&all);
  family_shell::DeduplicateShortcuts(&all);

  // 全部：用扫描结果整表替换本地列表
  g_service.config().shortcuts = all;

  // 常用：始终保留配置中的用户选择；仅按 path 刷新 title。
  // 不要对 favorites 做 Filter/按目标去重，否则可能整表被清掉并写回空数组。
  auto& favs = g_service.config().favorites;
  for (auto& fav : favs) {
    for (const auto& sc : all) {
      if (_wcsicmp(fav.path.c_str(), sc.path.c_str()) == 0) {
        if (!sc.title.empty()) {
          fav.title = sc.title;
        }
        break;
      }
    }
  }
}

void InvalidateAppsScan() {
  ++g_appsScanGen;
  g_appsScanLoading = false;
  g_appsStatus.clear();
}

void StartAppsScan() {
  if (g_appsScanLoading) {
    return;
  }
  g_appsScanLoading = true;
  g_appsStatus = L"正在扫描开始菜单…";
  const unsigned gen = ++g_appsScanGen;
  family_shell::ui::RefreshAppsWindow();

  std::thread([gen]() {
    auto* items = new std::vector<family_shell::ShortcutEntry>();
    *items = family_shell::EnumerateStartMenuShortcuts();
    HWND target = (g_host && IsWindow(g_host)) ? g_host : nullptr;
    if (target) {
      if (!PostMessageW(target, WM_APPS_SCAN_DONE, static_cast<WPARAM>(gen),
                        reinterpret_cast<LPARAM>(items))) {
        delete items;
      }
    } else {
      delete items;
    }
  }).detach();
}


void HandleAppsScanDone(unsigned gen, std::vector<family_shell::ShortcutEntry>* items) {
  if (!items || gen != g_appsScanGen) {
    delete items;
    return;
  }
  ApplyScannedShortcuts(*items);
  delete items;
  ClearIconCache();
  SaveConfig();
  g_appsScanLoading = false;
  if (g_service.config().shortcuts.empty()) {
    g_appsStatus = L"未找到开始菜单应用";
  } else {
    wchar_t buf[64];
    swprintf_s(buf, L"已加载 %u 项",
               static_cast<unsigned>(g_service.config().shortcuts.size()));
    g_appsStatus = buf;
  }
  family_shell::ui::RefreshAppsWindow();
}

const std::vector<family_shell::ShortcutEntry>& AppsVisibleList() {
  if (g_appsTab == kAppsTabFav) {
    return g_service.config().favorites;
  }
  return g_service.config().shortcuts;
}

bool IsFavoritePath(const std::wstring& path) {
  for (const auto& fav : g_service.config().favorites) {
    if (_wcsicmp(fav.path.c_str(), path.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

void ToggleFavorite(const family_shell::ShortcutEntry& sc) {
  auto& favs = g_service.config().favorites;
  for (auto it = favs.begin(); it != favs.end(); ++it) {
    if (_wcsicmp(it->path.c_str(), sc.path.c_str()) == 0) {
      favs.erase(it);
      SaveConfig();
      return;
    }
  }
  favs.push_back(sc);
  SaveConfig();
}


void ShowAppsWindow() {
  family_shell::ui::ShowAppsWindow();
  g_apps = family_shell::ui::GetAppsWindowHwnd();
}

void InstallAppsWindowBridge() {
  family_shell::ui::AppsWindowCallbacks cb = {};
  cb.on_prepare_show = []() {
    const size_t before = g_service.config().shortcuts.size();
    family_shell::FilterToApplicationShortcuts(&g_service.config().shortcuts);
    family_shell::DeduplicateShortcuts(&g_service.config().shortcuts);
    if (g_service.config().shortcuts.size() != before) {
      SaveConfig();
      ClearIconCache();
    }
    if (g_appsTab == kAppsTabAll && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    }
  };
  cb.get_tab = []() { return g_appsTab; };
  cb.set_tab = [](int tab) {
    if (tab != kAppsTabFav && tab != kAppsTabAll) {
      return;
    }
    if (g_appsTab == tab) {
      return;
    }
    g_appsTab = tab;
    if (g_appsTab == kAppsTabAll && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    } else if (g_appsTab == kAppsTabFav) {
      g_appsStatus.clear();
    }
  };
  cb.is_loading = []() { return g_appsScanLoading; };
  cb.get_status = [](std::wstring* out) {
    if (out) {
      *out = g_appsStatus;
    }
  };
  cb.item_count = []() { return AppsVisibleList().size(); };
  cb.item_at = [](size_t index, std::wstring* title, std::wstring* path) -> bool {
    const auto& items = AppsVisibleList();
    if (index >= items.size()) {
      return false;
    }
    if (title) {
      *title = items[index].title;
    }
    if (path) {
      *path = items[index].path;
    }
    return true;
  };
  cb.icon_for_path = [](const std::wstring& path, int size) -> HICON {
    return IconForPath(path, size);
  };
  cb.on_load = []() { StartAppsScan(); };
  cb.on_launch = [](const std::wstring& path) {
    for (const auto& sc : AppsVisibleList()) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        LaunchShortcut(sc);
        return;
      }
    }
    family_shell::ShortcutEntry sc;
    sc.path = path;
    LaunchShortcut(sc);
  };
  cb.on_toggle_favorite = [](const std::wstring& path) {
    for (const auto& sc : AppsVisibleList()) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleFavorite(sc);
        return;
      }
    }
    for (const auto& sc : g_service.config().shortcuts) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleFavorite(sc);
        return;
      }
    }
  };
  cb.is_favorite = [](const std::wstring& path) { return IsFavoritePath(path); };
  cb.on_hide = []() {
    if (g_appsScanLoading) {
      InvalidateAppsScan();
    }
  };
  family_shell::ui::SetAppsWindowCallbacks(cb);
}

void DestroyTaskStrip() {
  family_shell::ui::HideTaskStrip();
  g_taskStrip = nullptr;
}

void EnsureTaskStrip(HINSTANCE hi) {
  (void)hi;
  if (g_mainThreadId != 0 && GetCurrentThreadId() != g_mainThreadId) {
    return;
  }
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  if (g_stripH < 24) {
    g_stripH = MeasureSystemTaskbarHeight();
  }
  family_shell::ui::TaskStripCallbacks cb = {};
  cb.on_apps = []() {
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_SHOW_APPS, 0, 0);
    } else {
      ShowAppsWindow();
    }
  };
  cb.on_settings = []() { ShowSettings(DialogOwner()); };
  cb.on_terminal = []() {
    // Prefer Windows Terminal; fall back to cmd. Start in user profile.
    wchar_t home[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    const wchar_t* cwd = (n > 0 && n < MAX_PATH) ? home : nullptr;
    HINSTANCE wt = NULL;
    if (cwd) {
      wchar_t args[MAX_PATH + 16];
      swprintf_s(args, L"-d \"%s\"", home);
      wt = ShellExecuteW(nullptr, L"open", L"wt.exe", args, cwd, SW_SHOWNORMAL);
    } else {
      wt = ShellExecuteW(nullptr, L"open", L"wt.exe", nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (reinterpret_cast<INT_PTR>(wt) <= 32) {
      ShellExecuteW(nullptr, L"open", L"cmd.exe", nullptr, cwd, SW_SHOWNORMAL);
    }
  };
  cb.on_explorer = []() {
    ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
  };
  cb.on_task_manager = []() {
    ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
  };
  cb.on_system_settings = []() {
    ShellExecuteW(nullptr, L"open", L"ms-settings:", nullptr, nullptr, SW_SHOWNORMAL);
  };
  family_shell::ui::ShowTaskStrip(sx, sy, g_stripH, cb);
  g_taskStrip = family_shell::ui::GetTaskStripHwnd();
}

void ApplyShellUi() {
  if (g_mainThreadId != 0 && GetCurrentThreadId() != g_mainThreadId) {
    if (g_host && IsWindow(g_host)) {
      SendMessageW(g_host, WM_APPLY_SHELL_UI, 0, 0);
    }
    return;
  }

  HINSTANCE hi = GetModuleHandleW(nullptr);
  const bool custom = (g_service.config().taskbarMode == "custom");

  // Keep config + system taskbar in sync with the selected mode.
  g_service.config().hideTaskbar = custom;

  if (custom) {
    // Measure while the system tray is still visible, then hide it and show ours.
    if (!(g_taskStrip && IsWindow(g_taskStrip)) && !family_shell::ui::IsTaskStripVisible()) {
      g_stripH = MeasureSystemTaskbarHeight();
    }
    g_service.desktop().hideTaskbar(true);
    EnsureTaskStrip(hi);
  } else {
    DestroyTaskStrip();
    g_service.desktop().hideTaskbar(false);
  }

  if (family_shell::ui::IsAppsWindowVisible()) {
    family_shell::ui::RefreshAppsWindow();
  }
}

void InstallSettingsWindowBridge() {
  family_shell::ui::SettingsWindowCallbacks cb = {};
  cb.load_state = [](family_shell::ui::SettingsState* out) {
    if (!out) {
      return;
    }
    const auto& c = g_service.config();
    out->hide_icons = c.hideIcons;
    out->black_wallpaper = c.blackWallpaper;
    out->disable_desktop_context = c.disableDesktopContext;
    out->autostart = c.autostart;
    out->restore_on_exit = c.restoreOnExit;
    out->taskbar_custom = (c.taskbarMode == "custom");
  };
  cb.on_apply = [](const family_shell::ui::SettingsState& st) {
    auto& c = g_service.config();
    c.hideIcons = st.hide_icons;
    c.taskbarMode = st.taskbar_custom ? "custom" : "system";
    c.blackWallpaper = st.black_wallpaper;
    c.disableDesktopContext = st.disable_desktop_context;
    c.autostart = st.autostart;
    c.restoreOnExit = st.restore_on_exit;
    ApplyAndSave();
    AlertBox(SettingsOrDialogOwner(), L"已应用。", MB_OK | MB_ICONINFORMATION);
  };
  cb.on_restore_desktop = []() {
    std::wstring err;
    g_service.restoreSystemDesktop(&err);
    AlertBox(SettingsOrDialogOwner(), L"已恢复系统桌面。", MB_OK | MB_ICONINFORMATION);
  };
  cb.on_add_shortcut = []() { AddShortcut(SettingsOrDialogOwner()); };
  cb.on_exit_app = []() {
    if (AlertBox(SettingsOrDialogOwner(), L"确定退出 Family Shell？",
                 MB_OKCANCEL | MB_ICONWARNING) == IDOK) {
      family_shell::ui::CloseSettingsWindow();
      if (g_host && IsWindow(g_host)) {
        PostMessageW(g_host, WM_CLOSE, 0, 0);
      }
    }
  };
  cb.on_closed = []() { g_settingsUnlocked = false; };
  family_shell::ui::SetSettingsWindowCallbacks(cb);
}

void ShowSettings(HWND owner) {
  if (!RequireAuth(owner, L"解锁设置")) {
    return;
  }
  g_settingsUnlocked = true;
  DialogSession session;
  family_shell::ui::ShowSettingsWindow();
}

void SetupTray(HWND hwnd) {
  ZeroMemory(&g_tray, sizeof(g_tray));
  g_tray.cbSize = sizeof(g_tray);
  g_tray.hWnd = hwnd;
  g_tray.uID = kTrayId;
  g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  g_tray.uCallbackMessage = WM_TRAY;
  g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(g_tray.szTip, L"Family Shell");
  Shell_NotifyIconW(NIM_ADD, &g_tray);
}

void RemoveTray() {
  Shell_NotifyIconW(NIM_DELETE, &g_tray);
}

void ShowTrayMenu(HWND hwnd) {
  if (g_authPromptOpen || g_dialogOpen > 0 || family_shell::ui::IsShellPopupMenuOpen()) {
    return;
  }
  POINT pt;
  GetCursorPos(&pt);
  std::vector<family_shell::ui::ShellPopupItem> items;
  items.push_back({L"打开应用入口", [hwnd] { PostMessageW(hwnd, WM_SHOW_APPS, 0, 0); }});
  items.push_back({L"打开设置", [hwnd] { ShowSettings(hwnd); }});
  items.push_back({L"", {}, true});
  items.push_back({L"恢复系统桌面", [hwnd] {
                     if (RequireAuth(hwnd, L"恢复系统桌面")) {
                       std::wstring err;
                       g_service.restoreSystemDesktop(&err);
                     }
                   }});
  items.push_back({L"退出程序", [hwnd] {
                     if (RequireAuth(hwnd, L"退出程序")) {
                       DestroyWindow(hwnd);
                     }
                   }});
  family_shell::ui::ShowShellPopupMenu(hwnd, pt, std::move(items),
                                       family_shell::ui::ShellPopupAlign::BottomLeft);
}


LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE:
      SetTimer(hwnd, kTimerShellUi, 2000, nullptr);
      return 0;
    case WM_TIMER:
      if (wParam == kTimerShellUi) {
        ApplyShellUi();
      }
      return 0;
    case WM_APPLY_SHELL_UI:
      ApplyShellUi();
      return 0;
    case WM_SHOW_APPS:
      ShowAppsWindow();
      return 0;
    case WM_APPS_SCAN_DONE:
      HandleAppsScanDone(static_cast<unsigned>(wParam),
                         reinterpret_cast<std::vector<family_shell::ShortcutEntry>*>(lParam));
      return 0;
    case WM_TRAY:
      if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
        ShowTrayMenu(hwnd);
      } else if (lParam == WM_LBUTTONDBLCLK) {
        PostMessageW(hwnd, WM_SHOW_APPS, 0, 0);
      }
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd, kTimerShellUi);
      RemoveTray();
      DestroyTaskStrip();
      family_shell::ui::DestroyAppsWindow();
      g_apps = nullptr;
      if (g_dialogOwner && IsWindow(g_dialogOwner)) {
        DestroyWindow(g_dialogOwner);
        g_dialogOwner = nullptr;
      }
      {
        std::wstring err;
        g_service.shutdown(&err);
      }
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace


int APIENTRY wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int) {
  g_mainThreadId = GetCurrentThreadId();
  using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
  auto pSetDpiCtx = reinterpret_cast<SetDpiCtxFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
  if (!pSetDpiCtx || !pSetDpiCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
    SetProcessDPIAware();
  }

  family_shell::ui::InitAuraRuntime();
  {
    MessageLoop message_loop(MessageLoop::TYPE_UI);

    HRESULT ole_hr = OleInitialize(nullptr);
    (void)ole_hr;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);
    DialogOwner();

    std::wstring err;
    g_stripH = MeasureSystemTaskbarHeight();
    g_service.initialize(&err);
    EnsurePasswordSet();

    WNDCLASSW hostWc = {};
    hostWc.lpfnWndProc = HostProc;
    hostWc.hInstance = hi;
    hostWc.lpszClassName = L"FamilyShellHost";
    RegisterClassW(&hostWc);
    HWND host = CreateWindowExW(0, L"FamilyShellHost", L"Family Shell Host", WS_OVERLAPPED, 0, 0, 0,
                                0, nullptr, nullptr, hi, nullptr);
    g_host = host;
    SetupTray(host);

    InstallAppsWindowBridge();
    InstallSettingsWindowBridge();

    ApplyShellUi();
    StartAppsScan();

    MessageLoopForUI::current()->Run(nullptr);

    family_shell::ui::DestroyAppsWindow();
    g_apps = nullptr;
    DestroyTaskStrip();
    if (SUCCEEDED(ole_hr)) {
      OleUninitialize();
    }
  }
  family_shell::ui::ShutdownAuraRuntime();
  return 0;
}
