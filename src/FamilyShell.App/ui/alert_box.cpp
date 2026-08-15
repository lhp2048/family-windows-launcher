#include "ui/alert_box.h"

#include <memory>
#include <string>

#include "auralite/async/awaiters.h"
#include "auralite/ui/button.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/row.h"
#include "auralite/ui/window.h"
#include "ui/modal_loop.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kAlertW = 360;
constexpr int kAlertH = 220;

void StyleDialogWindow(HWND hwnd, int w, int h) {
  if (!hwnd) {
    return;
  }
  LONG style = GetWindowLongW(hwnd, GWL_STYLE);
  style &= ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
             WS_MAXIMIZEBOX | WS_SYSMENU);
  style |= WS_POPUP | WS_CLIPCHILDREN;
  SetWindowLongW(hwnd, GWL_STYLE, style);
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TOPMOST;
  ex &= ~WS_EX_TOOLWINDOW;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

void ActivateDialogHwnd(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  AllowSetForegroundWindow(ASFW_ANY);
  ShowWindow(hwnd, SW_SHOWNORMAL);
  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  SetActiveWindow(hwnd);
  SetFocus(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
}

}  // namespace

int ShowAlertBox(const wchar_t* text, UINT type) {
  auralite::async::EnsureUiProxy();

  int result = IDCANCEL;
  const bool has_cancel =
      ((type & MB_TYPEMASK) == MB_OKCANCEL) || ((type & MB_TYPEMASK) == MB_YESNO);

  auralite::ui::Window window;
  window.set_quit_on_close(false);
  if (!window.Create(L"Family Shell", kAlertW, kAlertH)) {
    return IDCANCEL;
  }
  StyleDialogWindow(window.hwnd(), kAlertW, kAlertH);

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(16.f).fill_width().fill_height();

  auralite::ColorF accent = auralite::ColorF::FromRgb(70, 140, 220);
  const wchar_t* mark = L"i";
  if (type & MB_ICONERROR) {
    accent = auralite::ColorF::FromRgb(200, 80, 80);
    mark = L"!";
  } else if (type & MB_ICONWARNING) {
    accent = auralite::ColorF::FromRgb(210, 160, 60);
    mark = L"!";
  }

  auto* badge = new auralite::ui::Label();
  badge->text(mark)
      .font_size(18.f)
      .color(accent)
      .align(auralite::ui::TextAlign::Center)
      .preferred_height(36.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(badge));

  auto* body = new auralite::ui::Label();
  body->text(text ? text : L"")
      .font_size(13.f)
      .align(auralite::ui::TextAlign::Center)
      .fixed_height(72.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(body));

  auto* row = new auralite::ui::Row();
  row->spacing(14.f).main_align(auralite::ui::Align::Center).fill_width().fixed_height(40.f);

  const auralite::ColorF label = auralite::ColorF::FromRgb(235, 240, 245);

  auto* ok = new auralite::ui::Button();
  ok->text(L"确定")
      .preferred_size(100.f, 34.f)
      .bg(auralite::ColorF::FromRgb(36, 90, 140))
      .bg_hover(auralite::ColorF::FromRgb(48, 110, 170))
      .bg_pressed(auralite::ColorF::FromRgb(28, 70, 120))
      .text_color(label)
      .on_click([&] {
        result = IDOK;
        QuitModalLoop();
      });
  row->AddChild(std::unique_ptr<auralite::ui::Button>(ok));

  if (has_cancel) {
    auto* cancel = new auralite::ui::Button();
    cancel->text(L"取消")
        .preferred_size(100.f, 34.f)
        .bg(auralite::ColorF::FromRgb(36, 40, 48))
        .bg_hover(auralite::ColorF::FromRgb(50, 56, 66))
        .bg_pressed(auralite::ColorF::FromRgb(28, 32, 38))
        .text_color(label)
        .on_click([&] {
          result = IDCANCEL;
          QuitModalLoop();
        });
    row->AddChild(std::unique_ptr<auralite::ui::Button>(cancel));
  }

  root->AddChild(std::unique_ptr<auralite::ui::Row>(row));
  window.SetRoot(std::move(root));

  ActivateDialogHwnd(window.hwnd());
  window.SetFocusNode(ok);
  RunModalLoop(window.hwnd());
  return result;
}

}  // namespace ui
}  // namespace family_shell
