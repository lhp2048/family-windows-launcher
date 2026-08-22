#pragma once

#include <functional>
#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

// Modal password prompt. |verify| is called on OK/Enter; return true to accept.
// Wrong password: toast on this window and stay open for retry.
// Returns true only when verify succeeds. Cancel/close → false.
bool ShowPasswordPrompt(HWND owner, const wchar_t* title,
                        const std::function<bool(const std::wstring&)>& verify);

}  // namespace ui
}  // namespace family_shell
