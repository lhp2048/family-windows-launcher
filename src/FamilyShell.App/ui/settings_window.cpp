#include "ui/settings_window.h"

#include <algorithm>
#include <windows.h>

#include "base/at_exit.h"
#include "gfx/canvas.h"
#include "gfx/color.h"
#include "gfx/font.h"
#include "gfx/rect.h"
#include "ui/modal_loop.h"
#include "view_framework/app/event.h"
#include "view_framework/app/keyboard_codes_win.h"
#include "view_framework/view.h"
#include "view_framework/widget/widget_win.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kSetW = 480;
constexpr int kSetH = 460;
constexpr int kRowCount = 7;
constexpr int kBtnCount = 5;

enum {
  kRowHideIcons = 0,
  kRowTaskbarSys = 1,
  kRowTaskbarCustom = 2,
  kRowBlackWall = 3,
  kRowNoCtx = 4,
  kRowAutostart = 5,
  kRowRestore = 6,
  kBtnApply = 0,
  kBtnRestoreDesk = 1,
  kBtnAddShortcut = 2,
  kBtnClose = 3,
  kBtnExit = 4
};

SettingsWindowCallbacks g_cb = {};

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

gfx::Rect RowRect(int row, int w) {
  const int row_h = 38;
  const int content_w = 400;
  const int x0 = (w - content_w) / 2;
  const int y0 = 58;
  return gfx::Rect(x0, y0 + row * row_h, content_w, row_h - 4);
}

gfx::Rect BtnRect(int btn, int w, int h) {
  // Wider buttons so labels like「添加快捷方式」fit with 13px text.
  const int bw = 132;
  const int bh = 32;
  const int gap = 10;
  const int row_gap = 10;
  const int row = (btn >= 3) ? 1 : 0;
  const int col = (btn >= 3) ? (btn - 3) : btn;
  const int cols = (row == 0) ? 3 : 2;
  const int total = bw * cols + gap * (cols - 1);
  const int x0 = (w - total) / 2;
  const int y_base = h - 18 - bh * 2 - row_gap;
  return gfx::Rect(x0 + col * (bw + gap), y_base + row * (bh + row_gap), bw, bh);
}

bool RowChecked(const SettingsState& st, int row) {
  switch (row) {
    case kRowHideIcons:
      return st.hide_icons;
    case kRowTaskbarSys:
      return !st.taskbar_custom;
    case kRowTaskbarCustom:
      return st.taskbar_custom;
    case kRowBlackWall:
      return st.black_wallpaper;
    case kRowNoCtx:
      return st.disable_desktop_context;
    case kRowAutostart:
      return st.autostart;
    case kRowRestore:
      return st.restore_on_exit;
    default:
      return false;
  }
}

void ToggleRow(SettingsState* st, int row) {
  switch (row) {
    case kRowHideIcons:
      st->hide_icons = !st->hide_icons;
      break;
    case kRowTaskbarSys:
      st->taskbar_custom = false;
      break;
    case kRowTaskbarCustom:
      st->taskbar_custom = true;
      break;
    case kRowBlackWall:
      st->black_wallpaper = !st->black_wallpaper;
      break;
    case kRowNoCtx:
      st->disable_desktop_context = !st->disable_desktop_context;
      break;
    case kRowAutostart:
      st->autostart = !st->autostart;
      break;
    case kRowRestore:
      st->restore_on_exit = !st->restore_on_exit;
      break;
    default:
      break;
  }
}

const wchar_t* RowLabel(int row) {
  switch (row) {
    case kRowHideIcons:
      return L"隐藏桌面图标";
    case kRowTaskbarSys:
      return L"任务栏：系统";
    case kRowTaskbarCustom:
      return L"任务栏：自研";
    case kRowBlackWall:
      return L"黑色桌面背景";
    case kRowNoCtx:
      return L"禁用桌面右键菜单";
    case kRowAutostart:
      return L"开机自启动";
    case kRowRestore:
      return L"退出时恢复系统桌面";
    default:
      return L"";
  }
}

const wchar_t* BtnLabel(int btn) {
  switch (btn) {
    case kBtnApply:
      return L"应用";
    case kBtnRestoreDesk:
      return L"恢复桌面";
    case kBtnAddShortcut:
      return L"添加快捷方式";
    case kBtnClose:
      return L"关闭";
    case kBtnExit:
      return L"退出应用";
    default:
      return L"";
  }
}

class SettingsView : public view::View {
 public:
  explicit SettingsView(SettingsState* state)
      : state_(state), hot_row_(-1), hot_btn_(-1) {
    SetFocusable(true);
  }

  virtual void Paint(gfx::Canvas* canvas) {
    const int w = width();
    const int h = height();
    const gfx::Font title_font = FontPx(L"Segoe UI", 18, FW_SEMIBOLD);
    const gfx::Font row_font = FontPx(L"Segoe UI", 14, FW_NORMAL);
    const gfx::Font btn_font = FontPx(L"Segoe UI", 13, FW_NORMAL);
    const gfx::Font check_font = FontPx(L"Segoe UI", 12, FW_NORMAL);

    canvas->FillRectInt(gfx::Color(14, 16, 20), 0, 0, w, h);
    canvas->DrawStringInt(L"设置", title_font, gfx::Color(230, 236, 242), 0, 16, w, 28,
                          gfx::Canvas::TEXT_ALIGN_CENTER);

    for (int i = 0; i < kRowCount; ++i) {
      const gfx::Rect row = RowRect(i, w);
      if (hot_row_ == i) {
        canvas->FillRectInt(gfx::Color(28, 34, 42), row.x(), row.y(), row.width(), row.height());
      }
      const bool on = RowChecked(*state_, i);
      const int chip_h = row.height() - 14;
      canvas->FillRectInt(on ? gfx::Color(36, 90, 140) : gfx::Color(40, 44, 52), row.x() + 8,
                          row.y() + 7, 18, chip_h);
      if (on) {
        canvas->DrawStringInt(L"\x2713", check_font, gfx::Color(235, 240, 245), row.x() + 8,
                              row.y() + 7, 18, chip_h, gfx::Canvas::TEXT_ALIGN_CENTER);
      }
      canvas->DrawStringInt(RowLabel(i), row_font, gfx::Color(210, 218, 226), row.x() + 36, row.y(),
                            row.width() - 44, row.height(), gfx::Canvas::TEXT_ALIGN_LEFT);
    }

    for (int b = 0; b < kBtnCount; ++b) {
      const gfx::Rect br = BtnRect(b, w, h);
      gfx::Color fill(36, 40, 48);
      if (b == kBtnApply) {
        fill = (hot_btn_ == b) ? gfx::Color(48, 110, 170) : gfx::Color(36, 90, 140);
      } else if (b == kBtnExit) {
        fill = (hot_btn_ == b) ? gfx::Color(160, 60, 60) : gfx::Color(130, 48, 48);
      } else if (hot_btn_ == b) {
        fill = gfx::Color(50, 56, 66);
      }
      canvas->FillRectInt(fill, br.x(), br.y(), br.width(), br.height());
      canvas->DrawStringInt(BtnLabel(b), btn_font, gfx::Color(235, 240, 245), br.x(), br.y(),
                            br.width(), br.height(), gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, w, 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, h - 1, w, 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, 1, h);
    canvas->FillRectInt(gfx::Color(92, 110, 136), w - 1, 0, 1, h);
  }

  virtual bool OnMousePressed(const view::MouseEvent& event) {
    RequestFocus();
    return event.IsLeftMouseButton();
  }

  virtual void OnMouseReleased(const view::MouseEvent& event, bool canceled) {
    if (canceled || !event.IsLeftMouseButton()) {
      return;
    }
    for (int i = 0; i < kRowCount; ++i) {
      if (RowRect(i, width()).Contains(event.x(), event.y())) {
        ToggleRow(state_, i);
        SchedulePaint();
        return;
      }
    }
    for (int b = 0; b < kBtnCount; ++b) {
      if (BtnRect(b, width(), height()).Contains(event.x(), event.y())) {
        HandleButton(b);
        return;
      }
    }
  }

  virtual void OnMouseMoved(const view::MouseEvent& event) {
    int hot_row = -1;
    int hot_btn = -1;
    for (int i = 0; i < kRowCount; ++i) {
      if (RowRect(i, width()).Contains(event.x(), event.y())) {
        hot_row = i;
        break;
      }
    }
    for (int b = 0; b < kBtnCount; ++b) {
      if (BtnRect(b, width(), height()).Contains(event.x(), event.y())) {
        hot_btn = b;
        break;
      }
    }
    if (hot_row != hot_row_ || hot_btn != hot_btn_) {
      hot_row_ = hot_row;
      hot_btn_ = hot_btn;
      SchedulePaint();
    }
  }

  virtual bool OnKeyPressed(const view::KeyEvent& e) {
    if (e.GetKeyCode() == view::VKEY_ESCAPE) {
      Close();
      return true;
    }
    return false;
  }

 private:
  void HandleButton(int btn) {
    if (btn == kBtnApply) {
      if (g_cb.on_apply) {
        g_cb.on_apply(*state_);
      }
    } else if (btn == kBtnRestoreDesk) {
      if (g_cb.on_restore_desktop) {
        g_cb.on_restore_desktop();
      }
    } else if (btn == kBtnAddShortcut) {
      if (g_cb.on_add_shortcut) {
        g_cb.on_add_shortcut();
      }
    } else if (btn == kBtnClose) {
      Close();
    } else if (btn == kBtnExit) {
      if (g_cb.on_exit_app) {
        g_cb.on_exit_app();
      }
    }
  }

  void Close() {
    QuitModalLoop();
  }

  SettingsState* state_;
  int hot_row_;
  int hot_btn_;
};

}  // namespace

void SetSettingsWindowCallbacks(const SettingsWindowCallbacks& cb) {
  g_cb = cb;
}

void ShowSettingsWindow() {
  SettingsState state = {};
  if (g_cb.load_state) {
    g_cb.load_state(&state);
  }

  view::WidgetWin* w = new view::WidgetWin();
  w->set_window_style(WS_POPUP | WS_CLIPCHILDREN);
  w->set_window_ex_style(WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
  w->set_delete_on_destroy(true);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - kSetW) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - kSetH) / 2;
  w->Init(NULL, gfx::Rect(x, y, kSetW, kSetH));
  SettingsView* view = new SettingsView(&state);
  w->SetContentsView(view);
  w->Show();
  HWND hwnd = w->GetNativeView();
  if (hwnd) {
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
  }
  view->RequestFocus();
  RunModalLoop();
  w->CloseNow();
  if (g_cb.on_closed) {
    g_cb.on_closed();
  }
}

}  // namespace ui
}  // namespace family_shell
