#include "ui/task_strip.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <commctrl.h>

#include "mx/ui.h"
#include "base/at_exit.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/calendar_popup.h"
#include "ui/lunar_util.h"
#include "ui/shell_popup_menu.h"
#include "ui/window_switcher.h"

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Gdi32.lib")

namespace family_shell {
namespace ui {
namespace {

  enum {
    kChipSettings = 0,
    kChipApps = 1,
    kChipWindows = 2,
    kChipCount = 3,
    // Inset so icons do not cover the strip edge / top divider.
    kChipEdge = 3,
    kChipGap = 3,
    // Gap between last icon and the clock block.
    kIconsClockGap = 8,
    // Start pin reorder after moving this many DIP.
    kPinDragSlop = 6
  };

constexpr UINT_PTR kStripSubclassId = 43;
constexpr UINT_PTR kStripTimerId = 1;

TaskStripCallbacks g_callbacks = {};
std::unique_ptr<mx::ui::Window> g_strip_window;
class TaskStripPanel;
TaskStripPanel* g_strip_panel = nullptr;
bool g_aura_inited = false;
base::AtExitManager* g_at_exit = nullptr;
std::map<std::wstring, std::unique_ptr<mx::Image>> g_pin_images;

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
  const int side = strip_h - kChipEdge * 2;
  return side > 16 ? side : (strip_h > 0 ? strip_h : 48);
}

mx::RectF ChipRectAt(int chip, int strip_h) {
  const int side = ChipSideFromH(strip_h);
  const int y = kChipEdge;
  const int x = kChipEdge + chip * (side + kChipGap);
  return R(static_cast<float>(x), static_cast<float>(y), static_cast<float>(side),
           static_cast<float>(side));
}

mx::RectF PinRectAt(int pin, int strip_h) {
  return ChipRectAt(kChipCount + pin, strip_h);
}

size_t PinCount() {
  return g_callbacks.pin_count ? g_callbacks.pin_count() : 0;
}

// How many pins fit entirely to the left of |icons_right_limit| (local x).
int VisiblePinCount(int strip_h, int icons_right_limit) {
  const int n = static_cast<int>(PinCount());
  int visible = 0;
  for (int i = 0; i < n; ++i) {
    const mx::RectF r = PinRectAt(i, strip_h);
    if (static_cast<int>(r.x + r.w) > icons_right_limit) {
      break;
    }
    ++visible;
  }
  return visible;
}

std::vector<uint8_t> BgraFromHIcon(HICON icon, int size) {
  std::vector<uint8_t> out(static_cast<size_t>(size * size * 4), 0);
  if (!icon || size <= 0) {
    return out;
  }
  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = size;
  bmi.bmiHeader.biHeight = -size;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP dib = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!dib || !bits) {
    if (dib) {
      DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return out;
  }
  HGDIOBJ old = SelectObject(mem, dib);
  DrawIconEx(mem, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
  SelectObject(mem, old);
  memcpy(out.data(), bits, out.size());
  DeleteObject(dib);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
  return out;
}

mx::Image* CachedPinImage(mx::Canvas& canvas, const std::wstring& path, int size) {
  auto it = g_pin_images.find(path);
  if (it != g_pin_images.end() && it->second && !it->second->empty()) {
    return it->second.get();
  }
  if (!g_callbacks.icon_for_pin) {
    return nullptr;
  }
  HICON icon = g_callbacks.icon_for_pin(path, size);
  if (!icon) {
    return nullptr;
  }
  auto bgra = BgraFromHIcon(icon, size);
  auto img = std::make_unique<mx::Image>();
  if (!img->CreateFromBgra(canvas, static_cast<UINT>(size), static_cast<UINT>(size),
                           bgra.data(), static_cast<UINT>(size * 4))) {
    return nullptr;
  }
  mx::Image* raw = img.get();
  g_pin_images[path] = std::move(img);
  return raw;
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

void RunAppUsageCallback() {
  if (g_callbacks.on_app_usage) {
    g_callbacks.on_app_usage();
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
    const int clock_battery_gap = (std::max)(4, (6 * scale) / 100);
    const int date_font_px = (std::max)(10, (13 * scale) / 100);
    const int clock_font_px = date_font_px + 2;  // two steps larger than date
    const int bat_font_px = (std::max)(10, (13 * scale) / 100);
    const int body_w = (std::max)(10, (12 * scale) / 100);
    const int body_h = (std::max)(12, (15 * scale) / 100);

    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.window_bg);
    canvas.FillRect(R(bounds_.x, bounds_.y, w, 1.f), th.divider);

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
    // Hug content width (old min 120 left a large empty gutter before the battery).
    const int clock_w = (std::max)(w1, w2) + 4;
    const int clock_right = present ? (col_left - clock_battery_gap) : (static_cast<int>(w) - 8);
    const int clock_left = clock_right - clock_w;
    clock_left_ = clock_left;
    clock_w_ = clock_w;
    icons_right_limit_ = (std::max)(0, clock_left - kIconsClockGap);
    visible_pins_ = VisiblePinCount(strip_h_, icons_right_limit_);

    for (int i = 0; i < kChipCount; ++i) {
      DrawChip(canvas, i, strip_h_);
    }
    for (int i = 0; i < visible_pins_; ++i) {
      DrawPin(canvas, i, strip_h_);
    }
    if (pin_dragging_ && pressed_pin_ >= 0) {
      DrawPinDragOverlay(canvas, strip_h_);
    }

    const int top_h = strip_h_ / 2;
    const int bot_h = strip_h_ - top_h;
    const bool clock_lit = hot_clock_ || IsCalendarPopupOpen();
    if (clock_lit && clock_w > 0) {
      const float pad_y = 2.f;
      canvas.FillRect(
          R(bounds_.x + static_cast<float>(clock_left), bounds_.y + pad_y,
            static_cast<float>(clock_w), static_cast<float>(strip_h_) - pad_y * 2.f),
          th.accent_soft);
    }

    canvas.DrawText(line1,
                    R(bounds_.x + clock_left, bounds_.y + 2.f, static_cast<float>(clock_w),
                      static_cast<float>(top_h - 2)),
                    th.text, static_cast<float>(clock_font_px),
                    UiFace(), mx::TextHAlign::Right);
    canvas.DrawText(line2,
                    R(bounds_.x + clock_left, bounds_.y + top_h - 1.f, static_cast<float>(clock_w),
                      static_cast<float>(bot_h)),
                    th.text_muted, static_cast<float>(date_font_px),
                    UiFace(), mx::TextHAlign::Right);

    if (present) {
      // Charging: green (legacy strip look). Idle: muted frame; low battery danger fill.
      const mx::ColorF bat_green = {0.24f, 0.81f, 0.56f, 1.f};
      const mx::ColorF frame = charging ? bat_green : th.text_muted;
      const mx::ColorF fill_c =
          charging ? bat_green : (percent <= 20 ? th.danger : th.text);
      const mx::ColorF pct_c = charging ? bat_green : th.text_muted;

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
                      pct_c, static_cast<float>(bat_font_px), UiFace(),
                      mx::TextHAlign::Center);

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
    const float lx = event.x - bounds_.x;
    const float ly = event.y - bounds_.y;
    if (event.button == mx::ui::MouseButton::Right) {
      const int pin = HitPin(lx, ly);
      if (pin >= 0) {
        ShowPinContextMenu(pin);
        return;
      }
      ShowStripContextMenu();
      return;
    }
    if (event.button != mx::ui::MouseButton::Left) {
      return;
    }
    if (HitClock(lx, ly)) {
      ToggleCalendar();
      return;
    }
    pressed_chip_ = HitChip(lx, ly);
    pressed_pin_ = HitPin(lx, ly);
    pin_dragging_ = false;
    pin_drag_before_ = -1;
    pin_down_x_ = lx;
    pin_down_y_ = ly;
    pin_drag_x_ = lx;
    pin_drag_y_ = ly;
    if (pressed_chip_ >= 0) {
      RequestRepaint();
      ActivateChip(pressed_chip_);
    } else if (pressed_pin_ >= 0) {
      // Defer activate until mouse-up so drag can reorder without launching.
      RequestRepaint();
    }
  }

  void OnMouseUp(const mx::ui::MouseEvent& event) override {
    (void)event;
    if (pressed_pin_ >= 0) {
      if (pin_dragging_ && pin_drag_before_ >= 0 && g_callbacks.on_pin_reorder) {
        const int from = pressed_pin_;
        // insert-before → final index after erase
        if (pin_drag_before_ != from && pin_drag_before_ != from + 1) {
          int to = pin_drag_before_;
          if (to > from) {
            --to;
          }
          if (to != from) {
            g_callbacks.on_pin_reorder(static_cast<size_t>(from),
                                       static_cast<size_t>(to));
          }
        }
      } else if (!pin_dragging_) {
        ActivatePin(pressed_pin_);
      }
    }
    pressed_chip_ = -1;
    pressed_pin_ = -1;
    pin_dragging_ = false;
    pin_drag_before_ = -1;
    RequestRepaint();
  }

  void OnMouseMove(const mx::ui::MouseEvent& event) override {
    const float lx = event.x - bounds_.x;
    const float ly = event.y - bounds_.y;

    if (pressed_pin_ >= 0) {
      const float dx = lx - pin_down_x_;
      const float dy = ly - pin_down_y_;
      if (!pin_dragging_ &&
          (dx * dx + dy * dy) >= static_cast<float>(kPinDragSlop * kPinDragSlop)) {
        pin_dragging_ = true;
        tooltip(L"");
      }
      if (pin_dragging_) {
        pin_drag_x_ = lx;
        pin_drag_y_ = ly;
        pin_drag_before_ = DropInsertBefore(lx);
        RequestRepaint();
        return;
      }
    }

    const int hot = HitChip(lx, ly);
    const int hot_pin = HitPin(lx, ly);
    const bool on_clock = HitClock(lx, ly);
    if (hot != hot_chip_ || hot_pin != hot_pin_ || on_clock != hot_clock_) {
      hot_chip_ = hot;
      hot_pin_ = hot_pin;
      hot_clock_ = on_clock;
      if (hot == kChipApps) {
        tooltip(L"应用");
      } else if (hot == kChipSettings) {
        tooltip(L"应用设置");
      } else if (hot == kChipWindows) {
        tooltip(L"窗口");
      } else if (hot_pin >= 0) {
        std::wstring title;
        std::wstring path;
        if (g_callbacks.pin_at &&
            g_callbacks.pin_at(static_cast<size_t>(hot_pin), &title, &path) &&
            !title.empty()) {
          tooltip(title);
        } else {
          tooltip(L"");
        }
      } else if (on_clock) {
        tooltip(L"日历");
      } else {
        tooltip(L"");
      }
      RequestRepaint();
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (pressed_pin_ >= 0 && pin_dragging_) {
      // Capture keeps delivering move/up; ignore leave while dragging.
      return;
    }
    if (hot_chip_ != -1 || hot_pin_ != -1 || hot_clock_) {
      hot_chip_ = -1;
      hot_pin_ = -1;
      hot_clock_ = false;
      tooltip(L"");
      RequestRepaint();
    }
  }

 private:
  void RequestRepaint() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  bool HitClock(float x, float y) const {
    if (clock_w_ <= 0) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    return Contains(R(static_cast<float>(clock_left_), 0.f,
                      static_cast<float>(clock_w_), static_cast<float>(h)),
                    x, y);
  }

  RECT ClockScreenRect() const {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !g_strip_window || clock_w_ <= 0) {
      return empty;
    }
    const float dpi = g_strip_window->dpi();
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    mx::RectF clock_dip =
        R(bounds_.x + static_cast<float>(clock_left_), bounds_.y,
          static_cast<float>(clock_w_), static_cast<float>(h));
    POINT tl = {static_cast<LONG>(mx::PxFromDip(clock_dip.x, dpi)),
                static_cast<LONG>(mx::PxFromDip(clock_dip.y, dpi))};
    POINT br = {
        static_cast<LONG>(mx::PxFromDip(clock_dip.x + clock_dip.w, dpi)),
        static_cast<LONG>(mx::PxFromDip(clock_dip.y + clock_dip.h, dpi))};
    ClientToScreen(hwnd, &tl);
    ClientToScreen(hwnd, &br);
    RECT clock_screen = {tl.x, tl.y, br.x, br.y};
    return clock_screen;
  }

  void ToggleCalendar() {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    ToggleCalendarPopup(hwnd, ClockScreenRect());
  }

  RECT PinScreenRect(int pin) const {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !g_strip_window) {
      return empty;
    }
    const float dpi = g_strip_window->dpi();
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    mx::RectF chip_dip = PinRectAt(pin, h);
    chip_dip.x += bounds_.x;
    chip_dip.y += bounds_.y;
    POINT tl = {static_cast<LONG>(mx::PxFromDip(chip_dip.x, dpi)),
                static_cast<LONG>(mx::PxFromDip(chip_dip.y, dpi))};
    POINT br = {
        static_cast<LONG>(mx::PxFromDip(chip_dip.x + chip_dip.w, dpi)),
        static_cast<LONG>(mx::PxFromDip(chip_dip.y + chip_dip.h, dpi))};
    ClientToScreen(hwnd, &tl);
    ClientToScreen(hwnd, &br);
    RECT chip_screen = {tl.x, tl.y, br.x, br.y};
    return chip_screen;
  }

  void ActivatePin(int pin) {
    if (!g_callbacks.on_pin_activate || pin < 0) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    g_callbacks.on_pin_activate(static_cast<size_t>(pin), PinScreenRect(pin));
  }

  void ShowPinContextMenu(int pin) {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    if (!hwnd || pin < 0) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    POINT pt = {};
    GetCursorPos(&pt);
    const size_t index = static_cast<size_t>(pin);
    const RECT anchor = PinScreenRect(pin);
    std::vector<ShellPopupItem> items;
    items.push_back({L"打开", [index, anchor] {
                       if (g_callbacks.on_pin_activate) {
                         g_callbacks.on_pin_activate(index, anchor);
                       }
                     }});
    items.push_back({L"取消固定", [index] {
                       if (g_callbacks.on_pin_toggle) {
                         g_callbacks.on_pin_toggle(index);
                       }
                     }});
    ShowShellPopupMenu(hwnd, pt, std::move(items), ShellPopupAlign::BottomLeft);
  }

  void ActivateChip(int chip) {
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (chip == kChipApps && g_callbacks.on_apps) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunAppsCallback));
    } else if (chip == kChipSettings && g_callbacks.on_settings) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunSettingsCallback));
    } else if (chip == kChipWindows) {
      HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
      if (!hwnd || !g_strip_window) {
        return;
      }
      const float dpi = g_strip_window->dpi();
      const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
      mx::RectF chip_dip = ChipRectAt(kChipWindows, h);
      chip_dip.x += bounds_.x;
      chip_dip.y += bounds_.y;
      POINT tl = {static_cast<LONG>(mx::PxFromDip(chip_dip.x, dpi)),
                  static_cast<LONG>(mx::PxFromDip(chip_dip.y, dpi))};
      POINT br = {
          static_cast<LONG>(mx::PxFromDip(chip_dip.x + chip_dip.w, dpi)),
          static_cast<LONG>(mx::PxFromDip(chip_dip.y + chip_dip.h, dpi))};
      ClientToScreen(hwnd, &tl);
      ClientToScreen(hwnd, &br);
      RECT chip_screen = {tl.x, tl.y, br.x, br.y};
      ToggleWindowSwitcher(hwnd, chip_screen);
    }
  }

  void ShowStripContextMenu() {
    HWND hwnd = g_strip_window ? g_strip_window->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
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
    items.push_back({L"应用管控", [] {
                       MessageLoop::current()->PostTask(
                           new FunctionTask(&RunAppUsageCallback));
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

  int HitPin(float x, float y) const {
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int n = visible_pins_ >= 0 ? visible_pins_
                                     : VisiblePinCount(h, icons_right_limit_);
    for (int i = 0; i < n; ++i) {
      if (Contains(PinRectAt(i, h), x, y)) {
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
    const wchar_t* label = L"\xE71D";
    if (chip == kChipSettings) {
      label = L"\xE713";
    } else if (chip == kChipWindows) {
      label = L"\xE7C4";  // Task View
    }
    // Glyph ~half the chip so MDL2 stays readable at full-height cells.
    const int icon_px = (std::max)(18, static_cast<int>(r.h) * 11 / 20);
    canvas.DrawText(label, r, th.text,
                    static_cast<float>(icon_px), L"Segoe MDL2 Assets",
                    mx::TextHAlign::Center);
  }

  void DrawPin(mx::Canvas& canvas, int pin, int strip_h) {
    mx::RectF r = PinRectAt(pin, strip_h);
    r.x += bounds_.x;
    r.y += bounds_.y;
    const auto& th = mx::ui::Theme::Active();

    // Source slot: empty placeholder while the icon floats with the cursor.
    if (pin_dragging_ && pressed_pin_ == pin) {
      mx::ColorF hole = th.surface_alt;
      hole.a = 0.45f;
      canvas.FillRect(r, hole);
      canvas.DrawDashedRect(r, th.accent, 1.5f);
      return;
    }

    if (hot_pin_ == pin && !pin_dragging_) {
      canvas.FillRect(r, th.accent_soft);
    } else if (pressed_pin_ == pin && !pin_dragging_) {
      canvas.FillRect(r, th.accent);
    }

    std::wstring title;
    std::wstring path;
    if (!g_callbacks.pin_at ||
        !g_callbacks.pin_at(static_cast<size_t>(pin), &title, &path) ||
        path.empty()) {
      return;
    }
    constexpr float kIconInset = 4.f;
    const float draw = (std::max)(16.f, r.h - kIconInset * 2.f);
    const float ix = r.x + (r.w - draw) * 0.5f;
    const float iy = r.y + (r.h - draw) * 0.5f;
    const int icon_px = static_cast<int>(draw);
    mx::Image* img = CachedPinImage(canvas, path, icon_px);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, draw, draw));
    } else {
      canvas.DrawText(L"\xE8A5", r, th.text,
                      static_cast<float>((std::max)(18, icon_px * 11 / 20)),
                      L"Segoe MDL2 Assets", mx::TextHAlign::Center);
    }
  }

  void DrawPinDragOverlay(mx::Canvas& canvas, int strip_h) {
    const auto& th = mx::ui::Theme::Active();
    const int n = visible_pins_ >= 0 ? visible_pins_
                                     : VisiblePinCount(strip_h, icons_right_limit_);
    if (n <= 0 || pressed_pin_ < 0) {
      return;
    }

    // Bright insertion caret between slots.
    float line_x = bounds_.x;
    if (pin_drag_before_ >= 0 && pin_drag_before_ < n) {
      const mx::RectF r = PinRectAt(pin_drag_before_, strip_h);
      line_x = bounds_.x + r.x;
    } else if (n > 0) {
      const mx::RectF r = PinRectAt(n - 1, strip_h);
      line_x = bounds_.x + r.x + r.w;
    }
    const float line_top = bounds_.y + 2.f;
    const float line_h = static_cast<float>(strip_h) - 4.f;
    canvas.FillRect(R(line_x - 1.5f, line_top, 3.f, line_h), th.accent);
    canvas.FillEllipse(R(line_x - 4.f, line_top - 1.f, 8.f, 8.f), th.accent);
    canvas.FillEllipse(R(line_x - 4.f, line_top + line_h - 7.f, 8.f, 8.f), th.accent);

    // Floating ghost icon under the cursor (slightly larger + ring).
    std::wstring title;
    std::wstring path;
    if (!g_callbacks.pin_at ||
        !g_callbacks.pin_at(static_cast<size_t>(pressed_pin_), &title, &path) ||
        path.empty()) {
      return;
    }
    const mx::RectF home = PinRectAt(pressed_pin_, strip_h);
    const float side = home.w;
    const float ghost = side + 6.f;
    const float gx = bounds_.x + pin_drag_x_ - ghost * 0.5f;
    const float gy = bounds_.y + pin_drag_y_ - ghost * 0.5f;
    const mx::RectF gr = R(gx, gy, ghost, ghost);

    mx::ColorF shadow = {0.f, 0.f, 0.f, 0.45f};
    canvas.FillRect(R(gr.x + 2.f, gr.y + 3.f, gr.w, gr.h), shadow);
    canvas.FillRect(gr, th.surface);
    canvas.DrawRect(gr, th.accent, 2.f);

    constexpr float kIconInset = 5.f;
    const float draw = (std::max)(16.f, ghost - kIconInset * 2.f);
    const float ix = gr.x + (gr.w - draw) * 0.5f;
    const float iy = gr.y + (gr.h - draw) * 0.5f;
    const int icon_px = static_cast<int>(draw);
    mx::Image* img = CachedPinImage(canvas, path, icon_px);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, draw, draw));
    } else {
      canvas.DrawText(L"\xE8A5", gr, th.text,
                      static_cast<float>((std::max)(18, icon_px * 11 / 20)),
                      L"Segoe MDL2 Assets", mx::TextHAlign::Center);
    }
  }

  // Returns insert-before index in [0, n] (n = after last visible pin).
  int DropInsertBefore(float lx) const {
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int n = visible_pins_ >= 0 ? visible_pins_
                                     : VisiblePinCount(h, icons_right_limit_);
    if (n <= 0) {
      return 0;
    }
    for (int i = 0; i < n; ++i) {
      const mx::RectF r = PinRectAt(i, h);
      if (lx < r.x + r.w * 0.5f) {
        return i;
      }
    }
    return n;
  }

  int strip_h_ = 48;
  int hot_chip_ = -1;
  int pressed_chip_ = -1;
  int hot_pin_ = -1;
  int pressed_pin_ = -1;
  bool hot_clock_ = false;
  bool pin_dragging_ = false;
  int pin_drag_before_ = -1;
  float pin_down_x_ = 0.f;
  float pin_down_y_ = 0.f;
  float pin_drag_x_ = 0.f;
  float pin_drag_y_ = 0.f;
  int icons_right_limit_ = 0;
  int visible_pins_ = 0;
  int clock_left_ = 0;
  int clock_w_ = 0;
};

}  // namespace

void RefreshTaskStrip() {
  g_pin_images.clear();
  if (g_strip_window) {
    g_strip_window->Invalidate();
  }
}

void InitMxUiRuntime() {
  if (g_aura_inited) {
    return;
  }
  g_at_exit = new base::AtExitManager();
  mx::ui::Theme::RegisterBuiltInLight();
  mx::ui::Theme::RegisterBuiltInDark();
  mx::ui::Theme::SetActive("dark");
  g_aura_inited = true;
}

void ShutdownMxUiRuntime() {
  HideTaskStrip();
  if (g_aura_inited) {
    delete g_at_exit;
    g_at_exit = nullptr;
    g_aura_inited = false;
  }
}

void ShowTaskStrip(int screen_w, int screen_h, int strip_h, const TaskStripCallbacks& cb) {
  mx::async::EnsureUiProxy();
  InitMxUiRuntime();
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
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  if (!g_strip_window->Create(L"Family Shell Strip", w_dip, h_dip, opt)) {
    g_strip_window.reset();
    return;
  }
  g_strip_window->set_theme("dark");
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
  HideWindowSwitcher();
  HideCalendarPopup();
  g_pin_images.clear();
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
