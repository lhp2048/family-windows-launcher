#pragma once

namespace family_shell {
namespace ui {

// Task 0 smoke: one empty auralite::ui::Window on the existing MessageLoop.
// Call after MessageLoopForUI is live (e.g. PostTask from wWinMain).
void ShowAuraliteSmokeWindow();
void DestroyAuraliteSmokeWindow();

}  // namespace ui
}  // namespace family_shell
