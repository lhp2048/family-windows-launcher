#pragma once

#include <memory>
#include <string>

namespace mx::ui {
class Toast;
enum class ToastVariant;
}  // namespace mx::ui

namespace family_shell {
namespace ui {

enum class AppToastKind { Info, Success, Danger };

// Shared placement: top-center inside the host window client area.
std::unique_ptr<mx::ui::Toast> MakeAppToast(const std::wstring& text,
                                            AppToastKind kind,
                                            float duration_sec = 2.2f);
std::unique_ptr<mx::ui::Toast> MakeAppToast(const std::wstring& text,
                                            mx::ui::ToastVariant variant,
                                            float duration_sec = 2.2f);

// Non-modal tip. Prefers an open MxUI window; otherwise a short-lived host.
void ShowAppToast(const std::wstring& text, AppToastKind kind = AppToastKind::Info);

// Always on the current monitor work area, centered (e.g. usage-block tips).
void ShowAppToastScreenCenter(const std::wstring& text, AppToastKind kind = AppToastKind::Info);

}  // namespace ui
}  // namespace family_shell
