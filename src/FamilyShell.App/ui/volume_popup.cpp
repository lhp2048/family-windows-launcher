#include "ui/volume_popup.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include <commctrl.h>

#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "mx/ui.h"
#include "ui/calendar_popup.h"
#include "ui/task_strip.h"
#include "ui/volume_control.h"
#include "ui/window_switcher.h"

namespace family_shell {
namespace ui {
namespace {

// Win10-style flyout: device title + [icon | horizontal slider | number].
constexpr float kPad = 8.f;
constexpr float kStripGap = 6.f;
constexpr float kPanelW = 280.f;
constexpr float kPanelH = 58.f;
constexpr float kTitleH = 14.f;
constexpr float kRowH = 26.f;
constexpr float kIconBtn = 22.f;
constexpr float kValueW = 24.f;
constexpr UINT_PTR kVolSubclassId = 46;
constexpr UINT kMsgVolAutoHide = WM_APP + 80;
constexpr UINT_PTR kVolAutoHideTimerId = 9203;
constexpr DWORD kVolAutoHideGraceMs = 300;

std::unique_ptr<mx::ui::Window> g_window;
mx::ui::Slider* g_slider = nullptr;
mx::ui::Label* g_device = nullptr;
mx::ui::Label* g_value = nullptr;
mx::ui::Button* g_mute = nullptr;
bool g_syncing = false;
DWORD g_shown_tick = 0;

float PanelHeightDip() { return kPanelH; }

void InvalidateStrip() {
  InvalidateAllTaskStrips();
}

void UpdateValueLabel(float level, bool muted) {
  if (!g_value) {
    return;
  }
  wchar_t buf[16];
  if (muted) {
    swprintf_s(buf, L"0");
  } else {
    swprintf_s(buf, L"%d", static_cast<int>(level * 100.f + 0.5f));
  }
  g_value->text(buf);
  g_value->Invalidate();
}

void UpdateMuteButton(const MasterVolumeState& st) {
  if (!g_mute) {
    return;
  }
  g_mute->text(VolumeTrayIconGlyph(st));
  g_mute->Invalidate();
}

void SyncUiFromSystem() {
  MasterVolumeState st;
  if (!QueryMasterVolume(&st) || !st.ok) {
    if (g_device) {
      g_device->text(L"无法读取音量");
      g_device->Invalidate();
    }
    return;
  }
  if (g_device) {
    g_device->text(st.device_name.empty() ? L"扬声器" : st.device_name.c_str());
    g_device->Invalidate();
  }
  g_syncing = true;
  if (g_slider) {
    g_slider->value(st.level);
  }
  g_syncing = false;
  UpdateValueLabel(st.level, st.muted);
  UpdateMuteButton(st);
}

void PrepareVolumeUiBeforeShow() {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  ShowWindow(g_window->hwnd(), SW_HIDE);
  SyncUiFromSystem();
  g_window->RequestLayout();
  UpdateWindow(g_window->hwnd());
}

void OnVolumeChanged(float level) {
  if (g_syncing) {
    return;
  }
  SetMasterVolumeLevel(level);
  MasterVolumeState st;
  if (QueryMasterVolume(&st) && st.ok) {
    UpdateValueLabel(st.level, st.muted);
    UpdateMuteButton(st);
  } else {
    UpdateValueLabel(level, false);
  }
  InvalidateStrip();
}

void ToggleMute() {
  MasterVolumeState st;
  if (!QueryMasterVolume(&st) || !st.ok) {
    return;
  }
  SetMasterVolumeMuted(!st.muted);
  SyncUiFromSystem();
  InvalidateStrip();
}

void PlaceVolume(HWND strip_hwnd, const RECT& volume_screen, int width_dip,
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

  const int edge = static_cast<int>(std::ceil(mx::PxFromDip(8.f, dpi)));
  int x = work.right - pw - edge;
  int y = volume_screen.top - ph - static_cast<int>(mx::PxFromDip(kStripGap, dpi));
  if (x < work.left) {
    x = work.left;
  }
  if (y < work.top) {
    y = work.top;
  }
  if (y + ph > volume_screen.top) {
    y = (std::max)(work.top, volume_screen.top - ph);
  }

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

class HideVolumeTask : public Task {
 public:
  void Run() override { HideVolumePopup(); }
};

void ScheduleHideVolume() {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new HideVolumeTask());
  } else {
    HideVolumePopup();
  }
}

LRESULT CALLBACK VolumeWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR, DWORD_PTR);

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
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  const int w = static_cast<int>(std::ceil(kPanelW));
  const int h = static_cast<int>(std::ceil(PanelHeightDip()));
  if (!g_window->Create(L"Family Shell Volume", w, h, opt)) {
    g_window.reset();
    return;
  }
  g_window->set_theme("dark");
  ShowWindow(g_window->hwnd(), SW_HIDE);

  LONG ex = GetWindowLongW(g_window->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  SetWindowLongW(g_window->hwnd(), GWL_EXSTYLE, ex);

  MasterVolumeState init_st;
  QueryMasterVolume(&init_st);
  const bool init_ok = init_st.ok;
  const float init_level = init_ok ? init_st.level : 0.f;
  const bool init_muted = init_ok && init_st.muted;

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(kPad).spacing(6.f).fill_width().fill_height();

  g_device = new mx::ui::Label();
  g_device->text(init_ok ? (init_st.device_name.empty() ? L"扬声器"
                                                        : init_st.device_name.c_str())
                         : L"扬声器")
      .font_size(11.f)
      .trim(mx::ui::TextTrim::End)
      .color(mx::ui::Theme::Active().text)
      .fill_width()
      .fixed_height(kTitleH);
  root->AddChild(std::unique_ptr<mx::ui::Label>(g_device));

  auto* row = new mx::ui::Row();
  row->spacing(8.f).fill_width().fixed_height(kRowH).v_align(mx::ui::Align::Center);

  g_mute = new mx::ui::Button();
  g_mute->text(init_ok ? VolumeTrayIconGlyph(init_st) : L"\xE767")
      .preferred_size(kIconBtn, kIconBtn)
      .variant(mx::ui::ButtonVariant::Secondary);
  g_mute->on_click([] { ToggleMute(); });
  row->AddChild(std::unique_ptr<mx::ui::Button>(g_mute));

  g_slider = new mx::ui::Slider();
  g_slider->orientation(mx::ui::SliderOrientation::Horizontal)
      .value(init_level)
      .step(0.01f)
      .fill_width()
      .weight(1.f)
      .fixed_height(kRowH);
  g_slider->on_changed([](float v) { OnVolumeChanged(v); });
  row->AddChild(std::unique_ptr<mx::ui::Slider>(g_slider));

  wchar_t init_value[16];
  if (init_muted) {
    swprintf_s(init_value, L"0");
  } else {
    swprintf_s(init_value, L"%d", static_cast<int>(init_level * 100.f + 0.5f));
  }
  g_value = new mx::ui::Label();
  g_value->text(init_value)
      .font_size(11.f)
      .color(mx::ui::Theme::Active().text)
      .align(mx::ui::TextAlign::Right)
      .fixed_width(kValueW)
      .fixed_height(kRowH);
  row->AddChild(std::unique_ptr<mx::ui::Label>(g_value));

  root->AddChild(std::unique_ptr<mx::ui::Row>(row));

  g_window->SetRoot(std::move(root));
  g_window->SetFocusNode(g_slider);
  g_window->AddAccelerator("Esc", [] { ScheduleHideVolume(); });
  SetWindowSubclass(g_window->hwnd(), VolumeWndSubclass, kVolSubclassId, 0);
  PrepareVolumeUiBeforeShow();
}

LRESULT CALLBACK VolumeWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    if (action == WA_INACTIVE && !minimized) {
      PostMessageW(hwnd, kMsgVolAutoHide, 0, 0);
    }
  } else if (msg == kMsgVolAutoHide) {
    if (!IsWindowVisible(hwnd)) {
      return 0;
    }
    SetTimer(hwnd, kVolAutoHideTimerId, kVolAutoHideGraceMs, nullptr);
  } else if (msg == WM_TIMER && wparam == kVolAutoHideTimerId) {
    KillTimer(hwnd, kVolAutoHideTimerId);
    if (GetTickCount() - g_shown_tick < kVolAutoHideGraceMs) {
      return 0;
    }
    HWND fg = GetForegroundWindow();
    if (fg == hwnd) {
      return 0;
    }
    ScheduleHideVolume();
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class OpenVolumeTask : public Task {
 public:
  OpenVolumeTask(HWND strip, RECT volume) : strip_(strip), volume_(volume) {}

  void Run() override { OpenNow(strip_, volume_); }

  static void OpenNow(HWND strip_hwnd, const RECT& volume_screen) {
    if (IsWindowSwitcherOpen()) {
      HideWindowSwitcher();
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    EnsureWindow();
    if (!g_window || !g_window->hwnd()) {
      return;
    }
    PrepareVolumeUiBeforeShow();
    const int want_w = static_cast<int>(std::ceil(kPanelW));
    const int want_h = static_cast<int>(std::ceil(PanelHeightDip()));
    PlaceVolume(strip_hwnd, volume_screen, want_w, want_h);
    g_shown_tick = GetTickCount();
    SetForegroundWindow(g_window->hwnd());
    if (strip_hwnd) {
      InvalidateRect(strip_hwnd, nullptr, FALSE);
    }
  }

 private:
  HWND strip_;
  RECT volume_;
};

}  // namespace

void HideVolumePopup() {
  if (!g_window) {
    g_slider = nullptr;
    g_device = nullptr;
    g_value = nullptr;
    g_mute = nullptr;
    return;
  }
  if (g_window->hwnd()) {
    KillTimer(g_window->hwnd(), kVolAutoHideTimerId);
    RemoveWindowSubclass(g_window->hwnd(), VolumeWndSubclass, kVolSubclassId);
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  g_window.reset();
  g_slider = nullptr;
  g_device = nullptr;
  g_value = nullptr;
  g_mute = nullptr;
  InvalidateStrip();
}

bool IsVolumePopupOpen() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

void ToggleVolumePopup(HWND strip_hwnd, const RECT& volume_screen) {
  if (IsVolumePopupOpen()) {
    HideVolumePopup();
    return;
  }
  if (!MessageLoop::current()) {
    OpenVolumeTask::OpenNow(strip_hwnd, volume_screen);
    return;
  }
  MessageLoop::current()->PostTask(new OpenVolumeTask(strip_hwnd, volume_screen));
}

}  // namespace ui
}  // namespace family_shell
