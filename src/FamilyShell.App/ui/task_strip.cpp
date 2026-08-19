#include "ui/task_strip.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <commctrl.h>

#include "mx/async/awaiters.h"
#include "mx/canvas.h"
#include "mx/ui/node.h"
#include "mx/ui/theme.h"
#include "mx/ui/window.h"
#include "base/at_exit.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/lunar_util.h"
#include "ui/shell_popup_menu.h"

#pragma comment(lib, "Comctl32.lib")

namespace family_shell {
namespace ui {
namespace {

enum {
  kChipApps = 0,
  kChipSettings = 1,
  kChipCount = 2,
  kChipPad = 6,
  kChipGap = 6
};

constexpr UINT_PTR kStripSubclassId = 43;
constexpr UINT_PTR kStripTimerId = 1;

TaskStripCallbacks g_callbacks = {};
std::unique_ptr<mx::ui::Window> g_strip_window;
class TaskStripPanel;
TaskStripPanel* g_strip_panel = nullptr;
bool g_aura_inited = false;
base::AtExitManager* g_at_exit = nullptr;

mx::RectF R(float x, float y, float w, float h) {
  return mx::RectF{x, y, w, h};
}

float MonitorDpiAt(int x, int y) {
  POINT pt = {x, y};
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
  static GetDpiForMonitorFn fn = nullptr;
  static bool looked_up = false;
  if (!looked_up) {
    looked_up = true;
    HMODULE shcore = LoadLibraryW(L"Shcore.dll");
    if (shcore) {
      fn = reinterpret_cast<GetDpiForMonitorFn>(
          GetProcAddress(shcore, "GetDpiForMonitor"));
    }
  }
  UINT dpi_x = 96;
  UINT dpi_y = 96;
  // MDT_EFFECTIVE_DPI == 0
  if (fn && SUCCEEDED(fn(mon, 0, &dpi_x, &dpi_y)) && dpi_x > 0) {
    return static_cast<float>(dpi_x);
  }
  return mx::kDipDpi;
}

int PxToCreateDip(int px, float dpi) {
  return (std::max)(
      1, static_cast<int>(std::ceil(
             mx::DipFromPx(static_cast<float>((std::max)(1, px)), dpi))));
}

bool Contains(const mx::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

const wchar_t* UiFace() {
  return mx::ui::Theme::Active().font_ui.c_str();
}

int ChipSideFromH(int strip_h) {
  const int side = strip_h - kChipPad * 2;
  return side > 20 ? side : strip_h;
}

mx::RectF ChipRectAt(int chip, int strip_h) {
  const int side = ChipSideFromH(strip_h);
  const int y = (strip_h - side) / 2;
  const int x = kChipPad + chip * (side + kChipGap);
  return R(static_cast<float>(x), static_cast<float>(y), static_cast<float>(side),
           static_cast<float>(side));
}

bool QueryBattery(bool* present, bool* charging, int* percent) {
  SYSTEM_POWER_STATUS sps = {};
  if (!GetSystemPowerStatus(&sps)) {
    return false;
  }
  *present = false;
  *charging = false;
  *percent = 0;
  if ((sps.BatteryFlag & 128) != 0) {
    return true;
  }
  if (sps.BatteryLifePercent > 100) {
    return true;
  }
  *present = true;
  *percent = static_cast<int>(sps.BatteryLifePercent);
  *charging = (sps.ACLineStatus == 1) || ((sps.BatteryFlag & 8) != 0);
  return true;
}

void RunAppsCallback() {
  if (g_callbacks.on_apps) {
    g_callbacks.on_apps();
  }
}

void RunSettingsCallback() {
  if (g_callbacks.on_settings) {
    g_callbacks.on_settings();
  }
}

class FunctionTask : public Task {
 public:
  explicit FunctionTask(void (*fn)()) : fn_(fn) {}
  void Run() override {
    if (fn_) {
      fn_();
    }
  }

 private:
  void (*fn_)();
};

void StyleStripWindow(HWND hwnd, int x, int y, int w, int h) {
  if (!hwnd) {
    return;
  }
  LONG style = GetWindowLongW(hwnd, GWL_STYLE);
  style &= ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
             WS_MAXIMIZEBOX | WS_SYSMENU);
  style |= WS_POPUP | WS_CLIPCHILDREN;
  SetWindowLongW(hwnd, GWL_STYLE, style);
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

LRESULT CALLBACK StripWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                  UINT_PTR, DWORD_PTR) {
  if (msg == WM_TIMER && wparam == kStripTimerId) {
    if (g_strip_window) {
      g_strip_window->Invalidate();
    }
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class TaskStripPanel : public mx::ui::Node {
 public:
  explicit TaskStripPanel(int strip_h) : strip_h_(strip_h) {
    fill_width().fill_height();
  }

  ~TaskStripPanel() override {
    if (g_strip_panel == this) {
      g_strip_panel = nullptr;
    }
  }

  void SetStripHeight(int strip_h) { strip_h_ = strip_h; }

  mx::ui::SizeF Measure(float max_w, float max_h) override {
    return ResolveSize(max_w, max_h, max_w, max_h);
  }

  void Paint(mx::Canvas& canvas) override {
    const float w = bounds_.w;
    const float h = bounds_.h > 0.f ? bounds_.h : static_cast<float>(strip_h_);
    strip_h_ = static_cast<int>(h);
    const int scale = (std::max)(1, (strip_h_ * 100) / 48);
    const int battery_right_inset = (std::max)(2, (2 * scale) / 100);
    const int clock_battery_gap = (10 * scale) / 100;
    const int clock_font_px = (std::max)(12, (17 * scale) / 100);
    const int date_font_px = (std::max)(10, (13 * scale) / 100);
    const int bat_font_px = (std::max)(10, (13 * scale) / 100);
    const int body_w = (std::max)(10, (12 * scale) / 100);
    const int body_h = (std::max)(12, (15 * scale) / 100);

    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.window_bg);
    canvas.FillRect(R(bounds_.x, bounds_.y, w, 1.f), th.divider);

    for (int i = 0; i < kChipCount; ++i) {
      DrawChip(canvas, i, strip_h_);
    }

    bool present = false;
    bool charging = false;
    int percent = 0;
    QueryBattery(&present, &charging, &percent);

    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t time_part[16];
    swprintf_s(time_part, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);

    std::wstring line1 = WeekdayShort(st.wDayOfWeek);
    if (!line1.empty()) {
      line1 += L"  ";
    }
    line1 += time_part;

    wchar_t md[16];
    swprintf_s(md, L"%02d-%02d", st.wMonth, st.wDay);
    std::wstring line2 = md;
    const std::wstring lunar = FormatLunarMonthDay(st.wYear, st.wMonth, st.wDay);
    if (!lunar.empty()) {
      line2 += L" · ";
      line2 += lunar;
    }
    const std::wstring term = SolarTermName(st.wYear, st.wMonth, st.wDay);
    if (!term.empty()) {
      line2 += L" · ";
      line2 += term;
    }

    wchar_t pct[16] = L"";
    int battery_col_w = 0;
    int col_left = static_cast<int>(w);
    int col_right = static_cast<int>(w) - battery_right_inset;
    if (present) {
      swprintf_s(pct, L"%d%%", percent);
      const int pct_w =
          static_cast<int>(canvas.MeasureTextWidth(pct, static_cast<float>(bat_font_px), UiFace()));
      battery_col_w = (std::max)(body_w + 4, pct_w + 2);
      if (battery_col_w < 22) {
        battery_col_w = 22;
      }
      col_left = col_right - battery_col_w;
    }

    const int w1 =
        static_cast<int>(canvas.MeasureTextWidth(line1, static_cast<float>(clock_font_px), UiFace()));
    const int w2 =
        static_cast<int>(canvas.MeasureTextWidth(line2, static_cast<float>(date_font_px), UiFace()));
    int clock_w = (std::max)(w1, w2) + 4;
    if (clock_w < 120) {
      clock_w = 120;
    }
    const int clock_right = present ? (col_left - clock_battery_gap) : (static_cast<int>(w) - 8);
    const int clock_left = clock_right - clock_w;
    const int top_h = strip_h_ / 2;
    const int bot_h = strip_h_ - top_h;

    canvas.DrawText(line1,
                    R(bounds_.x + clock_left, bounds_.y + 2.f, static_cast<float>(clock_w),
                      static_cast<float>(top_h - 2)),
                    th.text, static_cast<float>(clock_font_px),
                    UiFace(), mx::TextHAlign::Center);
    canvas.DrawText(line2,
                    R(bounds_.x + clock_left, bounds_.y + top_h - 1.f, static_cast<float>(clock_w),
                      static_cast<float>(bot_h)),
                    th.text_muted, static_cast<float>(date_font_px),
                    UiFace(), mx::TextHAlign::Center);

    if (present) {
      const int pct_h = bat_font_px + 2;
      const int gap_body_pct = (std::max)(3, (4 * scale) / 100);
      const int bx = col_left + (battery_col_w - body_w) / 2;
      const int avail_top = 3;
      const int avail_bot = strip_h_ - pct_h - 2 - gap_body_pct;
      const int avail_h = (std::max)(body_h, avail_bot - avail_top);
      const int bh = (std::min)(body_h, avail_h);
      const int by = avail_top + (avail_h - bh) / 2;

      canvas.DrawText(pct,
                      R(bounds_.x + col_left, bounds_.y + strip_h_ - pct_h - 2.f,
                        static_cast<float>(battery_col_w), static_cast<float>(pct_h)),
                      charging ? th.warning : th.text_muted,
                      static_cast<float>(bat_font_px), UiFace(), mx::TextHAlign::Center);

      const mx::ColorF frame = charging ? th.warning : th.text_muted;
      const mx::ColorF fill_c = th.glyph;
      const mx::ColorF hole = th.window_bg;
      const int cap_h = (std::max)(2, scale / 50);
      const int body_top = by + cap_h;
      canvas.FillRect(R(bounds_.x + bx + body_w / 4.f, bounds_.y + by, body_w / 2.f,
                        static_cast<float>(cap_h)),
                      frame);
      canvas.FillRect(
          R(bounds_.x + bx, bounds_.y + body_top, static_cast<float>(body_w), static_cast<float>(bh)),
          frame);
      if (bh > 2 && body_w > 2) {
        canvas.FillRect(R(bounds_.x + bx + 1.f, bounds_.y + body_top + 1.f,
                          static_cast<float>(body_w - 2), static_cast<float>(bh - 2)),
                        hole);
        const int inner_h = bh - 2;
        const int fill_h = (inner_h > 0) ? (inner_h * percent / 100) : 0;
        if (fill_h > 0) {
          canvas.FillRect(R(bounds_.x + bx + 2.f, bounds_.y + body_top + bh - 1.f - fill_h,
                            static_cast<float>(body_w - 4), static_cast<float>(fill_h)),
                          fill_c);
        }
      }
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& event) override {
    if (event.button == mx::ui::MouseButton::Right) {
      ShowStripContextMenu();
      return;
    }
    if (event.button != mx::ui::MouseButton::Left) {
      return;
    }
    pressed_chip_ = HitChip(event.x - bounds_.x, event.y - bounds_.y);
    if (pressed_chip_ >= 0) {
      RequestRepaint();
      ActivateChip(pressed_chip_);
    }
  }

  void OnMouseUp(const mx::ui::MouseEvent&) override {
    if (pressed_chip_ != -1) {
      pressed_chip_ = -1;
      RequestRepaint();
    }
  }

  void OnMouseMove(const mx::ui::MouseEvent& event) override {
    const int hot = HitChip(event.x - bounds_.x, event.y - bounds_.y);
    if (hot != hot_chip_) {
      hot_chip_ = hot;
      RequestRepaint();
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (hot_chip_ != -1) {
      hot_chip_ = -1;
      RequestRepaint();
    }
  }

 private:
  void RequestRepaint() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void ActivateChip(int chip) {
    if (chip == kChipApps && g_callbacks.on_apps) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunAppsCallback));
    } else if (chip == kChipSettings && g_callbacks.on_settings) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunSettingsCallback));
    }
  }

  void ShowStripContextMenu() {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    POINT pt = {};
    GetCursorPos(&pt);

    std::vector<ShellPopupItem> items;
    items.push_back({L"终端", [] {
                       if (g_callbacks.on_terminal) {
                         g_callbacks.on_terminal();
                       }
                     }});
    items.push_back({L"应用中心", [] {
                       if (g_callbacks.on_apps) {
                         MessageLoop::current()->PostTask(
                             new FunctionTask(&RunAppsCallback));
                       }
                     }});
    items.push_back({L"", {}, true});
    items.push_back({L"资源管理器", [] {
                       if (g_callbacks.on_explorer) {
                         g_callbacks.on_explorer();
                       }
                     }});
    items.push_back({L"任务管理器", [] {
                       if (g_callbacks.on_task_manager) {
                         g_callbacks.on_task_manager();
                       }
                     }});
    items.push_back({L"应用设置", [] {
                       if (g_callbacks.on_settings) {
                         MessageLoop::current()->PostTask(
                             new FunctionTask(&RunSettingsCallback));
                       }
                     }});
    items.push_back({L"系统设置", [] {
                       if (g_callbacks.on_system_settings) {
                         g_callbacks.on_system_settings();
                       }
                     }});
    ShowShellPopupMenu(hwnd, pt, std::move(items), ShellPopupAlign::BottomLeft);
  }

  int HitChip(float x, float y) const {
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    for (int i = 0; i < kChipCount; ++i) {
      if (Contains(ChipRectAt(i, h), x, y)) {
        return i;
      }
    }
    return -1;
  }

  void DrawChip(mx::Canvas& canvas, int chip, int strip_h) {
    mx::RectF r = ChipRectAt(chip, strip_h);
    r.x += bounds_.x;
    r.y += bounds_.y;
    const auto& th = mx::ui::Theme::Active();
    mx::ColorF fill = th.surface_alt;
    if (pressed_chip_ == chip) {
      fill = th.accent;
    } else if (hot_chip_ == chip) {
      fill = th.accent_soft;
    }
    canvas.FillRect(r, fill);
    const wchar_t* label = (chip == kChipSettings) ? L"\xE713" : L"\xE71D";
    const int icon_px = (std::max)(16, static_cast<int>(r.h) * 11 / 20);
    canvas.DrawText(label, r, th.text,
                    static_cast<float>(icon_px), L"Segoe MDL2 Assets",
                    mx::TextHAlign::Center);
  }

  int strip_h_ = 48;
  int hot_chip_ = -1;
  int pressed_chip_ = -1;
};

}  // namespace

void InitAuraRuntime() {
  if (g_aura_inited) {
    return;
  }
  g_at_exit = new base::AtExitManager();
  mx::ui::Theme::RegisterBuiltInLight();
  mx::ui::Theme::RegisterBuiltInDark();
  mx::ui::Theme::SetActive("dark");
  g_aura_inited = true;
}

void ShutdownAuraRuntime() {
  HideTaskStrip();
  if (g_aura_inited) {
    delete g_at_exit;
    g_at_exit = nullptr;
    g_aura_inited = false;
  }
}

void ShowTaskStrip(int screen_w, int screen_h, int strip_h, const TaskStripCallbacks& cb) {
  mx::async::EnsureUiProxy();
  InitAuraRuntime();
  g_callbacks = cb;

  const int x = 0;
  const int y = screen_h - strip_h;

  if (g_strip_window && g_strip_window->hwnd() && IsWindow(g_strip_window->hwnd())) {
    HWND hwnd = g_strip_window->hwnd();
    if (g_strip_panel) {
      g_strip_panel->SetStripHeight(strip_h);
    }
    // Heal path (ApplyShellUi every 2s): refresh callbacks / size only — do not
    // re-assert HWND_TOPMOST or menus get covered.
    RECT wr = {};
    GetWindowRect(hwnd, &wr);
    const int cur_w = wr.right - wr.left;
    const int cur_h = wr.bottom - wr.top;
    if (wr.left != x || wr.top != y || cur_w != screen_w || cur_h != strip_h) {
      SetWindowPos(hwnd, nullptr, x, y, screen_w, strip_h,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!IsWindowVisible(hwnd)) {
      ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    return;
  }

  // screen_w / strip_h are physical px (GetSystemMetrics / taskbar measure).
  // Window::Create expects DIP sizes.
  const float dpi = MonitorDpiAt(x, y);
  const int w_dip = PxToCreateDip(screen_w, dpi);
  const int h_dip = PxToCreateDip(strip_h, dpi);

  g_strip_window = std::make_unique<mx::ui::Window>();
  g_strip_window->set_quit_on_close(false);
  if (!g_strip_window->Create(L"Family Shell Strip", w_dip, h_dip)) {
    g_strip_window.reset();
    return;
  }
  StyleStripWindow(g_strip_window->hwnd(), x, y, screen_w, strip_h);
  SetWindowSubclass(g_strip_window->hwnd(), StripWndSubclass, kStripSubclassId, 0);

  auto panel = std::make_unique<TaskStripPanel>(strip_h);
  g_strip_panel = panel.get();
  g_strip_window->SetRoot(std::move(panel));

  ShowWindow(g_strip_window->hwnd(), SW_SHOWNOACTIVATE);
  SetTimer(g_strip_window->hwnd(), kStripTimerId, 1000, nullptr);
  g_strip_window->Invalidate();
}

void HideTaskStrip() {
  if (!g_strip_window) {
    g_strip_panel = nullptr;
    return;
  }
  HWND hwnd = g_strip_window->hwnd();
  if (hwnd) {
    KillTimer(hwnd, kStripTimerId);
    RemoveWindowSubclass(hwnd, StripWndSubclass, kStripSubclassId);
  }
  g_strip_panel = nullptr;
  g_strip_window.reset();
}

bool IsTaskStripVisible() {
  return g_strip_window && g_strip_window->hwnd() && IsWindowVisible(g_strip_window->hwnd());
}

HWND GetTaskStripHwnd() {
  return g_strip_window ? g_strip_window->hwnd() : nullptr;
}

}  // namespace ui
}  // namespace family_shell
