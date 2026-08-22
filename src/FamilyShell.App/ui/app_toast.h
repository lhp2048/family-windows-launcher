#pragma once

#include <string>

namespace family_shell {
namespace ui {

enum class AppToastKind { Info, Success, Danger };

// Non-modal tip. Prefers an open MxUI window; otherwise a short-lived host.
void ShowAppToast(const std::wstring& text, AppToastKind kind = AppToastKind::Info);

}  // namespace ui
}  // namespace family_shell
