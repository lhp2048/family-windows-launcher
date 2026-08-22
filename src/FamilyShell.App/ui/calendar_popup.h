#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

// |clock_screen|: task-strip clock block in screen coords (right-anchor panel).
void ToggleCalendarPopup(HWND strip_hwnd, const RECT& clock_screen);
void HideCalendarPopup();
bool IsCalendarPopupOpen();

}  // namespace ui
}  // namespace family_shell
