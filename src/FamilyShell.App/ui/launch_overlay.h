#pragma once

#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

// Scheme A: fly from |anchor_screen| to a center card. Non-blocking; call after
// LaunchPath succeeds. Polls for the app window, then fades out.
void ShowLaunchOverlay(const std::wstring& app_path, const std::wstring& title,
                       HICON icon, const RECT& anchor_screen);

void HideLaunchOverlay();
bool IsLaunchOverlayActive();

}  // namespace ui
}  // namespace family_shell
