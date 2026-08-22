#include "ui/password_prompt.h"

#include <memory>
#include <string>

#include <commctrl.h>

#include "mx/ui.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kPwdW = 360;
constexpr int kPwdH = 240;
constexpr UINT_PTR kPwdSubclassId = 45;
constexpr UINT kMsgAutoClose = WM_APP + 79;
constexpr UINT kMsgPwdToast = WM_APP + 80;
constexpr UINT_PTR kPwdAutoCloseTimerId = 9301;
constexpr UINT_PTR kPwdFgPollTimerId = 9302;
constexpr DWORD kPwdAutoCloseGraceMs = 300;

struct PwdAutoCloseCtx {
  mx::ui::Window* window = nullptr;
  DWORD shown_tick = 0;
  DWORD hold_open_until = 0;
};

void StopPwdAutoCloseTimers(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  KillTimer(hwnd, kPwdAutoCloseTimerId);
  KillTimer(hwnd, kPwdFgPollTimerId);
}

bool IsOwnedOrSelf(HWND hwnd, HWND candidate) {
  if (!candidate) {
    return false;
  }
  if (candidate == hwnd || IsChild(hwnd, candidate)) {
    return true;
  }
  HWND root = GetAncestor(candidate, GA_ROOT);
  if (root == hwnd) {
    return true;
  }
  return root && GetWindow(root, GW_OWNER) == hwnd;
}

void TryAutoClosePassword(HWND hwnd, PwdAutoCloseCtx* ctx) {
  if (!hwnd || !ctx || !ctx->window || !IsWindowVisible(hwnd)) {
    return;
  }
  if (ctx->hold_open_until != 0 && GetTickCount() < ctx->hold_open_until) {
    return;
  }
  const DWORD elapsed = GetTickCount() - ctx->shown_tick;
  if (elapsed < kPwdAutoCloseGraceMs) {
    SetTimer(hwnd, kPwdAutoCloseTimerId, kPwdAutoCloseGraceMs - elapsed + 10, nullptr);
    return;
  }

  HWND fg = GetForegroundWindow();
  const bool lost_fg = fg != hwnd && !IsOwnedOrSelf(hwnd, fg);

  bool click_outside = false;
  if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
      (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
    POINT pt = {};
    GetCursorPos(&pt);
    if (!IsOwnedOrSelf(hwnd, WindowFromPoint(pt))) {
      click_outside = true;
    }
  }

  if (!lost_fg && !click_outside) {
    return;
  }
  StopPwdAutoCloseTimers(hwnd);
  ctx->window->EndModal(IDCANCEL);
}

void PresentPwdToast(mx::ui::Window* window, const std::wstring& msg) {
  if (!window || !window->hwnd()) {
    return;
  }
  // MxUI overlay toast (same as gallery / settings).
  auto toast = std::make_unique<mx::ui::Toast>();
  toast->text(msg)
      .variant(mx::ui::ToastVariant::Danger)
      .duration_sec(2.2f)
      .animate(true);
  window->ShowToast(std::move(toast));
  window->Invalidate();
}

LRESULT CALLBACK PwdWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                UINT_PTR, DWORD_PTR ref_data) {
  auto* ctx = reinterpret_cast<PwdAutoCloseCtx*>(ref_data);
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    if (action == WA_INACTIVE && !minimized && ctx && ctx->window) {
      PostMessageW(hwnd, kMsgAutoClose, 0, 0);
    }
  } else if (msg == kMsgAutoClose) {
    TryAutoClosePassword(hwnd, ctx);
    return 0;
  } else if (msg == kMsgPwdToast) {
    std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lparam));
    if (ctx && ctx->window && text) {
      ctx->hold_open_until = GetTickCount() + 2500;
      PresentPwdToast(ctx->window, *text);
    }
    return 0;
  } else if (msg == WM_TIMER) {
    if (wparam == kPwdAutoCloseTimerId) {
      KillTimer(hwnd, kPwdAutoCloseTimerId);
      TryAutoClosePassword(hwnd, ctx);
      return 0;
    }
    if (wparam == kPwdFgPollTimerId) {
      TryAutoClosePassword(hwnd, ctx);
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void QueuePwdToast(HWND hwnd, const wchar_t* msg) {
  if (!hwnd || !msg) {
    return;
  }
  auto* heap = new std::wstring(msg);
  if (!PostMessageW(hwnd, kMsgPwdToast, 0, reinterpret_cast<LPARAM>(heap))) {
    delete heap;
  }
}

}  // namespace

bool ShowPasswordPrompt(HWND owner, const wchar_t* title,
                        const std::function<bool(const std::wstring&)>& verify) {
  mx::async::EnsureUiProxy();

  mx::ui::Window window;
  if (!window.Create(L"Family Shell", kPwdW, kPwdH,
                     mx::ui::Window::WindowOptions::Dialog(owner))) {
    return false;
  }
  window.set_theme("dark");

  PwdAutoCloseCtx auto_close;
  auto_close.window = &window;
  auto_close.shown_tick = GetTickCount();
  SetWindowSubclass(window.hwnd(), PwdWndSubclass, kPwdSubclassId,
                    reinterpret_cast<DWORD_PTR>(&auto_close));
  SetTimer(window.hwnd(), kPwdFgPollTimerId, 200, nullptr);

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().fill_height();

  auto* bar = new mx::ui::TitleBar();
  bar->title(title ? title : L"Password")
      .close(true)
      .minimize(false)
      .maximize(false);
  root->AddChild(std::unique_ptr<mx::ui::TitleBar>(bar));

  auto* body = new mx::ui::Column();
  body->padding(24.f).spacing(14.f).fill_width().fill_height();

  auto* field = new mx::ui::TextField();
  field->password(true)
      .placeholder(L"管理密码")
      .font_size(15.f)
      .preferred_size(static_cast<float>(kPwdW - 72), 40.f)
      .fill_width();
  body->AddChild(std::unique_ptr<mx::ui::TextField>(field));

  HWND hwnd = window.hwnd();
  auto try_submit = [&window, field, hwnd, &auto_close, &verify] {
    const std::wstring pwd = field->text();
    if (pwd.empty()) {
      auto_close.hold_open_until = GetTickCount() + 2500;
      QueuePwdToast(hwnd, L"请输入管理密码");
      window.SetFocusNode(field);
      return;
    }
    if (!verify || !verify(pwd)) {
      auto_close.hold_open_until = GetTickCount() + 2500;
      field->text(L"");
      QueuePwdToast(hwnd, L"密码错误");
      window.SetFocusNode(field);
      return;
    }
    StopPwdAutoCloseTimers(window.hwnd());
    window.EndModal(IDOK);
  };
  auto finish_cancel = [&] {
    StopPwdAutoCloseTimers(window.hwnd());
    window.EndModal(IDCANCEL);
  };
  field->on_submit(try_submit);

  auto* row = new mx::ui::Row();
  row->spacing(14.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(40.f);

  auto* ok_btn = new mx::ui::Button();
  ok_btn->text(L"确定")
      .preferred_size(100.f, 34.f)
      .is_default(true)
      .on_click(try_submit);
  row->AddChild(std::unique_ptr<mx::ui::Button>(ok_btn));

  auto* cancel_btn = new mx::ui::Button();
  cancel_btn->text(L"取消")
      .preferred_size(100.f, 34.f)
      .variant(mx::ui::ButtonVariant::Secondary)
      .on_click(finish_cancel);
  row->AddChild(std::unique_ptr<mx::ui::Button>(cancel_btn));

  body->AddChild(std::unique_ptr<mx::ui::Row>(row));
  root->AddChild(std::unique_ptr<mx::ui::Column>(body));
  window.SetRoot(std::move(root));
  window.SetFocusNode(field);
  window.AddAccelerator("Esc", finish_cancel);

  const int result = window.RunModal();
  if (window.hwnd()) {
    StopPwdAutoCloseTimers(window.hwnd());
    RemoveWindowSubclass(window.hwnd(), PwdWndSubclass, kPwdSubclassId);
  }
  return result == IDOK;
}

}  // namespace ui
}  // namespace family_shell
