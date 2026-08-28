#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <wtsapi32.h>

#pragma comment(lib, "Wtsapi32.lib")

#include "family_shell/desktop_shell_service.h"
#include "family_shell/start_menu_enumerator.h"
#include "ui/task_strip.h"
#include "ui/crash_reporting.h"
#include "ui/process_bootstrap.h"
#include "ui/apps_window.h"
#include "ui/add_app_dialog.h"
#include "ui/alert_box.h"
#include "ui/app_toast.h"
#include "ui/password_prompt.h"
#include "ui/settings_window.h"
#include "ui/shell_popup_menu.h"
#include "ui/app_usage_window.h"
#include "ui/usage_overlay.h"
#include "ui/launch_overlay.h"
#include "ui/window_switcher.h"
#include "ui/volume_popup.h"
#include "ui/calendar_popup.h"
#include "ui/display_sync.h"
#include "ui/show_desktop.h"
#include "ui/wifi_control.h"
#include "family_shell/usage_control.h"
#include "message_framework/message_loop.h"
#include "resource.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <functional>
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
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "ole32.lib")

#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_APPLY_SHELL_UI = WM_APP + 2;
constexpr UINT WM_APPS_SCAN_DONE = WM_APP + 3;
constexpr UINT WM_SHOW_APPS = WM_APP + 4;
constexpr UINT WM_PIN_ACTIVATE = WM_APP + 5;
constexpr UINT WM_PIN_TOGGLE = WM_APP + 6;
constexpr UINT WM_APPLY_SETTINGS = WM_APP + 7;
constexpr UINT WM_UI_RESUME = WM_APP + 8;
constexpr UINT WM_UI_DISPLAY_CHANGED = WM_APP + 9;
constexpr UINT WM_TRAY_EXIT = WM_APP + 10;
constexpr UINT WM_TRAY_APP_USAGE = WM_APP + 11;
constexpr UINT WM_TRAY_RESTORE_DESKTOP = WM_APP + 12;
constexpr UINT_PTR kTimerShellUi = 3;
constexpr UINT_PTR kTimerUsage = 4;
constexpr UINT_PTR kTimerDisplaySync = 5;
constexpr int kTrayId = 1;
constexpr int kAppsTabFav = 0;
constexpr int kAppsTabSystem = 1;
constexpr int kAppsTabCustom = 2;
int g_stripH = 48;
RECT g_pendingPinAnchor = {};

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

HICON LoadAppIcon(int size) {
  const HINSTANCE hi = GetModuleHandleW(nullptr);
  const int cx = size > 0 ? size : GetSystemMetrics(SM_CXICON);
  const int cy = size > 0 ? size : GetSystemMetrics(SM_CYICON);
  return static_cast<HICON>(
      LoadImageW(hi, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
}


family_shell::DesktopShellService g_service;
NOTIFYICONDATAW g_tray = {};
HWND g_host = nullptr;
HWND g_apps = nullptr;
HWND g_taskStrip = nullptr;
bool g_display_sync_scheduled = false;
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
void RecoverShellUi(bool defer_wifi);
void RecoverUiAfterWake();
void ShowSettings(HWND owner);
void ShowAppUsage(HWND owner);
void ConfirmExitApp();
void ConfirmRestoreDesktop();
void TickUsageControl();
std::wstring RequestUsageExtra(const std::string& app_id, int bonus_minutes,
                               const std::wstring& password);
void ClearIconCache();
void InvalidateAppsScan();
void ApplyScannedShortcuts(const std::vector<family_shell::ShortcutEntry>& scanned);
void StartAppsScan();
void HandleAppsScanDone(unsigned gen, std::vector<family_shell::ShortcutEntry>* items);
bool IsFavoritePath(const std::wstring& path);
void ToggleFavorite(const family_shell::ShortcutEntry& sc);
bool IsTaskbarPinnedPath(const std::wstring& path);
void ToggleTaskbarPin(family_shell::ShortcutEntry sc);
void ActivateOrLaunch(const family_shell::ShortcutEntry& sc, HWND strip,
                      const RECT& anchor, bool center_picker = false);
bool LaunchPath(const std::wstring& path);
HICON IconForPath(const std::wstring& path, int size);
void TipToast(const wchar_t* text, family_shell::ui::AppToastKind kind);

std::wstring AppDisplayLabel(const std::wstring& title, const std::wstring& path) {
  if (!title.empty()) {
    return title;
  }
  if (path.empty()) {
    return L"该应用";
  }
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash + 1 < path.size()) {
    return path.substr(slash + 1);
  }
  return path;
}

std::wstring UsageAppDisplayNameQuery(const std::string& app_id) {
  if (app_id.empty()) {
    return L"该应用";
  }
  const auto& cfg = g_service.config();
  auto match = [](const std::vector<family_shell::ShortcutEntry>& list,
                  const std::string& id) -> std::wstring {
    for (const auto& sc : list) {
      if (family_shell::NormalizeUsageAppId(sc.path) == id && !sc.title.empty()) {
        return sc.title;
      }
    }
    return L"";
  };
  std::wstring name = match(cfg.favorites, app_id);
  if (name.empty()) {
    name = match(cfg.customApps, app_id);
  }
  if (name.empty()) {
    name = match(cfg.shortcuts, app_id);
  }
  if (name.empty()) {
    name = family_shell::UsageDisplayNameForAppId(cfg.usage, app_id);
  }
  return name.empty() ? L"该应用" : name;
}

bool UsageAllowsLaunch(const family_shell::ShortcutEntry& sc) {
  const std::string app_id = family_shell::NormalizeUsageAppId(sc.path);
  if (app_id.empty()) {
    return true;
  }
  const auto reason = family_shell::GetUsageBlockReason(
      g_service.config().usage, app_id, family_shell::LocalMinutesNow(),
      family_shell::LocalDayString());
  const std::wstring who = AppDisplayLabel(sc.title, sc.path);
  wchar_t buf[512] = {};
  if (reason == family_shell::kUsageBlockOutsideWindow) {
    swprintf_s(buf, L"「%s」当前不在可用时段，可在蒙版上申请临时开放。", who.c_str());
    family_shell::ui::ShowAppToastScreenCenter(buf, family_shell::ui::AppToastKind::Danger);
    return false;
  }
  if (reason == family_shell::kUsageBlockQuotaExhausted) {
    swprintf_s(buf, L"「%s」今日可用时长已用完，可在蒙版上申请临时加时。", who.c_str());
    family_shell::ui::ShowAppToastScreenCenter(buf, family_shell::ui::AppToastKind::Danger);
    return false;
  }
  return true;
}

bool IsPathUsageBlockedQuery(const std::wstring& path) {
  return family_shell::IsUsageBlockedForPath(g_service.config().usage, path);
}

void ColdLaunchWithOverlay(const family_shell::ShortcutEntry& sc, const RECT& anchor) {
  if (!UsageAllowsLaunch(sc)) {
    return;
  }
  if (!LaunchPath(sc.path)) {
    TipToast(L"无法启动该应用", family_shell::ui::AppToastKind::Danger);
    return;
  }
  family_shell::ui::ShowLaunchOverlay(sc.path, sc.title, IconForPath(sc.path, 64), anchor);
}

void HandlePinActivate(size_t index);
void HandlePinToggle(size_t index);
void HandlePinReorder(size_t from, size_t to);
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
  // MxUI Dialog centers on owner. A 0x0 CW_USEDEFAULT hwnd lands near the
  // origin and clamps the modal to the work-area top-left — put a 1x1 anchor
  // at the primary work-area center instead.
  POINT pt = {0, 0};
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  int x = 0;
  int y = 0;
  if (mon && GetMonitorInfoW(mon, &mi)) {
    x = (mi.rcWork.left + mi.rcWork.right) / 2;
    y = (mi.rcWork.top + mi.rcWork.bottom) / 2;
  }
  g_dialogOwner = CreateWindowExW(
      WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"FamilyShellDialogOwner",
      L"Family Shell", WS_POPUP, x, y, 1, 1, nullptr, nullptr,
      GetModuleHandleW(nullptr), nullptr);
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

void TipToast(const wchar_t* text, family_shell::ui::AppToastKind kind) {
  family_shell::ui::ShowAppToast(text, kind);
}

bool PromptPassword(HWND owner, const wchar_t* title,
                    const std::function<bool(const std::wstring&)>& verify) {
  if (g_authPromptOpen) {
    return false;
  }
  g_authPromptOpen = true;
  DialogSession session;
  const HWND dlg = owner ? owner : SettingsOrDialogOwner();
  const bool ok = family_shell::ui::ShowPasswordPrompt(dlg, title, verify);
  g_authPromptOpen = false;
  return ok;
}

bool RequireAuth(HWND owner, const wchar_t* title) {
  const HWND dlg = owner ? owner : SettingsOrDialogOwner();
  if (!g_service.auth().hasPassword(g_service.config())) {
    TipToast(L"请先设置管理密码。", family_shell::ui::AppToastKind::Danger);
    return false;
  }
  return PromptPassword(dlg, title, [](const std::wstring& pwd) {
    return g_service.auth().verify(g_service.config(), pwd);
  });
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
  if (!UsageAllowsLaunch(sc)) {
    return;
  }
  if (!LaunchPath(sc.path)) {
    TipToast(L"无法启动该应用（商店应用请用包激活）",
             family_shell::ui::AppToastKind::Danger);
  }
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

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
  return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

bool ContainsIgnoreCase(const std::wstring& hay, const wchar_t* needle) {
  if (!needle || !needle[0] || hay.empty()) {
    return false;
  }
  std::wstring h = hay;
  std::wstring n = needle;
  for (size_t i = 0; i < h.size(); ++i) {
    h[i] = static_cast<wchar_t>(towlower(h[i]));
  }
  for (size_t i = 0; i < n.size(); ++i) {
    n[i] = static_cast<wchar_t>(towlower(n[i]));
  }
  return h.find(n) != std::wstring::npos;
}

bool IsWindowsAppsPath(const std::wstring& path) {
  return ContainsIgnoreCase(path, L"\\windowsapps\\");
}

std::wstring ParentDir(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  if (slash == std::wstring::npos) {
    return std::wstring();
  }
  return path.substr(0, slash);
}

// PackageFullName → PackageFamilyName (Name_PublisherId).
std::wstring PackageFamilyFromFullName(const std::wstring& full) {
  const size_t dd = full.find(L"__");
  if (dd == std::wstring::npos || dd + 2 >= full.size()) {
    return std::wstring();
  }
  const std::wstring publisher = full.substr(dd + 2);
  std::wstring left = full.substr(0, dd);
  const size_t arch = left.find_last_of(L'_');
  if (arch == std::wstring::npos) {
    return std::wstring();
  }
  left = left.substr(0, arch);
  const size_t ver = left.find_last_of(L'_');
  if (ver == std::wstring::npos) {
    return std::wstring();
  }
  left = left.substr(0, ver);
  if (left.empty() || publisher.empty()) {
    return std::wstring();
  }
  return left + L"_" + publisher;
}

bool PackageRootAndRelExe(const std::wstring& path, std::wstring* root,
                          std::wstring* rel_exe) {
  if (!root || !rel_exe) {
    return false;
  }
  std::wstring lower = path;
  for (size_t i = 0; i < lower.size(); ++i) {
    lower[i] = static_cast<wchar_t>(towlower(lower[i]));
  }
  const std::wstring marker = L"\\windowsapps\\";
  const size_t pos = lower.find(marker);
  if (pos == std::wstring::npos) {
    return false;
  }
  const size_t name_start = pos + marker.size();
  const size_t name_end = path.find_first_of(L"\\/", name_start);
  if (name_end == std::wstring::npos || name_end <= name_start) {
    return false;
  }
  *root = path.substr(0, name_end);
  if (name_end + 1 >= path.size()) {
    return false;
  }
  *rel_exe = path.substr(name_end + 1);
  for (size_t i = 0; i < rel_exe->size(); ++i) {
    if ((*rel_exe)[i] == L'/') {
      (*rel_exe)[i] = L'\\';
    }
  }
  return true;
}

bool ReadTextFileLimited(const std::wstring& path, std::string* out, size_t max_bytes) {
  if (!out) {
    return false;
  }
  out->clear();
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return false;
  }
  LARGE_INTEGER sz = {};
  if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0) {
    CloseHandle(h);
    return false;
  }
  const size_t n = static_cast<size_t>(
      (std::min)(sz.QuadPart, static_cast<LONGLONG>(max_bytes)));
  out->resize(n);
  DWORD read = 0;
  const BOOL ok = ReadFile(h, &(*out)[0], static_cast<DWORD>(n), &read, nullptr);
  CloseHandle(h);
  if (!ok || read == 0) {
    out->clear();
    return false;
  }
  out->resize(read);
  return true;
}

bool FindAppIdInManifest(const std::wstring& manifest_path,
                         const std::wstring& rel_exe, std::wstring* app_id) {
  if (!app_id) {
    return false;
  }
  app_id->clear();
  std::string utf8;
  if (!ReadTextFileLimited(manifest_path, &utf8, 2 * 1024 * 1024)) {
    return false;
  }
  // Prefer Application entries whose Executable matches |rel_exe|.
  std::wstring want = rel_exe;
  for (size_t i = 0; i < want.size(); ++i) {
    if (want[i] == L'/') {
      want[i] = L'\\';
    }
  }
  size_t search = 0;
  while (search < utf8.size()) {
    const size_t app_tag = utf8.find("<Application ", search);
    if (app_tag == std::string::npos) {
      break;
    }
    const size_t tag_end = utf8.find('>', app_tag);
    if (tag_end == std::string::npos) {
      break;
    }
    const std::string tag = utf8.substr(app_tag, tag_end - app_tag);
    const size_t id_key = tag.find("Id=\"");
    const size_t exe_key = tag.find("Executable=\"");
    if (id_key != std::string::npos && exe_key != std::string::npos) {
      const size_t id_start = id_key + 4;
      const size_t id_end = tag.find('"', id_start);
      const size_t exe_start = exe_key + 12;
      const size_t exe_end = tag.find('"', exe_start);
      if (id_end != std::string::npos && exe_end != std::string::npos) {
        std::string id8 = tag.substr(id_start, id_end - id_start);
        std::string exe8 = tag.substr(exe_start, exe_end - exe_start);
        for (size_t i = 0; i < exe8.size(); ++i) {
          if (exe8[i] == '/') {
            exe8[i] = '\\';
          }
        }
        std::wstring exe_w(exe8.begin(), exe8.end());
        std::wstring id_w(id8.begin(), id8.end());
        if (EqualsIgnoreCase(exe_w, want) && !id_w.empty()) {
          *app_id = id_w;
          return true;
        }
        if (app_id->empty() && !id_w.empty()) {
          *app_id = id_w;  // fallback: first Application Id
        }
      }
    }
    search = tag_end + 1;
  }
  return !app_id->empty();
}

bool TryAumidFromShellItem(const std::wstring& path, std::wstring* aumid) {
  if (!aumid) {
    return false;
  }
  aumid->clear();
  IShellItem2* item = nullptr;
  if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
      !item) {
    return false;
  }
  PROPVARIANT pv;
  PropVariantInit(&pv);
  const HRESULT hr = item->GetProperty(PKEY_AppUserModel_ID, &pv);
  item->Release();
  if (FAILED(hr) || pv.vt != VT_LPWSTR || !pv.pwszVal || !pv.pwszVal[0]) {
    PropVariantClear(&pv);
    return false;
  }
  *aumid = pv.pwszVal;
  PropVariantClear(&pv);
  return true;
}

bool ResolveAumidForPath(const std::wstring& path, std::wstring* aumid) {
  if (!aumid || path.empty()) {
    return false;
  }
  if (TryAumidFromShellItem(path, aumid)) {
    return true;
  }
  std::wstring root;
  std::wstring rel;
  if (!PackageRootAndRelExe(path, &root, &rel)) {
    return false;
  }
  const size_t slash = root.find_last_of(L"\\/");
  if (slash == std::wstring::npos) {
    return false;
  }
  const std::wstring full_name = root.substr(slash + 1);
  const std::wstring family = PackageFamilyFromFullName(full_name);
  if (family.empty()) {
    return false;
  }
  std::wstring app_id;
  const std::wstring manifest = root + L"\\AppxManifest.xml";
  if (!FindAppIdInManifest(manifest, rel, &app_id) || app_id.empty()) {
    app_id = L"App";
  }
  *aumid = family + L"!" + app_id;
  return true;
}

bool LaunchByAumid(const std::wstring& aumid) {
  if (aumid.empty()) {
    return false;
  }
  const std::wstring shell_path = L"shell:AppsFolder\\" + aumid;
  SHELLEXECUTEINFOW sei = {};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_FLAG_NO_UI;
  sei.lpVerb = L"open";
  sei.lpFile = shell_path.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (ShellExecuteExW(&sei)) {
    return true;
  }

  IApplicationActivationManager* aam = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&aam));
  if (FAILED(hr) || !aam) {
    return false;
  }
  DWORD pid = 0;
  hr = aam->ActivateApplication(aumid.c_str(), nullptr, AO_NONE, &pid);
  aam->Release();
  return SUCCEEDED(hr);
}

// Launch desktop exe or WindowsApps packaged app. Returns false on failure.
bool LaunchPath(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }

  if (IsWindowsAppsPath(path)) {
    std::wstring aumid;
    if (ResolveAumidForPath(path, &aumid) && LaunchByAumid(aumid)) {
      return true;
    }
  }

  SHELLEXECUTEINFOW sei = {};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"open";
  sei.lpFile = path.c_str();
  const std::wstring dir = ParentDir(path);
  if (!dir.empty()) {
    sei.lpDirectory = dir.c_str();
  }
  sei.nShow = SW_SHOWNORMAL;
  if (ShellExecuteExW(&sei)) {
    if (sei.hProcess) {
      CloseHandle(sei.hProcess);
    }
    return true;
  }

  std::wstring aumid;
  if (ResolveAumidForPath(path, &aumid) && LaunchByAumid(aumid)) {
    return true;
  }
  return false;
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
  if (g_appsTab == kAppsTabCustom) {
    return g_service.config().customApps;
  }
  return g_service.config().shortcuts;
}

void RemovePathFromList(std::vector<family_shell::ShortcutEntry>* list,
                        const std::wstring& path) {
  if (!list) {
    return;
  }
  for (auto it = list->begin(); it != list->end();) {
    if (_wcsicmp(it->path.c_str(), path.c_str()) == 0) {
      it = list->erase(it);
    } else {
      ++it;
    }
  }
}

void EnsureFavorite(const family_shell::ShortcutEntry& sc, bool want) {
  auto& favs = g_service.config().favorites;
  const bool has = IsFavoritePath(sc.path);
  if (want && !has) {
    favs.push_back(sc);
  } else if (!want && has) {
    RemovePathFromList(&favs, sc.path);
  }
}

void SyncPathInList(std::vector<family_shell::ShortcutEntry>* list,
                    const std::wstring& old_path,
                    const family_shell::ShortcutEntry& neu) {
  if (!list) {
    return;
  }
  for (auto& e : *list) {
    if (_wcsicmp(e.path.c_str(), old_path.c_str()) == 0) {
      e = neu;
    }
  }
}

void AddCustomAppFromDialog() {
  DialogSession session;
  family_shell::ui::AddAppDialogInput in;
  family_shell::ui::AddAppDialogResult out;
  HWND owner = family_shell::ui::GetAppsWindowHwnd();
  if (!owner) {
    owner = DialogOwner();
  }
  if (!family_shell::ui::ShowAddAppDialog(owner, in, &out)) {
    return;
  }
  auto& customs = g_service.config().customApps;
  for (const auto& e : customs) {
    if (_wcsicmp(e.path.c_str(), out.path.c_str()) == 0) {
      TipToast(L"该应用已在自定义列表中", family_shell::ui::AppToastKind::Danger);
      return;
    }
  }
  family_shell::ShortcutEntry sc;
  sc.title = out.title;
  sc.path = out.path;
  customs.push_back(sc);
  EnsureFavorite(sc, out.add_favorite);
  SaveConfig();
  ClearIconCache();
  family_shell::ui::RefreshAppsWindow();
  TipToast(L"已添加应用", family_shell::ui::AppToastKind::Info);
}

void EditCustomAppFromDialog(const std::wstring& path) {
  auto& customs = g_service.config().customApps;
  size_t idx = customs.size();
  for (size_t i = 0; i < customs.size(); ++i) {
    if (_wcsicmp(customs[i].path.c_str(), path.c_str()) == 0) {
      idx = i;
      break;
    }
  }
  if (idx >= customs.size()) {
    return;
  }
  DialogSession session;
  family_shell::ui::AddAppDialogInput in;
  in.editing = true;
  in.title = customs[idx].title;
  in.path = customs[idx].path;
  in.add_favorite = IsFavoritePath(customs[idx].path);
  family_shell::ui::AddAppDialogResult out;
  HWND owner = family_shell::ui::GetAppsWindowHwnd();
  if (!owner) {
    owner = DialogOwner();
  }
  if (!family_shell::ui::ShowAddAppDialog(owner, in, &out)) {
    return;
  }
  for (size_t i = 0; i < customs.size(); ++i) {
    if (i == idx) {
      continue;
    }
    if (_wcsicmp(customs[i].path.c_str(), out.path.c_str()) == 0) {
      TipToast(L"该路径已被其他自定义应用使用", family_shell::ui::AppToastKind::Danger);
      return;
    }
  }
  const std::wstring old_path = customs[idx].path;
  family_shell::ShortcutEntry neu;
  neu.title = out.title;
  neu.path = out.path;
  customs[idx] = neu;
  if (_wcsicmp(old_path.c_str(), neu.path.c_str()) != 0) {
    SyncPathInList(&g_service.config().favorites, old_path, neu);
    SyncPathInList(&g_service.config().taskbarPins, old_path, neu);
    family_shell::ui::RefreshTaskStrip();
  }
  EnsureFavorite(neu, out.add_favorite);
  SaveConfig();
  ClearIconCache();
  family_shell::ui::RefreshAppsWindow();
  TipToast(L"已保存修改", family_shell::ui::AppToastKind::Info);
}

void RemoveCustomApp(const std::wstring& path) {
  RemovePathFromList(&g_service.config().customApps, path);
  RemovePathFromList(&g_service.config().favorites, path);
  RemovePathFromList(&g_service.config().taskbarPins, path);
  SaveConfig();
  ClearIconCache();
  family_shell::ui::RefreshTaskStrip();
  family_shell::ui::RefreshAppsWindow();
  TipToast(L"已删除自定义应用", family_shell::ui::AppToastKind::Info);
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

constexpr size_t kMaxTaskbarPins = 12;

bool IsTaskbarPinnedPath(const std::wstring& path) {
  for (const auto& pin : g_service.config().taskbarPins) {
    if (_wcsicmp(pin.path.c_str(), path.c_str()) == 0) {
      return true;
    }
  }
  const std::string id = family_shell::NormalizeUsageAppId(path);
  if (id.empty()) {
    return false;
  }
  for (const auto& pin : g_service.config().taskbarPins) {
    if (family_shell::NormalizeUsageAppId(pin.path) == id) {
      return true;
    }
  }
  return false;
}

void ToggleTaskbarPin(family_shell::ShortcutEntry sc) {
  auto& pins = g_service.config().taskbarPins;
  for (auto it = pins.begin(); it != pins.end(); ++it) {
    if (_wcsicmp(it->path.c_str(), sc.path.c_str()) == 0) {
      pins.erase(it);
      SaveConfig();
      family_shell::ui::RefreshTaskStrip();
      TipToast(L"已从任务栏取消固定", family_shell::ui::AppToastKind::Info);
      return;
    }
  }
  const std::string new_id = family_shell::NormalizeUsageAppId(sc.path);
  if (!new_id.empty()) {
    for (auto it = pins.begin(); it != pins.end(); ++it) {
      if (family_shell::NormalizeUsageAppId(it->path) == new_id) {
        pins.erase(it);
        SaveConfig();
        family_shell::ui::RefreshTaskStrip();
        TipToast(L"已从任务栏取消固定", family_shell::ui::AppToastKind::Info);
        return;
      }
    }
  }
  if (pins.size() >= kMaxTaskbarPins) {
    TipToast(L"任务栏固定已达上限（12）", family_shell::ui::AppToastKind::Danger);
    return;
  }
  pins.push_back(std::move(sc));
  SaveConfig();
  family_shell::ui::RefreshTaskStrip();
  TipToast(L"已添加到任务栏", family_shell::ui::AppToastKind::Info);
}

void HandlePinActivate(size_t index) {
  const auto& pins = g_service.config().taskbarPins;
  if (index >= pins.size()) {
    return;
  }
  // Copy: ShellExecute may pump messages that refresh strip / config.
  const family_shell::ShortcutEntry sc = pins[index];
  ActivateOrLaunch(sc, family_shell::ui::GetTaskStripHwnd(), g_pendingPinAnchor);
}

void HandlePinToggle(size_t index) {
  const auto& pins = g_service.config().taskbarPins;
  if (index >= pins.size()) {
    return;
  }
  ToggleTaskbarPin(pins[index]);
}

void HandlePinReorder(size_t from, size_t to) {
  auto& pins = g_service.config().taskbarPins;
  if (from >= pins.size() || to >= pins.size() || from == to) {
    return;
  }
  family_shell::ShortcutEntry item = pins[from];
  pins.erase(pins.begin() + static_cast<std::ptrdiff_t>(from));
  pins.insert(pins.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
  SaveConfig();
  family_shell::ui::RefreshTaskStrip();
}

void ActivateOrLaunch(const family_shell::ShortcutEntry& sc, HWND strip,
                      const RECT& anchor, bool center_picker) {
  if (!UsageAllowsLaunch(sc)) {
    return;
  }
  const auto hwnds = family_shell::ui::EnumWindowsForAppPath(sc.path);
  if (hwnds.empty()) {
    ColdLaunchWithOverlay(sc, anchor);
    return;
  }
  if (hwnds.size() == 1) {
    family_shell::ui::ToggleAppWindowFromTaskbar(hwnds[0]);
    return;
  }
  const auto placement = center_picker
                             ? family_shell::ui::SwitcherPlacement::CenterOnScreen
                             : family_shell::ui::SwitcherPlacement::NearAnchor;
  family_shell::ui::ShowAppWindowPicker(strip, anchor, sc.path, placement);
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
    if (g_appsTab == kAppsTabSystem && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    }
  };
  cb.get_tab = []() { return g_appsTab; };
  cb.set_tab = [](int tab) {
    if (tab != kAppsTabFav && tab != kAppsTabSystem && tab != kAppsTabCustom) {
      return;
    }
    if (g_appsTab == tab) {
      return;
    }
    g_appsTab = tab;
    if (g_appsTab == kAppsTabSystem && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    } else if (g_appsTab == kAppsTabCustom) {
      wchar_t buf[64];
      swprintf_s(buf, L"自定义 %u 项",
                 static_cast<unsigned>(g_service.config().customApps.size()));
      g_appsStatus = buf;
    } else {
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
  cb.on_launch = [](const std::wstring& path, const RECT& anchor_screen) {
    family_shell::ShortcutEntry sc;
    for (const auto& item : AppsVisibleList()) {
      if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
        sc = item;
        break;
      }
    }
    if (sc.path.empty()) {
      sc.path = path;
    }
    family_shell::ui::HideAppsWindow();
    ActivateOrLaunch(sc, family_shell::ui::GetTaskStripHwnd(), anchor_screen, true);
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
  cb.on_toggle_taskbar_pin = [](const std::wstring& path) {
    for (const auto& sc : AppsVisibleList()) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleTaskbarPin(sc);
        return;
      }
    }
    for (const auto& sc : g_service.config().shortcuts) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleTaskbarPin(sc);
        return;
      }
    }
    for (const auto& sc : g_service.config().favorites) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleTaskbarPin(sc);
        return;
      }
    }
    family_shell::ShortcutEntry sc;
    sc.path = path;
    sc.title = path;
    ToggleTaskbarPin(sc);
  };
  cb.is_taskbar_pinned = [](const std::wstring& path) {
    return IsTaskbarPinnedPath(path);
  };
  cb.on_add_custom_app = []() { AddCustomAppFromDialog(); };
  cb.on_edit_custom_app = [](const std::wstring& path) {
    EditCustomAppFromDialog(path);
  };
  cb.on_remove_custom_app = [](const std::wstring& path) { RemoveCustomApp(path); };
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
  cb.on_app_usage = []() { ShowAppUsage(DialogOwner()); };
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
  cb.pin_count = []() { return g_service.config().taskbarPins.size(); };
  cb.pin_at = [](size_t index, std::wstring* title, std::wstring* path) -> bool {
    const auto& pins = g_service.config().taskbarPins;
    if (index >= pins.size()) {
      return false;
    }
    if (title) {
      *title = pins[index].title;
    }
    if (path) {
      *path = pins[index].path;
    }
    return true;
  };
  cb.icon_for_pin = [](const std::wstring& path, int size) -> HICON {
    return IconForPath(path, size);
  };
  cb.on_pin_activate = [](size_t index, const RECT& anchor_screen) {
    g_pendingPinAnchor = anchor_screen;
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_PIN_ACTIVATE, static_cast<WPARAM>(index), 0);
    } else {
      HandlePinActivate(index);
    }
  };
  cb.on_pin_toggle = [](size_t index) {
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_PIN_TOGGLE, static_cast<WPARAM>(index), 0);
    } else {
      HandlePinToggle(index);
    }
  };
  cb.on_pin_reorder = [](size_t from, size_t to) {
    HandlePinReorder(from, to);
  };
  cb.on_running_app_activate = [](const std::wstring& path, const std::wstring& title,
                                  const RECT& anchor_screen) {
    family_shell::ShortcutEntry sc;
    sc.path = path;
    sc.title = title;
    g_pendingPinAnchor = anchor_screen;
    ActivateOrLaunch(sc, family_shell::ui::GetTaskStripHwnd(), anchor_screen);
  };
  cb.on_running_app_toggle_pin = [](const std::wstring& path, const std::wstring& title) {
    family_shell::ShortcutEntry sc;
    sc.path = path;
    sc.title = title;
    ToggleTaskbarPin(sc);
  };
  family_shell::ui::SetTaskbarShowRunningApps(g_service.config().taskbarShowRunningApps);
  family_shell::ui::ShowTaskStrip(g_stripH, cb);
  family_shell::ui::SetTaskbarTrayConfig(g_service.config().taskbarTray);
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

void RecoverShellUi(bool defer_wifi) {
  if (defer_wifi) {
    family_shell::ui::DeferWifiQueryAfterResume();
  }
  family_shell::ui::HideVolumePopup();
  family_shell::ui::HideCalendarPopup();
  family_shell::ui::HideWindowSwitcher();
  g_service.desktop().reapplyTaskbarHidden();
  ApplyShellUi();
  family_shell::ui::RecoverTaskStripsAfterWake();
  if (family_shell::ui::IsAppsWindowVisible()) {
    HWND apps = family_shell::ui::GetAppsWindowHwnd();
    family_shell::ui::RefreshAppsWindow();
    if (apps && IsWindow(apps)) {
      ShowWindow(apps, SW_SHOWNOACTIVATE);
      SetWindowPos(apps, HWND_TOP, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
      PostMessageW(apps, WM_DISPLAYCHANGE, 0, 0);
    }
  }
}

void RecoverUiAfterWake() {
  RecoverShellUi(true);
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
    out->taskbar_show_running_apps = c.taskbarShowRunningApps;
    out->taskbar_tray = c.taskbarTray;
  };
  cb.on_apply = [](const family_shell::ui::SettingsState& st) {
    auto& c = g_service.config();
    c.hideIcons = st.hide_icons;
    c.taskbarMode = st.taskbar_custom ? "custom" : "system";
    c.blackWallpaper = st.black_wallpaper;
    c.disableDesktopContext = st.disable_desktop_context;
    c.autostart = st.autostart;
    c.restoreOnExit = st.restore_on_exit;
    c.taskbarShowRunningApps = st.taskbar_show_running_apps;
    c.taskbarTray = st.taskbar_tray;
    family_shell::ui::SetTaskbarTrayConfig(c.taskbarTray);
    family_shell::ui::SetTaskbarShowRunningApps(c.taskbarShowRunningApps);
    family_shell::ui::RefreshTaskStrip();
    // Defer shell apply: running applyFromConfig / ApplyShellUi inside the
    // settings modal button callback can re-enter Win32/MxUI and crash
    // (especially when writing HKCU Run for autostart).
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_APPLY_SETTINGS, 0, 0);
    } else {
      ApplyAndSave();
    }
  };
  cb.on_restore_desktop = []() {
    std::wstring err;
    g_service.restoreSystemDesktop(&err);
    TipToast(L"已恢复系统桌面。", family_shell::ui::AppToastKind::Success);
  };
  cb.on_add_shortcut = []() { AddShortcut(SettingsOrDialogOwner()); };
  cb.on_exit_app = []() {
    family_shell::ui::CloseSettingsWindow();
    family_shell::ui::CloseAppUsageWindow();
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_CLOSE, 0, 0);
    }
  };
  cb.on_closed = []() { g_settingsUnlocked = false; };
  cb.on_app_usage = []() {
    family_shell::ui::CloseSettingsWindow();
    ShowAppUsage(DialogOwner());
  };
  cb.on_require_auth = [](const wchar_t* title) -> bool {
    return RequireAuth(SettingsOrDialogOwner(),
                       title && title[0] ? title : L"验证管理密码");
  };
  family_shell::ui::SetSettingsWindowCallbacks(cb);
}

void ShowAppUsage(HWND owner) {
  if (!RequireAuth(owner, L"解锁应用管控")) {
    return;
  }
  DialogSession session;

  family_shell::ui::AppUsageWindowCallbacks cb = {};
  cb.load = [](family_shell::UsageControlConfig* usage,
               std::vector<family_shell::ShortcutEntry>* apps,
               std::vector<std::string>* fav_ids,
               std::vector<std::string>* system_ids,
               std::vector<std::string>* custom_ids) {
    if (!usage || !apps) {
      return;
    }
    *usage = g_service.config().usage;
    apps->clear();
    if (fav_ids) {
      fav_ids->clear();
    }
    if (system_ids) {
      system_ids->clear();
    }
    if (custom_ids) {
      custom_ids->clear();
    }

    auto remember = [](std::vector<std::string>* ids, const std::wstring& path) {
      if (!ids) {
        return;
      }
      const std::string id = family_shell::NormalizeUsageAppId(path);
      if (id.empty()) {
        return;
      }
      for (size_t i = 0; i < ids->size(); ++i) {
        if ((*ids)[i] == id) {
          return;
        }
      }
      ids->push_back(id);
    };

    auto append_unique = [apps](const family_shell::ShortcutEntry& sc) {
      if (sc.path.empty()) {
        return;
      }
      for (size_t j = 0; j < apps->size(); ++j) {
        if (_wcsicmp((*apps)[j].path.c_str(), sc.path.c_str()) == 0) {
          if ((*apps)[j].title.empty() && !sc.title.empty()) {
            (*apps)[j].title = sc.title;
          }
          return;
        }
      }
      apps->push_back(sc);
    };

    const auto& cfg = g_service.config();
    for (size_t i = 0; i < cfg.favorites.size(); ++i) {
      append_unique(cfg.favorites[i]);
      remember(fav_ids, cfg.favorites[i].path);
    }
    for (size_t i = 0; i < cfg.customApps.size(); ++i) {
      append_unique(cfg.customApps[i]);
      remember(custom_ids, cfg.customApps[i].path);
    }
    for (size_t i = 0; i < cfg.shortcuts.size(); ++i) {
      append_unique(cfg.shortcuts[i]);
      remember(system_ids, cfg.shortcuts[i].path);
    }
    for (size_t i = 0; i < usage->catalog.size(); ++i) {
      family_shell::ShortcutEntry sc;
      sc.title = usage->catalog[i].title;
      sc.path = usage->catalog[i].path;
      append_unique(sc);
      remember(custom_ids, sc.path);
    }
  };
  cb.save = [](const family_shell::UsageControlConfig& usage) {
    g_service.config().usage = usage;
    family_shell::CanonicalizeUsageAppIds(&g_service.config().usage);
    SaveConfig();
  };
  family_shell::ui::SetAppUsageWindowCallbacks(cb);
  family_shell::ui::ShowAppUsageWindow();
}

std::wstring RequestUsageExtra(const std::string& app_id, int bonus_minutes,
                               const std::wstring& password) {
  if (app_id.empty() || bonus_minutes <= 0) {
    return L"无效的加时请求";
  }
  auto& cfg = g_service.config();
  if (g_service.auth().hasPassword(cfg)) {
    if (password.empty()) {
      return L"请输入管理密码";
    }
    if (!g_service.auth().verify(cfg, password)) {
      return L"密码错误";
    }
  }
  const int now_m = family_shell::LocalMinutesNow();
  const std::string day = family_shell::LocalDayString();
  const auto reason =
      family_shell::GetUsageBlockReason(cfg.usage, app_id, now_m, day);
  if (reason == family_shell::kUsageBlockOutsideWindow) {
    family_shell::GrantUsageTempAccess(&cfg.usage, app_id, now_m, bonus_minutes);
  } else if (reason == family_shell::kUsageBlockQuotaExhausted) {
    family_shell::GrantUsageBonus(&cfg.usage, app_id, bonus_minutes);
  } else {
    // Not blocked anymore (race) — still extend quota as a safe default.
    family_shell::GrantUsageBonus(&cfg.usage, app_id, bonus_minutes);
  }
  SaveConfig();
  TickUsageControl();
  return L"";
}

void TickUsageControl() {
  auto& usage = g_service.config().usage;
  family_shell::CanonicalizeUsageAppIds(&usage);
  if (usage.bindings.empty()) {
    family_shell::ui::ClearUsageOverlays();
    return;
  }

  const std::string day = family_shell::LocalDayString();
  const int now_m = family_shell::LocalMinutesNow();
  bool dirty = false;

  // Prune old day stats lightly.
  for (size_t i = 0; i < usage.dayStats.size();) {
    if (usage.dayStats[i].day != day) {
      usage.dayStats.erase(usage.dayStats.begin() + static_cast<std::ptrdiff_t>(i));
      dirty = true;
    } else {
      ++i;
    }
  }

  static std::map<std::string, int> sec_acc;

  HWND fg = GetForegroundWindow();
  DWORD fg_pid = 0;
  if (fg) {
    GetWindowThreadProcessId(fg, &fg_pid);
  }
  std::wstring fg_path;
  if (fg_pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, fg_pid);
    if (h) {
      wchar_t buf[MAX_PATH] = {};
      DWORD n = MAX_PATH;
      if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
        fg_path = buf;
      }
      CloseHandle(h);
    }
  }
  const std::string fg_id = family_shell::NormalizeUsageAppId(fg_path);

  for (size_t i = 0; i < usage.bindings.size(); ++i) {
    const family_shell::UsageBinding& b = usage.bindings[i];
    if (!b.enabled) {
      continue;
    }
    const family_shell::UsagePolicy* p = family_shell::FindUsagePolicy(usage, b.policyId);
    if (!p) {
      continue;
    }
    const std::string meter = family_shell::EffectiveMeterMode(usage, *p);
    bool active = false;
    if (meter == "process") {
      // Cheap check: if any top-level window belongs to this exe.
      struct Ctx {
        std::string id;
        bool hit = false;
      } ctx = {b.appId, false};
      EnumWindows(
          [](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(lp);
            if (!IsWindowVisible(hwnd)) {
              return TRUE;
            }
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) {
              return TRUE;
            }
            wchar_t buf[MAX_PATH] = {};
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
              if (family_shell::NormalizeUsageAppId(buf) == c->id) {
                c->hit = true;
                CloseHandle(h);
                return FALSE;
              }
            }
            CloseHandle(h);
            return TRUE;
          },
          reinterpret_cast<LPARAM>(&ctx));
      active = ctx.hit;
    } else {
      active = (fg_id == b.appId);
    }
    if (!active) {
      continue;
    }
    sec_acc[b.appId] += 5;
    while (sec_acc[b.appId] >= 60) {
      sec_acc[b.appId] -= 60;
      family_shell::UsageDayStat* st =
          family_shell::FindOrCreateDayStat(&usage, b.appId, day);
      if (st) {
        st->usedMinutes += 1;
        dirty = true;
      }
    }
  }

  std::vector<std::string> blocked;
  std::map<std::string, family_shell::UsageBlockReason> reasons;
  for (size_t i = 0; i < usage.bindings.size(); ++i) {
    const std::string& id = usage.bindings[i].appId;
    const auto reason = family_shell::GetUsageBlockReason(usage, id, now_m, day);
    if (reason != family_shell::kUsageBlockNone) {
      blocked.push_back(id);
      reasons[id] = reason;
    }
  }
  family_shell::ui::SyncUsageOverlays(blocked, reasons);

  if (dirty) {
    SaveConfig();
  }
}

void ShowSettings(HWND owner) {
  (void)owner;
  g_settingsUnlocked = false;
  DialogSession session;
  family_shell::ui::ShowSettingsWindow();
}

void ConfirmExitApp() {
  if (!RequireAuth(DialogOwner(), L"退出程序")) {
    return;
  }
  family_shell::ui::CloseSettingsWindow();
  family_shell::ui::CloseAppUsageWindow();
  if (g_host && IsWindow(g_host)) {
    PostMessageW(g_host, WM_CLOSE, 0, 0);
  }
}

void ConfirmRestoreDesktop() {
  if (!RequireAuth(DialogOwner(), L"恢复系统桌面")) {
    return;
  }
  std::wstring err;
  g_service.restoreSystemDesktop(&err);
}

void SetupTray(HWND hwnd) {
  ZeroMemory(&g_tray, sizeof(g_tray));
  g_tray.cbSize = sizeof(g_tray);
  g_tray.hWnd = hwnd;
  g_tray.uID = kTrayId;
  g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  g_tray.uCallbackMessage = WM_TRAY;
  g_tray.hIcon = LoadAppIcon(GetSystemMetrics(SM_CXSMICON));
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
  items.push_back({L"应用管控", [hwnd] { PostMessageW(hwnd, WM_TRAY_APP_USAGE, 0, 0); }});
  items.push_back({L"打开设置", [hwnd] { ShowSettings(hwnd); }});
  items.push_back({L"", {}, true});
  items.push_back({L"恢复系统桌面",
                   [hwnd] { PostMessageW(hwnd, WM_TRAY_RESTORE_DESKTOP, 0, 0); }});
  items.push_back({L"退出程序", [hwnd] { PostMessageW(hwnd, WM_TRAY_EXIT, 0, 0); }});
  family_shell::ui::ShowShellPopupMenu(hwnd, pt, std::move(items),
                                       family_shell::ui::ShellPopupAlign::BottomLeft);
}


LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (family_shell::ui::HandleUsageOverlayWatchMessage(msg, wParam, lParam)) {
    return 0;
  }
  switch (msg) {
    case WM_CREATE:
      SetTimer(hwnd, kTimerShellUi, 2000, nullptr);
      SetTimer(hwnd, kTimerUsage, 5000, nullptr);
      WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);
      family_shell::ui::SetUsageOverlayExtraHandler(
          [](const std::string& app_id, int minutes, const std::wstring& password) {
            return RequestUsageExtra(app_id, minutes, password);
          });
      family_shell::ui::StartUsageOverlayWatch(hwnd);
      return 0;
    case WM_TIMER:
      if (wParam == kTimerShellUi) {
        ApplyShellUi();
      } else if (wParam == kTimerUsage) {
        TickUsageControl();
      } else if (wParam == kTimerDisplaySync) {
        KillTimer(hwnd, kTimerDisplaySync);
        g_display_sync_scheduled = false;
        RecoverShellUi(false);
      }
      return 0;
    case WM_APPLY_SHELL_UI:
      ApplyShellUi();
      return 0;
    case WM_SHOW_APPS:
      ShowAppsWindow();
      return 0;
    case WM_PIN_ACTIVATE:
      HandlePinActivate(static_cast<size_t>(wParam));
      return 0;
    case WM_PIN_TOGGLE:
      HandlePinToggle(static_cast<size_t>(wParam));
      return 0;
    case WM_APPLY_SETTINGS:
      ApplyAndSave();
      return 0;
    case WM_UI_RESUME:
      RecoverUiAfterWake();
      return 0;
    case WM_UI_DISPLAY_CHANGED:
      family_shell::ui::NotifyDisplayTopologyChanging();
      family_shell::ui::DismissShellPopupMenu();
      family_shell::ui::HideVolumePopup();
      family_shell::ui::HideCalendarPopup();
      family_shell::ui::HideWindowSwitcher();
      if (!g_display_sync_scheduled) {
        g_display_sync_scheduled = true;
        SetTimer(hwnd, kTimerDisplaySync, 500, nullptr);
      }
      return 0;
    case WM_POWERBROADCAST:
      if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
        PostMessageW(hwnd, WM_UI_RESUME, 0, 0);
        return TRUE;
      }
      break;
    case WM_WTSSESSION_CHANGE:
      if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_CONSOLE_CONNECT) {
        PostMessageW(hwnd, WM_UI_RESUME, 0, 0);
      }
      return 0;
    case WM_DISPLAYCHANGE:
      family_shell::ui::NotifyDisplayTopologyChanging();
      PostMessageW(hwnd, WM_UI_DISPLAY_CHANGED, 0, 0);
      return 0;
    case WM_APPS_SCAN_DONE:
      HandleAppsScanDone(static_cast<unsigned>(wParam),
                         reinterpret_cast<std::vector<family_shell::ShortcutEntry>*>(lParam));
      return 0;
    case WM_TRAY:
      if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
        ShowTrayMenu(hwnd);
      } else if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK ||
                 lParam == NIN_SELECT || lParam == NIN_KEYSELECT) {
        PostMessageW(hwnd, WM_SHOW_APPS, 0, 0);
      }
      return 0;
    case WM_TRAY_EXIT:
      ConfirmExitApp();
      return 0;
    case WM_TRAY_APP_USAGE:
      ShowAppUsage(DialogOwner());
      return 0;
    case WM_TRAY_RESTORE_DESKTOP:
      ConfirmRestoreDesktop();
      return 0;
    case WM_DESTROY:
      family_shell::ui::RestoreShowDesktopIfActive();
      KillTimer(hwnd, kTimerShellUi);
      KillTimer(hwnd, kTimerUsage);
      KillTimer(hwnd, kTimerDisplaySync);
      WTSUnRegisterSessionNotification(hwnd);
      family_shell::ui::StopUsageOverlayWatch();
      family_shell::ui::ClearUsageOverlays();
      RemoveTray();
      DestroyTaskStrip();
      family_shell::ui::CloseAppUsageWindow();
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
  family_shell::ui::InstallCrashMinidumpHandler();
  if (!family_shell::ui::AcquireAppSingleInstance()) {
    return 0;
  }
  family_shell::ui::EnsureWatchdogCompanion();
  g_mainThreadId = GetCurrentThreadId();
  using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
  auto pSetDpiCtx = reinterpret_cast<SetDpiCtxFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
  if (!pSetDpiCtx || !pSetDpiCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
    SetProcessDPIAware();
  }

  family_shell::ui::InitMxUiRuntime();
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
    family_shell::ui::SetUsagePathBlockedQuery(IsPathUsageBlockedQuery);
    family_shell::ui::SetUsageAppDisplayNameQuery(UsageAppDisplayNameQuery);

    WNDCLASSW hostWc = {};
    hostWc.lpfnWndProc = HostProc;
    hostWc.hInstance = hi;
    hostWc.hIcon = LoadAppIcon(GetSystemMetrics(SM_CXICON));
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

    family_shell::ui::CloseAppUsageWindow();
    family_shell::ui::DestroyAppsWindow();
    g_apps = nullptr;
    DestroyTaskStrip();
    if (SUCCEEDED(ole_hr)) {
      OleUninitialize();
    }
  }
  family_shell::ui::ShutdownMxUiRuntime();
  family_shell::ui::ReleaseAppSingleInstance();
  return 0;
}
