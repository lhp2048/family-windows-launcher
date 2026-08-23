#include "ui/calendar_popup.h"
#include "ui/volume_popup.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <commctrl.h>

#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "mx/ui.h"
#include "ui/lunar_util.h"
#include "ui/task_strip.h"
#include "ui/window_switcher.h"

namespace family_shell {
namespace ui {
namespace {

constexpr float kPad = 12.f;
constexpr float kTextInset = 4.f;
constexpr float kStripGap = 6.f;
constexpr float kTitleH = 28.f;
constexpr float kWeekH = 22.f;
constexpr float kCell = 38.f;
constexpr float kCellGap = 2.f;
constexpr float kFooterH = 44.f;
constexpr float kNavBtn = 28.f;
constexpr float kPanelW = 320.f;
constexpr int kRows = 6;
constexpr int kCols = 7;
constexpr UINT_PTR kCalSubclassId = 45;
constexpr UINT kMsgCalAutoHide = WM_APP + 79;
constexpr UINT_PTR kCalAutoHideTimerId = 9202;
constexpr DWORD kCalAutoHideGraceMs = 300;

struct DayCell {
  int y = 0;
  int m = 0;
  int d = 0;
  bool other = false;
};

std::unique_ptr<mx::ui::Window> g_window;
class CalendarPanel;
CalendarPanel* g_panel = nullptr;
DWORD g_shown_tick = 0;

mx::RectF R(float x, float y, float w, float h) {
  return mx::RectF{x, y, w, h};
}

bool Contains(const mx::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

const wchar_t* UiFace() {
  return mx::ui::Theme::Active().font_ui.c_str();
}

bool IsLeapYear(int y) {
  return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int DaysInMonth(int y, int m) {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) {
    return 30;
  }
  if (m == 2 && IsLeapYear(y)) {
    return 29;
  }
  return kDays[m - 1];
}

WORD DayOfWeek(int y, int m, int d) {
  SYSTEMTIME st = {};
  st.wYear = static_cast<WORD>(y);
  st.wMonth = static_cast<WORD>(m);
  st.wDay = static_cast<WORD>(d);
  FILETIME ft = {};
  if (!SystemTimeToFileTime(&st, &ft)) {
    return 0;
  }
  SYSTEMTIME out = {};
  if (!FileTimeToSystemTime(&ft, &out)) {
    return 0;
  }
  return out.wDayOfWeek;
}

bool SameDay(int y1, int m1, int d1, int y2, int m2, int d2) {
  return y1 == y2 && m1 == m2 && d1 == d2;
}

void ShiftMonth(int* y, int* m, int delta) {
  int nm = *m + delta;
  int ny = *y;
  while (nm < 1) {
    nm += 12;
    --ny;
  }
  while (nm > 12) {
    nm -= 12;
    ++ny;
  }
  *y = ny;
  *m = nm;
}

void BuildGrid(int view_y, int view_m, std::vector<DayCell>* out) {
  out->clear();
  out->reserve(42);
  const int dim = DaysInMonth(view_y, view_m);
  const int start = static_cast<int>(DayOfWeek(view_y, view_m, 1));
  int py = view_y;
  int pm = view_m;
  ShiftMonth(&py, &pm, -1);
  const int pdim = DaysInMonth(py, pm);
  for (int i = 0; i < start; ++i) {
    DayCell c;
    c.y = py;
    c.m = pm;
    c.d = pdim - start + i + 1;
    c.other = true;
    out->push_back(c);
  }
  for (int d = 1; d <= dim; ++d) {
    DayCell c;
    c.y = view_y;
    c.m = view_m;
    c.d = d;
    c.other = false;
    out->push_back(c);
  }
  int ny = view_y;
  int nm = view_m;
  ShiftMonth(&ny, &nm, 1);
  int nd = 1;
  while (static_cast<int>(out->size()) < 42) {
    DayCell c;
    c.y = ny;
    c.m = nm;
    c.d = nd++;
    c.other = true;
    out->push_back(c);
  }
}

float PanelHeightDip() {
  const float grid_h =
      static_cast<float>(kRows) * kCell + static_cast<float>(kRows - 1) * kCellGap;
  return kPad + kTitleH + 4.f + kWeekH + 4.f + grid_h + 8.f + kFooterH + kPad;
}

void ScheduleHideCalendar();

LRESULT CALLBACK CalendarWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR);

class CalendarPanel : public mx::ui::UserControl {
 public:
  CalendarPanel() {
    fill_width().fill_height();
    wants_mouse_wheel(false);
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    view_y_ = st.wYear;
    view_m_ = st.wMonth;
    sel_y_ = st.wYear;
    sel_m_ = st.wMonth;
    sel_d_ = st.wDay;
    Rebuild();
  }

  void JumpToday() {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    view_y_ = st.wYear;
    view_m_ = st.wMonth;
    sel_y_ = st.wYear;
    sel_m_ = st.wMonth;
    sel_d_ = st.wDay;
    Rebuild();
    Invalidate();
  }

  void Paint(mx::Canvas& canvas) override {
    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.surface);

    wchar_t title[64];
    swprintf_s(title, L"%d年%d月", view_y_, view_m_);
    canvas.DrawText(title,
                    R(bounds_.x + kPad + kTextInset, bounds_.y + kPad + kTextInset,
                      160.f, kTitleH - kTextInset * 2.f),
                    th.text, 15.f, UiFace(), mx::TextHAlign::Left);

    const mx::RectF prev = PrevBtnRect();
    const mx::RectF today = TodayBtnRect();
    const mx::RectF next = NextBtnRect();
    DrawNavBtn(canvas, prev, L"\xE76B", hot_nav_ == 0);
    DrawNavBtn(canvas, today, L"今天", hot_nav_ == 1);
    DrawNavBtn(canvas, next, L"\xE76C", hot_nav_ == 2);

    const float week_y = bounds_.y + kPad + kTitleH + 4.f;
    static const wchar_t* kWd[] = {L"日", L"一", L"二", L"三", L"四", L"五", L"六"};
    for (int i = 0; i < kCols; ++i) {
      const mx::RectF wr = CellRect(0, i);
      mx::ColorF c = th.text_muted;
      if (i == 0 || i == 6) {
        c = mx::ColorF{1.f, 0.55f, 0.55f, 0.7f};
      }
      canvas.DrawText(kWd[i], R(wr.x, week_y, wr.w, kWeekH), c, 11.f, UiFace(),
                      mx::TextHAlign::Center);
    }

    SYSTEMTIME now = {};
    GetLocalTime(&now);
    const float grid_top = week_y + kWeekH + 4.f;
    for (int i = 0; i < static_cast<int>(cells_.size()) && i < 42; ++i) {
      const int row = i / kCols;
      const int col = i % kCols;
      const DayCell& cell = cells_[static_cast<size_t>(i)];
      mx::RectF r = CellRect(row, col);
      r.y = grid_top + static_cast<float>(row) * (kCell + kCellGap);

      const bool today =
          SameDay(cell.y, cell.m, cell.d, now.wYear, now.wMonth, now.wDay);
      const bool selected =
          SameDay(cell.y, cell.m, cell.d, sel_y_, sel_m_, sel_d_);
      const bool hot = (hot_cell_ == i);

      if (today) {
        canvas.FillRect(r, th.accent_soft);
        canvas.DrawRect(r, th.accent, 1.f);
      } else if (selected || hot) {
        canvas.FillRect(r, th.surface_alt);
      }

      const WORD wd = DayOfWeek(cell.y, cell.m, cell.d);
      mx::ColorF day_c = th.text;
      if (cell.other) {
        day_c = th.text_muted;
        day_c.a *= 0.55f;
      } else if (wd == 0 || wd == 6) {
        day_c = mx::ColorF{1.f, 0.55f, 0.55f, 1.f};
      }

      wchar_t day_s[8];
      swprintf_s(day_s, L"%d", cell.d);
      canvas.DrawText(day_s, R(r.x, r.y + 4.f, r.w, 16.f), day_c, 13.f, UiFace(),
                      mx::TextHAlign::Center);

      const std::wstring term = SolarTermName(cell.y, cell.m, cell.d);
      const std::wstring lun = FormatLunarCellLabel(cell.y, cell.m, cell.d);
      mx::ColorF lun_c = term.empty() ? th.text_muted : mx::ColorF{0.49f, 0.72f, 1.f, 1.f};
      if (cell.other) {
        lun_c.a *= 0.45f;
      }
      canvas.DrawText(lun, R(r.x + 1.f, r.y + 20.f, r.w - 2.f, 14.f), lun_c, 9.f,
                      UiFace(), mx::TextHAlign::Center);
    }

    const float foot_y = bounds_.y + bounds_.h - kPad - kFooterH;
    canvas.FillRect(R(bounds_.x + kPad, foot_y, bounds_.w - kPad * 2.f, 1.f),
                    th.border);

    const WORD swd = DayOfWeek(sel_y_, sel_m_, sel_d_);
    wchar_t main_line[80];
    swprintf_s(main_line, L"%d年%d月%d日  %s", sel_y_, sel_m_, sel_d_,
               WeekdayShort(swd));
    canvas.DrawText(main_line,
                    R(bounds_.x + kPad + kTextInset, foot_y + 8.f + kTextInset,
                      bounds_.w - kPad * 2.f - kTextInset * 2.f, 16.f),
                    th.text, 13.f, UiFace(), mx::TextHAlign::Left);

    std::wstring sub = L"农历";
    sub += FormatLunarMonthDay(sel_y_, sel_m_, sel_d_);
    const std::wstring term = SolarTermName(sel_y_, sel_m_, sel_d_);
    if (!term.empty()) {
      sub += L"  ·  ";
      sub += term;
    }
    canvas.DrawText(sub,
                    R(bounds_.x + kPad + kTextInset, foot_y + 26.f + kTextInset,
                      bounds_.w - kPad * 2.f - kTextInset * 2.f, 14.f),
                    th.text_muted, 12.f, UiFace(), mx::TextHAlign::Left);
  }

  void OnMouseMove(const mx::ui::MouseEvent& e) override {
    const float lx = e.x - bounds_.x;
    const float ly = e.y - bounds_.y;
    int nav = -1;
    if (Contains(PrevBtnRectLocal(), lx, ly)) {
      nav = 0;
    } else if (Contains(TodayBtnRectLocal(), lx, ly)) {
      nav = 1;
    } else if (Contains(NextBtnRectLocal(), lx, ly)) {
      nav = 2;
    }
    const int cell = HitCell(lx, ly);
    if (nav != hot_nav_ || cell != hot_cell_) {
      hot_nav_ = nav;
      hot_cell_ = cell;
      Invalidate();
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (hot_nav_ != -1 || hot_cell_ != -1) {
      hot_nav_ = -1;
      hot_cell_ = -1;
      Invalidate();
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left) {
      return;
    }
    const float lx = e.x - bounds_.x;
    const float ly = e.y - bounds_.y;
    if (Contains(PrevBtnRectLocal(), lx, ly)) {
      ShiftMonth(&view_y_, &view_m_, -1);
      Rebuild();
      Invalidate();
      return;
    }
    if (Contains(TodayBtnRectLocal(), lx, ly)) {
      JumpToday();
      return;
    }
    if (Contains(NextBtnRectLocal(), lx, ly)) {
      ShiftMonth(&view_y_, &view_m_, 1);
      Rebuild();
      Invalidate();
      return;
    }
    const int idx = HitCell(lx, ly);
    if (idx >= 0 && idx < static_cast<int>(cells_.size())) {
      const DayCell& c = cells_[static_cast<size_t>(idx)];
      sel_y_ = c.y;
      sel_m_ = c.m;
      sel_d_ = c.d;
      if (c.other) {
        view_y_ = c.y;
        view_m_ = c.m;
        Rebuild();
      }
      Invalidate();
    }
  }

 private:
  void Rebuild() { BuildGrid(view_y_, view_m_, &cells_); }

  void Invalidate() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void DrawNavBtn(mx::Canvas& canvas, const mx::RectF& r, const wchar_t* label,
                  bool hot) {
    const auto& th = mx::ui::Theme::Active();
    if (hot) {
      canvas.FillRect(r, th.surface_alt);
    }
    const mx::RectF text_r =
        R(r.x + kTextInset, r.y + kTextInset, r.w - kTextInset * 2.f, r.h - kTextInset * 2.f);
    const bool glyph = (label[0] == L'\xE76B' || label[0] == L'\xE76C');
    canvas.DrawText(label, text_r, glyph ? th.text : th.accent, glyph ? 14.f : 12.f,
                    glyph ? L"Segoe MDL2 Assets" : UiFace(), mx::TextHAlign::Center);
  }

  mx::RectF PrevBtnRect() const {
    const mx::RectF local = PrevBtnRectLocal();
    return R(bounds_.x + local.x, bounds_.y + local.y, local.w, local.h);
  }
  mx::RectF TodayBtnRect() const {
    const mx::RectF local = TodayBtnRectLocal();
    return R(bounds_.x + local.x, bounds_.y + local.y, local.w, local.h);
  }
  mx::RectF NextBtnRect() const {
    const mx::RectF local = NextBtnRectLocal();
    return R(bounds_.x + local.x, bounds_.y + local.y, local.w, local.h);
  }

  mx::RectF NextBtnRectLocal() const {
    return R(bounds_.w - kPad - kNavBtn, kPad, kNavBtn, kNavBtn);
  }
  mx::RectF TodayBtnRectLocal() const {
    return R(bounds_.w - kPad - kNavBtn - 4.f - 44.f, kPad, 44.f, kNavBtn);
  }
  mx::RectF PrevBtnRectLocal() const {
    return R(bounds_.w - kPad - kNavBtn - 4.f - 44.f - 4.f - kNavBtn, kPad, kNavBtn,
             kNavBtn);
  }

  mx::RectF CellRect(int /*row*/, int col) const {
    const float grid_w = bounds_.w - kPad * 2.f;
    const float cell_w =
        (grid_w - static_cast<float>(kCols - 1) * kCellGap) / static_cast<float>(kCols);
    const float x = kPad + static_cast<float>(col) * (cell_w + kCellGap);
    return R(x, 0.f, cell_w, kCell);
  }

  int HitCell(float lx, float ly) const {
    const float week_y = kPad + kTitleH + 4.f;
    const float grid_top = week_y + kWeekH + 4.f;
    if (ly < grid_top) {
      return -1;
    }
    for (int i = 0; i < static_cast<int>(cells_.size()) && i < 42; ++i) {
      const int row = i / kCols;
      const int col = i % kCols;
      mx::RectF r = CellRect(row, col);
      r.y = grid_top + static_cast<float>(row) * (kCell + kCellGap);
      if (Contains(r, lx, ly)) {
        return i;
      }
    }
    return -1;
  }

  int view_y_ = 2026;
  int view_m_ = 1;
  int sel_y_ = 2026;
  int sel_m_ = 1;
  int sel_d_ = 1;
  int hot_nav_ = -1;
  int hot_cell_ = -1;
  std::vector<DayCell> cells_;
};

void PlaceCalendar(HWND strip_hwnd, const RECT& clock_screen, int width_dip,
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

  // Flush to the right of the monitor work area (system-tray calendar style).
  const int edge =
      static_cast<int>(std::ceil(mx::PxFromDip(8.f, dpi)));
  int x = work.right - pw - edge;
  int y = clock_screen.top - ph - static_cast<int>(mx::PxFromDip(kStripGap, dpi));
  if (x < work.left) {
    x = work.left;
  }
  if (y < work.top) {
    y = work.top;
  }
  if (y + ph > clock_screen.top) {
    y = (std::max)(work.top, clock_screen.top - ph);
  }

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

class HideCalendarTask : public Task {
 public:
  void Run() override { HideCalendarPopup(); }
};

void ScheduleHideCalendar() {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new HideCalendarTask());
  } else {
    HideCalendarPopup();
  }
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
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  const int w = static_cast<int>(std::ceil(kPanelW));
  const int h = static_cast<int>(std::ceil(PanelHeightDip()));
  if (!g_window->Create(L"Family Shell Calendar", w, h, opt)) {
    g_window.reset();
    return;
  }
  g_window->set_theme("dark");

  LONG ex = GetWindowLongW(g_window->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  SetWindowLongW(g_window->hwnd(), GWL_EXSTYLE, ex);

  auto panel = std::make_unique<CalendarPanel>();
  g_panel = panel.get();
  g_window->SetRoot(std::move(panel));
  g_window->SetFocusNode(g_panel);
  g_window->AddAccelerator("Esc", [] { ScheduleHideCalendar(); });
  SetWindowSubclass(g_window->hwnd(), CalendarWndSubclass, kCalSubclassId, 0);
}

LRESULT CALLBACK CalendarWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    if (action == WA_INACTIVE && !minimized) {
      PostMessageW(hwnd, kMsgCalAutoHide, 0, 0);
    }
  } else if (msg == kMsgCalAutoHide) {
    if (!IsWindowVisible(hwnd)) {
      return 0;
    }
    SetTimer(hwnd, kCalAutoHideTimerId, kCalAutoHideGraceMs, nullptr);
  } else if (msg == WM_TIMER && wparam == kCalAutoHideTimerId) {
    KillTimer(hwnd, kCalAutoHideTimerId);
    if (GetTickCount() - g_shown_tick < kCalAutoHideGraceMs) {
      return 0;
    }
    // Hide on any deactivation (including clicks on the task strip / desktop).
    HWND fg = GetForegroundWindow();
    if (fg == hwnd) {
      return 0;
    }
    ScheduleHideCalendar();
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class OpenCalendarTask : public Task {
 public:
  OpenCalendarTask(HWND strip, RECT clock) : strip_(strip), clock_(clock) {}

  void Run() override { OpenNow(strip_, clock_); }

  static void OpenNow(HWND strip_hwnd, const RECT& clock_screen) {
    if (IsWindowSwitcherOpen()) {
      HideWindowSwitcher();
    }
    if (IsVolumePopupOpen()) {
      HideVolumePopup();
    }
    EnsureWindow();
    if (!g_window || !g_window->hwnd()) {
      return;
    }
    if (g_panel) {
      g_panel->JumpToday();
    }
    const int want_w = static_cast<int>(std::ceil(kPanelW));
    const int want_h = static_cast<int>(std::ceil(PanelHeightDip()));
    PlaceCalendar(strip_hwnd, clock_screen, want_w, want_h);
    g_shown_tick = GetTickCount();
    g_window->Invalidate();
    SetForegroundWindow(g_window->hwnd());
    if (strip_hwnd) {
      InvalidateRect(strip_hwnd, nullptr, FALSE);
    }
  }

 private:
  HWND strip_;
  RECT clock_;
};

}  // namespace

void HideCalendarPopup() {
  if (!g_window) {
    g_panel = nullptr;
    return;
  }
  if (g_window->hwnd()) {
    KillTimer(g_window->hwnd(), kCalAutoHideTimerId);
    RemoveWindowSubclass(g_window->hwnd(), CalendarWndSubclass, kCalSubclassId);
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  g_window.reset();
  g_panel = nullptr;
  InvalidateAllTaskStrips();
}

bool IsCalendarPopupOpen() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

void ToggleCalendarPopup(HWND strip_hwnd, const RECT& clock_screen) {
  if (IsCalendarPopupOpen()) {
    HideCalendarPopup();
    return;
  }
  if (!MessageLoop::current()) {
    OpenCalendarTask::OpenNow(strip_hwnd, clock_screen);
    return;
  }
  MessageLoop::current()->PostTask(new OpenCalendarTask(strip_hwnd, clock_screen));
}

}  // namespace ui
}  // namespace family_shell
