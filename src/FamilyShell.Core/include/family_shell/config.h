#pragma once

#include <string>
#include <vector>

namespace family_shell {

struct ShortcutEntry {
  std::wstring title;
  std::wstring path;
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
};

}  // namespace family_shell
