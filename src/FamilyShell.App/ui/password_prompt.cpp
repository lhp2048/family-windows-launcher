#include "ui/password_prompt.h"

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

constexpr int kPwdW = 360;
constexpr int kPwdH = 200;
constexpr COLORREF kEditBg = RGB(28, 32, 38);
constexpr COLORREF kEditFg = RGB(230, 236, 242);

gfx::Rect FieldRect(int w) {
  return gfx::Rect(36, 78, w - 72, 40);
}

gfx::Rect OkBtn(int w, int h) {
  const int bw = 100;
  const int bh = 34;
  const int gap = 14;
  const int total = bw * 2 + gap;
  const int x0 = (w - total) / 2;
  return gfx::Rect(x0, h - 56, bw, bh);
}

gfx::Rect CancelBtn(int w, int h) {
  const int bw = 100;
  const int bh = 34;
  const int gap = 14;
  const int total = bw * 2 + gap;
  const int x0 = (w - total) / 2;
  return gfx::Rect(x0 + bw + gap, h - 56, bw, bh);
}

class PasswordView;

struct PasswordSession {
  view::WidgetWin* widget;
  PasswordView* view;
  HWND edit;
  HFONT font;
  HBRUSH edit_brush;
  WNDPROC prev_edit_proc;
  HBITMAP caret_bmp;
  std::wstring title;
  std::wstring* out;
  bool ok;
  int hot;
};

PasswordSession* g_pwd = NULL;

int EditTextHeight(HFONT font) {
  HDC hdc = GetDC(NULL);
  HFONT old = font ? static_cast<HFONT>(SelectObject(hdc, font)) : NULL;
  TEXTMETRICW tm = {};
  GetTextMetricsW(hdc, &tm);
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(NULL, hdc);
  int h = tm.tmHeight + 2;
  if (h < 16) {
    h = 16;
  }
  return h;
}

void InstallCaret(PasswordSession* s) {
  if (!s || !s->edit || GetFocus() != s->edit) {
    return;
  }
  DestroyCaret();
  const int h = EditTextHeight(s->font);
  const int w = 2;
  if (s->caret_bmp) {
    DeleteObject(s->caret_bmp);
    s->caret_bmp = NULL;
  }
  HDC screen = GetDC(NULL);
  HDC mem = CreateCompatibleDC(screen);
  s->caret_bmp = CreateCompatibleBitmap(screen, w, h);
  HGDIOBJ old = SelectObject(mem, s->caret_bmp);
  RECT rc = {0, 0, w, h};
  HBRUSH br = CreateSolidBrush(RGB(200, 210, 220));
  FillRect(mem, &rc, br);
  DeleteObject(br);
  SelectObject(mem, old);
  DeleteDC(mem);
  ReleaseDC(NULL, screen);
  CreateCaret(s->edit, s->caret_bmp, w, h);
  ShowCaret(s->edit);
}

void AcceptPassword(PasswordSession* s) {
  if (!s) {
    return;
  }
  if (s->edit) {
    wchar_t buf[512] = {};
    GetWindowTextW(s->edit, buf, 512);
    if (s->out) {
      *s->out = buf;
    }
  }
  s->ok = true;
  QuitModalLoop();
}

void CancelPassword(PasswordSession* s) {
  if (!s) {
    return;
  }
  s->ok = false;
  QuitModalLoop();
}

LRESULT CALLBACK PasswordEditProc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param) {
  PasswordSession* s = g_pwd;
  WNDPROC prev = (s && s->prev_edit_proc) ? s->prev_edit_proc : DefWindowProcW;
  switch (msg) {
    case WM_SETFOCUS: {
      const LRESULT r = CallWindowProcW(prev, hwnd, msg, w_param, l_param);
      InstallCaret(s);
      const int len = GetWindowTextLengthW(hwnd);
      SendMessageW(hwnd, EM_SETSEL, len, len);
      return r;
    }
    case WM_KILLFOCUS:
      DestroyCaret();
      break;
    case WM_KEYDOWN:
      if (w_param == VK_RETURN) {
        AcceptPassword(s);
        return 0;
      }
      if (w_param == VK_ESCAPE) {
        CancelPassword(s);
        return 0;
      }
      // fall through
    case WM_LBUTTONDOWN:
    case WM_CHAR: {
      if (msg == WM_CHAR && (w_param == VK_RETURN || w_param == VK_ESCAPE)) {
        return 0;
      }
      const LRESULT r = CallWindowProcW(prev, hwnd, msg, w_param, l_param);
      if (GetFocus() == hwnd) {
        InstallCaret(s);
      }
      return r;
    }
    default:
      break;
  }
  return CallWindowProcW(prev, hwnd, msg, w_param, l_param);
}

class PasswordView : public view::View {
 public:
  explicit PasswordView(PasswordSession* session) : session_(session) {
    SetFocusable(true);
  }

  virtual void Paint(gfx::Canvas* canvas) {
    const int w = width();
    const int h = height();
    canvas->FillRectInt(gfx::Color(14, 16, 20), 0, 0, w, h);
    canvas->DrawStringInt(session_->title, gfx::Font(L"Segoe UI", 14), gfx::Color(230, 236, 242), 0,
                          24, w, 28, gfx::Canvas::TEXT_ALIGN_CENTER);
    const gfx::Rect field = FieldRect(w);
    canvas->FillRectInt(gfx::Color(28, 32, 38), field.x(), field.y(), field.width(), field.height());
    canvas->FillRectInt(gfx::Color(58, 68, 82), field.x(), field.y(), field.width(), 1);
    canvas->FillRectInt(gfx::Color(58, 68, 82), field.x(), field.bottom() - 1, field.width(), 1);
    canvas->FillRectInt(gfx::Color(58, 68, 82), field.x(), field.y(), 1, field.height());
    canvas->FillRectInt(gfx::Color(58, 68, 82), field.right() - 1, field.y(), 1, field.height());

    const gfx::Rect ok = OkBtn(w, h);
    const gfx::Rect cancel = CancelBtn(w, h);
    canvas->FillRectInt(session_->hot == 0 ? gfx::Color(48, 110, 170) : gfx::Color(36, 90, 140),
                        ok.x(), ok.y(), ok.width(), ok.height());
    canvas->DrawStringInt(L"确定", gfx::Font(L"Segoe UI", 13), gfx::Color(235, 240, 245), ok.x(),
                          ok.y(), ok.width(), ok.height(), gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->FillRectInt(session_->hot == 1 ? gfx::Color(50, 56, 66) : gfx::Color(36, 40, 48),
                        cancel.x(), cancel.y(), cancel.width(), cancel.height());
    canvas->DrawStringInt(L"取消", gfx::Font(L"Segoe UI", 13), gfx::Color(235, 240, 245),
                          cancel.x(), cancel.y(), cancel.width(), cancel.height(),
                          gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, w, 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, h - 1, w, 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, 1, h);
    canvas->FillRectInt(gfx::Color(92, 110, 136), w - 1, 0, 1, h);
  }

  virtual bool OnMousePressed(const view::MouseEvent& event) {
    if (event.IsLeftMouseButton() && session_->edit) {
      const gfx::Rect field = FieldRect(width());
      if (field.Contains(event.x(), event.y())) {
        SetFocus(session_->edit);
        return true;
      }
    }
    return event.IsLeftMouseButton();
  }

  virtual void OnMouseReleased(const view::MouseEvent& event, bool canceled) {
    if (canceled || !event.IsLeftMouseButton()) {
      return;
    }
    if (OkBtn(width(), height()).Contains(event.x(), event.y())) {
      Accept();
      return;
    }
    if (CancelBtn(width(), height()).Contains(event.x(), event.y())) {
      Cancel();
    }
  }

  virtual void OnMouseMoved(const view::MouseEvent& event) {
    int hot = -1;
    if (OkBtn(width(), height()).Contains(event.x(), event.y())) {
      hot = 0;
    } else if (CancelBtn(width(), height()).Contains(event.x(), event.y())) {
      hot = 1;
    }
    if (hot != session_->hot) {
      session_->hot = hot;
      SchedulePaint();
    }
  }

  virtual bool OnKeyPressed(const view::KeyEvent& e) {
    if (e.GetKeyCode() == view::VKEY_ESCAPE) {
      Cancel();
      return true;
    }
    if (e.GetKeyCode() == view::VKEY_RETURN) {
      Accept();
      return true;
    }
    return false;
  }

  void Accept() { AcceptPassword(session_); }

  void Cancel() { CancelPassword(session_); }

 private:
  PasswordSession* session_;
};

class PasswordWidgetWin : public view::WidgetWin {
 public:
  virtual LRESULT OnWndProc(UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == WM_CTLCOLOREDIT && g_pwd && g_pwd->edit &&
        reinterpret_cast<HWND>(l_param) == g_pwd->edit) {
      HDC hdc = reinterpret_cast<HDC>(w_param);
      SetTextColor(hdc, kEditFg);
      SetBkColor(hdc, kEditBg);
      if (!g_pwd->edit_brush) {
        g_pwd->edit_brush = CreateSolidBrush(kEditBg);
      }
      return reinterpret_cast<LRESULT>(g_pwd->edit_brush);
    }
    return view::WidgetWin::OnWndProc(message, w_param, l_param);
  }
};

void LayoutEdit(PasswordSession* s) {
  if (!s || !s->edit) {
    return;
  }
  const gfx::Rect field = FieldRect(kPwdW);
  const int text_h = EditTextHeight(s->font);
  int edit_h = text_h + 2;
  const int field_h = field.height();
  if (edit_h > field_h - 4) {
    edit_h = field_h - 4;
  }
  const int edit_w = field.width() - 16;
  const int edit_x = field.x() + 8;
  const int edit_y = field.y() + (field_h - edit_h) / 2;
  SetWindowPos(s->edit, NULL, edit_x, edit_y, edit_w, edit_h, SWP_NOZORDER | SWP_SHOWWINDOW);
}

}  // namespace

bool ShowPasswordPrompt(const wchar_t* title, std::wstring* out) {
  PasswordSession session = {};
  session.title = title ? title : L"Password";
  session.out = out;
  session.ok = false;
  session.hot = -1;
  session.edit = NULL;
  session.font = NULL;
  session.edit_brush = NULL;
  session.prev_edit_proc = NULL;
  session.caret_bmp = NULL;
  g_pwd = &session;

  PasswordWidgetWin* w = new PasswordWidgetWin();
  w->set_window_style(WS_POPUP | WS_CLIPCHILDREN);
  w->set_window_ex_style(WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
  w->set_delete_on_destroy(true);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - kPwdW) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - kPwdH) / 2;
  w->Init(NULL, gfx::Rect(x, y, kPwdW, kPwdH));
  session.widget = w;
  PasswordView* view = new PasswordView(&session);
  session.view = view;
  w->SetContentsView(view);
  w->Show();

  HWND parent = w->GetNativeView();
  session.edit =
      CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_PASSWORD | ES_AUTOHSCROLL, 0, 0,
                      10, 10, parent, NULL, GetModuleHandleW(NULL), NULL);
  if (session.edit) {
    session.font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    SendMessageW(session.edit, WM_SETFONT, reinterpret_cast<WPARAM>(session.font), TRUE);
    session.prev_edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        session.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PasswordEditProc)));
    LayoutEdit(&session);
    SetFocus(session.edit);
  }

  RunModalLoop();

  DestroyCaret();
  if (session.edit) {
    if (session.prev_edit_proc) {
      SetWindowLongPtrW(session.edit, GWLP_WNDPROC,
                        reinterpret_cast<LONG_PTR>(session.prev_edit_proc));
    }
    DestroyWindow(session.edit);
    session.edit = NULL;
  }
  if (session.font) {
    DeleteObject(session.font);
    session.font = NULL;
  }
  if (session.edit_brush) {
    DeleteObject(session.edit_brush);
    session.edit_brush = NULL;
  }
  if (session.caret_bmp) {
    DeleteObject(session.caret_bmp);
    session.caret_bmp = NULL;
  }
  g_pwd = NULL;
  w->CloseNow();
  return session.ok;
}

}  // namespace ui
}  // namespace family_shell
