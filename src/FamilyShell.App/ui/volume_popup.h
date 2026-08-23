#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

// |volume_screen|: task-strip volume chip in screen coords (right-anchor panel).
void ToggleVolumePopup(HWND strip_hwnd, const RECT& volume_screen);
void HideVolumePopup();
bool IsVolumePopupOpen();

}  // namespace ui
}  // namespace family_shell
