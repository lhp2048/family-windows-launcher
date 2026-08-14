#pragma once

namespace family_shell {
namespace ui {

// Nested MessageLoopForUI run; call QuitModalLoop() to return.
void RunModalLoop();
void QuitModalLoop();

}  // namespace ui
}  // namespace family_shell
