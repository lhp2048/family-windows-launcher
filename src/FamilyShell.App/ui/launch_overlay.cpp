#include "ui/launch_overlay.h"

#include <commctrl.h>

#include "ui/window_switcher.h"

#include "mx/canvas.h"
#include "mx/ui/theme.h"
#include "mx/ui/window.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace family_shell {
namespace ui {
namespace {

constexpr UINT_PTR kAnimTimerId = 71;
constexpr UINT_PTR kPollTimerId = 72;
constexpr DWORD kFlyMs = 380;
constexpr DWORD kPollMs = 50;
constexpr DWORD kTimeoutMs = 8000;
constexpr DWORD kHandoffFadeMs = 220;
constexpr float kGhostSize = 40.f;
constexpr float kCardW = 240.f;
constexpr float kCardH = 148.f;
constexpr float kCardIcon = 52.f;
constexpr float kScrimAlpha = 0.48f;

float EaseOutCubic(float t) {
  const float u = 1.f - std::max(0.f, std::min(1.f, t));
  return 1.f - u * u * u;
}

std::vector<uint8_t> BgraFromHIcon(HICON icon, int size) {
  std::vector<uint8_t> out(static_cast<size_t>(size) * static_cast<size_t>(size) * 4, 0);
  if (!icon || size <= 0) {
    return out;
  }
  HDC screen = GetDC(nullptr);
  if (!screen) {
    return out;
  }
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = size;
  bi.bmiHeader.biHeight = -size;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!dib || !bits) {
    ReleaseDC(nullptr, screen);
    return out;
  }
  HDC mem = CreateCompatibleDC(screen);
  HGDIOBJ old = SelectObject(mem, dib);
  DrawIconEx(mem, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
  SelectObject(mem, old);
  memcpy(out.data(), bits, out.size());
  DeleteObject(dib);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return out;
}

class LaunchOverlayPanel;

std::unique_ptr<mx::ui::Window> g_window;
LaunchOverlayPanel* g_panel = nullptr;
std::wstring g_watch_path;
DWORD g_started_tick = 0;
bool g_active = false;
bool g_handoff = false;
DWORD g_handoff_tick = 0;
POINT g_monitor_origin = {};
float g_client_w = 1.f;
float g_client_h = 1.f;

class LaunchOverlayPanel : public mx::ui::Node {
 public:
  LaunchOverlayPanel() { fill_width().fill_height(); }

  void SetContent(std::wstring title, std::vector<uint8_t> icon_bgra, int icon_px,
                  POINT anchor_dip, float card_cx, float card_cy) {
    title_ = std::move(title);
    icon_bgra_ = std::move(icon_bgra);
    icon_px_ = icon_px;
    icon_.reset();
    anchor_ = anchor_dip;
    card_cx_ = card_cx;
    card_cy_ = card_cy;
    started_tick_ = GetTickCount();
    handoff_ = false;
    handoff_tick_ = 0;
  }

  void BeginHandoff() {
    if (handoff_) {
      return;
    }
    handoff_ = true;
    handoff_tick_ = GetTickCount();
  }

  void Paint(mx::Canvas& canvas) override {
    EnsureIcon(canvas);

    const DWORD now = GetTickCount();
    const float fly_t = handoff_ ? 1.f
                                 : EaseOutCubic(static_cast<float>(now - started_tick_) /
                                                static_cast<float>(kFlyMs));
    const float ghost_alpha = handoff_ ? 0.f : (fly_t < 0.92f ? 1.f : (1.f - fly_t) / 0.08f);

    float card_alpha = 0.f;
    float card_scale = 0.88f;
    if (fly_t >= 1.f) {
      card_alpha = 1.f;
      card_scale = 1.f;
    } else if (fly_t > 0.55f) {
      const float u = (fly_t - 0.55f) / 0.45f;
      card_alpha = u;
      card_scale = 0.88f + 0.12f * u;
    }
    if (handoff_) {
      const float fade =
          static_cast<float>(now - handoff_tick_) / static_cast<float>(kHandoffFadeMs);
      card_alpha *= std::max(0.f, 1.f - fade);
    }

    float scrim_alpha = 0.f;
    if (handoff_) {
      const float fade =
          static_cast<float>(now - handoff_tick_) / static_cast<float>(kHandoffFadeMs);
      scrim_alpha = kScrimAlpha * std::max(0.f, 1.f - fade);
    } else {
      const float ramp = std::min(1.f, fly_t / 0.22f);
      scrim_alpha = kScrimAlpha * ramp;
    }
    if (scrim_alpha > 0.001f && bounds_.w > 0.f && bounds_.h > 0.f) {
      canvas.FillRect(bounds_, mx::ColorF{0.f, 0.f, 0.f, scrim_alpha});
    }

    const float gx = anchor_.x + (card_cx_ - anchor_.x) * fly_t;
    const float gy = anchor_.y + (card_cy_ - kCardIcon * 0.5f - anchor_.y) * fly_t;

    if (ghost_alpha > 0.01f && icon_ && !icon_->empty()) {
      const float gs = kGhostSize;
      mx::RectF gr{gx - gs * 0.5f, gy - gs * 0.5f, gs, gs};
      canvas.DrawImage(*icon_, gr);
    }

    if (card_alpha > 0.01f) {
      const auto& th = mx::ui::Theme::Active();
      const float cw = kCardW * card_scale;
      const float ch = kCardH * card_scale;
      mx::RectF card{card_cx_ - cw * 0.5f, card_cy_ - ch * 0.5f, cw, ch};

      const mx::ColorF panel_fill{18.f / 255.f, 24.f / 255.f, 30.f / 255.f, card_alpha};
      const mx::ColorF border{1.f, 1.f, 1.f, 0.08f * card_alpha};
      canvas.FillRoundedRect(card, 18.f, 18.f, panel_fill);
      canvas.DrawRoundedRect(card, 18.f, 18.f, border, 1.f);

      if (icon_ && !icon_->empty()) {
        const float is = kCardIcon * card_scale;
        mx::RectF ir{card_cx_ - is * 0.5f, card.y + 18.f * card_scale, is, is};
        canvas.DrawImage(*icon_, ir);
      }

      mx::ColorF text_c = th.text;
      text_c.a *= card_alpha;
      const float title_y = card.y + (18.f + kCardIcon + 8.f) * card_scale;
      canvas.DrawText(title_, mx::RectF{card.x + 16.f * card_scale, title_y,
                                        card.w - 32.f * card_scale, 20.f * card_scale},
                      text_c, 16.f * card_scale, th.font_ui.c_str(), mx::TextHAlign::Center);

      mx::ColorF sub_c = th.text_muted;
      sub_c.a *= card_alpha * 0.85f;
      canvas.DrawText(L"正在启动",
                      mx::RectF{card.x + 16.f * card_scale, title_y + 22.f * card_scale,
                                card.w - 32.f * card_scale, 16.f * card_scale},
                      sub_c, 12.f * card_scale, th.font_ui.c_str(), mx::TextHAlign::Center);

      const int phase = static_cast<int>((now / 180) % 3);
      const float dot_y = card.y + card.h - 22.f * card_scale;
      const float dot_gap = 10.f * card_scale;
      const float dots_w = dot_gap * 2.f;
      float dot_x = card_cx_ - dots_w * 0.5f;
      for (int i = 0; i < 3; ++i) {
        mx::ColorF dot = th.accent;
        dot.a *= card_alpha * (i == phase ? 1.f : 0.35f);
        mx::RectF dr{dot_x, dot_y, 6.f * card_scale, 6.f * card_scale};
        canvas.FillRoundedRect(dr, 3.f, 3.f, dot);
        dot_x += dot_gap;
      }
    }
  }

 private:
  void EnsureIcon(mx::Canvas& canvas) {
    if (icon_ || icon_bgra_.empty() || icon_px_ <= 0) {
      return;
    }
    icon_ = std::make_unique<mx::Image>();
    if (!icon_->CreateFromBgra(canvas, static_cast<UINT>(icon_px_), static_cast<UINT>(icon_px_),
                                icon_bgra_.data(),
                                static_cast<UINT>(icon_px_) * 4)) {
      icon_.reset();
    }
  }

  std::wstring title_;
  std::vector<uint8_t> icon_bgra_;
  int icon_px_ = 0;
  std::unique_ptr<mx::Image> icon_;
  POINT anchor_ = {};
  float card_cx_ = 0.f;
  float card_cy_ = 0.f;
  DWORD started_tick_ = 0;
  bool handoff_ = false;
  DWORD handoff_tick_ = 0;
};

void StopTimers() {
  if (g_window && g_window->hwnd()) {
    KillTimer(g_window->hwnd(), kAnimTimerId);
    KillTimer(g_window->hwnd(), kPollTimerId);
  }
}

void FinishOverlay() {
  StopTimers();
  g_active = false;
  g_handoff = false;
  g_watch_path.clear();
  if (g_window && g_window->hwnd()) {
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
}

class HideLaunchOverlayTask : public Task {
 public:
  void Run() override { FinishOverlay(); }
};

void OnPollTimer() {
  if (!g_active || g_watch_path.empty()) {
    return;
  }
  if (GetTickCount() - g_started_tick > kTimeoutMs) {
    FinishOverlay();
    return;
  }
  const auto hwnds = EnumWindowsForAppPath(g_watch_path);
  if (!hwnds.empty()) {
    g_handoff = true;
    g_handoff_tick = GetTickCount();
    if (g_panel) {
      g_panel->BeginHandoff();
    }
    if (g_window) {
      g_window->Invalidate();
    }
  }
}

void OnAnimTimer() {
  if (!g_active) {
    return;
  }
  if (g_handoff && g_handoff_tick != 0 &&
      GetTickCount() - g_handoff_tick >= kHandoffFadeMs) {
    FinishOverlay();
    return;
  }
  if (g_window) {
    g_window->Invalidate();
  }
}

LRESULT CALLBACK OverlaySubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR) {
  if (msg == WM_TIMER) {
    if (wparam == kAnimTimerId) {
      OnAnimTimer();
      return 0;
    }
    if (wparam == kPollTimerId) {
      OnPollTimer();
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

bool EnsureOverlayWindow() {
  if (g_window && g_window->hwnd() && IsWindow(g_window->hwnd())) {
    return g_panel != nullptr;
  }

  g_window = std::make_unique<mx::ui::Window>();
  g_window->set_quit_on_close(false);
  g_window->set_theme("dark");

  if (!g_window->CreateLayeredOverlay(800, 600)) {
    g_window.reset();
    g_panel = nullptr;
    return false;
  }

  HWND hwnd = g_window->hwnd();
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TRANSPARENT;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  SetWindowSubclass(hwnd, OverlaySubclass, 77, 0);

  auto panel = std::make_unique<LaunchOverlayPanel>();
  g_panel = panel.get();
  g_window->SetRoot(std::move(panel));
  return true;
}

void PlaceOnMonitor(const RECT& anchor_screen) {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  POINT apt = {static_cast<LONG>((anchor_screen.left + anchor_screen.right) / 2),
               static_cast<LONG>((anchor_screen.top + anchor_screen.bottom) / 2)};
  HMONITOR mon = MonitorFromPoint(apt, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (!mon || !GetMonitorInfoW(mon, &mi)) {
    return;
  }

  g_monitor_origin.x = mi.rcMonitor.left;
  g_monitor_origin.y = mi.rcMonitor.top;
  const int pw = mi.rcMonitor.right - mi.rcMonitor.left;
  const int ph = mi.rcMonitor.bottom - mi.rcMonitor.top;

  const float dpi = g_window->dpi();
  g_client_w = mx::DipFromPx(static_cast<float>(pw), dpi);
  g_client_h = mx::DipFromPx(static_cast<float>(ph), dpi);

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, mi.rcMonitor.left, mi.rcMonitor.top, pw, ph,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
  g_window->Invalidate();
}

class ShowLaunchTask : public Task {
 public:
  ShowLaunchTask(std::wstring path, std::wstring title, HICON icon, RECT anchor)
      : path_(std::move(path)),
        title_(std::move(title)),
        icon_(icon),
        anchor_(anchor) {}

  void Run() override {
    if (path_.empty()) {
      return;
    }
    StopTimers();
    g_active = false;
    g_handoff = false;
    g_watch_path.clear();

    if (!EnsureOverlayWindow() || !g_window || !g_panel) {
      return;
    }

    PlaceOnMonitor(anchor_);

    const float dpi = g_window->dpi();
    const float anchor_px_x =
        static_cast<float>((anchor_.left + anchor_.right) / 2 - g_monitor_origin.x);
    const float anchor_px_y =
        static_cast<float>((anchor_.top + anchor_.bottom) / 2 - g_monitor_origin.y);
    const POINT anchor_dip = {
        static_cast<LONG>(mx::DipFromPx(anchor_px_x, dpi)),
        static_cast<LONG>(mx::DipFromPx(anchor_px_y, dpi))};

    const float card_cx = g_client_w * 0.5f;
    const float card_cy = g_client_h * 0.58f;

    const int icon_px = 64;
    std::vector<uint8_t> bgra;
    if (icon_) {
      bgra = BgraFromHIcon(icon_, icon_px);
    }

    g_panel->SetContent(title_, std::move(bgra), icon_px, anchor_dip, card_cx, card_cy);
    g_watch_path = path_;
    g_started_tick = GetTickCount();
    g_active = true;

    HWND hwnd = g_window->hwnd();
    SetTimer(hwnd, kAnimTimerId, 33, nullptr);
    SetTimer(hwnd, kPollTimerId, kPollMs, nullptr);
    g_window->Invalidate();
  }

 private:
  std::wstring path_;
  std::wstring title_;
  HICON icon_;
  RECT anchor_;
};

}  // namespace

void ShowLaunchOverlay(const std::wstring& app_path, const std::wstring& title, HICON icon,
                       const RECT& anchor_screen) {
  if (app_path.empty()) {
    return;
  }
  RECT anchor = anchor_screen;
  if (anchor.left >= anchor.right || anchor.top >= anchor.bottom) {
    const int cx = GetSystemMetrics(SM_CXSCREEN) / 2;
    const int cy = GetSystemMetrics(SM_CYSCREEN) / 2;
    anchor = {cx - 20, cy - 20, cx + 20, cy + 20};
  }

  std::wstring display_title = title;
  if (display_title.empty()) {
    const size_t slash = app_path.find_last_of(L"\\/");
    display_title = (slash == std::wstring::npos) ? app_path : app_path.substr(slash + 1);
  }

  auto* task = new ShowLaunchTask(app_path, display_title, icon, anchor);
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(task);
  } else {
    task->Run();
    delete task;
  }
}

void HideLaunchOverlay() {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new HideLaunchOverlayTask());
  } else {
    FinishOverlay();
  }
}

bool IsLaunchOverlayActive() { return g_active; }

}  // namespace ui
}  // namespace family_shell
