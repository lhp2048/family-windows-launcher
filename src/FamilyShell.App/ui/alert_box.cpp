#include "ui/alert_box.h"

#include <string>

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

constexpr int kAlertW = 360;
constexpr int kAlertH = 220;

gfx::Rect OkRect(int w, int h, bool has_cancel) {
  const int bw = 100;
  const int bh = 34;
  const int gap = 14;
  const int y = h - 56;
  if (!has_cancel) {
    return gfx::Rect((w - bw) / 2, y, bw, bh);
  }
  const int total = bw * 2 + gap;
  const int x0 = (w - total) / 2;
  return gfx::Rect(x0, y, bw, bh);
}

gfx::Rect CancelRect(int w, int h) {
  const int bw = 100;
  const int bh = 34;
  const int gap = 14;
  const int total = bw * 2 + gap;
  const int x0 = (w - total) / 2;
  return gfx::Rect(x0 + bw + gap, h - 56, bw, bh);
}

class AlertView : public view::View {
 public:
  AlertView(const std::wstring& text, UINT type, int* result)
      : text_(text), type_(type), result_(result), hot_(-1) {
    has_cancel_ = ((type & MB_TYPEMASK) == MB_OKCANCEL) || ((type & MB_TYPEMASK) == MB_YESNO);
    SetFocusable(true);
  }

  virtual void Paint(gfx::Canvas* canvas) {
    const int w = width();
    const int h = height();
    canvas->FillRectInt(gfx::Color(14, 16, 20), 0, 0, w, h);

    gfx::Color accent(70, 140, 220);
    const wchar_t* mark = L"i";
    if (type_ & MB_ICONERROR) {
      accent = gfx::Color(200, 80, 80);
      mark = L"!";
    } else if (type_ & MB_ICONWARNING) {
      accent = gfx::Color(210, 160, 60);
      mark = L"!";
    }
    const int bx = (w - 36) / 2;
    canvas->FillRectInt(accent, bx, 28, 36, 36);
    gfx::Font ui(L"Segoe UI", 16);
    canvas->DrawStringInt(mark, ui, gfx::Color(255, 255, 255), bx, 28, 36, 36,
                          gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->DrawStringInt(text_, gfx::Font(L"Segoe UI", 13), gfx::Color(220, 228, 236), 36, 80,
                          w - 72, h - 160, gfx::Canvas::TEXT_ALIGN_CENTER);

    const gfx::Rect ok = OkRect(w, h, has_cancel_);
    canvas->FillRectInt(hot_ == 0 ? gfx::Color(48, 110, 170) : gfx::Color(36, 90, 140), ok.x(),
                        ok.y(), ok.width(), ok.height());
    canvas->DrawStringInt(L"确定", gfx::Font(L"Segoe UI", 13), gfx::Color(235, 240, 245), ok.x(),
                          ok.y(), ok.width(), ok.height(), gfx::Canvas::TEXT_ALIGN_CENTER);
    if (has_cancel_) {
      const gfx::Rect cancel = CancelRect(w, h);
      canvas->FillRectInt(hot_ == 1 ? gfx::Color(50, 56, 66) : gfx::Color(36, 40, 48), cancel.x(),
                          cancel.y(), cancel.width(), cancel.height());
      canvas->DrawStringInt(L"取消", gfx::Font(L"Segoe UI", 13), gfx::Color(235, 240, 245),
                            cancel.x(), cancel.y(), cancel.width(), cancel.height(),
                            gfx::Canvas::TEXT_ALIGN_CENTER);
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
    const gfx::Rect ok = OkRect(width(), height(), has_cancel_);
    if (ok.Contains(event.x(), event.y())) {
      Finish(IDOK);
      return;
    }
    if (has_cancel_) {
      const gfx::Rect cancel = CancelRect(width(), height());
      if (cancel.Contains(event.x(), event.y())) {
        Finish(IDCANCEL);
      }
    }
  }

  virtual void OnMouseMoved(const view::MouseEvent& event) {
    int hot = -1;
    if (OkRect(width(), height(), has_cancel_).Contains(event.x(), event.y())) {
      hot = 0;
    } else if (has_cancel_ &&
               CancelRect(width(), height()).Contains(event.x(), event.y())) {
      hot = 1;
    }
    if (hot != hot_) {
      hot_ = hot;
      SchedulePaint();
    }
  }

  virtual bool OnKeyPressed(const view::KeyEvent& e) {
    if (e.GetKeyCode() == view::VKEY_ESCAPE) {
      Finish(has_cancel_ ? IDCANCEL : IDOK);
      return true;
    }
    if (e.GetKeyCode() == view::VKEY_RETURN) {
      Finish(IDOK);
      return true;
    }
    return false;
  }

 private:
  void Finish(int code) {
    if (result_) {
      *result_ = code;
    }
    QuitModalLoop();
  }

  std::wstring text_;
  UINT type_;
  int* result_;
  bool has_cancel_;
  int hot_;
};

}  // namespace

int ShowAlertBox(const wchar_t* text, UINT type) {
  int result = IDCANCEL;
  view::WidgetWin* w = new view::WidgetWin();
  w->set_window_style(WS_POPUP | WS_CLIPCHILDREN);
  w->set_window_ex_style(WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
  w->set_delete_on_destroy(true);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - kAlertW) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - kAlertH) / 2;
  w->Init(NULL, gfx::Rect(x, y, kAlertW, kAlertH));
  AlertView* view = new AlertView(text ? text : L"", type, &result);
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
  return result;
}

}  // namespace ui
}  // namespace family_shell
