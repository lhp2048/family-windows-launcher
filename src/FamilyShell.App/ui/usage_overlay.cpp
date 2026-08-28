#include "ui/usage_overlay.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <dwmapi.h>

#include "family_shell/usage_control.h"
#include "ui/app_toast.h"

#include "mx/ui/button.h"
#include "mx/ui/column.h"
#include "mx/ui/label.h"
#include "mx/ui/row.h"
#include "mx/ui/text_field.h"
#include "mx/ui/toast.h"
#include "mx/ui/window.h"

#pragma comment(lib, "Dwmapi.lib")

#ifndef ACCENT_ENABLE_ACRYLICBLURBEHIND
#define ACCENT_ENABLE_ACRYLICBLURBEHIND 4
#endif
#ifndef WCA_ACCENT_POLICY
#define WCA_ACCENT_POLICY 19
#endif

namespace family_shell {
namespace ui {
namespace {

struct AccentPolicy {
  int AccentState;
  int AccentFlags;
  int GradientColor;
  int AnimationId;
};

struct WindowCompositionAttributeData {
  int Attribute;
  PVOID Data;
  ULONG DataSize;
};

using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WindowCompositionAttributeData*);

constexpr UINT kWmUsageFgChanged = WM_APP + 90;
constexpr UINT kWmUsageRequestExtra = WM_APP + 91;

struct ExtraRequest {
  std::string app_id;
  int minutes = 15;
  std::wstring password;
};

struct OverlayEntry {
  HWND target = nullptr;
  std::string app_id;
  std::unique_ptr<mx::ui::Window> window;
  mx::ui::TextField* password = nullptr;
  mx::ui::Label* title = nullptr;
  mx::ui::Label* tip = nullptr;
  mx::ui::Label* status = nullptr;
};

std::map<HWND, OverlayEntry> g_overlays;
std::vector<std::string> g_blocked_ids;
std::map<std::string, UsageBlockReason> g_reasons;
UsageOverlayExtraHandler g_on_extra;
UsageAppDisplayNameFn g_app_display_name = nullptr;
std::string g_pinned_app_id;
HWND g_watch_host = nullptr;
HWINEVENTHOOK g_fg_hook = nullptr;

UsageBlockReason ReasonFor(const std::string& app_id) {
  auto it = g_reasons.find(app_id);
  if (it == g_reasons.end()) {
    return kUsageBlockNone;
  }
  return it->second;
}

void ReasonCopy(UsageBlockReason reason, const std::wstring& app_name,
                std::wstring* title, std::wstring* tip, std::wstring* status_hint) {
  const std::wstring who = app_name.empty() ? L"该应用" : app_name;
  if (reason == kUsageBlockOutsideWindow) {
    if (title) {
      *title = L"「" + who + L"」当前不在可用时段";
    }
    if (tip) {
      *tip = L"申请临时开放（从现在起延长可用，当日有效）";
    }
    if (status_hint) {
      *status_hint = L"临时开放当日有效，次日清零";
    }
  } else {
    if (title) {
      *title = L"「" + who + L"」今日可用时长已用完";
    }
    if (tip) {
      *tip = L"申请临时加时（增加今日额度，次日清零）";
    }
    if (status_hint) {
      *status_hint = L"临时加时计入今日额度，次日清零";
    }
  }
}

std::wstring DisplayNameForAppId(const std::string& app_id) {
  if (g_app_display_name) {
    const std::wstring name = g_app_display_name(app_id);
    if (!name.empty()) {
      return name;
    }
  }
  return app_id.empty() ? L"该应用" : L"该应用";
}

bool IsBlockedId(const std::string& id) {
  if (id.empty()) {
    return false;
  }
  for (const auto& b : g_blocked_ids) {
    if (b == id) {
      return true;
    }
  }
  return false;
}

std::string OverlayAppIdForHwnd(HWND hwnd) {
  for (const auto& kv : g_overlays) {
    if (!kv.second.window) {
      continue;
    }
    const HWND oh = kv.second.window->hwnd();
    if (oh == hwnd || IsChild(oh, hwnd)) {
      return kv.second.app_id;
    }
  }
  return {};
}

bool IsOverlayHwnd(HWND hwnd) {
  return !OverlayAppIdForHwnd(hwnd).empty();
}

std::wstring PathForProcess(DWORD pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) {
    return L"";
  }
  wchar_t buf[MAX_PATH] = {};
  DWORD n = MAX_PATH;
  std::wstring path;
  if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
    path = buf;
  }
  CloseHandle(h);
  return path;
}

std::string AppIdForHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return std::string();
  }
  // Focus on frost panel → map back to the blocked app.
  const std::string via_overlay = OverlayAppIdForHwnd(hwnd);
  if (!via_overlay.empty()) {
    return via_overlay;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (!pid) {
    return std::string();
  }
  return NormalizeUsageAppId(PathForProcess(pid));
}

bool IsCandidateTarget(HWND hwnd) {
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
    return false;
  }
  if (IsOverlayHwnd(hwnd)) {
    return false;
  }
  if (GetWindow(hwnd, GW_OWNER) != nullptr) {
    return false;
  }
  if (GetAncestor(hwnd, GA_ROOT) != hwnd) {
    return false;
  }
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  if (ex & WS_EX_TOOLWINDOW) {
    return false;
  }
  if (ex & WS_EX_NOACTIVATE) {
    return false;
  }
  wchar_t cls[128] = {};
  GetClassNameW(hwnd, cls, 128);
  if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
      wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
    return false;
  }
  return true;
}

void ApplyFrostedGlass(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  BOOL dark = TRUE;
  DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

  static SetWindowCompositionAttributeFn set_wca = nullptr;
  static bool resolved = false;
  if (!resolved) {
    resolved = true;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
      set_wca = reinterpret_cast<SetWindowCompositionAttributeFn>(
          GetProcAddress(user32, "SetWindowCompositionAttribute"));
    }
  }
  if (set_wca) {
    AccentPolicy policy = {};
    policy.AccentState = ACCENT_ENABLE_ACRYLICBLURBEHIND;
    policy.AccentFlags = 2;
    // AABBGGRR — soft dark acrylic
    policy.GradientColor = static_cast<int>(0xCC1A1C22);
    WindowCompositionAttributeData data = {};
    data.Attribute = WCA_ACCENT_POLICY;
    data.Data = &policy;
    data.DataSize = sizeof(policy);
    set_wca(hwnd, &data);
  }
  SetLayeredWindowAttributes(hwnd, 0, 230, LWA_ALPHA);
}

void PlaceOver(HWND overlay, HWND target) {
  if (!overlay || !target || !IsWindow(overlay) || !IsWindow(target)) {
    return;
  }
  RECT rc = {};
  GetWindowRect(target, &rc);
  // Size/move only — do NOT raise to HWND_TOP. Overlay is owned by |target|,
  // so Win32 keeps it above that window's band without covering other apps.
  SetWindowPos(overlay, nullptr, rc.left, rc.top, rc.right - rc.left,
               rc.bottom - rc.top,
               SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER);
  ApplyFrostedGlass(overlay);
}

void SetStatusForApp(const std::string& app_id, const std::wstring& msg) {
  std::wstring hint;
  ReasonCopy(ReasonFor(app_id), DisplayNameForAppId(app_id), nullptr, nullptr, &hint);
  for (auto& kv : g_overlays) {
    if (kv.second.app_id != app_id || !kv.second.status) {
      continue;
    }
    kv.second.status->text(msg.empty() ? hint : msg);
  }
}

void ToastForApp(const std::string& app_id, const std::wstring& msg) {
  for (auto& kv : g_overlays) {
    if (kv.second.app_id != app_id || !kv.second.window) {
      continue;
    }
    kv.second.window->ShowToast(
        MakeAppToast(msg, AppToastKind::Danger, 2.f));
  }
}

void ApplyExtraResult(const std::string& app_id, const std::wstring& err) {
  if (err.empty()) {
    SetStatusForApp(app_id, L"");
    return;
  }
  ToastForApp(app_id, err);
}

void ApplyReasonLabels(OverlayEntry* e) {
  if (!e) {
    return;
  }
  std::wstring title;
  std::wstring tip;
  std::wstring hint;
  ReasonCopy(ReasonFor(e->app_id), DisplayNameForAppId(e->app_id), &title, &tip, &hint);
  if (e->title) {
    e->title->text(title);
  }
  if (e->tip) {
    e->tip->text(tip);
  }
  if (e->status) {
    e->status->text(hint);
  }
}

void PostExtraRequest(const std::string& app_id, int minutes,
                      const std::wstring& password) {
  g_pinned_app_id = app_id;
  if (g_watch_host && IsWindow(g_watch_host)) {
    auto* heap = new ExtraRequest{app_id, minutes, password};
    if (!PostMessageW(g_watch_host, kWmUsageRequestExtra, 0,
                      reinterpret_cast<LPARAM>(heap))) {
      delete heap;
      g_pinned_app_id.clear();
    }
    return;
  }
  if (g_on_extra) {
    ApplyExtraResult(app_id, g_on_extra(app_id, minutes, password));
  }
  g_pinned_app_id.clear();
}

void EnsureOverlay(HWND target, const std::string& app_id) {
  auto it = g_overlays.find(target);
  if (it != g_overlays.end()) {
    it->second.app_id = app_id;
    ApplyReasonLabels(&it->second);
    PlaceOver(it->second.window->hwnd(), target);
    return;
  }

  RECT trc = {};
  GetWindowRect(target, &trc);
  const int px_w = (std::max)(320, static_cast<int>(trc.right - trc.left));
  const int px_h = (std::max)(200, static_cast<int>(trc.bottom - trc.top));

  OverlayEntry e;
  e.target = target;
  e.app_id = app_id;
  e.window = std::make_unique<mx::ui::Window>();
  e.window->set_quit_on_close(false);

  mx::ui::Window::WindowOptions opt;
  opt.owner = target;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = false;
  opt.center_on_owner = false;
  opt.resizable = false;
  opt.corner_radius = 0.f;
  opt.border_width = 0.f;
  if (!e.window->Create(L"Family Shell Lock", px_w, px_h, opt)) {
    return;
  }
  e.window->set_theme("dark");

  LONG oex = GetWindowLongW(e.window->hwnd(), GWL_EXSTYLE);
  oex |= WS_EX_TOOLWINDOW | WS_EX_LAYERED;
  oex &= ~(WS_EX_TOPMOST | WS_EX_NOACTIVATE);
  SetWindowLongW(e.window->hwnd(), GWL_EXSTYLE, oex);

  std::wstring title_txt;
  std::wstring tip_txt;
  std::wstring hint_txt;
  ReasonCopy(ReasonFor(app_id), DisplayNameForAppId(app_id), &title_txt, &tip_txt, &hint_txt);

  const mx::ColorF veil(0.08f, 0.09f, 0.12f, 0.55f);
  auto root = std::make_unique<mx::ui::Column>();
  root->padding(28.f)
      .spacing(16.f)
      .fill_width()
      .fill_height()
      .bg(veil)
      .h_align(mx::ui::Align::Center)
      .v_align(mx::ui::Align::Center);

  auto* card = new mx::ui::Column();
  card->padding(20.f)
      .spacing(12.f)
      .hug_width()
      .hug_height()
      .bg(mx::ColorF(0.12f, 0.13f, 0.16f, 0.88f))
      .h_align(mx::ui::Align::Center);

  auto* lab = new mx::ui::Label();
  lab->text(title_txt)
      .font_size(15.f)
      .align(mx::ui::TextAlign::Center)
      .wrap(true)
      .fixed_width(320.f)
      .hug_height();
  e.title = lab;
  card->AddChild(std::unique_ptr<mx::ui::Label>(lab));

  auto* tip = new mx::ui::Label();
  tip->text(tip_txt)
      .font_size(12.f)
      .align(mx::ui::TextAlign::Center)
      .wrap(true)
      .fixed_width(320.f)
      .hug_height();
  e.tip = tip;
  card->AddChild(std::unique_ptr<mx::ui::Label>(tip));

  auto* pwd = new mx::ui::TextField();
  pwd->placeholder(L"管理密码")
      .password(true)
      .preferred_size(280.f, 34.f);
  e.password = pwd;
  card->AddChild(std::unique_ptr<mx::ui::TextField>(pwd));

  auto* status = new mx::ui::Label();
  status->text(hint_txt)
      .font_size(11.f)
      .align(mx::ui::TextAlign::Center)
      .fixed_width(320.f)
      .hug_height();
  e.status = status;
  card->AddChild(std::unique_ptr<mx::ui::Label>(status));

  const std::string aid = app_id;
  mx::ui::TextField* pwd_ptr = pwd;

  auto make_min_btn = [aid, pwd_ptr](const wchar_t* label, int minutes) {
    auto* b = new mx::ui::Button();
    b->text(label)
        .preferred_size(88.f, 32.f)
        .variant(mx::ui::ButtonVariant::Primary)
        .on_click([aid, pwd_ptr, minutes] {
          std::wstring pass;
          if (pwd_ptr) {
            pass = pwd_ptr->text();
          }
          PostExtraRequest(aid, minutes, pass);
        });
    return b;
  };

  auto* row = new mx::ui::Row();
  row->spacing(8.f).hug_width().hug_height().h_align(mx::ui::Align::Center);
  row->AddChild(std::unique_ptr<mx::ui::Button>(make_min_btn(L"+5 分钟", 5)));
  row->AddChild(std::unique_ptr<mx::ui::Button>(make_min_btn(L"+15 分钟", 15)));
  row->AddChild(std::unique_ptr<mx::ui::Button>(make_min_btn(L"+30 分钟", 30)));
  card->AddChild(std::unique_ptr<mx::ui::Row>(row));

  root->AddChild(std::unique_ptr<mx::ui::Column>(card));

  e.window->SetRoot(std::move(root));
  PlaceOver(e.window->hwnd(), target);
  g_overlays[target] = std::move(e);
}

void CALLBACK ForegroundWinEvent(HWINEVENTHOOK /*hook*/, DWORD event, HWND /*hwnd*/,
                                 LONG /*id_object*/, LONG /*id_child*/,
                                 DWORD /*thread*/, DWORD /*time*/) {
  if (event != EVENT_SYSTEM_FOREGROUND || !g_watch_host || !IsWindow(g_watch_host)) {
    return;
  }
  PostMessageW(g_watch_host, kWmUsageFgChanged, 0, 0);
}

}  // namespace

void SetUsageOverlayExtraHandler(UsageOverlayExtraHandler fn) {
  g_on_extra = std::move(fn);
}

void SetUsageAppDisplayNameQuery(UsageAppDisplayNameFn fn) { g_app_display_name = fn; }

std::wstring UsageAppDisplayNameForId(const std::string& app_id) {
  return DisplayNameForAppId(app_id);
}

void StartUsageOverlayWatch(HWND host) {
  g_watch_host = host;
  if (g_fg_hook || !host) {
    return;
  }
  g_fg_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                              nullptr, &ForegroundWinEvent, 0, 0,
                              WINEVENT_OUTOFCONTEXT);
}

void StopUsageOverlayWatch() {
  if (g_fg_hook) {
    UnhookWinEvent(g_fg_hook);
    g_fg_hook = nullptr;
  }
  g_watch_host = nullptr;
}

bool HandleUsageOverlayWatchMessage(UINT msg, WPARAM /*wparam*/, LPARAM lparam) {
  if (msg == kWmUsageFgChanged) {
    SyncUsageOverlays(g_blocked_ids, g_reasons);
    return true;
  }
  if (msg == kWmUsageRequestExtra) {
    std::unique_ptr<ExtraRequest> req(reinterpret_cast<ExtraRequest*>(lparam));
    if (req && g_on_extra) {
      g_pinned_app_id = req->app_id;
      ApplyExtraResult(req->app_id,
                       g_on_extra(req->app_id, req->minutes, req->password));
    }
    g_pinned_app_id.clear();
    SyncUsageOverlays(g_blocked_ids, g_reasons);
    return true;
  }
  return false;
}

void ClearUsageOverlays() {
  g_overlays.clear();
  g_blocked_ids.clear();
  g_reasons.clear();
  g_pinned_app_id.clear();
}

void PinUsageOverlays(const std::string& app_id) { g_pinned_app_id = app_id; }

void UnpinUsageOverlays() { g_pinned_app_id.clear(); }

void SyncUsageOverlays(const std::vector<std::string>& blocked_app_ids,
                       const std::map<std::string, UsageBlockReason>& reasons) {
  g_blocked_ids = blocked_app_ids;
  g_reasons = reasons;

  std::map<HWND, bool> keep;
  EnumWindows(
      [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* keep_map = reinterpret_cast<std::map<HWND, bool>*>(lp);
        if (!IsCandidateTarget(hwnd)) {
          return TRUE;
        }
        const std::string id = AppIdForHwnd(hwnd);
        if (!IsBlockedId(id)) {
          return TRUE;
        }
        (*keep_map)[hwnd] = true;
        EnsureOverlay(hwnd, id);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&keep));

  for (auto it = g_overlays.begin(); it != g_overlays.end();) {
    if (keep.find(it->first) == keep.end() || !IsWindow(it->first)) {
      it = g_overlays.erase(it);
    } else {
      ++it;
    }
  }
}

}  // namespace ui
}  // namespace family_shell
