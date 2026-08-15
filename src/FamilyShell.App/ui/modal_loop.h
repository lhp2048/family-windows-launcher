#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

// Nested MessageLoopForUI run; call QuitModalLoop() to return.
// |focus_hwnd|: keep Win32 keyboard focus on this window (dialog HWND).
void RunModalLoop(HWND focus_hwnd = nullptr);
void QuitModalLoop();

}  // namespace ui
}  // namespace family_shell
