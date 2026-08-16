#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

// MB_* compatible type flags; returns IDOK / IDCANCEL.
int ShowAlertBox(HWND owner, const wchar_t* text, UINT type);

}  // namespace ui
}  // namespace family_shell
