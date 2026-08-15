#include "ui/modal_loop.h"

#include "message_framework/message_loop.h"

namespace family_shell {
namespace ui {
namespace {

HWND g_modal_focus_hwnd = nullptr;

bool IsImeUiWindow(HWND hwnd) {
  if (!hwnd) {
    return false;
  }
  wchar_t cls[128] = {};
  GetClassNameW(hwnd, cls, 128);
  if (wcsstr(cls, L"IME") != nullptr || wcsstr(cls, L"MSCTFIME") != nullptr) {
    return true;
  }
  // Text input panel / candidate often owned, not child of our dialog.
  const HWND owner = GetWindow(hwnd, GW_OWNER);
  if (owner && owner == g_modal_focus_hwnd) {
    return true;
  }
  return false;
}

// Nested modal dispatcher: pump messages and keep keyboard focus on the dialog.
// AuraLite paints an internal caret even when Win32 focus is elsewhere; without
// this, typing goes to the previous foreground app (e.g. after NOACTIVATE strip).
class ModalDispatcher : public MessageLoopForUI::Dispatcher {
 public:
  bool Dispatch(const MSG& msg) override {
    if (g_modal_focus_hwnd && IsWindow(g_modal_focus_hwnd)) {
      const HWND focus = GetFocus();
      if (focus != g_modal_focus_hwnd && !IsChild(g_modal_focus_hwnd, focus) &&
          !IsImeUiWindow(focus)) {
        if (GetForegroundWindow() != g_modal_focus_hwnd) {
          SetForegroundWindow(g_modal_focus_hwnd);
        }
        SetActiveWindow(g_modal_focus_hwnd);
        SetFocus(g_modal_focus_hwnd);
      }
    }
    TranslateMessage(&msg);
    DispatchMessage(&msg);
    return true;
  }
};

}  // namespace

void RunModalLoop(HWND focus_hwnd) {
  g_modal_focus_hwnd = focus_hwnd;
  ModalDispatcher dispatcher;
  MessageLoopForUI::current()->Run(&dispatcher);
  g_modal_focus_hwnd = nullptr;
}

void QuitModalLoop() {
  if (MessageLoop::current()) {
    MessageLoop::current()->Quit();
  }
}

}  // namespace ui
}  // namespace family_shell
