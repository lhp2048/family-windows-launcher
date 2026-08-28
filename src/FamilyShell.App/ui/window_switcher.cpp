#include "ui/window_switcher.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <dwmapi.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>

#include "family_shell/usage_control.h"
#include "mx/ui.h"
#include "mx/ui/vertical_scrollbar.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/apps_window.h"
#include "ui/calendar_popup.h"
#include "ui/settings_window.h"
#include "ui/task_strip.h"
#include "ui/usage_overlay.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "propsys.lib")

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace family_shell {
namespace ui {
namespace {

constexpr float kCardW = 180.f;
constexpr float kCardH = 148.f;
constexpr float kGap = 12.f;
constexpr int kCols = 3;
constexpr float kPad = 12.f;
constexpr float kHeaderH = 0.f;
constexpr float kThumbH = 110.f;
constexpr float kTitleH = 28.f;
constexpr float kStripGap = 6.f;
constexpr int kThumbPxW = 320;
constexpr int kThumbPxH = 200;
constexpr float kZoomW = 420.f;
constexpr float kZoomH = 290.f;
constexpr int kZoomPxW = 640;
constexpr int kZoomPxH = 400;
constexpr int kZoomGapPx = 10;
constexpr float kActionBtn = 22.f;
constexpr float kActionGap = 4.f;
constexpr float kActionPad = 4.f;

enum class CardAction { None, Pin, Minimize, Maximize, Close };
constexpr UINT_PTR kSwitcherSubclassId = 44;
constexpr UINT kMsgAutoHide = WM_APP + 78;
constexpr UINT_PTR kSwitcherAutoHideTimerId = 9201;
constexpr UINT_PTR kSwitcherListRefreshTimerId = 9202;
constexpr DWORD kSwitcherAutoHideGraceMs = 300;
constexpr DWORD kSwitcherSuppressHwndMs = 8000;
constexpr UINT kSwitcherListRefreshIntervalMs = 400;

struct WinEntry {
  HWND hwnd = nullptr;
  std::wstring title;
  std::unique_ptr<mx::Image> image;
  int capture_w = 0;
  int capture_h = 0;
  bool capture_iconic = false;
};

std::unique_ptr<mx::ui::Window> g_window;
std::unique_ptr<mx::ui::Window> g_zoom;
class SwitcherPanel;
SwitcherPanel* g_panel = nullptr;
DWORD g_shown_tick = 0;
HWND g_zoom_target = nullptr;
std::wstring g_zoom_title;
SwitcherPlacement g_switcher_placement = SwitcherPlacement::NearAnchor;
RECT g_switcher_chip_screen = {};
HWND g_switcher_strip_hwnd = nullptr;

UsagePathBlockedFn g_usage_path_blocked = nullptr;

std::wstring PathForPid(DWORD pid);
std::string AppIdForWindow(HWND hwnd);

bool PathUsageBlocked(const std::wstring& path) {
  return g_usage_path_blocked && !path.empty() && g_usage_path_blocked(path);
}

bool HwndUsageBlocked(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (!pid) {
    return false;
  }
  return PathUsageBlocked(PathForPid(pid));
}

void HideZoomPreview();
void ShowZoomPreview(HWND target, const std::wstring& title, const RECT& card_screen);
HWND ZoomHwnd();
void ScheduleHideSwitcher();
void ScheduleActivateAndClose(HWND target);
void RestoreSwitcherFocus();
void ScheduleRestoreSwitcherFocus();
void PlaceSwitcher(HWND strip_hwnd, const RECT& chip_screen, int width_dip,
                   int height_dip);
void PlaceSwitcherCentered(HWND ref_hwnd, int width_dip, int height_dip);
void SyncSwitcherHostWidth(size_t entry_count);
LRESULT CALLBACK SwitcherWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR);

mx::RectF R(float x, float y, float w, float h) {
  return mx::RectF{x, y, w, h};
}

bool Contains(const mx::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

bool IsCloaked(HWND hwnd) {
  BOOL cloaked = FALSE;
  if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
    return false;
  }
  return cloaked != FALSE;
}

bool ShellUiHwnd(HWND hwnd) {
  if (!hwnd) {
    return false;
  }
  if (IsTaskStripHwnd(hwnd)) {
    return true;
  }
  if (hwnd == GetAppsWindowHwnd()) {
    return true;
  }
  if (hwnd == SettingsWindowHwnd()) {
    return true;
  }
  if (g_window && hwnd == g_window->hwnd()) {
    return true;
  }
  if (hwnd == ZoomHwnd()) {
    return true;
  }
  return false;
}

bool AltTabCandidate(HWND hwnd) {
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
    return false;
  }
  if (ShellUiHwnd(hwnd)) {
    return false;
  }
  if (GetWindow(hwnd, GW_OWNER) != nullptr) {
    return false;
  }
  const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (ex & WS_EX_TOOLWINDOW) {
    return false;
  }
  if (IsCloaked(hwnd)) {
    return false;
  }
  wchar_t title[512] = {};
  GetWindowTextW(hwnd, title, 512);
  if (title[0] == 0) {
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (!(style & WS_CAPTION) && !(style & WS_THICKFRAME)) {
      return false;
    }
  }
  return true;
}

BOOL CALLBACK EnumAltTabProc(HWND hwnd, LPARAM lp) {
  auto* out = reinterpret_cast<std::vector<WinEntry>*>(lp);
  if (AltTabCandidate(hwnd)) {
    WinEntry e;
    e.hwnd = hwnd;
    wchar_t title[512] = {};
    GetWindowTextW(hwnd, title, 512);
    e.title = title[0] ? title : L"(无标题)";
    out->push_back(std::move(e));
  }
  return TRUE;
}

struct AppIdEnumCtx {
  std::string app_id;
  std::vector<HWND>* out = nullptr;
};

struct AppPathEnumCtx {
  std::wstring path;
  std::string path_id;
  std::wstring package_family;
  std::wstring exe_leaf;
  std::wstring aumid;
  std::vector<HWND>* out = nullptr;
};

std::wstring PathForPid(DWORD pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) {
    return L"";
  }
  // WindowsApps paths often exceed MAX_PATH.
  std::wstring path(1024, L'\0');
  DWORD n = static_cast<DWORD>(path.size());
  if (!QueryFullProcessImageNameW(h, 0, &path[0], &n) || n == 0) {
    CloseHandle(h);
    return L"";
  }
  CloseHandle(h);
  path.resize(n);
  return path;
}

std::wstring FileLeaf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return (slash == std::wstring::npos) ? path : path.substr(slash + 1);
}

bool IsExplorerExecutablePath(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }
  std::wstring leaf = FileLeaf(path);
  for (wchar_t& ch : leaf) {
    ch = static_cast<wchar_t>(towlower(ch));
  }
  return leaf == L"explorer.exe";
}

bool IsExplorerFolderWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  wchar_t cls[64] = {};
  if (GetClassNameW(hwnd, cls, 64) == 0) {
    return false;
  }
  return _wcsicmp(cls, L"CabinetWClass") == 0 ||
         _wcsicmp(cls, L"ExploreWClass") == 0;
}

BOOL CALLBACK EnumExplorerFolderProc(HWND hwnd, LPARAM lp) {
  auto* out = reinterpret_cast<std::vector<HWND>*>(lp);
  if (!AltTabCandidate(hwnd) || !IsExplorerFolderWindow(hwnd)) {
    return TRUE;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  const std::wstring proc = pid ? PathForPid(pid) : L"";
  if (IsExplorerExecutablePath(proc)) {
    out->push_back(hwnd);
  }
  return TRUE;
}

std::vector<HWND> EnumExplorerFolderWindows() {
  std::vector<HWND> out;
  EnumWindows(EnumExplorerFolderProc, reinterpret_cast<LPARAM>(&out));
  return out;
}

void CloseExplorerFolderWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  hwnd = GetAncestor(hwnd, GA_ROOT);
  if (!hwnd || !IsWindow(hwnd) || !IsExplorerFolderWindow(hwnd)) {
    return;
  }
  PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool IsExplorerShellWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  hwnd = GetAncestor(hwnd, GA_ROOT);
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  if (IsExplorerFolderWindow(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  const std::wstring proc = pid ? PathForPid(pid) : L"";
  return IsExplorerExecutablePath(proc);
}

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

std::wstring PackageFamilyFromPath(const std::wstring& path) {
  std::wstring lower = path;
  for (size_t i = 0; i < lower.size(); ++i) {
    lower[i] = static_cast<wchar_t>(towlower(lower[i]));
  }
  const std::wstring marker = L"\\windowsapps\\";
  const size_t pos = lower.find(marker);
  if (pos == std::wstring::npos) {
    return std::wstring();
  }
  const size_t name_start = pos + marker.size();
  const size_t name_end = path.find_first_of(L"\\/", name_start);
  if (name_end == std::wstring::npos || name_end <= name_start) {
    return std::wstring();
  }
  return PackageFamilyFromFullName(path.substr(name_start, name_end - name_start));
}

bool WindowAumid(HWND hwnd, std::wstring* out) {
  if (!hwnd || !out) {
    return false;
  }
  out->clear();
  IPropertyStore* store = nullptr;
  if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))) || !store) {
    return false;
  }
  PROPVARIANT pv;
  PropVariantInit(&pv);
  const HRESULT hr = store->GetValue(PKEY_AppUserModel_ID, &pv);
  store->Release();
  if (FAILED(hr) || pv.vt != VT_LPWSTR || !pv.pwszVal || !pv.pwszVal[0]) {
    PropVariantClear(&pv);
    return false;
  }
  *out = pv.pwszVal;
  PropVariantClear(&pv);
  return true;
}

std::string AppIdForWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return {};
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (!pid) {
    return {};
  }
  return NormalizeUsageAppId(PathForPid(pid));
}

std::wstring LockedTooltipForHwnd(HWND hwnd) {
  std::wstring who = L"该应用";
  if (hwnd && IsWindow(hwnd)) {
    const std::string id = AppIdForWindow(hwnd);
    if (!id.empty()) {
      who = UsageAppDisplayNameForId(id);
    }
  }
  return L"「" + who + L"」已锁定";
}

bool WindowMatchesAppPath(HWND hwnd, const AppPathEnumCtx& c) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  const std::wstring proc = pid ? PathForPid(pid) : std::wstring();
  const std::string proc_id = proc.empty() ? std::string() : NormalizeUsageAppId(proc);

  if (!c.path_id.empty() && !proc_id.empty() && proc_id == c.path_id) {
    return true;
  }

  // Packaged apps: version folders change; match family + exe leaf.
  if (!c.package_family.empty()) {
    if (!proc.empty()) {
      const std::wstring fam = PackageFamilyFromPath(proc);
      if (!fam.empty() && _wcsicmp(fam.c_str(), c.package_family.c_str()) == 0) {
        if (c.exe_leaf.empty() ||
            _wcsicmp(FileLeaf(proc).c_str(), c.exe_leaf.c_str()) == 0) {
          return true;
        }
      }
    }
    // ApplicationFrameHost / window property carries AUMID Family!AppId.
    std::wstring wa;
    if (WindowAumid(hwnd, &wa)) {
      const std::wstring prefix = c.package_family + L"!";
      if (wa.size() > prefix.size() &&
          _wcsnicmp(wa.c_str(), prefix.c_str(), prefix.size()) == 0) {
        return true;
      }
    }
  }

  if (!c.aumid.empty()) {
    std::wstring wa;
    if (WindowAumid(hwnd, &wa) && _wcsicmp(wa.c_str(), c.aumid.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

BOOL CALLBACK EnumAppIdProc(HWND hwnd, LPARAM lp) {
  auto* c = reinterpret_cast<AppIdEnumCtx*>(lp);
  if (!AltTabCandidate(hwnd)) {
    return TRUE;
  }
  if (AppIdForWindow(hwnd) == c->app_id) {
    c->out->push_back(hwnd);
  }
  return TRUE;
}

BOOL CALLBACK EnumAppPathProc(HWND hwnd, LPARAM lp) {
  auto* c = reinterpret_cast<AppPathEnumCtx*>(lp);
  if (!AltTabCandidate(hwnd)) {
    return TRUE;
  }
  if (WindowMatchesAppPath(hwnd, *c)) {
    c->out->push_back(hwnd);
  }
  return TRUE;
}

void FillAppPathCtx(const std::wstring& path, AppPathEnumCtx* c) {
  if (!c) {
    return;
  }
  c->path = path;
  c->path_id = NormalizeUsageAppId(path);
  c->package_family = PackageFamilyFromPath(path);
  c->exe_leaf = FileLeaf(path);
  c->aumid.clear();
  // Prefer shell item AUMID when available.
  IShellItem2* item = nullptr;
  if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) &&
      item) {
    PROPVARIANT pv;
    PropVariantInit(&pv);
    if (SUCCEEDED(item->GetProperty(PKEY_AppUserModel_ID, &pv)) && pv.vt == VT_LPWSTR &&
        pv.pwszVal && pv.pwszVal[0]) {
      c->aumid = pv.pwszVal;
    }
    PropVariantClear(&pv);
    item->Release();
  }
}

std::vector<WinEntry> CollectWinEntries(const std::wstring& filter_path) {
  std::vector<WinEntry> entries;
  if (filter_path.empty()) {
    EnumWindows(EnumAltTabProc, reinterpret_cast<LPARAM>(&entries));
  } else {
    std::vector<HWND> hwnds;
    AppPathEnumCtx ctx = {};
    FillAppPathCtx(filter_path, &ctx);
    ctx.out = &hwnds;
    EnumWindows(EnumAppPathProc, reinterpret_cast<LPARAM>(&ctx));
    for (HWND h : hwnds) {
      WinEntry e;
      e.hwnd = h;
      wchar_t title[512] = {};
      GetWindowTextW(h, title, 512);
      e.title = title[0] ? title : L"(无标题)";
      entries.push_back(std::move(e));
    }
  }
  return entries;
}

bool WinEntryListsMatch(const std::vector<WinEntry>& a,
                        const std::vector<WinEntry>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    bool found = false;
    for (size_t j = 0; j < b.size(); ++j) {
      if (a[i].hwnd == b[j].hwnd && a[i].title == b[j].title) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

void StartSwitcherListRefresh(HWND hwnd) {
  if (hwnd) {
    SetTimer(hwnd, kSwitcherListRefreshTimerId, kSwitcherListRefreshIntervalMs,
             nullptr);
  }
}

void StopSwitcherListRefresh(HWND hwnd) {
  if (hwnd) {
    KillTimer(hwnd, kSwitcherListRefreshTimerId);
  }
}

bool IsHwndTopmost(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  return (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

void SetHwndTopmost(HWND hwnd, bool topmost) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  SetWindowPos(hwnd, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool IsHwndMaximized(HWND hwnd) {
  return hwnd && IsWindow(hwnd) && IsZoomed(hwnd) != FALSE;
}

bool HwndCoversArea(HWND hwnd, const RECT& area, int tol = 4) {
  if (!hwnd || !IsWindowVisible(hwnd)) {
    return false;
  }
  RECT wr = {};
  if (!GetWindowRect(hwnd, &wr)) {
    return false;
  }
  return wr.left <= area.left + tol && wr.top <= area.top + tol &&
         wr.right >= area.right - tol && wr.bottom >= area.bottom - tol;
}

bool MonitorRectsForHwnd(HWND hwnd, RECT* monitor, RECT* work) {
  HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (!mon || !GetMonitorInfoW(mon, &mi)) {
    return false;
  }
  if (monitor) {
    *monitor = mi.rcMonitor;
  }
  if (work) {
    *work = mi.rcWork;
  }
  return true;
}

// Borderless fullscreen: covers the physical monitor but IsZoomed is false.
bool IsHwndBorderlessFullscreen(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd) || IsZoomed(hwnd)) {
    return false;
  }
  RECT monitor = {};
  if (!MonitorRectsForHwnd(hwnd, &monitor, nullptr)) {
    return false;
  }
  return HwndCoversArea(hwnd, monitor);
}

// Fills the work area without WS_MAXIMIZE (some players / UWP apps).
bool IsHwndWorkAreaFilled(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd) || IsZoomed(hwnd)) {
    return false;
  }
  RECT monitor = {};
  RECT work = {};
  if (!MonitorRectsForHwnd(hwnd, &monitor, &work)) {
    return false;
  }
  if (!HwndCoversArea(hwnd, work)) {
    return false;
  }
  return !HwndCoversArea(hwnd, monitor);
}

bool IsHwndExpanded(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd)) {
    return false;
  }
  if (IsZoomed(hwnd)) {
    return true;
  }
  WINDOWPLACEMENT wp = {};
  wp.length = sizeof(wp);
  if (GetWindowPlacement(hwnd, &wp) && wp.showCmd == SW_SHOWMAXIMIZED) {
    return true;
  }
  if (IsHwndBorderlessFullscreen(hwnd)) {
    return true;
  }
  if (IsHwndWorkAreaFilled(hwnd)) {
    return true;
  }
  return false;
}

bool CanMinimizeHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  return (GetWindowLongPtr(hwnd, GWL_STYLE) & WS_MINIMIZEBOX) != 0;
}

bool CanMaximizeHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  return (GetWindowLongPtr(hwnd, GWL_STYLE) & WS_MAXIMIZEBOX) != 0;
}

bool CanToggleHwndExpand(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  if (IsHwndExpanded(hwnd)) {
    return true;
  }
  return CanMaximizeHwnd(hwnd);
}

void RestoreHwndExpand(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (IsZoomed(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
    return;
  }

  WINDOWPLACEMENT wp = {};
  wp.length = sizeof(wp);
  if (GetWindowPlacement(hwnd, &wp)) {
    if (wp.showCmd == SW_SHOWMAXIMIZED) {
      ShowWindow(hwnd, SW_RESTORE);
      return;
    }
    const RECT& nr = wp.rcNormalPosition;
    const int nw = nr.right - nr.left;
    const int nh = nr.bottom - nr.top;
    if (nw > 100 && nh > 100) {
      wp.showCmd = SW_SHOWNORMAL;
      SetWindowPlacement(hwnd, &wp);
      if (!IsHwndExpanded(hwnd)) {
        return;
      }
    }
  }

  SendMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
  if (!IsHwndExpanded(hwnd)) {
    return;
  }

  RECT work = {};
  if (!MonitorRectsForHwnd(hwnd, nullptr, &work)) {
    return;
  }
  const int w = (work.right - work.left) * 4 / 5;
  const int h = (work.bottom - work.top) * 4 / 5;
  const int x = work.left + ((work.right - work.left) - w) / 2;
  const int y = work.top + ((work.bottom - work.top) - h) / 2;
  SetWindowPos(hwnd, nullptr, x, y, w, h,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
}

void ToggleHwndExpand(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (IsHwndExpanded(hwnd)) {
    RestoreHwndExpand(hwnd);
  } else if (CanMaximizeHwnd(hwnd)) {
    ShowWindow(hwnd, SW_MAXIMIZE);
  }
}

void DrawActionChrome(mx::Canvas& canvas, const mx::RectF& btn, bool action_hot,
                      const mx::ui::ThemeTokens& th) {
  mx::ColorF bg = th.window_bg;
  bg.a = 0.78f;
  if (action_hot) {
    bg = th.accent_soft;
    bg.a = 1.f;
  }
  canvas.FillRoundedRect(btn, 4.f, 4.f, bg);
  canvas.DrawRoundedRect(btn, 4.f, 4.f, action_hot ? th.accent : th.border, 1.f);
}

void DrawCloseIcon(mx::Canvas& canvas, const mx::RectF& btn, const mx::ColorF& color) {
  const float cx = btn.x + btn.w * 0.5f;
  const float cy = btn.y + btn.h * 0.5f;
  const float o = btn.w * 0.18f;
  const float stroke = 1.6f;
  canvas.DrawLine(cx - o, cy - o, cx + o, cy + o, color, stroke);
  canvas.DrawLine(cx + o, cy - o, cx - o, cy + o, color, stroke);
}

void DrawPinIcon(mx::Canvas& canvas, const mx::RectF& btn, const mx::ColorF& color,
                 bool pinned) {
  // Classic thumbtack: flat round cap → cone body → vertical needle.
  const float cx = btn.x + btn.w * 0.5f;
  const float s = btn.w;
  const float top = btn.y + s * 0.16f;
  const float stroke = pinned ? 1.7f : 1.45f;

  const float cap_w = s * 0.46f;
  const float cap_h = s * 0.24f;
  const mx::RectF cap = R(cx - cap_w * 0.5f, top, cap_w, cap_h);

  const float cone_top = top + cap_h * 0.72f;
  const float cone_bot = top + s * 0.50f;
  const float cone_half = s * 0.20f;
  const float tip = top + s * 0.68f;

  if (pinned) {
    canvas.FillEllipse(cap, color);
    // Soft fill for the cone (stacked strokes), then crisp outline + needle.
    const float mid_y = cone_top + (cone_bot - cone_top) * 0.42f;
    canvas.DrawLine(cx - cone_half * 0.72f, mid_y, cx + cone_half * 0.72f, mid_y, color,
                    3.2f);
    canvas.DrawLine(cx - cone_half * 0.38f, cone_top + (cone_bot - cone_top) * 0.68f,
                    cx + cone_half * 0.38f, cone_top + (cone_bot - cone_top) * 0.68f,
                    color, 2.4f);
    canvas.DrawLine(cx - cone_half, cone_top, cx, cone_bot, color, stroke);
    canvas.DrawLine(cx + cone_half, cone_top, cx, cone_bot, color, stroke);
    canvas.DrawLine(cx - cone_half, cone_top, cx + cone_half, cone_top, color, stroke);
    canvas.DrawLine(cx, cone_bot, cx, tip, color, 2.f);
  } else {
    canvas.DrawEllipse(cap, color, stroke);
    canvas.DrawLine(cx - cone_half, cone_top, cx + cone_half, cone_top, color, stroke);
    canvas.DrawLine(cx - cone_half, cone_top, cx, cone_bot, color, stroke);
    canvas.DrawLine(cx + cone_half, cone_top, cx, cone_bot, color, stroke);
    canvas.DrawLine(cx, cone_bot, cx, tip, color, stroke);
  }
}

void DrawMinimizeIcon(mx::Canvas& canvas, const mx::RectF& btn, const mx::ColorF& color) {
  const float cx = btn.x + btn.w * 0.5f;
  const float y = btn.y + btn.h * 0.62f;
  const float half = btn.w * 0.22f;
  canvas.DrawLine(cx - half, y, cx + half, y, color, 1.8f);
}

void DrawMaximizeIcon(mx::Canvas& canvas, const mx::RectF& btn, const mx::ColorF& color,
                      bool maximized) {
  const float cx = btn.x + btn.w * 0.5f;
  const float cy = btn.y + btn.h * 0.5f;
  const float s = btn.w * 0.34f;
  const float stroke = 1.5f;
  if (maximized) {
    const mx::RectF back = R(cx - s * 0.55f, cy - s * 0.12f, s, s);
    const mx::RectF front = R(cx - s * 0.05f, cy - s * 0.52f, s, s);
    canvas.DrawRect(back, color, stroke);
    canvas.DrawRect(front, color, stroke);
  } else {
    const mx::RectF box = R(cx - s * 0.5f, cy - s * 0.45f, s, s);
    canvas.DrawRect(box, color, stroke);
  }
}

mx::RectF CloseBtnRect(const mx::RectF& card) {
  const float x = card.x + card.w - kActionPad - kActionBtn;
  const float y = card.y + kActionPad;
  return R(x, y, kActionBtn, kActionBtn);
}

mx::RectF MaximizeBtnRect(const mx::RectF& card) {
  const mx::RectF close = CloseBtnRect(card);
  return R(close.x - kActionGap - kActionBtn, close.y, kActionBtn, kActionBtn);
}

mx::RectF MinimizeBtnRect(const mx::RectF& card) {
  const mx::RectF max = MaximizeBtnRect(card);
  return R(max.x - kActionGap - kActionBtn, max.y, kActionBtn, kActionBtn);
}

mx::RectF PinBtnRect(const mx::RectF& card) {
  const mx::RectF min = MinimizeBtnRect(card);
  return R(min.x - kActionGap - kActionBtn, min.y, kActionBtn, kActionBtn);
}

void DrawPinActionButton(mx::Canvas& canvas, const mx::RectF& btn, bool action_hot,
                         const mx::ui::ThemeTokens& th, bool pinned) {
  DrawActionChrome(canvas, btn, action_hot, th);
  const mx::ColorF pin_c = pinned ? th.accent : th.text_muted;
  DrawPinIcon(canvas, btn, pin_c, pinned);
}

void DrawMinimizeActionButton(mx::Canvas& canvas, const mx::RectF& btn, bool action_hot,
                              const mx::ui::ThemeTokens& th, bool enabled) {
  DrawActionChrome(canvas, btn, action_hot, th);
  DrawMinimizeIcon(canvas, btn, enabled ? th.text_muted : th.border);
}

void DrawMaximizeActionButton(mx::Canvas& canvas, const mx::RectF& btn, bool action_hot,
                              const mx::ui::ThemeTokens& th, bool maximized, bool enabled) {
  DrawActionChrome(canvas, btn, action_hot, th);
  DrawMaximizeIcon(canvas, btn, enabled ? th.text_muted : th.border, maximized);
}

void DrawCloseActionButton(mx::Canvas& canvas, const mx::RectF& btn, bool action_hot,
                           const mx::ui::ThemeTokens& th, bool enabled) {
  DrawActionChrome(canvas, btn, action_hot, th);
  DrawCloseIcon(canvas, btn, enabled ? th.text_muted : th.border);
}

constexpr UINT kTaskMgrSingletonMsg = 0x4D3;

using EndTaskProc = BOOL(WINAPI*)(HWND hWnd, BOOL fShutDown, BOOL fForce);

bool IsTaskManagerHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  wchar_t cls[64] = {};
  if (GetClassNameW(hwnd, cls, 64) == 0) {
    return false;
  }
  return _wcsicmp(cls, L"TaskManagerWindow") == 0;
}

void BrieflyFocusHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  DWORD pid = 0;
  const DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
  if (pid) {
    AllowSetForegroundWindow(pid);
  }
  HWND fg = GetForegroundWindow();
  const DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  if (tid && fg_tid && tid != fg_tid) {
    AttachThreadInput(cur_tid, fg_tid, TRUE);
    AttachThreadInput(fg_tid, tid, TRUE);
  }
  SetForegroundWindow(hwnd);
  if (tid && fg_tid && tid != fg_tid) {
    AttachThreadInput(fg_tid, tid, FALSE);
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
}

void RequestCloseHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  hwnd = GetAncestor(hwnd, GA_ROOT);
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }

  if (IsExplorerFolderWindow(hwnd)) {
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return;
  }
  if (IsExplorerShellWindow(hwnd)) {
    // Never EndTask desktop / tray / other shell windows owned by explorer.exe.
    return;
  }

  if (IsTaskManagerHwnd(hwnd)) {
    DWORD_PTR result = 0;
    SendMessageTimeoutW(hwnd, kTaskMgrSingletonMsg, 0, 0, SMTO_ABORTIFHUNG, 3000,
                        &result);
    if (!IsWindow(hwnd)) {
      return;
    }
  }

  BrieflyFocusHwnd(hwnd);
  PostMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
  PostMessageW(hwnd, WM_CLOSE, 0, 0);
  DWORD_PTR ignored = 0;
  SendMessageTimeoutW(hwnd, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 1000, &ignored);

  if (IsWindow(hwnd)) {
    static const EndTaskProc end_task = reinterpret_cast<EndTaskProc>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "EndTask"));
    if (end_task) {
      end_task(hwnd, FALSE, FALSE);
    }
  }
}

void ActivateHwndImpl(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (IsIconic(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
  }
  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
}

bool IsForegroundAppWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND fg = GetForegroundWindow();
  if (!fg) {
    return false;
  }
  if (fg == hwnd) {
    return true;
  }
  return GetAncestor(fg, GA_ROOT) == hwnd;
}

void ToggleAppWindowFromTaskbarImpl(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (IsIconic(hwnd)) {
    ActivateHwndImpl(hwnd);
    return;
  }
  if (!IsWindowVisible(hwnd)) {
    ShowWindow(hwnd, SW_SHOW);
    ActivateHwndImpl(hwnd);
    return;
  }
  if (IsForegroundAppWindow(hwnd)) {
    if (!HwndUsageBlocked(hwnd)) {
      ShowWindow(hwnd, SW_MINIMIZE);
    }
    return;
  }
  ActivateHwndImpl(hwnd);
}

class ActivateCloseTask : public Task {
 public:
  explicit ActivateCloseTask(HWND target) : target_(target) {}
  void Run() override {
    HideWindowSwitcher();
    ActivateHwndImpl(target_);
  }

 private:
  HWND target_;
};

class HideSwitcherTask : public Task {
 public:
  void Run() override { HideWindowSwitcher(); }
};

void ScheduleActivateAndClose(HWND target) {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new ActivateCloseTask(target));
  } else {
    HideWindowSwitcher();
    ActivateHwndImpl(target);
  }
}

void ScheduleHideSwitcher() {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new HideSwitcherTask());
  } else {
    HideWindowSwitcher();
  }
}

float PanelContentWidth(size_t n) {
  int cols = static_cast<int>((std::min)(n, static_cast<size_t>(kCols)));
  if (cols < 1) {
    cols = 1;
  }
  return kPad * 2.f + static_cast<float>(cols) * kCardW +
         static_cast<float>(cols - 1) * kGap;
}

int PanelWidthDip(size_t n) {
  return static_cast<int>(std::ceil(PanelContentWidth(n)));
}

int RowsFor(size_t n) {
  if (n == 0) {
    return 1;
  }
  return static_cast<int>((n + static_cast<size_t>(kCols) - 1) /
                          static_cast<size_t>(kCols));
}

float ContentHeightDip(size_t n) {
  const int rows = RowsFor(n == 0 ? 1 : n);
  const float body = static_cast<float>(rows) * kCardH +
                     static_cast<float>((std::max)(0, rows - 1)) * kGap;
  return kHeaderH + kPad + body + kPad;
}

bool WorkAreaForRef(HWND ref_hwnd, RECT* work);

void ReadHwndCaptureState(HWND hwnd, int* out_w, int* out_h, bool* out_iconic) {
  if (!hwnd || !IsWindow(hwnd) || !out_w || !out_h || !out_iconic) {
    return;
  }
  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  *out_w = wr.right - wr.left;
  *out_h = wr.bottom - wr.top;
  *out_iconic = IsIconic(hwnd) != FALSE;
}

void StoreEntryCaptureState(WinEntry& entry) {
  ReadHwndCaptureState(entry.hwnd, &entry.capture_w, &entry.capture_h,
                       &entry.capture_iconic);
}

bool EntryCaptureStateMatches(const WinEntry& entry) {
  if (!entry.hwnd || !IsWindow(entry.hwnd)) {
    return false;
  }
  int w = 0;
  int h = 0;
  bool iconic = false;
  ReadHwndCaptureState(entry.hwnd, &w, &h, &iconic);
  return w == entry.capture_w && h == entry.capture_h && iconic == entry.capture_iconic;
}

// Snapshot source HWND into premultiplied BGRA (top-down) for mx::Image.
bool CaptureWindowBgra(HWND hwnd, int out_w, int out_h, std::vector<uint8_t>* bgra) {
  if (!hwnd || !IsWindow(hwnd) || !bgra || out_w <= 0 || out_h <= 0) {
    return false;
  }

  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  const int sw = (std::max)(1, static_cast<int>(wr.right - wr.left));
  const int sh = (std::max)(1, static_cast<int>(wr.bottom - wr.top));

  HDC src = GetWindowDC(hwnd);
  if (!src) {
    return false;
  }
  HDC mem = CreateCompatibleDC(src);
  HDC scaled = CreateCompatibleDC(src);
  if (!mem || !scaled) {
    if (mem) {
      DeleteDC(mem);
    }
    if (scaled) {
      DeleteDC(scaled);
    }
    ReleaseDC(hwnd, src);
    return false;
  }

  BITMAPINFO full_bmi = {};
  full_bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  full_bmi.bmiHeader.biWidth = sw;
  full_bmi.bmiHeader.biHeight = -sh;
  full_bmi.bmiHeader.biPlanes = 1;
  full_bmi.bmiHeader.biBitCount = 32;
  full_bmi.bmiHeader.biCompression = BI_RGB;
  void* full_bits = nullptr;
  HBITMAP full_dib =
      CreateDIBSection(mem, &full_bmi, DIB_RGB_COLORS, &full_bits, nullptr, 0);

  BITMAPINFO out_bmi = {};
  out_bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  out_bmi.bmiHeader.biWidth = out_w;
  out_bmi.bmiHeader.biHeight = -out_h;
  out_bmi.bmiHeader.biPlanes = 1;
  out_bmi.bmiHeader.biBitCount = 32;
  out_bmi.bmiHeader.biCompression = BI_RGB;
  void* out_bits = nullptr;
  HBITMAP out_dib =
      CreateDIBSection(scaled, &out_bmi, DIB_RGB_COLORS, &out_bits, nullptr, 0);

  if (!full_dib || !full_bits || !out_dib || !out_bits) {
    if (full_dib) {
      DeleteObject(full_dib);
    }
    if (out_dib) {
      DeleteObject(out_dib);
    }
    DeleteDC(mem);
    DeleteDC(scaled);
    ReleaseDC(hwnd, src);
    return false;
  }

  HGDIOBJ old_full = SelectObject(mem, full_dib);
  HGDIOBJ old_out = SelectObject(scaled, out_dib);

  BOOL printed = PrintWindow(hwnd, mem, 2);
  if (!printed) {
    printed = PrintWindow(hwnd, mem, 0);
  }
  if (!printed) {
    BitBlt(mem, 0, 0, sw, sh, src, 0, 0, SRCCOPY);
  }

  SetStretchBltMode(scaled, HALFTONE);
  StretchBlt(scaled, 0, 0, out_w, out_h, mem, 0, 0, sw, sh, SRCCOPY);

  bgra->resize(static_cast<size_t>(out_w * out_h * 4));
  auto* px = static_cast<uint8_t*>(out_bits);
  for (int i = 0; i < out_w * out_h; ++i) {
    (*bgra)[static_cast<size_t>(i * 4 + 0)] = px[i * 4 + 0];
    (*bgra)[static_cast<size_t>(i * 4 + 1)] = px[i * 4 + 1];
    (*bgra)[static_cast<size_t>(i * 4 + 2)] = px[i * 4 + 2];
    (*bgra)[static_cast<size_t>(i * 4 + 3)] = 255;
  }

  SelectObject(mem, old_full);
  SelectObject(scaled, old_out);
  DeleteObject(full_dib);
  DeleteObject(out_dib);
  DeleteDC(mem);
  DeleteDC(scaled);
  ReleaseDC(hwnd, src);
  return true;
}

HWND ZoomHwnd() {
  return g_zoom && g_zoom->hwnd() ? g_zoom->hwnd() : nullptr;
}

class ZoomPanel : public mx::ui::UserControl {
 public:
  ZoomPanel() {
    fill_width().fill_height();
    wants_mouse_wheel(false);
  }

  void SetContent(std::unique_ptr<mx::Image> image, std::wstring title, HWND target) {
    image_ = std::move(image);
    title_ = std::move(title);
    target_ = target;
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void Paint(mx::Canvas& canvas) override {
    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.surface);
    canvas.DrawRect(bounds_, th.accent, 2.f);
    const mx::RectF img_r =
        R(bounds_.x + 10.f, bounds_.y + 10.f, bounds_.w - 20.f, bounds_.h - 42.f);
    canvas.FillRect(img_r, th.window_bg);
    if (image_ && !image_->empty()) {
      canvas.DrawImage(*image_, img_r);
    }
    canvas.DrawText(title_,
                    R(bounds_.x + 10.f, bounds_.y + bounds_.h - 28.f, bounds_.w - 20.f, 22.f),
                    th.text, 13.f, th.font_ui.c_str(), mx::TextHAlign::Left);
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    // Close after leave; PostTask avoids destroying during dispatch.
    if (MessageLoop::current()) {
      MessageLoop::current()->PostTask(new HideZoomTask());
    } else {
      HideZoomPreview();
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left || !target_) {
      return;
    }
    pressed_ = true;
  }

  void OnMouseUp(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left || !target_ || !pressed_) {
      return;
    }
    pressed_ = false;
    ScheduleActivateAndClose(target_);
  }

 private:
  class HideZoomTask : public Task {
   public:
    void Run() override { HideZoomPreview(); }
  };

  std::unique_ptr<mx::Image> image_;
  std::wstring title_;
  HWND target_ = nullptr;
  bool pressed_ = false;
};

void HideZoomPreview() {
  g_zoom_target = nullptr;
  g_zoom_title.clear();
  if (!g_zoom) {
    return;
  }
  if (g_zoom->hwnd()) {
    ShowWindow(g_zoom->hwnd(), SW_HIDE);
  }
  g_zoom.reset();
}

void ShowZoomPreview(HWND target, const std::wstring& title, const RECT& card_screen) {
  if (!target || !IsWindow(target)) {
    HideZoomPreview();
    return;
  }
  if (g_zoom && g_zoom->hwnd() && IsWindowVisible(g_zoom->hwnd()) &&
      g_zoom_target == target) {
    return;
  }

  g_zoom_target = target;
  g_zoom_title = title;
  HideZoomPreview();  // reset window; restores cleared target below
  g_zoom_target = target;
  g_zoom_title = title;

  g_zoom = std::make_unique<mx::ui::Window>();
  g_zoom->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  if (!g_zoom->Create(L"Family Shell Zoom", static_cast<int>(kZoomW),
                      static_cast<int>(kZoomH), opt)) {
    g_zoom.reset();
    return;
  }
  g_zoom->set_theme("dark");
  LONG ex = GetWindowLongW(g_zoom->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
  SetWindowLongW(g_zoom->hwnd(), GWL_EXSTYLE, ex);

  class ZoomCapturePanel : public ZoomPanel {
   public:
    void Paint(mx::Canvas& canvas) override {
      if (!ready_) {
        ready_ = true;
        std::vector<uint8_t> bgra;
        if (CaptureWindowBgra(target_hwnd_, kZoomPxW, kZoomPxH, &bgra)) {
          auto img = std::make_unique<mx::Image>();
          if (img->CreateFromBgra(canvas, static_cast<UINT>(kZoomPxW),
                                  static_cast<UINT>(kZoomPxH), bgra.data(),
                                  static_cast<UINT>(kZoomPxW * 4))) {
            SetContent(std::move(img), title_text_, target_hwnd_);
          }
        } else {
          SetContent(nullptr, title_text_, target_hwnd_);
        }
      }
      ZoomPanel::Paint(canvas);
    }
    HWND target_hwnd_ = nullptr;
    std::wstring title_text_;
    bool ready_ = false;
  };

  auto panel = std::make_unique<ZoomCapturePanel>();
  panel->target_hwnd_ = target;
  panel->title_text_ = title;
  g_zoom->SetRoot(std::move(panel));

  const float dpi = g_zoom->dpi();
  const int pw = static_cast<int>(std::ceil(mx::PxFromDip(kZoomW, dpi)));
  const int ph = static_cast<int>(std::ceil(mx::PxFromDip(kZoomH, dpi)));

  // Always dock to the right of the switcher panel; Y follows the hovered card.
  RECT panel_rc = card_screen;
  if (g_window && g_window->hwnd() && IsWindow(g_window->hwnd())) {
    GetWindowRect(g_window->hwnd(), &panel_rc);
  }

  int x = panel_rc.right + kZoomGapPx;
  int y = card_screen.top;

  HMONITOR mon = MonitorFromRect(&panel_rc, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }
  if (x + pw > work.right) {
    x = work.right - pw;
  }
  if (x < work.left) {
    x = work.left;
  }
  if (y + ph > work.bottom) {
    y = work.bottom - ph;
  }
  if (y < work.top) {
    y = work.top;
  }

  SetWindowPos(g_zoom->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
  g_zoom->Invalidate();
}

class SwitcherPanel : public mx::ui::UserControl {
 public:
  SwitcherPanel() {
    set_focusable(true);
    wants_mouse_wheel(true);
    fill_width().fill_height();
    tooltip_instant(true);
  }

  ~SwitcherPanel() override {
    if (g_panel == this) {
      g_panel = nullptr;
    }
  }

  void SetEntries(std::vector<WinEntry> entries) {
    entries_ = std::move(entries);
    vscroll_.set_scroll_offset(0.f);
    hot_index_ = -1;
    hot_action_ = CardAction::None;
    hot_action_index_ = -1;
    pressed_index_ = -1;
    pressed_action_ = CardAction::None;
    capture_pending_ = true;
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void SetFilterPath(std::wstring path) { filter_path_ = std::move(path); }

  void StartListRefresh() {
    if (mx::ui::Window* w = host_window()) {
      StartSwitcherListRefresh(w->hwnd());
    }
  }

  bool ResyncEntries() {
    CleanupSuppressed();
    const bool stale = InvalidateStaleCaptures();

    std::vector<WinEntry> fresh = CollectWinEntries(filter_path_);
    fresh.erase(std::remove_if(fresh.begin(), fresh.end(),
                               [this](const WinEntry& e) {
                                 return IsHwndSuppressed(e.hwnd);
                               }),
                fresh.end());

    if (!filter_path_.empty() && fresh.empty()) {
      ScheduleHideSwitcher();
      return true;
    }

    for (auto& e : fresh) {
      for (auto& old : entries_) {
        if (old.hwnd == e.hwnd && old.image && EntryCaptureStateMatches(old)) {
          e.image = std::move(old.image);
          e.capture_w = old.capture_w;
          e.capture_h = old.capture_h;
          e.capture_iconic = old.capture_iconic;
          break;
        }
      }
    }

    if (WinEntryListsMatch(entries_, fresh)) {
      MarkCapturesNeeded();
      if (capture_pending_ || stale) {
        if (mx::ui::Window* w = host_window()) {
          w->Invalidate();
        }
      }
      return stale || capture_pending_;
    }

    entries_ = std::move(fresh);
    if (hot_index_ >= static_cast<int>(entries_.size())) {
      hot_index_ = -1;
    }
    if (hot_action_index_ >= static_cast<int>(entries_.size())) {
      hot_action_index_ = -1;
      hot_action_ = CardAction::None;
    }
    ClampScroll();
    capture_pending_ = true;
    SyncSwitcherHostWidth(entries_.size());
    if (mx::ui::Window* w = host_window()) {
      w->Invalidate();
    }
    return true;
  }

  void Paint(mx::Canvas& canvas) override {
    EnsureCaptures(canvas);

    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.window_bg);

    if (entries_.empty()) {
      canvas.DrawText(L"暂无可见窗口",
                      R(bounds_.x + kPad, bounds_.y + kPad, bounds_.w - kPad * 2.f,
                        40.f),
                      th.text_muted, 13.f, th.font_ui.c_str(), mx::TextHAlign::Left);
      return;
    }

    canvas.PushAxisAlignedClip(ContentViewport());

    for (size_t i = 0; i < entries_.size(); ++i) {
      const mx::RectF card = CardRect(static_cast<int>(i));
      if (card.y + card.h < bounds_.y + kHeaderH || card.y > bounds_.y + bounds_.h) {
        continue;
      }
      const bool hot = static_cast<int>(i) == hot_index_;
      canvas.FillRect(card, hot ? th.surface_alt : th.surface);
      canvas.DrawRect(card, hot ? th.accent : th.border, hot ? 2.f : 1.f);

      const mx::RectF thumb = ThumbRectInCard(card);
      canvas.FillRect(thumb, th.window_bg);
      if (entries_[i].image && !entries_[i].image->empty()) {
        canvas.DrawImage(*entries_[i].image, thumb);
      }

      const mx::RectF title =
          R(card.x + 8.f, card.y + kThumbH, card.w - 16.f, kTitleH);
      canvas.DrawText(entries_[i].title, title, th.text, 12.f, th.font_ui.c_str(),
                      mx::TextHAlign::Left);

      const bool pin_hot =
          static_cast<int>(i) == hot_action_index_ && hot_action_ == CardAction::Pin;
      const bool min_hot =
          static_cast<int>(i) == hot_action_index_ && hot_action_ == CardAction::Minimize;
      const bool max_hot =
          static_cast<int>(i) == hot_action_index_ && hot_action_ == CardAction::Maximize;
      const bool close_hot =
          static_cast<int>(i) == hot_action_index_ && hot_action_ == CardAction::Close;
      const mx::RectF pin_btn = PinBtnRect(card);
      const mx::RectF min_btn = MinimizeBtnRect(card);
      const mx::RectF max_btn = MaximizeBtnRect(card);
      const mx::RectF close_btn = CloseBtnRect(card);
      HWND card_hwnd = entries_[i].hwnd;
      const bool pinned =
          card_hwnd && IsWindow(card_hwnd) && IsHwndTopmost(card_hwnd);
      const bool expanded =
          card_hwnd && IsWindow(card_hwnd) && IsHwndExpanded(card_hwnd);
      const bool usage_locked =
          card_hwnd && IsWindow(card_hwnd) && HwndUsageBlocked(card_hwnd);
      const bool can_min =
          card_hwnd && CanMinimizeHwnd(card_hwnd) && !usage_locked;
      const bool can_max =
          card_hwnd && CanToggleHwndExpand(card_hwnd) && !usage_locked;
      const bool can_close = card_hwnd && !usage_locked;

      DrawPinActionButton(canvas, pin_btn, pin_hot, th, pinned);
      DrawMinimizeActionButton(canvas, min_btn, min_hot, th, can_min);
      DrawMaximizeActionButton(canvas, max_btn, max_hot, th, expanded, can_max);
      DrawCloseActionButton(canvas, close_btn, close_hot, th, can_close);
    }

    canvas.PopAxisAlignedClip();

    SyncVScrollBar();
    vscroll_.Paint(canvas);
  }

  void OnMouseMove(const mx::ui::MouseEvent& e) override {
    SyncVScrollBar();
    if (vscroll_.dragging()) {
      if (vscroll_.OnMouseMove(e)) {
        if (host_window()) {
          host_window()->Invalidate();
        }
      }
      return;
    }

    CardAction action = CardAction::None;
    const int action_card = HitCardAction(e.x, e.y, &action);
    if (action_card != hot_action_index_ || action != hot_action_) {
      hot_action_index_ = action_card;
      hot_action_ = action;
      if (host_window()) {
        host_window()->Invalidate();
      }
    }

    const int hit = (action_card >= 0 && action != CardAction::None) ? action_card
                                                                     : HitCard(e.x, e.y);
    if (hit != hot_index_) {
      hot_index_ = hit;
      if (host_window()) {
        host_window()->Invalidate();
      }
    }

    if (action == CardAction::Pin) {
      if (action_card >= 0 && action_card < static_cast<int>(entries_.size())) {
        HWND h = entries_[static_cast<size_t>(action_card)].hwnd;
        tooltip(h && IsWindow(h) && IsHwndTopmost(h) ? L"取消置顶" : L"置顶");
      } else {
        tooltip(L"置顶");
      }
    } else if (action == CardAction::Minimize) {
      if (action_card >= 0 && action_card < static_cast<int>(entries_.size())) {
        HWND h = entries_[static_cast<size_t>(action_card)].hwnd;
        tooltip(h && HwndUsageBlocked(h) ? LockedTooltipForHwnd(h) : L"最小化");
      } else {
        tooltip(L"最小化");
      }
    } else if (action == CardAction::Maximize) {
      if (action_card >= 0 && action_card < static_cast<int>(entries_.size())) {
        HWND h = entries_[static_cast<size_t>(action_card)].hwnd;
        if (h && HwndUsageBlocked(h)) {
          tooltip(LockedTooltipForHwnd(h));
        } else {
          tooltip(h && IsWindow(h) && IsHwndExpanded(h) ? L"还原" : L"最大化");
        }
      } else {
        tooltip(L"最大化");
      }
    } else if (action == CardAction::Close) {
      if (action_card >= 0 && action_card < static_cast<int>(entries_.size())) {
        HWND h = entries_[static_cast<size_t>(action_card)].hwnd;
        tooltip(h && HwndUsageBlocked(h) ? LockedTooltipForHwnd(h) : L"关闭窗口");
      } else {
        tooltip(L"关闭窗口");
      }
    } else {
      tooltip(L"");
    }
    if (mx::ui::Window* w = host_window()) {
      w->SyncTooltip();
    }
    if (hit >= 0 && hit < static_cast<int>(entries_.size()) && host_window() &&
        host_window()->hwnd()) {
      const mx::RectF card = CardRect(hit);
      const float dpi = host_window()->dpi();
      POINT tl = {static_cast<LONG>(mx::PxFromDip(card.x, dpi)),
                  static_cast<LONG>(mx::PxFromDip(card.y, dpi))};
      POINT br = {static_cast<LONG>(mx::PxFromDip(card.x + card.w, dpi)),
                  static_cast<LONG>(mx::PxFromDip(card.y + card.h, dpi))};
      ClientToScreen(host_window()->hwnd(), &tl);
      ClientToScreen(host_window()->hwnd(), &br);
      RECT card_screen = {tl.x, tl.y, br.x, br.y};
      ShowZoomPreview(entries_[static_cast<size_t>(hit)].hwnd,
                      entries_[static_cast<size_t>(hit)].title, card_screen);
    } else if (hit < 0) {
      // Empty panel area — close zoom (moving onto zoom uses a different HWND).
      POINT pt = {};
      GetCursorPos(&pt);
      HWND under = WindowFromPoint(pt);
      if (under != ZoomHwnd()) {
        HideZoomPreview();
      }
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (hot_index_ != -1 || hot_action_index_ != -1) {
      hot_index_ = -1;
      hot_action_index_ = -1;
      hot_action_ = CardAction::None;
      if (host_window()) {
        host_window()->Invalidate();
      }
    }
    tooltip(L"");
    if (mx::ui::Window* w = host_window()) {
      w->SyncTooltip();
    }
    pressed_index_ = -1;
    pressed_action_ = CardAction::None;
    // Leaving panel toward the zoom float: keep zoom until its own leave.
    POINT pt = {};
    GetCursorPos(&pt);
    if (WindowFromPoint(pt) != ZoomHwnd()) {
      HideZoomPreview();
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left) {
      return;
    }
    SyncVScrollBar();
    if (vscroll_.OnMouseDown(e)) {
      return;
    }
    CardAction action = CardAction::None;
    const int action_card = HitCardAction(e.x, e.y, &action);
    if (action_card >= 0 && action != CardAction::None) {
      pressed_index_ = action_card;
      pressed_action_ = action;
      return;
    }
    pressed_index_ = HitCard(e.x, e.y);
    pressed_action_ = CardAction::None;
  }

  void OnMouseUp(const mx::ui::MouseEvent& e) override {
    if (e.button == mx::ui::MouseButton::Left) {
      vscroll_.OnMouseUp(e);
    }
    if (e.button != mx::ui::MouseButton::Left) {
      return;
    }
    CardAction hit_action = CardAction::None;
    const int action_hit = HitCardAction(e.x, e.y, &hit_action);
    const int hit = HitCard(e.x, e.y);
    const int pressed = pressed_index_;
    const CardAction pressed_action = pressed_action_;
    pressed_index_ = -1;
    pressed_action_ = CardAction::None;

    if (pressed >= 0 && pressed == action_hit && pressed_action == hit_action &&
        pressed_action != CardAction::None &&
        pressed < static_cast<int>(entries_.size())) {
      HWND target = entries_[static_cast<size_t>(pressed)].hwnd;
      if (target && IsWindow(target)) {
        const bool usage_locked = HwndUsageBlocked(target);
        if (pressed_action == CardAction::Pin) {
          SetHwndTopmost(target, !IsHwndTopmost(target));
          RefreshEntryCapture(static_cast<size_t>(pressed));
          ScheduleRestoreSwitcherFocus();
        } else if (pressed_action == CardAction::Minimize) {
          if (!usage_locked && CanMinimizeHwnd(target)) {
            ShowWindow(target, SW_MINIMIZE);
            RefreshEntryCapture(static_cast<size_t>(pressed));
            ScheduleRestoreSwitcherFocus();
          }
        } else if (pressed_action == CardAction::Maximize) {
          if (!usage_locked && CanToggleHwndExpand(target)) {
            ToggleHwndExpand(target);
            RefreshEntryCapture(static_cast<size_t>(pressed));
            ScheduleRestoreSwitcherFocus();
          }
        } else if (pressed_action == CardAction::Close) {
          if (!usage_locked) {
            if (g_zoom_target == target) {
              HideZoomPreview();
            }
            RequestCloseHwnd(target);
            SuppressHwnd(target);
            RemoveEntryByHwnd(target);
            if (!filter_path_.empty() && entries_.empty()) {
              ScheduleHideSwitcher();
            } else {
              ClampScroll();
              if (host_window()) {
                host_window()->Invalidate();
              }
            }
          }
        }
      }
      return;
    }

    if (pressed < 0 || hit != pressed || pressed_action != CardAction::None ||
        hit >= static_cast<int>(entries_.size())) {
      return;
    }
    HWND target = entries_[static_cast<size_t>(hit)].hwnd;
    // Do not destroy this Window while MxUI is still dispatching mouse events.
    ScheduleActivateAndClose(target);
  }

  void OnMouseWheel(const mx::ui::MouseEvent& e) override {
    SyncVScrollBar();
    if (!NeedsScrollbar() || e.wheel_delta == 0) {
      return;
    }
    const float lines =
        static_cast<float>(e.wheel_delta) / static_cast<float>(WHEEL_DELTA);
    vscroll_.set_scroll_offset(vscroll_.scroll_offset() - lines * 48.f);
    vscroll_.ClampScroll();
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

 private:
  bool InvalidateStaleCaptures() {
    bool changed = false;
    for (auto& e : entries_) {
      if (!e.image || !e.hwnd || !IsWindow(e.hwnd)) {
        continue;
      }
      if (EntryCaptureStateMatches(e)) {
        continue;
      }
      e.image.reset();
      e.capture_w = 0;
      e.capture_h = 0;
      e.capture_iconic = false;
      changed = true;
    }
    if (changed) {
      MarkCapturesNeeded();
    }
    return changed;
  }

  void MarkCapturesNeeded() {
    for (const auto& e : entries_) {
      if (e.hwnd && IsWindow(e.hwnd) && !e.image) {
        capture_pending_ = true;
        return;
      }
    }
  }

  void EnsureCaptures(mx::Canvas& canvas) {
    if (!capture_pending_) {
      return;
    }
    bool still_missing = false;
    for (auto& e : entries_) {
      if (e.image) {
        continue;
      }
      if (!e.hwnd || !IsWindow(e.hwnd)) {
        continue;
      }
      std::vector<uint8_t> bgra;
      if (!CaptureWindowBgra(e.hwnd, kThumbPxW, kThumbPxH, &bgra)) {
        still_missing = true;
        continue;
      }
      auto img = std::make_unique<mx::Image>();
      if (img->CreateFromBgra(canvas, static_cast<UINT>(kThumbPxW),
                              static_cast<UINT>(kThumbPxH), bgra.data(),
                              static_cast<UINT>(kThumbPxW * 4))) {
        e.image = std::move(img);
        StoreEntryCaptureState(e);
      } else {
        still_missing = true;
      }
    }
    capture_pending_ = still_missing;
  }

  mx::RectF CardRect(int index) const {
    const int col = index % kCols;
    const int row = index / kCols;
    const float x = bounds_.x + kPad + static_cast<float>(col) * (kCardW + kGap);
    const float y = bounds_.y + kHeaderH + kPad +
                    static_cast<float>(row) * (kCardH + kGap) -
                    vscroll_.scroll_offset();
    return R(x, y, kCardW, kCardH);
  }

  static mx::RectF ThumbRectInCard(const mx::RectF& card) {
    return R(card.x + 6.f, card.y + 6.f, card.w - 12.f, kThumbH - 12.f);
  }

  int HitCard(float x, float y) const {
    if (y < bounds_.y + kHeaderH) {
      return -1;
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
      if (Contains(CardRect(static_cast<int>(i)), x, y)) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  int HitCardAction(float x, float y, CardAction* out_action) const {
    if (out_action) {
      *out_action = CardAction::None;
    }
    if (y < bounds_.y + kHeaderH) {
      return -1;
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
      const mx::RectF card = CardRect(static_cast<int>(i));
      if (Contains(CloseBtnRect(card), x, y)) {
        if (out_action) {
          *out_action = CardAction::Close;
        }
        return static_cast<int>(i);
      }
      if (Contains(MaximizeBtnRect(card), x, y)) {
        if (out_action) {
          *out_action = CardAction::Maximize;
        }
        return static_cast<int>(i);
      }
      if (Contains(MinimizeBtnRect(card), x, y)) {
        if (out_action) {
          *out_action = CardAction::Minimize;
        }
        return static_cast<int>(i);
      }
      if (Contains(PinBtnRect(card), x, y)) {
        if (out_action) {
          *out_action = CardAction::Pin;
        }
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  void RefreshEntryCapture(size_t index) {
    if (index >= entries_.size()) {
      return;
    }
    entries_[index].image.reset();
    entries_[index].capture_w = 0;
    entries_[index].capture_h = 0;
    entries_[index].capture_iconic = false;
    capture_pending_ = true;
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void PruneEntries() {
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [](const WinEntry& e) { return !e.hwnd || !IsWindow(e.hwnd); }),
        entries_.end());
    if (hot_index_ >= static_cast<int>(entries_.size())) {
      hot_index_ = -1;
    }
    if (hot_action_index_ >= static_cast<int>(entries_.size())) {
      hot_action_index_ = -1;
      hot_action_ = CardAction::None;
    }
  }

  void CleanupSuppressed() {
    for (auto it = suppressed_hwnds_.begin(); it != suppressed_hwnds_.end();) {
      if (!IsWindow(it->first) ||
          GetTickCount() - it->second >= kSwitcherSuppressHwndMs) {
        it = suppressed_hwnds_.erase(it);
      } else {
        ++it;
      }
    }
  }

  bool IsHwndSuppressed(HWND hwnd) const {
    if (!hwnd) {
      return false;
    }
    auto it = suppressed_hwnds_.find(hwnd);
    if (it == suppressed_hwnds_.end()) {
      return false;
    }
    if (!IsWindow(hwnd)) {
      return true;
    }
    if (GetTickCount() - it->second >= kSwitcherSuppressHwndMs) {
      return false;
    }
    return true;
  }

  void SuppressHwnd(HWND hwnd) {
    if (hwnd) {
      suppressed_hwnds_[hwnd] = GetTickCount();
    }
  }

  void RemoveEntryByHwnd(HWND hwnd) {
    if (!hwnd) {
      return;
    }
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [hwnd](const WinEntry& e) { return e.hwnd == hwnd; }),
        entries_.end());
    if (hot_index_ >= static_cast<int>(entries_.size())) {
      hot_index_ = -1;
    }
    if (hot_action_index_ >= static_cast<int>(entries_.size())) {
      hot_action_index_ = -1;
      hot_action_ = CardAction::None;
    }
    ClampScroll();
    SyncSwitcherHostWidth(entries_.size());
  }

  float ListContentHeight() const {
    return ContentHeightDip(entries_.empty() ? 1 : entries_.size());
  }

  bool NeedsScrollbar() const {
    return ListContentHeight() > bounds_.h && bounds_.h > 0.f;
  }

  mx::RectF ContentViewport() const {
    const float w = NeedsScrollbar()
                        ? (std::max)(0.f, bounds_.w - mx::ui::VerticalScrollbar::kWidth)
                        : bounds_.w;
    return R(bounds_.x, bounds_.y, w, bounds_.h);
  }

  void SyncVScrollBar() {
    vscroll_.set_content_height(ListContentHeight());
    vscroll_.set_viewport_height(bounds_.h);
    vscroll_.set_track_bounds(mx::RectF{
        bounds_.x + bounds_.w - mx::ui::VerticalScrollbar::kWidth, bounds_.y,
        mx::ui::VerticalScrollbar::kWidth, bounds_.h});
    vscroll_.ClampScroll();
  }

  void ClampScroll() {
    SyncVScrollBar();
  }

  std::vector<WinEntry> entries_;
  std::wstring filter_path_;
  std::unordered_map<HWND, DWORD> suppressed_hwnds_;
  mx::ui::VerticalScrollbar vscroll_;
  int hot_index_ = -1;
  int hot_action_index_ = -1;
  CardAction hot_action_ = CardAction::None;
  int pressed_index_ = -1;
  CardAction pressed_action_ = CardAction::None;
  bool capture_pending_ = false;
};

void RestoreSwitcherFocus() {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  HWND sw = g_window->hwnd();
  SetWindowPos(sw, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  SetForegroundWindow(sw);
  g_shown_tick = GetTickCount();
}

class RestoreSwitcherFocusTask : public Task {
 public:
  void Run() override { RestoreSwitcherFocus(); }
};

void ScheduleRestoreSwitcherFocus() {
  RestoreSwitcherFocus();
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new RestoreSwitcherFocusTask());
  }
}

void PlaceSwitcher(HWND strip_hwnd, const RECT& chip_screen, int width_dip,
                   int height_dip) {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  const float dpi = g_window->dpi();
  const int pw =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(width_dip), dpi)));
  const int ph =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(height_dip), dpi)));

  HMONITOR mon = MonitorFromWindow(strip_hwnd ? strip_hwnd : g_window->hwnd(),
                                   MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }

  int x = chip_screen.left;
  int y = chip_screen.top - ph - static_cast<int>(mx::PxFromDip(kStripGap, dpi));
  if (x + pw > work.right) {
    x = work.right - pw;
  }
  if (x < work.left) {
    x = work.left;
  }
  if (y < work.top) {
    y = work.top;
  }
  if (y + ph > chip_screen.top) {
    y = (std::max)(work.top, chip_screen.top - ph);
  }

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

bool WorkAreaForRef(HWND ref_hwnd, RECT* work) {
  if (!work) {
    return false;
  }
  HMONITOR mon = MonitorFromWindow(ref_hwnd ? ref_hwnd : GetDesktopWindow(),
                                   MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (mon && GetMonitorInfoW(mon, &mi)) {
    *work = mi.rcWork;
    return true;
  }
  work->left = 0;
  work->top = 0;
  work->right = GetSystemMetrics(SM_CXSCREEN);
  work->bottom = GetSystemMetrics(SM_CYSCREEN);
  return false;
}

void PlaceSwitcherCentered(HWND ref_hwnd, int width_dip, int height_dip) {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  const float dpi = g_window->dpi();
  const int pw =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(width_dip), dpi)));
  const int ph =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(height_dip), dpi)));

  RECT work = {};
  WorkAreaForRef(ref_hwnd ? ref_hwnd : g_window->hwnd(), &work);
  const int x = work.left + ((work.right - work.left) - pw) / 2;
  const int y = work.top + ((work.bottom - work.top) - ph) / 2;

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

void SyncSwitcherHostWidth(size_t entry_count) {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  const int want_w = PanelWidthDip(entry_count);
  const float dpi = g_window->dpi();
  RECT wr = {};
  GetWindowRect(g_window->hwnd(), &wr);
  const int cur_w_dip =
      static_cast<int>(std::round(mx::DipFromPx(static_cast<float>(wr.right - wr.left), dpi)));
  const int cur_h_dip =
      static_cast<int>(std::round(mx::DipFromPx(static_cast<float>(wr.bottom - wr.top), dpi)));
  if (cur_w_dip == want_w) {
    return;
  }
  if (g_switcher_placement == SwitcherPlacement::CenterOnScreen) {
    PlaceSwitcherCentered(g_switcher_strip_hwnd, want_w, cur_h_dip);
  } else {
    PlaceSwitcher(g_switcher_strip_hwnd, g_switcher_chip_screen, want_w, cur_h_dip);
  }
  g_window->RequestLayout();
}

int MaxPanelHeightDip(HWND strip_hwnd, const RECT& chip_screen) {
  HMONITOR mon =
      MonitorFromWindow(strip_hwnd ? strip_hwnd : nullptr, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }
  const float dpi = g_window ? g_window->dpi() : mx::kDipDpi;
  const float gap_px = mx::PxFromDip(kStripGap, dpi);
  const float avail_px =
      (std::max)(0.f, static_cast<float>(chip_screen.top) -
                          static_cast<float>(work.top) - gap_px);
  return (std::max)(
      static_cast<int>(kHeaderH + kPad * 2.f + kCardH),
      static_cast<int>(std::floor(mx::DipFromPx(avail_px, dpi))));
}

int MaxPanelHeightDipCentered(HWND ref_hwnd) {
  RECT work = {};
  WorkAreaForRef(ref_hwnd, &work);
  const float dpi = g_window ? g_window->dpi() : mx::kDipDpi;
  const float margin_px = mx::PxFromDip(48.f, dpi);
  const float avail_px =
      (std::max)(0.f, static_cast<float>(work.bottom - work.top) - margin_px);
  return (std::max)(
      static_cast<int>(kHeaderH + kPad * 2.f + kCardH),
      static_cast<int>(std::floor(mx::DipFromPx(avail_px, dpi))));
}

void EnsureWindow() {
  if (g_window && g_window->hwnd() && IsWindow(g_window->hwnd())) {
    return;
  }
  g_window = std::make_unique<mx::ui::Window>();
  g_window->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  // No corner radius: SetWindowRgn + D2D is enough risk; keep rectangular.
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  const int w = static_cast<int>(std::ceil(PanelContentWidth(kCols)));
  const int h = static_cast<int>(std::ceil(kHeaderH + kPad * 2.f + kCardH));
  if (!g_window->Create(L"Family Shell Windows", w, h, opt)) {
    g_window.reset();
    return;
  }
  g_window->set_theme("dark");

  LONG ex = GetWindowLongW(g_window->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  SetWindowLongW(g_window->hwnd(), GWL_EXSTYLE, ex);

  auto panel = std::make_unique<SwitcherPanel>();
  g_panel = panel.get();
  g_window->SetRoot(std::move(panel));
  g_window->SetFocusNode(g_panel);
  g_window->AddAccelerator("Esc", [] { ScheduleHideSwitcher(); });
  SetWindowSubclass(g_window->hwnd(), SwitcherWndSubclass, kSwitcherSubclassId, 0);
}

LRESULT CALLBACK SwitcherWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    HWND other = reinterpret_cast<HWND>(lparam);
    if (action == WA_INACTIVE && !minimized) {
      if (other && other == ZoomHwnd()) {
        return 0;
      }
      PostMessageW(hwnd, kMsgAutoHide, 0, 0);
    }
  } else if (msg == kMsgAutoHide) {
    if (!IsWindowVisible(hwnd)) {
      return 0;
    }
    const DWORD elapsed = GetTickCount() - g_shown_tick;
    if (elapsed < kSwitcherAutoHideGraceMs) {
      SetTimer(hwnd, kSwitcherAutoHideTimerId,
               kSwitcherAutoHideGraceMs - elapsed + 10, nullptr);
      return 0;
    }
    HWND fg = GetForegroundWindow();
    if (fg != hwnd && fg != ZoomHwnd()) {
      ScheduleHideSwitcher();
    }
    return 0;
  } else if (msg == WM_TIMER && wparam == kSwitcherAutoHideTimerId) {
    KillTimer(hwnd, kSwitcherAutoHideTimerId);
    PostMessageW(hwnd, kMsgAutoHide, 0, 0);
    return 0;
  } else if (msg == WM_TIMER && wparam == kSwitcherListRefreshTimerId) {
    if (g_panel) {
      g_panel->ResyncEntries();
    }
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class OpenSwitcherTask : public Task {
 public:
  OpenSwitcherTask(HWND strip, RECT chip, std::wstring filter_path = {},
                   SwitcherPlacement placement = SwitcherPlacement::NearAnchor)
      : strip_(strip),
        chip_(chip),
        filter_path_(std::move(filter_path)),
        placement_(placement) {}
  void Run() override { OpenSwitcherNow(strip_, chip_, filter_path_, placement_); }

  static void OpenSwitcherNow(HWND strip_hwnd, const RECT& chip_screen,
                              const std::wstring& filter_path = {},
                              SwitcherPlacement placement = SwitcherPlacement::NearAnchor) {
    if (IsWindowSwitcherOpen()) {
      HideWindowSwitcher();
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    EnsureWindow();
    if (!g_window || !g_window->hwnd()) {
      return;
    }

    std::vector<WinEntry> entries = CollectWinEntries(filter_path);
    if (!filter_path.empty() && entries.empty()) {
      return;
    }

    const bool centered = placement == SwitcherPlacement::CenterOnScreen;
    const int max_h = centered ? MaxPanelHeightDipCentered(strip_hwnd)
                               : MaxPanelHeightDip(strip_hwnd, chip_screen);
    const int content_h =
        static_cast<int>(std::ceil(ContentHeightDip(entries.size())));
    const int min_h = static_cast<int>(std::ceil(kHeaderH + kPad * 2.f + kCardH));
    const int want_h = (std::max)(min_h, (std::min)(max_h, content_h));
    const int want_w = PanelWidthDip(entries.size());

    g_switcher_placement = placement;
    g_switcher_chip_screen = chip_screen;
    g_switcher_strip_hwnd = strip_hwnd;

    if (centered) {
      PlaceSwitcherCentered(strip_hwnd, want_w, want_h);
    } else {
      PlaceSwitcher(strip_hwnd, chip_screen, want_w, want_h);
    }
    if (g_panel) {
      g_panel->SetFilterPath(filter_path);
      g_panel->SetEntries(std::move(entries));
      g_panel->StartListRefresh();
    }
    g_shown_tick = GetTickCount();
    g_window->Invalidate();
    SetForegroundWindow(g_window->hwnd());
  }

 private:
  HWND strip_;
  RECT chip_;
  std::wstring filter_path_;
  SwitcherPlacement placement_ = SwitcherPlacement::NearAnchor;
};

struct CollectGroupsCtx {
  std::vector<AltTabAppGroup> groups;
  std::map<std::string, size_t> index_by_id;
};

BOOL CALLBACK CollectGroupsProc(HWND hwnd, LPARAM lp) {
  auto* ctx = reinterpret_cast<CollectGroupsCtx*>(lp);
  if (!AltTabCandidate(hwnd)) {
    return TRUE;
  }
  const std::string id = AppIdForWindow(hwnd);
  if (id.empty()) {
    return TRUE;
  }
  auto it = ctx->index_by_id.find(id);
  if (it == ctx->index_by_id.end()) {
    AltTabAppGroup group;
    group.app_id = id;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    group.path = pid ? PathForPid(pid) : std::wstring();
    wchar_t title[512] = {};
    GetWindowTextW(hwnd, title, 512);
    group.title = title[0] ? title : FileLeaf(group.path);
    group.hwnds.push_back(hwnd);
    ctx->index_by_id[id] = ctx->groups.size();
    ctx->groups.push_back(std::move(group));
  } else {
    ctx->groups[it->second].hwnds.push_back(hwnd);
  }
  return TRUE;
}

std::vector<AltTabAppGroup> CollectAltTabAppGroupsImpl() {
  CollectGroupsCtx ctx;
  EnumWindows(CollectGroupsProc, reinterpret_cast<LPARAM>(&ctx));
  return ctx.groups;
}

}  // namespace

void ActivateHwnd(HWND hwnd) {
  ActivateHwndImpl(hwnd);
}

void ToggleAppWindowFromTaskbar(HWND hwnd) {
  ToggleAppWindowFromTaskbarImpl(hwnd);
}

void SetUsagePathBlockedQuery(UsagePathBlockedFn fn) { g_usage_path_blocked = fn; }

bool IsPathUsageBlocked(const std::wstring& path) { return PathUsageBlocked(path); }

bool IsHwndUsageBlocked(HWND hwnd) { return HwndUsageBlocked(hwnd); }

std::vector<AltTabAppGroup> CollectAltTabAppGroups() {
  return CollectAltTabAppGroupsImpl();
}

std::vector<HWND> EnumWindowsForAppPath(const std::wstring& path) {
  std::vector<HWND> out;
  if (path.empty()) {
    return out;
  }
  if (IsExplorerExecutablePath(path)) {
    return EnumExplorerFolderWindows();
  }
  AppPathEnumCtx ctx = {};
  FillAppPathCtx(path, &ctx);
  ctx.out = &out;
  EnumWindows(EnumAppPathProc, reinterpret_cast<LPARAM>(&ctx));
  return out;
}

void CloseWindowsForAppPath(const std::wstring& path) {
  if (PathUsageBlocked(path)) {
    return;
  }
  if (IsExplorerExecutablePath(path)) {
    for (HWND hwnd : EnumExplorerFolderWindows()) {
      CloseExplorerFolderWindow(hwnd);
    }
    return;
  }
  const auto hwnds = EnumWindowsForAppPath(path);
  for (HWND hwnd : hwnds) {
    if (hwnd && IsWindow(hwnd)) {
      RequestCloseHwnd(hwnd);
    }
  }
}

void ShowAppWindowPicker(HWND strip_hwnd, const RECT& anchor_screen,
                         const std::wstring& path, SwitcherPlacement placement) {
  if (path.empty()) {
    return;
  }
  if (IsWindowSwitcherOpen()) {
    HideWindowSwitcher();
  }
  if (!MessageLoop::current()) {
    OpenSwitcherTask::OpenSwitcherNow(strip_hwnd, anchor_screen, path, placement);
    return;
  }
  MessageLoop::current()->PostTask(
      new OpenSwitcherTask(strip_hwnd, anchor_screen, path, placement));
}

void HideWindowSwitcher() {
  HideZoomPreview();
  if (!g_window) {
    g_panel = nullptr;
    return;
  }
  if (g_window->hwnd()) {
    KillTimer(g_window->hwnd(), kSwitcherAutoHideTimerId);
    StopSwitcherListRefresh(g_window->hwnd());
    RemoveWindowSubclass(g_window->hwnd(), SwitcherWndSubclass, kSwitcherSubclassId);
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  g_window.reset();
  g_panel = nullptr;
}

bool IsWindowSwitcherOpen() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

void ToggleWindowSwitcher(HWND strip_hwnd, const RECT& chip_screen) {
  if (IsWindowSwitcherOpen()) {
    HideWindowSwitcher();
    return;
  }
  // Defer: opening a new MxUI window inside the strip's mouse handler re-enters
  // Win32/D2D and has crashed (0xC0000005).
  if (!MessageLoop::current()) {
    OpenSwitcherTask::OpenSwitcherNow(strip_hwnd, chip_screen);
    return;
  }
  MessageLoop::current()->PostTask(new OpenSwitcherTask(strip_hwnd, chip_screen));
}

bool IsShellUiHwnd(HWND hwnd) {
  return ShellUiHwnd(hwnd);
}

bool IsAltTabCandidate(HWND hwnd) {
  return AltTabCandidate(hwnd);
}

}  // namespace ui
}  // namespace family_shell
