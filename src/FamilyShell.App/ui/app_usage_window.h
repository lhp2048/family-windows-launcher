#pragma once

#include "family_shell/config.h"
#include "ui/app_toast.h"

#include <functional>
#include <string>
#include <vector>

#include <windows.h>

namespace family_shell {
namespace ui {

struct AppUsageWindowCallbacks {
  // Merge scanned shortcuts + favorites + usage.catalog into |apps|.
  void (*load)(UsageControlConfig* usage, std::vector<ShortcutEntry>* apps);
  void (*save)(const UsageControlConfig& usage);
};

void SetAppUsageWindowCallbacks(const AppUsageWindowCallbacks& cb);
void ShowAppUsageWindow();
void CloseAppUsageWindow();
bool IsAppUsageWindowOpen();

bool ShowAppUsageToast(const std::wstring& text, AppToastKind kind);

}  // namespace ui
}  // namespace family_shell
