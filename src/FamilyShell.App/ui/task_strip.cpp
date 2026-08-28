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

#include "family_shell/config.h"
#include "mx/ui.h"
#include "base/at_exit.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/calendar_popup.h"
#include "ui/display_sync.h"
#include "ui/lunar_util.h"
#include "ui/show_desktop.h"
#include "ui/shell_popup_menu.h"
#include "ui/taskbar_model.h"
#include "ui/taskbar_watcher.h"
#include "ui/volume_control.h"
#include "ui/volume_popup.h"
#include "ui/wifi_control.h"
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
    // Gap between last icon and the tray block (volume / clock / battery).
    kIconsClockGap = 8,
    // Gap between volume chip and clock.
    kClockVolumeGap = 4,
    // Start pin reorder after moving this many DIP.
    kPinDragSlop = 6,
    kHitOverflow = -2
  };

constexpr UINT_PTR kStripSubclassId = 43;

TaskStripCallbacks g_callbacks = {};
family_shell::TaskbarTrayConfig g_tray_config = {};
class TaskStripPanel;

struct MonitorLayout {
  HMONITOR monitor = nullptr;
  std::wstring device;
  RECT work = {};
  RECT monitor_rect = {};
  bool primary = false;
};

struct StripInstance {
  HMONITOR monitor = nullptr;
  std::wstring device;
  bool tray_only = false;
  std::unique_ptr<mx::ui::Window> window;
  TaskStripPanel* panel = nullptr;
};

std::vector<StripInstance> g_strips;
int g_strip_h = 48;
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

int DesktopBarWidth(int /*strip_h*/) {
  return 5;
}

mx::RectF ChipRectAt(int slot, int strip_h) {
  const int side = ChipSideFromH(strip_h);
  const int y = kChipEdge;
  const int x = kChipEdge + slot * (side + kChipGap);
  return R(static_cast<float>(x), static_cast<float>(y), static_cast<float>(side),
           static_cast<float>(side));
}

bool SystemChipVisible(int chip) {
  switch (chip) {
    case kChipSettings:
      return g_tray_config.showSettings;
    case kChipApps:
      return g_tray_config.showApps;
    case kChipWindows:
      return g_tray_config.showWindows;
    default:
      return false;
  }
}

bool DesktopTrayVisible() {
  return g_tray_config.showDesktop;
}

int VisibleSystemChipCount() {
  int n = 0;
  for (int i = 0; i < kChipCount; ++i) {
    if (SystemChipVisible(i)) {
      ++n;
    }
  }
  return n;
}

int SystemChipSlot(int chip) {
  if (!SystemChipVisible(chip)) {
    return -1;
  }
  int slot = 0;
  for (int i = 0; i < chip; ++i) {
    if (SystemChipVisible(i)) {
      ++slot;
    }
  }
  return slot;
}

mx::RectF SystemChipRect(int chip, int strip_h) {
  const int slot = SystemChipSlot(chip);
  if (slot < 0) {
    return R(0.f, 0.f, 0.f, 0.f);
  }
  return ChipRectAt(slot, strip_h);
}

mx::RectF PinRectAt(int pin, int strip_h) {
  return ChipRectAt(VisibleSystemChipCount() + pin, strip_h);
}

mx::RectF SlotRectAt(int slot, int strip_h) {
  return PinRectAt(slot, strip_h);
}

size_t SlotCount() {
  return GetTaskbarSlots().size();
}

TaskbarSlotLayout ComputeSlotLayout(int strip_h, int icons_right_limit) {
  const auto& slots = GetTaskbarSlots();
  const size_t total = slots.size();
  size_t pinned_count = 0;
  for (const TaskSlot& slot : slots) {
    if (slot.pinned) {
      ++pinned_count;
    }
  }

  auto count_fitting = [&](int reserved_slots) {
    const int base = VisibleSystemChipCount();
    int count = 0;
    for (int i = 0;; ++i) {
      const mx::RectF r = ChipRectAt(base + i + reserved_slots, strip_h);
      if (static_cast<int>(r.x + r.w) > icons_right_limit) {
        break;
      }
      count = i + 1;
    }
    return count;
  };

  TaskbarSlotLayout layout;
  if (total == 0) {
    return layout;
  }

  const int capacity = count_fitting(0);
  if (static_cast<size_t>(capacity) >= total) {
    layout.visible_count = total;
    layout.overflow_start = total;
    layout.overflow_button = false;
    return layout;
  }

  const int capacity_with_btn = count_fitting(1);
  if (capacity_with_btn <= 0) {
    layout.overflow_start = 0;
    layout.overflow_button = true;
    return layout;
  }

  const size_t show_pinned =
      (std::min)(pinned_count, static_cast<size_t>(capacity_with_btn));
  const size_t show_running = (std::min)(total - pinned_count,
                                         static_cast<size_t>(capacity_with_btn) -
                                             show_pinned);
  layout.visible_count = show_pinned + show_running;
  layout.overflow_start = layout.visible_count;
  layout.overflow_button = layout.visible_count < total;
  return layout;
}

std::wstring SlotHoverTooltip(const TaskSlot& slot) {
  if (slot.hwnds.empty()) {
    return slot.title;
  }
  std::wstring out;
  for (HWND hwnd : slot.hwnds) {
    wchar_t title[512] = {};
    if (hwnd && IsWindow(hwnd)) {
      GetWindowTextW(hwnd, title, 512);
    }
    std::wstring line = title[0] ? title : L"(无标题)";
    if (!out.empty()) {
      out.push_back(L'\n');
    }
    out += line;
  }
  return out;
}

void DrawPinRunningIndicator(mx::Canvas& canvas, const mx::RectF& chip,
                             const mx::ui::ThemeTokens& th, bool running,
                             bool active) {
  if (!running) {
    return;
  }
  constexpr float kLineH = 2.f;
  const float width_frac = active ? 0.74f : 0.44f;
  const float line_w = chip.w * width_frac;
  const float line_x = chip.x + (chip.w - line_w) * 0.5f;
  const float line_y = chip.y + chip.h - kLineH - 1.f;
  mx::ColorF color = active ? th.accent : th.text_muted;
  if (!active) {
    color.a *= 0.9f;
  }
  canvas.FillRoundedRect(R(line_x, line_y, line_w, kLineH), 1.f, 1.f, color);
}

// How many slot chips fit entirely to the left of |icons_right_limit| (local x).
int VisibleSlotCount(int strip_h, int icons_right_limit) {
  return static_cast<int>(ComputeSlotLayout(strip_h, icons_right_limit).visible_count);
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

BOOL CALLBACK CollectMonitorLayout(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
  auto* out = reinterpret_cast<std::vector<MonitorLayout>*>(param);
  MONITORINFOEXW mi = {};
  mi.cbSize = sizeof(mi);
  if (GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&mi))) {
    MonitorLayout layout;
    layout.monitor = monitor;
    layout.device = mi.szDevice;
    layout.work = mi.rcWork;
    layout.monitor_rect = mi.rcMonitor;
    layout.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    out->push_back(layout);
  }
  return TRUE;
}

std::vector<MonitorLayout> EnumerateMonitorLayouts() {
  std::vector<MonitorLayout> monitors;
  EnumDisplayMonitors(nullptr, nullptr, CollectMonitorLayout,
                      reinterpret_cast<LPARAM>(&monitors));
  if (monitors.empty()) {
    MonitorLayout fallback;
    fallback.monitor =
        MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi = {};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(fallback.monitor, reinterpret_cast<MONITORINFO*>(&mi))) {
      fallback.device = mi.szDevice;
      fallback.work = mi.rcWork;
      fallback.monitor_rect = mi.rcMonitor;
      fallback.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    } else {
      fallback.work.left = 0;
      fallback.work.top = 0;
      fallback.work.right = GetSystemMetrics(SM_CXSCREEN);
      fallback.work.bottom = GetSystemMetrics(SM_CYSCREEN);
      fallback.monitor_rect = fallback.work;
      fallback.primary = true;
    }
    monitors.push_back(fallback);
  }
  std::stable_sort(monitors.begin(), monitors.end(),
                   [](const MonitorLayout& a, const MonitorLayout& b) {
                     if (a.primary != b.primary) {
                       return a.primary > b.primary;
                     }
                     if (a.work.left != b.work.left) {
                       return a.work.left < b.work.left;
                     }
                     return a.work.top < b.work.top;
                   });
  return monitors;
}

struct StripPlacement {
  int x = 0;
  int y = 0;
  int w_dip = 0;
  int h_dip = 0;
  int outer_w = 0;
  int outer_h = 0;
};

float MonitorDpi(HMONITOR monitor) {
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (!monitor || !GetMonitorInfoW(monitor, &mi)) {
    return mx::kDipDpi;
  }
  const int cx = (mi.rcMonitor.left + mi.rcMonitor.right) / 2;
  const int cy = (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2;
  return MonitorDpiAt(cx, cy);
}

StripPlacement ComputeStripPlacement(const MonitorLayout& mon, int strip_h,
                                     bool tray_only, float win_dpi) {
  (void)tray_only;
  StripPlacement p;
  const RECT& r = mon.monitor_rect;
  const int mon_w = r.right - r.left;
  if (mon_w <= 0 || strip_h <= 0) {
    return p;
  }

  const float dpi = win_dpi > 0.f ? win_dpi : MonitorDpi(mon.monitor);
  p.h_dip = PxToCreateDip(strip_h, dpi);
  p.outer_h =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(p.h_dip), dpi)));
  p.w_dip = PxToCreateDip(mon_w, dpi);
  p.outer_w = mon_w;
  p.x = r.left;
  p.y = r.bottom - p.outer_h;
  return p;
}

void StyleStripWindow(HWND hwnd, int x, int y, int w, int h);

void ApplyStripPlacement(HWND hwnd, mx::ui::Window* window, const StripPlacement& p) {
  if (!hwnd || p.outer_w <= 0 || p.outer_h <= 0) {
    return;
  }
  StyleStripWindow(hwnd, p.x, p.y, p.outer_w, p.outer_h);
  if (window && window->hwnd() == hwnd) {
    window->RequestLayout();
  }
}

bool StripPlacementMatches(HWND hwnd, const StripPlacement& p) {
  if (!hwnd || p.outer_w <= 0 || p.outer_h <= 0) {
    return false;
  }
  RECT wr = {};
  if (!GetWindowRect(hwnd, &wr)) {
    return false;
  }
  const int cur_w = wr.right - wr.left;
  const int cur_h = wr.bottom - wr.top;
  auto eq_px = [](int a, int b) { return std::abs(a - b) <= 1; };
  return eq_px(wr.left, p.x) && eq_px(wr.top, p.y) && eq_px(cur_w, p.outer_w) &&
         eq_px(cur_h, p.outer_h);
}

void HideStripWindow(HWND hwnd) {
  if (hwnd && IsWindowVisible(hwnd)) {
    ShowWindow(hwnd, SW_HIDE);
  }
}

StripInstance* FindStripByMonitor(HMONITOR monitor) {
  for (StripInstance& strip : g_strips) {
    if (strip.monitor == monitor) {
      return &strip;
    }
  }
  return nullptr;
}

StripInstance* FindStripByDevice(const std::wstring& device) {
  if (device.empty()) {
    return nullptr;
  }
  for (StripInstance& strip : g_strips) {
    if (!strip.device.empty() && strip.device == device) {
      return &strip;
    }
  }
  return nullptr;
}

StripInstance* FindStripForMonitor(const MonitorLayout& mon) {
  if (StripInstance* strip = FindStripByDevice(mon.device)) {
    return strip;
  }
  return FindStripByMonitor(mon.monitor);
}

bool MonitorStillPresent(const StripInstance& strip,
                         const std::vector<MonitorLayout>& monitors) {
  for (const MonitorLayout& mon : monitors) {
    if ((!strip.device.empty() && !mon.device.empty() &&
         strip.device == mon.device) ||
        strip.monitor == mon.monitor) {
      return true;
    }
  }
  return false;
}

StripInstance* FindStripByHwnd(HWND hwnd) {
  if (!hwnd) {
    return nullptr;
  }
  for (StripInstance& strip : g_strips) {
    if (strip.window && strip.window->hwnd() == hwnd) {
      return &strip;
    }
  }
  return nullptr;
}

LRESULT CALLBACK StripWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                  UINT_PTR, DWORD_PTR);

void DestroyStripInstance(StripInstance& strip) {
  if (strip.window && strip.window->hwnd()) {
    HWND hwnd = strip.window->hwnd();
    if (!strip.tray_only) {
      StopTaskbarWatcher();
    }
    RemoveWindowSubclass(hwnd, StripWndSubclass, kStripSubclassId);
  }
  strip.panel = nullptr;
  strip.window.reset();
  strip.monitor = nullptr;
  strip.device.clear();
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
  if (msg == WM_DPICHANGED) {
    StripInstance* strip = FindStripByHwnd(hwnd);
    if (strip && strip->window) {
      HideStripWindow(hwnd);
      const LRESULT r = DefSubclassProc(hwnd, msg, wparam, lparam);
      for (const MonitorLayout& mon : EnumerateMonitorLayouts()) {
        if (FindStripForMonitor(mon) != strip) {
          continue;
        }
        const StripPlacement place = ComputeStripPlacement(
            mon, g_strip_h, strip->tray_only, strip->window->dpi());
        ApplyStripPlacement(hwnd, strip->window.get(), place);
        if (StripPlacementMatches(hwnd, place)) {
          ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        }
        break;
      }
      return r;
    }
  }
  if (TaskbarWatcherHandleMessage(hwnd, msg, wparam, lparam)) {
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class TaskStripPanel : public mx::ui::Node {
 public:
  TaskStripPanel(int strip_h, bool tray_only)
      : strip_h_(strip_h), tray_only_(tray_only) {
    fill_width().fill_height();
    tooltip_instant(true);
  }

  ~TaskStripPanel() override = default;

  void SetStripHeight(int strip_h) { strip_h_ = strip_h; }

  void SetTrayOnly(bool tray_only) {
    if (tray_only_ == tray_only) {
      return;
    }
    tray_only_ = tray_only;
    RequestRepaint();
  }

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
    const bool show_battery = g_tray_config.showBattery && present;
    const bool show_clock = g_tray_config.showClock;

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
    if (show_battery) {
      swprintf_s(pct, L"%d%%", percent);
      const int pct_w =
          static_cast<int>(canvas.MeasureTextWidth(pct, static_cast<float>(bat_font_px), UiFace()));
      battery_col_w = (std::max)(body_w + 4, pct_w + 2);
      if (battery_col_w < 22) {
        battery_col_w = 22;
      }
    }

    int clock_w = 0;
    if (show_clock) {
      const int w1 = static_cast<int>(
          canvas.MeasureTextWidth(line1, static_cast<float>(clock_font_px), UiFace()));
      const int w2 = static_cast<int>(
          canvas.MeasureTextWidth(line2, static_cast<float>(date_font_px), UiFace()));
      const int clock_pad = (std::max)(4, (4 * scale) / 100);
      clock_w = (std::max)(w1, w2) + clock_pad * 2;
    }
    const int clock_pad =
        show_clock ? (std::max)(4, (4 * scale) / 100) : 0;
    const int tray_chip_gap =
        (std::max)(static_cast<int>(kClockVolumeGap), (6 * scale) / 100);
    const int volume_w =
        (!tray_only_ && g_tray_config.showVolume) ? ChipSideFromH(strip_h_) : 0;

    WifiTrayState wifi_st;
    QueryWifiTrayState(&wifi_st);
    const int wifi_w =
        (!tray_only_ && g_tray_config.showWifi && wifi_st.adapter_present)
            ? ChipSideFromH(strip_h_)
            : 0;
    const int desktop_w =
        (!tray_only_ && DesktopTrayVisible()) ? DesktopBarWidth(strip_h_) : 0;

    const int right_inset = (std::max)(3, (3 * scale) / 100);
    int edge_right = static_cast<int>(w);
    int desktop_left = 0;
    if (desktop_w > 0) {
      desktop_left = edge_right - desktop_w;
      edge_right = desktop_left - tray_chip_gap;
    } else {
      edge_right = static_cast<int>(w) - right_inset;
    }

    int col_right = edge_right;
    int col_left = static_cast<int>(w);
    if (show_battery) {
      col_left = col_right - battery_col_w;
    }

    int tray_right = show_battery ? (col_left - clock_battery_gap) : edge_right;
    int clock_left = 0;
    if (show_clock && clock_w > 0) {
      const int clock_right = tray_right;
      clock_left = clock_right - clock_w;
      tray_right = clock_left;
    }

    const int volume_right = tray_right - tray_chip_gap;
    const int volume_left = volume_right - volume_w;
    tray_right = volume_left;

    int wifi_left = 0;
    if (wifi_w > 0) {
      const int wifi_right = tray_right - tray_chip_gap;
      wifi_left = wifi_right - wifi_w;
      tray_right = wifi_left;
    }

    battery_left_ = show_battery ? col_left : 0;
    battery_w_ = show_battery ? battery_col_w : 0;
    battery_percent_ = percent;
    battery_charging_ = charging;
    clock_left_ = clock_left;
    clock_w_ = clock_w;
    volume_left_ = volume_left;
    volume_w_ = volume_w;
    wifi_left_ = wifi_left;
    wifi_w_ = wifi_w;
    desktop_left_ = desktop_left;
    desktop_w_ = desktop_w;
    wifi_state_ = wifi_st;
    icons_right_limit_ = (std::max)(0, tray_right - kIconsClockGap);
    slot_layout_ = ComputeSlotLayout(strip_h_, icons_right_limit_);
    visible_slots_ = static_cast<int>(slot_layout_.visible_count);

    if (!tray_only_) {
      for (int i = 0; i < kChipCount; ++i) {
        if (SystemChipVisible(i)) {
          DrawChip(canvas, i, strip_h_);
        }
      }
      for (int i = 0; i < visible_slots_; ++i) {
        DrawSlot(canvas, i, strip_h_);
      }
      if (slot_layout_.overflow_button) {
        DrawOverflowButton(canvas, strip_h_);
      }
      if (pin_dragging_ && pressed_slot_ >= 0) {
        DrawPinDragOverlay(canvas, strip_h_);
      }
    }

    DrawWifiButton(canvas, strip_h_);
    DrawVolumeButton(canvas, strip_h_);
    DrawDesktopButton(canvas, strip_h_);

    const int top_h = strip_h_ / 2;
    const int bot_h = strip_h_ - top_h;
    const bool clock_lit = hot_clock_ || IsCalendarPopupOpen();
    const float clock_pad_f = static_cast<float>(clock_pad);
    if (show_clock && clock_w > 0) {
      if (clock_lit) {
        const float pad_y = 2.f;
        canvas.FillRect(
            R(bounds_.x + static_cast<float>(clock_left), bounds_.y + pad_y,
              static_cast<float>(clock_w), static_cast<float>(strip_h_) - pad_y * 2.f),
            th.accent_soft);
      }

      canvas.DrawText(line1,
                      R(bounds_.x + clock_left + clock_pad_f, bounds_.y + 2.f + clock_pad_f,
                        static_cast<float>(clock_w) - clock_pad_f * 2.f,
                        static_cast<float>(top_h - 2) - clock_pad_f),
                      th.text, static_cast<float>(clock_font_px),
                      UiFace(), mx::TextHAlign::Right);
      canvas.DrawText(line2,
                      R(bounds_.x + clock_left + clock_pad_f, bounds_.y + top_h - 1.f + clock_pad_f,
                        static_cast<float>(clock_w) - clock_pad_f * 2.f,
                        static_cast<float>(bot_h) - clock_pad_f),
                      th.text_muted, static_cast<float>(date_font_px),
                      UiFace(), mx::TextHAlign::Right);
    }

    if (show_battery) {
      if (hot_battery_) {
        const float pad_y = 2.f;
        canvas.FillRect(
            R(bounds_.x + static_cast<float>(col_left), bounds_.y + pad_y,
              static_cast<float>(battery_col_w), static_cast<float>(strip_h_) - pad_y * 2.f),
            th.accent_soft);
      }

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
      if (tray_only_) {
        return;
      }
      const int slot = HitSlot(lx, ly);
      if (slot == kHitOverflow) {
        ShowOverflowMenu();
        return;
      }
      if (slot >= 0) {
        ShowSlotContextMenu(slot);
        return;
      }
      ShowStripContextMenu();
      return;
    }
    if (event.button != mx::ui::MouseButton::Left) {
      return;
    }
    if (HitDesktop(lx, ly)) {
      ToggleShowDesktop();
      return;
    }
    if (HitWifi(lx, ly)) {
      OpenWifiList();
      return;
    }
    if (HitVolume(lx, ly)) {
      ToggleVolume();
      return;
    }
    if (HitClock(lx, ly)) {
      ToggleCalendar();
      return;
    }
    pressed_chip_ = HitChip(lx, ly);
    pressed_slot_ = HitSlot(lx, ly);
    pin_dragging_ = false;
    pin_drag_before_ = -1;
    pin_down_x_ = lx;
    pin_down_y_ = ly;
    pin_drag_x_ = lx;
    pin_drag_y_ = ly;
    if (pressed_chip_ >= 0) {
      RequestRepaint();
      ActivateChip(pressed_chip_);
    } else if (pressed_slot_ >= 0) {
      // Defer activate until mouse-up so drag can reorder without launching.
      RequestRepaint();
    } else if (pressed_slot_ == kHitOverflow) {
      RequestRepaint();
    }
  }

  void OnMouseUp(const mx::ui::MouseEvent& event) override {
    (void)event;
    if (pressed_slot_ >= 0) {
      if (pin_dragging_ && pin_drag_before_ >= 0 && g_callbacks.on_pin_reorder) {
        const auto& slots = GetTaskbarSlots();
        if (pressed_slot_ >= 0 &&
            static_cast<size_t>(pressed_slot_) < slots.size() &&
            slots[static_cast<size_t>(pressed_slot_)].pinned &&
            slots[static_cast<size_t>(pressed_slot_)].pin_index >= 0) {
          const int from = slots[static_cast<size_t>(pressed_slot_)].pin_index;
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
        }
      } else if (!pin_dragging_) {
        ActivateSlot(pressed_slot_);
      }
    } else if (pressed_slot_ == kHitOverflow && !pin_dragging_) {
      ShowOverflowMenu();
    }
    pressed_chip_ = -1;
    pressed_slot_ = -1;
    pin_dragging_ = false;
    pin_drag_before_ = -1;
    RequestRepaint();
  }

  void OnMouseMove(const mx::ui::MouseEvent& event) override {
    const float lx = event.x - bounds_.x;
    const float ly = event.y - bounds_.y;

    if (pressed_slot_ >= 0) {
      const auto& slots = GetTaskbarSlots();
      const bool can_drag = pressed_slot_ >= 0 &&
                            static_cast<size_t>(pressed_slot_) < slots.size() &&
                            slots[static_cast<size_t>(pressed_slot_)].pinned;
      const float dx = lx - pin_down_x_;
      const float dy = ly - pin_down_y_;
      if (!pin_dragging_ && can_drag &&
          (dx * dx + dy * dy) >= static_cast<float>(kPinDragSlop * kPinDragSlop)) {
        pin_dragging_ = true;
        tooltip(L"");
        if (mx::ui::Window* w = host_window()) {
          w->SyncTooltip();
        }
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
    const int hot_slot = HitSlot(lx, ly);
    const bool on_wifi = HitWifi(lx, ly);
    const bool on_volume = HitVolume(lx, ly);
    const bool on_clock = HitClock(lx, ly);
    const bool on_desktop = HitDesktop(lx, ly);
    const bool on_battery = HitBattery(lx, ly);
    if (hot != hot_chip_ || hot_slot != hot_slot_ || on_wifi != hot_wifi_ ||
        on_volume != hot_volume_ || on_clock != hot_clock_ ||
        on_desktop != hot_desktop_ || on_battery != hot_battery_) {
      hot_chip_ = hot;
      hot_slot_ = hot_slot;
      hot_wifi_ = on_wifi;
      hot_volume_ = on_volume;
      hot_clock_ = on_clock;
      hot_desktop_ = on_desktop;
      hot_battery_ = on_battery;
      if (hot == kChipApps) {
        tooltip(L"应用");
      } else if (hot == kChipSettings) {
        tooltip(L"应用设置");
      } else if (hot == kChipWindows) {
        tooltip(L"窗口");
      } else if (hot_slot >= 0) {
        const auto& slots = GetTaskbarSlots();
        if (static_cast<size_t>(hot_slot) < slots.size()) {
          tooltip(SlotHoverTooltip(slots[static_cast<size_t>(hot_slot)]));
        } else {
          tooltip(L"");
        }
      } else if (hot_slot == kHitOverflow) {
        tooltip(L"更多应用");
      } else if (on_wifi) {
        if (wifi_state_.connected && !wifi_state_.ssid.empty()) {
          tooltip(wifi_state_.ssid);
        } else {
          tooltip(L"网络");
        }
      } else if (on_volume) {
        tooltip(L"音量");
      } else if (on_clock) {
        tooltip(L"日历");
      } else if (on_desktop) {
        tooltip(IsShowDesktopActive() ? L"恢复窗口" : L"显示桌面");
      } else if (on_battery) {
        tooltip(BatteryTooltipText());
      } else {
        tooltip(L"");
      }
      if (mx::ui::Window* w = host_window()) {
        w->SyncTooltip();
      }
      RequestRepaint();
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (pressed_slot_ >= 0 && pin_dragging_) {
      // Capture keeps delivering move/up; ignore leave while dragging.
      return;
    }
    if (hot_chip_ != -1 || hot_slot_ != -1 || hot_wifi_ || hot_volume_ ||
        hot_clock_ || hot_desktop_ || hot_battery_) {
      hot_chip_ = -1;
      hot_slot_ = -1;
      hot_wifi_ = false;
      hot_volume_ = false;
      hot_clock_ = false;
      hot_desktop_ = false;
      hot_battery_ = false;
      tooltip(L"");
      if (mx::ui::Window* w = host_window()) {
        w->SyncTooltip();
      }
      RequestRepaint();
    }
  }

 private:
  void RequestRepaint() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  bool HitWifi(float x, float y) const {
    if (wifi_w_ <= 0) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int side = ChipSideFromH(h);
    const float top = (h - side) * 0.5f;
    return Contains(R(static_cast<float>(wifi_left_), top,
                      static_cast<float>(wifi_w_), static_cast<float>(side)),
                    x, y);
  }

  bool HitVolume(float x, float y) const {
    if (volume_w_ <= 0) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int side = ChipSideFromH(h);
    const float top = (h - side) * 0.5f;
    return Contains(R(static_cast<float>(volume_left_), top,
                      static_cast<float>(volume_w_), static_cast<float>(side)),
                    x, y);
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

  bool HitBattery(float x, float y) const {
    if (battery_w_ <= 0) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    return Contains(R(static_cast<float>(battery_left_), 0.f,
                      static_cast<float>(battery_w_), static_cast<float>(h)),
                    x, y);
  }

  std::wstring BatteryTooltipText() const {
    wchar_t buf[48] = {};
    if (battery_charging_) {
      swprintf_s(buf, L"正在充电 %d%%", battery_percent_);
    } else {
      swprintf_s(buf, L"电池 %d%%", battery_percent_);
    }
    return buf;
  }

  RECT ClockScreenRect() const {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !host_window() || clock_w_ <= 0) {
      return empty;
    }
    const float dpi = host_window()->dpi();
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

  RECT VolumeScreenRect() const {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !host_window() || volume_w_ <= 0) {
      return empty;
    }
    const float dpi = host_window()->dpi();
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int side = ChipSideFromH(h);
    const float top = (h - side) * 0.5f;
    mx::RectF vol_dip = R(bounds_.x + static_cast<float>(volume_left_),
                          bounds_.y + top, static_cast<float>(volume_w_),
                          static_cast<float>(side));
    POINT tl = {static_cast<LONG>(mx::PxFromDip(vol_dip.x, dpi)),
                static_cast<LONG>(mx::PxFromDip(vol_dip.y, dpi))};
    POINT br = {
        static_cast<LONG>(mx::PxFromDip(vol_dip.x + vol_dip.w, dpi)),
        static_cast<LONG>(mx::PxFromDip(vol_dip.y + vol_dip.h, dpi))};
    ClientToScreen(hwnd, &tl);
    ClientToScreen(hwnd, &br);
    RECT volume_screen = {tl.x, tl.y, br.x, br.y};
    return volume_screen;
  }

  void ToggleCalendar() {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    ToggleCalendarPopup(hwnd, ClockScreenRect());
  }

  void OpenWifiList() {
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    OpenSystemWifiList();
  }

  void ToggleVolume() {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    ToggleVolumePopup(hwnd, VolumeScreenRect());
  }

  RECT SlotScreenRect(int slot) const {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !host_window()) {
      return empty;
    }
    const float dpi = host_window()->dpi();
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    mx::RectF chip_dip = SlotRectAt(slot, h);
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

  void ActivateSlot(int slot) {
    if (slot < 0) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    const auto& slots = GetTaskbarSlots();
    if (static_cast<size_t>(slot) >= slots.size()) {
      return;
    }
    const TaskSlot& entry = slots[static_cast<size_t>(slot)];
    const RECT anchor = SlotScreenRect(slot);
    if (entry.pinned && entry.pin_index >= 0 && g_callbacks.on_pin_activate) {
      g_callbacks.on_pin_activate(static_cast<size_t>(entry.pin_index), anchor);
      return;
    }
    if (g_callbacks.on_running_app_activate) {
      g_callbacks.on_running_app_activate(entry.path, entry.title, anchor);
    }
  }

  void ShowSlotContextMenu(int slot) {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    if (!hwnd || slot < 0) {
      return;
    }
    const auto& slots = GetTaskbarSlots();
    if (static_cast<size_t>(slot) >= slots.size()) {
      return;
    }
    const TaskSlot& entry = slots[static_cast<size_t>(slot)];
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    POINT pt = {};
    GetCursorPos(&pt);
    const RECT anchor = SlotScreenRect(slot);
    const bool has_windows = !entry.hwnds.empty();
    const bool usage_locked = !entry.path.empty() && IsPathUsageBlocked(entry.path);
    std::vector<ShellPopupItem> items;
    if (entry.pinned && entry.pin_index >= 0) {
      const size_t index = static_cast<size_t>(entry.pin_index);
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
      if (has_windows) {
        const std::wstring path = entry.path;
        ShellPopupItem close_item;
        close_item.label = L"关闭";
        close_item.enabled = !usage_locked;
        if (!usage_locked) {
          close_item.on_click = [path] { CloseWindowsForAppPath(path); };
        }
        items.push_back(std::move(close_item));
      }
    } else {
      const std::wstring path = entry.path;
      const std::wstring title = entry.title;
      items.push_back({L"打开", [path, title, anchor] {
                         if (g_callbacks.on_running_app_activate) {
                           g_callbacks.on_running_app_activate(path, title, anchor);
                         }
                       }});
      items.push_back({L"固定到任务栏", [path, title] {
                         if (g_callbacks.on_running_app_toggle_pin) {
                           g_callbacks.on_running_app_toggle_pin(path, title);
                         }
                       }});
      if (has_windows) {
        ShellPopupItem close_item;
        close_item.label = L"关闭";
        close_item.enabled = !usage_locked;
        if (!usage_locked) {
          close_item.on_click = [path] { CloseWindowsForAppPath(path); };
        }
        items.push_back(std::move(close_item));
      }
    }
    ShowShellPopupMenu(hwnd, pt, std::move(items), ShellPopupAlign::BottomLeft);
  }

  void ShowOverflowMenu() {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    const auto& slots = GetTaskbarSlots();
    if (slot_layout_.overflow_start >= slots.size()) {
      return;
    }
    POINT pt = {};
    GetCursorPos(&pt);
    std::vector<ShellPopupItem> items;
    for (size_t i = slot_layout_.overflow_start; i < slots.size(); ++i) {
      const TaskSlot& entry = slots[i];
      std::wstring label = entry.title.empty() ? entry.path : entry.title;
      if (entry.hwnds.size() > 1) {
        label += L" (";
        label += std::to_wstring(entry.hwnds.size());
        label += L")";
      }
      const size_t slot_index = i;
      const RECT anchor = OverflowScreenRect();
      items.push_back({label, [slot_index, anchor] {
                         const auto& all = GetTaskbarSlots();
                         if (slot_index >= all.size()) {
                           return;
                         }
                         const TaskSlot& s = all[slot_index];
                         const RECT anchor_copy = anchor;
                         if (s.pinned && s.pin_index >= 0 && g_callbacks.on_pin_activate) {
                           g_callbacks.on_pin_activate(static_cast<size_t>(s.pin_index), anchor_copy);
                         } else if (g_callbacks.on_running_app_activate) {
                           g_callbacks.on_running_app_activate(s.path, s.title, anchor_copy);
                         }
                       }});
    }
    ShowShellPopupMenu(hwnd, pt, std::move(items), ShellPopupAlign::BottomLeft);
  }

  void ActivateChip(int chip) {
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    if (chip == kChipApps && g_callbacks.on_apps) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunAppsCallback));
    } else if (chip == kChipSettings && g_callbacks.on_settings) {
      MessageLoop::current()->PostTask(new FunctionTask(&RunSettingsCallback));
    } else if (chip == kChipWindows) {
      HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
      if (!hwnd || !host_window()) {
        return;
      }
      const float dpi = host_window()->dpi();
      const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
      mx::RectF chip_dip = SystemChipRect(kChipWindows, h);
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
    if (IsDisplayTopologyUnstable()) {
      return;
    }
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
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
    if (tray_only_) {
      return -1;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    for (int i = 0; i < kChipCount; ++i) {
      if (!SystemChipVisible(i)) {
        continue;
      }
      if (Contains(SystemChipRect(i, h), x, y)) {
        return i;
      }
    }
    return -1;
  }

  int HitSlot(float x, float y) const {
    if (tray_only_) {
      return -1;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const int n = visible_slots_ >= 0 ? visible_slots_
                                      : VisibleSlotCount(h, icons_right_limit_);
    for (int i = 0; i < n; ++i) {
      if (Contains(SlotRectAt(i, h), x, y)) {
        return i;
      }
    }
    if (slot_layout_.overflow_button && HitOverflow(x, y)) {
      return kHitOverflow;
    }
    return -1;
  }

  bool HitOverflow(float x, float y) const {
    if (!slot_layout_.overflow_button) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    return Contains(OverflowRect(h), x, y);
  }

  mx::RectF OverflowRect(int strip_h) const {
    return SlotRectAt(visible_slots_, strip_h);
  }

  RECT OverflowScreenRect() const {
    HWND hwnd = host_window() ? host_window()->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !host_window()) {
      return empty;
    }
    const float dpi = host_window()->dpi();
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    mx::RectF chip_dip = OverflowRect(h);
    chip_dip.x += bounds_.x;
    chip_dip.y += bounds_.y;
    POINT tl = {static_cast<LONG>(mx::PxFromDip(chip_dip.x, dpi)),
                static_cast<LONG>(mx::PxFromDip(chip_dip.y, dpi))};
    POINT br = {
        static_cast<LONG>(mx::PxFromDip(chip_dip.x + chip_dip.w, dpi)),
        static_cast<LONG>(mx::PxFromDip(chip_dip.y + chip_dip.h, dpi))};
    ClientToScreen(hwnd, &tl);
    ClientToScreen(hwnd, &br);
    return RECT{tl.x, tl.y, br.x, br.y};
  }

  void DrawWifiButton(mx::Canvas& canvas, int strip_h) {
    if (wifi_w_ <= 0) {
      return;
    }
    const int side = ChipSideFromH(strip_h);
    const float top = (strip_h - side) * 0.5f;
    mx::RectF r = R(bounds_.x + static_cast<float>(wifi_left_), bounds_.y + top,
                      static_cast<float>(wifi_w_), static_cast<float>(side));
    const auto& th = mx::ui::Theme::Active();
    if (hot_wifi_) {
      canvas.FillRect(r, th.accent_soft);
    }
    const wchar_t* glyph = WifiTrayIconGlyph(wifi_state_);
    const mx::ColorF color =
        wifi_state_.connected ? th.text : th.text_muted;
    const int icon_px = (std::max)(18, side * 11 / 20);
    canvas.DrawText(glyph, r, color, static_cast<float>(icon_px),
                    L"Segoe MDL2 Assets", mx::TextHAlign::Center);
  }

  void DrawVolumeButton(mx::Canvas& canvas, int strip_h) {
    if (volume_w_ <= 0) {
      return;
    }
    const int side = ChipSideFromH(strip_h);
    const float top = (strip_h - side) * 0.5f;
    mx::RectF r = R(bounds_.x + static_cast<float>(volume_left_), bounds_.y + top,
                      static_cast<float>(volume_w_), static_cast<float>(side));
    const auto& th = mx::ui::Theme::Active();
    if (hot_volume_ || IsVolumePopupOpen()) {
      canvas.FillRect(r, th.accent_soft);
    }
    MasterVolumeState vol;
    QueryMasterVolume(&vol);
    const wchar_t* glyph = VolumeTrayIconGlyph(vol);
    const int icon_px = (std::max)(18, side * 11 / 20);
    canvas.DrawText(glyph, r, vol.muted ? th.text_muted : th.text,
                    static_cast<float>(icon_px), L"Segoe MDL2 Assets",
                    mx::TextHAlign::Center);
  }

  void DrawDesktopButton(mx::Canvas& canvas, int strip_h) {
    if (desktop_w_ <= 0) {
      return;
    }
    const float inset = 1.f;
    const float bar_h = static_cast<float>(strip_h) - inset * 2.f;
    mx::RectF r = R(bounds_.x + static_cast<float>(desktop_left_), bounds_.y + inset,
                      static_cast<float>(desktop_w_), bar_h);
    const auto& th = mx::ui::Theme::Active();
    const mx::ColorF fill =
        (hot_desktop_ || IsShowDesktopActive()) ? th.accent_soft : th.surface_alt;
    canvas.FillRect(r, fill);
    canvas.FillRect(R(r.x, r.y, 1.f, r.h), th.divider);
  }

  bool HitDesktop(float x, float y) const {
    if (desktop_w_ <= 0) {
      return false;
    }
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    return Contains(R(static_cast<float>(desktop_left_), 0.f,
                      static_cast<float>(desktop_w_), static_cast<float>(h)),
                    x, y);
  }

  void DrawChip(mx::Canvas& canvas, int chip, int strip_h) {
    mx::RectF r = SystemChipRect(chip, strip_h);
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

  void DrawSlot(mx::Canvas& canvas, int slot, int strip_h) {
    const auto& slots = GetTaskbarSlots();
    if (slot < 0 || static_cast<size_t>(slot) >= slots.size()) {
      return;
    }
    const TaskSlot& entry = slots[static_cast<size_t>(slot)];
    mx::RectF r = SlotRectAt(slot, strip_h);
    r.x += bounds_.x;
    r.y += bounds_.y;
    const auto& th = mx::ui::Theme::Active();

    if (pin_dragging_ && pressed_slot_ == slot) {
      mx::ColorF hole = th.surface_alt;
      hole.a = 0.45f;
      canvas.FillRect(r, hole);
      canvas.DrawDashedRect(r, th.accent, 1.5f);
      return;
    }

    if (hot_slot_ == slot && !pin_dragging_) {
      canvas.FillRect(r, th.accent_soft);
    } else if (pressed_slot_ == slot && !pin_dragging_) {
      canvas.FillRect(r, th.accent);
    }

    if (entry.path.empty()) {
      return;
    }
    constexpr float kIconInset = 4.f;
    const float draw = (std::max)(16.f, r.h - kIconInset * 2.f);
    const float ix = r.x + (r.w - draw) * 0.5f;
    const float iy = r.y + (r.h - draw) * 0.5f;
    const int icon_px = static_cast<int>(draw);
    mx::Image* img = CachedPinImage(canvas, entry.path, icon_px);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, draw, draw));
    } else {
      canvas.DrawText(L"\xE8A5", r, th.text,
                      static_cast<float>((std::max)(18, icon_px * 11 / 20)),
                      L"Segoe MDL2 Assets", mx::TextHAlign::Center);
    }

    DrawPinRunningIndicator(canvas, r, th, entry.running, entry.active);
  }

  void DrawOverflowButton(mx::Canvas& canvas, int strip_h) {
    mx::RectF r = OverflowRect(strip_h);
    r.x += bounds_.x;
    r.y += bounds_.y;
    const auto& th = mx::ui::Theme::Active();
    if (hot_slot_ == kHitOverflow && !pin_dragging_) {
      canvas.FillRect(r, th.accent_soft);
    } else if (pressed_slot_ == kHitOverflow && !pin_dragging_) {
      canvas.FillRect(r, th.accent);
    }
    canvas.DrawText(L"\xE712", r, th.text,
                    static_cast<float>((std::max)(16, static_cast<int>(r.h) * 11 / 20)),
                    L"Segoe MDL2 Assets", mx::TextHAlign::Center);
  }

  void DrawPinDragOverlay(mx::Canvas& canvas, int strip_h) {
    const auto& th = mx::ui::Theme::Active();
    const auto& slots = GetTaskbarSlots();
    size_t pinned_visible = 0;
    for (size_t i = 0; i < slot_layout_.visible_count && i < slots.size(); ++i) {
      if (!slots[i].pinned) {
        break;
      }
      ++pinned_visible;
    }
    const int n = static_cast<int>(pinned_visible);
    if (n <= 0 || pressed_slot_ < 0) {
      return;
    }

    float line_x = bounds_.x;
    if (pin_drag_before_ >= 0 && pin_drag_before_ < n) {
      const mx::RectF r = SlotRectAt(pin_drag_before_, strip_h);
      line_x = bounds_.x + r.x;
    } else if (n > 0) {
      const mx::RectF r = SlotRectAt(n - 1, strip_h);
      line_x = bounds_.x + r.x + r.w;
    }
    const float line_top = bounds_.y + 2.f;
    const float line_h = static_cast<float>(strip_h) - 4.f;
    canvas.FillRect(R(line_x - 1.5f, line_top, 3.f, line_h), th.accent);
    canvas.FillEllipse(R(line_x - 4.f, line_top - 1.f, 8.f, 8.f), th.accent);
    canvas.FillEllipse(R(line_x - 4.f, line_top + line_h - 7.f, 8.f, 8.f), th.accent);

    if (static_cast<size_t>(pressed_slot_) >= slots.size()) {
      return;
    }
    const TaskSlot& entry = slots[static_cast<size_t>(pressed_slot_)];
    if (entry.path.empty()) {
      return;
    }
    const mx::RectF home = SlotRectAt(pressed_slot_, strip_h);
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
    mx::Image* img = CachedPinImage(canvas, entry.path, icon_px);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, draw, draw));
    } else {
      canvas.DrawText(L"\xE8A5", gr, th.text,
                      static_cast<float>((std::max)(18, icon_px * 11 / 20)),
                      L"Segoe MDL2 Assets", mx::TextHAlign::Center);
    }
  }

  // Returns insert-before pin index in [0, n] (n = after last visible pinned slot).
  int DropInsertBefore(float lx) const {
    const int h = strip_h_ > 0 ? strip_h_ : static_cast<int>(bounds_.h);
    const auto& slots = GetTaskbarSlots();
    size_t pinned_visible = 0;
    for (size_t i = 0; i < slot_layout_.visible_count && i < slots.size(); ++i) {
      if (!slots[i].pinned) {
        break;
      }
      ++pinned_visible;
    }
    const int n = static_cast<int>(pinned_visible);
    if (n <= 0) {
      return 0;
    }
    for (int i = 0; i < n; ++i) {
      const mx::RectF r = SlotRectAt(i, h);
      if (lx < r.x + r.w * 0.5f) {
        return i;
      }
    }
    return n;
  }

  int strip_h_ = 48;
  bool tray_only_ = false;
  int hot_chip_ = -1;
  int pressed_chip_ = -1;
  int hot_slot_ = -1;
  int pressed_slot_ = -1;
  bool hot_clock_ = false;
  bool hot_volume_ = false;
  bool hot_wifi_ = false;
  bool hot_desktop_ = false;
  bool hot_battery_ = false;
  bool pin_dragging_ = false;
  int pin_drag_before_ = -1;
  float pin_down_x_ = 0.f;
  float pin_down_y_ = 0.f;
  float pin_drag_x_ = 0.f;
  float pin_drag_y_ = 0.f;
  int icons_right_limit_ = 0;
  int visible_slots_ = 0;
  TaskbarSlotLayout slot_layout_;
  int clock_left_ = 0;
  int clock_w_ = 0;
  int volume_left_ = 0;
  int volume_w_ = 0;
  int wifi_left_ = 0;
  int wifi_w_ = 0;
  int desktop_left_ = 0;
  int desktop_w_ = 0;
  int battery_left_ = 0;
  int battery_w_ = 0;
  int battery_percent_ = 0;
  bool battery_charging_ = false;
  WifiTrayState wifi_state_;
};

}  // namespace

namespace {

bool CreateStripForMonitor(const MonitorLayout& mon, int strip_h, StripInstance* out) {
  if (!out) {
    return false;
  }
  const bool tray_only = !mon.primary;
  const float mon_dpi = MonitorDpi(mon.monitor);
  StripPlacement place = ComputeStripPlacement(mon, strip_h, tray_only, mon_dpi);
  if (place.outer_w <= 0 || place.outer_h <= 0) {
    return false;
  }

  out->monitor = mon.monitor;
  out->device = mon.device;
  out->tray_only = tray_only;
  out->window = std::make_unique<mx::ui::Window>();
  out->window->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  if (!out->window->Create(L"Family Shell Strip", place.w_dip, place.h_dip, opt)) {
    out->window.reset();
    out->monitor = nullptr;
    return false;
  }
  out->window->set_theme("dark");
  SetWindowSubclass(out->window->hwnd(), StripWndSubclass, kStripSubclassId, 0);

  auto panel = std::make_unique<TaskStripPanel>(strip_h, tray_only);
  out->panel = panel.get();
  out->window->SetRoot(std::move(panel));

  place = ComputeStripPlacement(mon, strip_h, tray_only, out->window->dpi());
  ApplyStripPlacement(out->window->hwnd(), out->window.get(), place);
  out->window->Invalidate();
  return true;
}

void UpdateStripGeometry(StripInstance& strip, const MonitorLayout& mon, int strip_h,
                         bool allow_reveal) {
  if (strip.panel) {
    strip.panel->SetStripHeight(strip_h);
  }
  if (!strip.window || !strip.window->hwnd()) {
    return;
  }
  const StripPlacement place =
      ComputeStripPlacement(mon, strip_h, strip.tray_only, strip.window->dpi());
  if (place.outer_w <= 0 || place.outer_h <= 0) {
    return;
  }
  HWND hwnd = strip.window->hwnd();
  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  const int cur_w = wr.right - wr.left;
  const int cur_h = wr.bottom - wr.top;
  const bool needs_move = !StripPlacementMatches(hwnd, place);
  if (needs_move) {
    HideStripWindow(hwnd);
    ApplyStripPlacement(hwnd, strip.window.get(), place);
  }
  if (allow_reveal && StripPlacementMatches(hwnd, place)) {
    if (!IsWindowVisible(hwnd)) {
      ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
  }
  strip.window->Invalidate();
}

}  // namespace

void RefreshTaskStrip() {
  g_pin_images.clear();
  RebuildTaskbarModel(g_callbacks);
  for (StripInstance& strip : g_strips) {
    if (strip.window) {
      strip.window->Invalidate();
    }
  }
}

void SetTaskbarShowRunningApps(bool show) {
  SetTaskbarModelShowRunningApps(show);
  RebuildTaskbarModel(g_callbacks);
}

void SetTaskbarTrayConfig(const family_shell::TaskbarTrayConfig& config) {
  g_tray_config = config;
}

const family_shell::TaskbarTrayConfig& GetTaskbarTrayConfig() {
  return g_tray_config;
}

void InvalidateAllTaskStrips() {
  for (StripInstance& strip : g_strips) {
    if (strip.window && strip.window->hwnd()) {
      InvalidateRect(strip.window->hwnd(), nullptr, FALSE);
    }
  }
}

void RecoverTaskStripsAfterWake() {
  if (g_strips.empty()) {
    return;
  }
  const std::vector<MonitorLayout> monitors = EnumerateMonitorLayouts();
  for (const MonitorLayout& mon : monitors) {
    StripInstance* strip = FindStripForMonitor(mon);
    if (!strip || !strip->window || !strip->window->hwnd()) {
      continue;
    }
    strip->monitor = mon.monitor;
    strip->device = mon.device;
    strip->tray_only = !mon.primary;
    UpdateStripGeometry(*strip, mon, g_strip_h, true);
    HWND hwnd = strip->window->hwnd();
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    strip->window->Invalidate();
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

void ShowTaskStrip(int strip_h, const TaskStripCallbacks& cb) {
  mx::async::EnsureUiProxy();
  InitMxUiRuntime();
  g_callbacks = cb;
  g_strip_h = strip_h;
  RebuildTaskbarModel(g_callbacks);

  const std::vector<MonitorLayout> monitors = EnumerateMonitorLayouts();

  for (auto it = g_strips.begin(); it != g_strips.end();) {
    if (!MonitorStillPresent(*it, monitors)) {
      DestroyStripInstance(*it);
      it = g_strips.erase(it);
    } else {
      ++it;
    }
  }

  for (const MonitorLayout& mon : monitors) {
    StripInstance* strip = FindStripForMonitor(mon);
    if (!strip) {
      StripInstance created;
      if (CreateStripForMonitor(mon, strip_h, &created)) {
        g_strips.push_back(std::move(created));
      }
      continue;
    }
    strip->monitor = mon.monitor;
    strip->device = mon.device;
    strip->tray_only = !mon.primary;
    if (strip->panel) {
      strip->panel->SetTrayOnly(strip->tray_only);
    }
    UpdateStripGeometry(*strip, mon, strip_h, false);
  }

  for (const MonitorLayout& mon : monitors) {
    StripInstance* strip = FindStripForMonitor(mon);
    if (strip) {
      UpdateStripGeometry(*strip, mon, strip_h, true);
    }
  }

  if (HWND host = GetTaskStripHwnd()) {
    StartTaskbarWatcher(host, &g_callbacks);
  }
}

void HideTaskStrip() {
  HideWindowSwitcher();
  HideCalendarPopup();
  HideVolumePopup();
  RestoreShowDesktopIfActive();
  StopTaskbarWatcher();
  g_pin_images.clear();
  while (!g_strips.empty()) {
    DestroyStripInstance(g_strips.back());
    g_strips.pop_back();
  }
}

bool IsTaskStripVisible() {
  for (const StripInstance& strip : g_strips) {
    if (strip.window && strip.window->hwnd() &&
        IsWindowVisible(strip.window->hwnd())) {
      return true;
    }
  }
  return false;
}

bool IsTaskStripHwnd(HWND hwnd) {
  return FindStripByHwnd(hwnd) != nullptr;
}

HWND GetTaskStripHwnd() {
  for (const StripInstance& strip : g_strips) {
    if (!strip.tray_only && strip.window && strip.window->hwnd()) {
      return strip.window->hwnd();
    }
  }
  if (!g_strips.empty() && g_strips[0].window) {
    return g_strips[0].window->hwnd();
  }
  return nullptr;
}

}  // namespace ui
}  // namespace family_shell
