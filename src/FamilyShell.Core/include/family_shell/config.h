#pragma once

#include "family_shell/usage_control.h"

#include <string>
#include <vector>

namespace family_shell {

struct ShortcutEntry {
  std::wstring title;
  std::wstring path;
};

// Custom task strip tray items (system chips + right-side indicators).
struct TaskbarTrayConfig {
  bool showSettings = true;
  bool showApps = true;
  bool showWindows = true;
  bool showDesktop = true;
  bool showWifi = true;
  bool showVolume = true;
  bool showClock = true;
  bool showBattery = true;
};

struct AppConfig {
  bool hideIcons = true;
  bool hideTaskbar = true;
  bool blackWallpaper = false;
  bool disableDesktopContext = true;
  bool autostart = false;
  bool restoreOnExit = true;
  // "system" | "custom" — custom creates TaskStrip and hides the system taskbar.
  std::string taskbarMode = "custom";
  std::string passwordSalt;
  std::string passwordHash;
  std::vector<ShortcutEntry> shortcuts;
  // Favorites shown on the "常用" tab (ordered).
  std::vector<ShortcutEntry> favorites;
  // Apps pinned to the custom task strip (ordered). Independent of favorites.
  std::vector<ShortcutEntry> taskbarPins;
  // When true (and taskbarMode == "custom"), show unpinned running apps on TaskStrip.
  bool taskbarShowRunningApps = false;
  TaskbarTrayConfig taskbarTray;
  // User-added apps shown on the "自定义" tab (ordered). Independent of shortcuts.
  std::vector<ShortcutEntry> customApps;
  UsageControlConfig usage;
};

}  // namespace family_shell
