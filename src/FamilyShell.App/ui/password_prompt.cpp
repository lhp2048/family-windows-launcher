#include "ui/password_prompt.h"

#include <memory>
#include <string>

#include "auralite/async/awaiters.h"
#include "auralite/ui/button.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/row.h"
#include "auralite/ui/text_field.h"
#include "auralite/ui/window.h"
#include "ui/modal_loop.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kPwdW = 360;
constexpr int kPwdH = 200;

void StyleDialogWindow(HWND hwnd, int w, int h) {
  if (!hwnd) {
    return;
  }
  LONG style = GetWindowLongW(hwnd, GWL_STYLE);
  style &= ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
             WS_MAXIMIZEBOX | WS_SYSMENU);
  style |= WS_POPUP | WS_CLIPCHILDREN;
  SetWindowLongW(hwnd, GWL_STYLE, style);
  // Avoid WS_EX_TOOLWINDOW / SWP_NOACTIVATE — both make keyboard focus unreliable
  // when opened from the NOACTIVATE task strip.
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

bool ShowPasswordPrompt(const wchar_t* title, std::wstring* out) {
  auralite::async::EnsureUiProxy();

  bool ok = false;
  auralite::ui::Window window;
  window.set_quit_on_close(false);
  if (!window.Create(L"Family Shell", kPwdW, kPwdH)) {
    return false;
  }
  StyleDialogWindow(window.hwnd(), kPwdW, kPwdH);

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(14.f).fill_width().fill_height();

  auto* heading = new auralite::ui::Label();
  heading->text(title ? title : L"Password")
      .font_size(14.f)
      .align(auralite::ui::TextAlign::Center)
      .preferred_height(28.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(heading));

  auto* field = new auralite::ui::TextField();
  field->password(true)
      .placeholder(L"")
      .font_size(15.f)
      .preferred_size(static_cast<float>(kPwdW - 72), 40.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::TextField>(field));

  auto finish_ok = [&] {
    if (out) {
      *out = field->text();
    }
    ok = true;
    QuitModalLoop();
  };
  auto finish_cancel = [&] {
    ok = false;
    QuitModalLoop();
  };
  field->on_submit(finish_ok);

  const auralite::ColorF label = auralite::ColorF::FromRgb(235, 240, 245);

  auto* row = new auralite::ui::Row();
  row->spacing(14.f).main_align(auralite::ui::Align::Center).fill_width().fixed_height(40.f);

  auto* ok_btn = new auralite::ui::Button();
  ok_btn->text(L"确定")
      .preferred_size(100.f, 34.f)
      .bg(auralite::ColorF::FromRgb(36, 90, 140))
      .bg_hover(auralite::ColorF::FromRgb(48, 110, 170))
      .bg_pressed(auralite::ColorF::FromRgb(28, 70, 120))
      .text_color(label)
      .on_click(finish_ok);
  row->AddChild(std::unique_ptr<auralite::ui::Button>(ok_btn));

  auto* cancel_btn = new auralite::ui::Button();
  cancel_btn->text(L"取消")
      .preferred_size(100.f, 34.f)
      .bg(auralite::ColorF::FromRgb(36, 40, 48))
      .bg_hover(auralite::ColorF::FromRgb(50, 56, 66))
      .bg_pressed(auralite::ColorF::FromRgb(28, 32, 38))
      .text_color(label)
      .on_click(finish_cancel);
  row->AddChild(std::unique_ptr<auralite::ui::Button>(cancel_btn));

  root->AddChild(std::unique_ptr<auralite::ui::Row>(row));
  window.SetRoot(std::move(root));

  ActivateDialogHwnd(window.hwnd());
  window.SetFocusNode(field);

  RunModalLoop(window.hwnd());
  return ok;
}

}  // namespace ui
}  // namespace family_shell
