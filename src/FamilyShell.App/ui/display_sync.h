#pragma once

namespace family_shell {
namespace ui {

// Call when WM_DISPLAYCHANGE / hot-plug is detected.
void NotifyDisplayTopologyChanging();

// True for a short window after display topology changes (GPU stack settling).
bool IsDisplayTopologyUnstable();

}  // namespace ui
}  // namespace family_shell
