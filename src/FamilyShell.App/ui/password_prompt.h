#pragma once

#include <string>

namespace family_shell {
namespace ui {

// Modal password prompt. Returns true if OK pressed and out filled.
bool ShowPasswordPrompt(const wchar_t* title, std::wstring* out);

}  // namespace ui
}  // namespace family_shell
