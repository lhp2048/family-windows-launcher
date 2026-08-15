#include "ui/modal_loop.h"

#include "message_framework/message_loop.h"

namespace family_shell {
namespace ui {

void RunModalLoop() {
  // Null dispatcher: TranslateMessage + DispatchMessage (no Views FocusManager).
  MessageLoopForUI::current()->Run(nullptr);
}

void QuitModalLoop() {
  if (MessageLoop::current()) {
    MessageLoop::current()->Quit();
  }
}

}  // namespace ui
}  // namespace family_shell
