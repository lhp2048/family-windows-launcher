#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>
#include <windows.h>

#include "family_shell/usage_control.h"

namespace family_shell {
namespace ui {

// Sync frosted lock overlays onto visible top-level windows of blocked apps.
// Overlays stay on those windows even when focus leaves; they are owned by the
// target (not HWND_TOPMOST), so other apps can still appear above them.
// |reasons| maps appId → OutsideWindow / QuotaExhausted for accurate copy.
void SyncUsageOverlays(const std::vector<std::string>& blocked_app_ids,
                       const std::map<std::string, UsageBlockReason>& reasons);
void ClearUsageOverlays();

// Keep overlays for app_id even if FG briefly leaves (e.g. toast).
void PinUsageOverlays(const std::string& app_id);
void UnpinUsageOverlays();

// Called when user confirms temporary grant on the overlay (password + minutes).
// Return empty string on success, or an error message to show on the panel.
using UsageOverlayExtraHandler =
    std::function<std::wstring(const std::string& app_id, int bonus_minutes,
                               const std::wstring& password)>;

void SetUsageOverlayExtraHandler(UsageOverlayExtraHandler fn);

using UsageAppDisplayNameFn = std::wstring (*)(const std::string& app_id);
void SetUsageAppDisplayNameQuery(UsageAppDisplayNameFn fn);
std::wstring UsageAppDisplayNameForId(const std::string& app_id);

void StartUsageOverlayWatch(HWND host);
void StopUsageOverlayWatch();

// Host WndProc: return true if message was handled.
bool HandleUsageOverlayWatchMessage(UINT msg, WPARAM wparam, LPARAM lparam);

}  // namespace ui
}  // namespace family_shell
