#pragma once

#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

// Modal password prompt. Returns true if OK pressed and out filled.
bool ShowPasswordPrompt(HWND owner, const wchar_t* title, std::wstring* out);

}  // namespace ui
}  // namespace family_shell
