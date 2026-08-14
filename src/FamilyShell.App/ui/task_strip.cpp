#include "ui/task_strip.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <windows.h>

#include "base/at_exit.h"
#include "base/file_path.h"
#include "gfx/canvas.h"
#include "gfx/color.h"
#include "gfx/font.h"
#include "gfx/gdiplus_initializer.h"
#include "gfx/rect.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/lunar_util.h"
#include "view_framework/app/resource_bundle.h"
#include "view_framework/view.h"
#include "view_framework/widget/widget.h"

namespace family_shell {
namespace ui {
namespace {

enum {
  kChipApps = 0,
  kChipSettings = 1,
  kChipCount = 2,
  kChipPad = 6,
  kChipGap = 6,
  kMenuTerminal = 4201,
  kMenuApps = 4202,
  kMenuSettings = 4203,
  kMenuExplorer = 4204,
  kMenuTaskMgr = 4205,
  kMenuSystemSettings = 4206
};

TaskStripCallbacks g_callbacks = {};
view::Widget* g_strip_widget = NULL;
bool g_aura_inited = false;
gfx::GdiplusInitializer* g_gdiplus = NULL;
base::AtExitManager* g_at_exit = NULL;

// Pixel-height font. AuraLite Font(name, size) uses points via LOGPIXELSY (often
// stuck at 96 under Per-Monitor DPI), so strip text would stay tiny on a tall bar.
// Prefer a CJK UI face so Latin digits and Chinese glyphs share one metrics
// set. Segoe UI falls back to YaHei/SimSun for 农历, which looks larger/heavier.
const wchar_t* UiFace() {
  return L"Microsoft YaHei UI";
}

gfx::Font FontPx(const wchar_t* face, int px, int weight) {
  if (px < 10) {
    px = 10;
  }
  HFONT hf = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_SWISS, face);
  if (!hf) {
    return gfx::Font(face, (std::max)(10, px * 72 / 96));
  }
  gfx::Font font(hf);
  DeleteObject(hf);
  return font;
}

int ChipSideFromH(int strip_h) {
  const int side = strip_h - kChipPad * 2;
  return side > 20 ? side : strip_h;
}

gfx::Rect ChipRectAt(int chip, int strip_h) {
  const int side = ChipSideFromH(strip_h);
  const int y = (strip_h - side) / 2;
  const int x = kChipPad + chip * (side + kChipGap);
  return gfx::Rect(x, y, side, side);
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

class TaskStripView : public view::View {
 public:
  explicit TaskStripView(int strip_h)
      : strip_h_(strip_h),
        hot_chip_(-1),
        pressed_chip_(-1),
        tick_factory_(this) {}

  virtual ~TaskStripView() {}

  void SetStripHeight(int strip_h) { strip_h_ = strip_h; }

  void StartTicks() {
    tick_factory_.RevokeAll();
    MessageLoop::current()->PostDelayedTask(tick_factory_.NewRunnableMethod(&TaskStripView::OnTick),
                                            1000);
  }

  void StopTicks() { tick_factory_.RevokeAll(); }

  virtual void Paint(gfx::Canvas* canvas) {
    const gfx::Rect lb = GetLocalBounds(false);
    const int h = lb.height() > 0 ? lb.height() : strip_h_;
    strip_h_ = h;
    // Scale layout from a 48px reference strip (physical px).
    const int scale = (std::max)(1, (h * 100) / 48);
    const int battery_right_inset = (std::max)(2, (2 * scale) / 100);
    const int clock_battery_gap = (10 * scale) / 100;
    const int clock_font_px = (std::max)(12, (17 * scale) / 100);
    const int date_font_px = (std::max)(10, (13 * scale) / 100);
    const int bat_font_px = (std::max)(10, (13 * scale) / 100);
    // Wider than the old 8px bar, but keep it a bit slim.
    const int body_w = (std::max)(10, (12 * scale) / 100);
    const int body_h = (std::max)(12, (15 * scale) / 100);

    canvas->FillRectInt(gfx::Color(22, 24, 28), lb.x(), lb.y(), lb.width(), lb.height());
    canvas->FillRectInt(gfx::Color(40, 44, 52), 0, 0, lb.width(), 1);

    for (int i = 0; i < kChipCount; ++i) {
      DrawChip(canvas, i, h);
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

    gfx::Font clock_font = FontPx(UiFace(), clock_font_px, FW_SEMIBOLD);
    gfx::Font date_font = FontPx(UiFace(), date_font_px, FW_NORMAL);
    gfx::Font bat_font = FontPx(UiFace(), bat_font_px, FW_SEMIBOLD);

    // Tight column flush to the right; bolt / body / % share one vertical center.
    // Do not size the column by ⚡ glyph width (it is much wider than the body).
    wchar_t pct[16] = L"";
    int battery_col_w = 0;
    int col_left = lb.width();
    int col_right = lb.width() - battery_right_inset;
    if (present) {
      swprintf_s(pct, L"%d%%", percent);
      const int pct_w = bat_font.GetStringWidth(pct);
      battery_col_w = (std::max)(body_w + 4, pct_w + 2);
      if (battery_col_w < 22) {
        battery_col_w = 22;
      }
      col_left = col_right - battery_col_w;
    }

    const int w1 = clock_font.GetStringWidth(line1);
    const int w2 = date_font.GetStringWidth(line2);
    int clock_w = (std::max)(w1, w2) + 4;
    if (clock_w < 120) {
      clock_w = 120;
    }
    const int clock_right = present ? (col_left - clock_battery_gap) : (lb.width() - 8);
    const int clock_left = clock_right - clock_w;
    const int top_h = h / 2;
    const int bot_h = h - top_h;
    canvas->DrawStringInt(line1, clock_font, gfx::Color(236, 240, 246), clock_left, 2, clock_w,
                          top_h - 2, gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->DrawStringInt(line2, date_font, gfx::Color(188, 196, 206), clock_left, top_h - 1,
                          clock_w, bot_h, gfx::Canvas::TEXT_ALIGN_CENTER);

    if (present) {
      const int pct_h = bat_font_px + 2;
      const int gap_body_pct = (std::max)(3, (4 * scale) / 100);
      const int bx = col_left + (battery_col_w - body_w) / 2;
      const int avail_top = 3;
      const int avail_bot = h - pct_h - 2 - gap_body_pct;
      const int avail_h = (std::max)(body_h, avail_bot - avail_top);
      const int bh = (std::min)(body_h, avail_h);
      const int by = avail_top + (avail_h - bh) / 2;
      canvas->DrawStringInt(pct, bat_font,
                            charging ? gfx::Color(255, 210, 96) : gfx::Color(200, 208, 218),
                            col_left, h - pct_h - 2, battery_col_w, pct_h,
                            gfx::Canvas::TEXT_ALIGN_CENTER);
      // Cap + body via FillRect only (GDI Rectangle's exclusive right/bottom
      // made the green fill look 1px off to one side).
      const COLORREF frame = charging ? RGB(255, 200, 72) : RGB(170, 178, 190);
      const COLORREF fill_c = charging ? RGB(64, 210, 150) : RGB(110, 186, 120);
      const COLORREF hole = RGB(22, 24, 28);
      const int cap_h = (std::max)(2, scale / 50);
      const int body_top = by + cap_h;
      const int body_bot = body_top + bh;
      canvas->FillRectInt(charging ? gfx::Color(255, 200, 72) : gfx::Color(170, 178, 190),
                          bx + body_w / 4, by, body_w - body_w / 2, cap_h);
      HDC hdc = canvas->BeginPlatformPaint();
      if (hdc) {
        HBRUSH frame_br = CreateSolidBrush(frame);
        HBRUSH hole_br = CreateSolidBrush(hole);
        HBRUSH fill_br = CreateSolidBrush(fill_c);
        RECT outer = {bx, body_top, bx + body_w, body_bot};
        FillRect(hdc, &outer, frame_br);
        RECT inner = {bx + 1, body_top + 1, bx + body_w - 1, body_bot - 1};
        FillRect(hdc, &inner, hole_br);
        const int inner_h = (body_bot - 1) - (body_top + 1);
        const int fill_h = (inner_h > 0) ? (inner_h * percent / 100) : 0;
        if (fill_h > 0) {
          // Same inset on L/R: outer±1 hole, then ±1 more for fill → ±2 from outer.
          RECT fr = {bx + 2, body_bot - 1 - fill_h, bx + body_w - 2, body_bot - 1};
          if (fr.top < body_top + 1) {
            fr.top = body_top + 1;
          }
          FillRect(hdc, &fr, fill_br);
        }
        DeleteObject(fill_br);
        DeleteObject(hole_br);
        DeleteObject(frame_br);
        canvas->EndPlatformPaint(hdc);
      }
    }
  }

  virtual bool OnMousePressed(const view::MouseEvent& event) {
    if (event.IsRightMouseButton()) {
      ShowStripContextMenu(event.x(), event.y());
      return true;
    }
    if (!event.IsLeftMouseButton()) {
      return false;
    }
    pressed_chip_ = HitChip(event.x(), event.y());
    if (pressed_chip_ >= 0) {
      SchedulePaint();
      return true;
    }
    return false;
  }

  virtual void OnMouseReleased(const view::MouseEvent& event, bool canceled) {
    if (!event.IsLeftMouseButton()) {
      return;
    }
    const int hit = canceled ? -1 : HitChip(event.x(), event.y());
    const int pressed = pressed_chip_;
    pressed_chip_ = -1;
    SchedulePaint();
    if (pressed >= 0 && pressed == hit) {
      if (pressed == kChipApps && g_callbacks.on_apps) {
        g_callbacks.on_apps();
      } else if (pressed == kChipSettings && g_callbacks.on_settings) {
        g_callbacks.on_settings();
      }
    }
  }

  virtual void OnMouseMoved(const view::MouseEvent& event) {
    const int hot = HitChip(event.x(), event.y());
    if (hot != hot_chip_) {
      hot_chip_ = hot;
      SchedulePaint();
    }
  }

  virtual void OnMouseExited(const view::MouseEvent& event) {
    (void)event;
    if (hot_chip_ != -1 || pressed_chip_ != -1) {
      hot_chip_ = -1;
      pressed_chip_ = -1;
      SchedulePaint();
    }
  }

 private:
  void ShowStripContextMenu(int client_x, int client_y) {
    HWND hwnd = g_strip_widget ? g_strip_widget->GetNativeView() : NULL;
    if (!hwnd) {
      return;
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) {
      return;
    }
    AppendMenuW(menu, MF_STRING, kMenuTerminal, L"终端");
    AppendMenuW(menu, MF_STRING, kMenuApps, L"应用中心");
    AppendMenuW(menu, MF_STRING, kMenuSettings, L"设置");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, kMenuExplorer, L"资源管理器");
    AppendMenuW(menu, MF_STRING, kMenuTaskMgr, L"任务管理器");
    AppendMenuW(menu, MF_STRING, kMenuSystemSettings, L"系统设置");

    POINT pt = {client_x, client_y};
    ClientToScreen(hwnd, &pt);
    SetForegroundWindow(hwnd);
    const int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                                   pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
    // Keep menu owner responsive after TrackPopupMenu.
    PostMessageW(hwnd, WM_NULL, 0, 0);

    if (cmd == kMenuTerminal) {
      if (g_callbacks.on_terminal) {
        g_callbacks.on_terminal();
      }
    } else if (cmd == kMenuApps) {
      if (g_callbacks.on_apps) {
        g_callbacks.on_apps();
      }
    } else if (cmd == kMenuSettings) {
      if (g_callbacks.on_settings) {
        g_callbacks.on_settings();
      }
    } else if (cmd == kMenuExplorer) {
      if (g_callbacks.on_explorer) {
        g_callbacks.on_explorer();
      }
    } else if (cmd == kMenuTaskMgr) {
      if (g_callbacks.on_task_manager) {
        g_callbacks.on_task_manager();
      }
    } else if (cmd == kMenuSystemSettings) {
      if (g_callbacks.on_system_settings) {
        g_callbacks.on_system_settings();
      }
    }
  }

  void OnTick() {
    SchedulePaint();
    MessageLoop::current()->PostDelayedTask(
        tick_factory_.NewRunnableMethod(&TaskStripView::OnTick), 1000);
  }

  int HitChip(int x, int y) const {
    const int h = height() > 0 ? height() : strip_h_;
    for (int i = 0; i < kChipCount; ++i) {
      if (ChipRectAt(i, h).Contains(x, y)) {
        return i;
      }
    }
    return -1;
  }

  void DrawChip(gfx::Canvas* canvas, int chip, int strip_h) {
    const gfx::Rect r = ChipRectAt(chip, strip_h);
    gfx::Color fill(48, 54, 64);
    if (pressed_chip_ == chip) {
      fill = gfx::Color(58, 110, 188);
    } else if (hot_chip_ == chip) {
      fill = gfx::Color(62, 70, 84);
    }
    canvas->FillRectInt(fill, r.x(), r.y(), r.width(), r.height());
    const wchar_t* label = (chip == kChipSettings) ? L"\xE713" : L"\xE71D";
    const int icon_px = (std::max)(16, r.height() * 11 / 20);
    gfx::Font icon_font = FontPx(L"Segoe MDL2 Assets", icon_px, FW_NORMAL);
    canvas->DrawStringInt(label, icon_font, gfx::Color(230, 236, 244), r.x(), r.y(), r.width(),
                          r.height(), gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  int strip_h_;
  int hot_chip_;
  int pressed_chip_;
  ScopedRunnableMethodFactory<TaskStripView> tick_factory_;
};

TaskStripView* g_strip_view = NULL;

}  // namespace

void InitAuraRuntime() {
  if (g_aura_inited) {
    return;
  }
  g_at_exit = new base::AtExitManager();
  g_gdiplus = new gfx::GdiplusInitializer();
  g_gdiplus->Init();
  ResourceBundle::InitSharedInstance(base::FilePath());
  g_aura_inited = true;
}

void ShutdownAuraRuntime() {
  HideTaskStrip();
  if (g_aura_inited) {
    ResourceBundle::CleanupSharedInstance();
    if (g_gdiplus) {
      g_gdiplus->UnInit();
      delete g_gdiplus;
      g_gdiplus = NULL;
    }
    delete g_at_exit;
    g_at_exit = NULL;
    g_aura_inited = false;
  }
}

void ShowTaskStrip(int screen_w, int screen_h, int strip_h, const TaskStripCallbacks& cb) {
  InitAuraRuntime();
  g_callbacks = cb;
  if (g_strip_widget) {
    if (g_strip_view) {
      g_strip_view->SetStripHeight(strip_h);
    }
    g_strip_widget->SetBounds(gfx::Rect(0, screen_h - strip_h, screen_w, strip_h));
    g_strip_widget->SetAlwaysOnTop(true);
    g_strip_widget->Show();
    return;
  }

  view::Widget* popup = view::Widget::CreatePopupWidget(
      view::Widget::NotTransparent, view::Widget::AcceptEvents, view::Widget::DeleteOnDestroy,
      view::Widget::DontMirrorOriginInRTL);
  popup->Init(NULL, gfx::Rect(0, screen_h - strip_h, screen_w, strip_h));

  TaskStripView* contents = new TaskStripView(strip_h);
  popup->SetContentsView(contents);
  popup->SetAlwaysOnTop(true);
  popup->Show();
  contents->StartTicks();
  g_strip_widget = popup;
  g_strip_view = contents;
}

void HideTaskStrip() {
  if (!g_strip_widget) {
    g_strip_view = NULL;
    return;
  }
  view::Widget* w = g_strip_widget;
  g_strip_widget = NULL;
  g_strip_view = NULL;
  w->CloseNow();
}

bool IsTaskStripVisible() {
  return g_strip_widget != NULL && g_strip_widget->IsVisible();
}

HWND GetTaskStripHwnd() {
  return g_strip_widget ? g_strip_widget->GetNativeView() : NULL;
}

}  // namespace ui
}  // namespace family_shell
