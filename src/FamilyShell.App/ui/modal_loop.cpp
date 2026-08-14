#include "ui/modal_loop.h"

#include "message_framework/message_loop.h"
#include "view_framework/focus/accelerator_handler.h"

namespace family_shell {
namespace ui {

void RunModalLoop() {
  view::AcceleratorHandler handler;
  MessageLoopForUI::current()->Run(&handler);
}

void QuitModalLoop() {
  if (MessageLoop::current()) {
    MessageLoop::current()->Quit();
  }
}

}  // namespace ui
}  // namespace family_shell
