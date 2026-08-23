#include "ui/app_toast.h"

#include <memory>

#include "ui/apps_window.h"
#include "ui/app_usage_window.h"
#include "ui/settings_window.h"

#include "mx/ui.h"

namespace family_shell {
namespace ui {
namespace {

std::unique_ptr<mx::ui::Window> g_toast_host;

mx::ui::ToastVariant ToVariant(AppToastKind kind) {
  if (kind == AppToastKind::Success) {
    return mx::ui::ToastVariant::Success;
  }
  if (kind == AppToastKind::Danger) {
    return mx::ui::ToastVariant::Danger;
  }
  return mx::ui::ToastVariant::Info;
}

void ApplyAppToastPlacement(mx::ui::Toast& toast) {
  toast.anchor(mx::ui::ToastAnchor::TopCenter).margin(16.f);
}

std::unique_ptr<mx::ui::Toast> MakeAppToastImpl(const std::wstring& text,
                                                mx::ui::ToastVariant variant,
                                                float duration_sec) {
  auto toast = std::make_unique<mx::ui::Toast>();
  toast->text(text).variant(variant).duration_sec(duration_sec);
  ApplyAppToastPlacement(*toast);
  return toast;
}

}  // namespace

std::unique_ptr<mx::ui::Toast> MakeAppToast(const std::wstring& text,
                                            AppToastKind kind,
                                            float duration_sec) {
  return MakeAppToastImpl(text, ToVariant(kind), duration_sec);
}

std::unique_ptr<mx::ui::Toast> MakeAppToast(const std::wstring& text,
                                            mx::ui::ToastVariant variant,
                                            float duration_sec) {
  return MakeAppToastImpl(text, variant, duration_sec);
}

namespace {

void PresentOn(mx::ui::Window* window, const std::wstring& text, AppToastKind kind) {
  if (!window || !window->hwnd() || !IsWindow(window->hwnd())) {
    return;
  }
  window->ShowToast(MakeAppToast(text, kind));
}

mx::ui::Window* EnsureFallbackHost() {
  if (g_toast_host && g_toast_host->hwnd() && IsWindow(g_toast_host->hwnd())) {
    return g_toast_host.get();
  }
  g_toast_host = std::make_unique<mx::ui::Window>();
  g_toast_host->set_quit_on_close(false);

  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.resizable = false;
  opt.center_on_owner = false;
  opt.corner_radius = 0.f;
  opt.border_width = 0.f;
  if (!g_toast_host->Create(L"Family Shell Tip", 420, 96, opt)) {
    g_toast_host.reset();
    return nullptr;
  }
  g_toast_host->set_theme("dark");

  HWND hwnd = g_toast_host->hwnd();
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOPMOST;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  SetLayeredWindowAttributes(hwnd, 0, 1, LWA_ALPHA);

  HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  int x = 100;
  int y = 100;
  if (mon && GetMonitorInfoW(mon, &mi)) {
    const int w = 420;
    const int h = 96;
    x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    y = mi.rcWork.top + 24;
  }
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, 420, 96, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  return g_toast_host.get();
}

}  // namespace

void ShowAppToast(const std::wstring& text, AppToastKind kind) {
  if (text.empty()) {
    return;
  }
  if (ShowSettingsToast(text, kind)) {
    return;
  }
  if (ShowAppsToast(text, kind)) {
    return;
  }
  if (ShowAppUsageToast(text, kind)) {
    return;
  }
  if (mx::ui::Window* host = EnsureFallbackHost()) {
    PresentOn(host, text, kind);
  }
}

}  // namespace ui
}  // namespace family_shell
