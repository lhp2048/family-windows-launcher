#pragma once

#include "family_shell/auth_service.h"
#include "family_shell/autostart.h"
#include "family_shell/config.h"
#include "family_shell/config_store.h"
#include "family_shell/wallpaper.h"
#include "family_shell/win32_desktop.h"

#include <string>

namespace family_shell {

// Orchestrates config + Win32 desktop control for normal mode (v1).
class DesktopShellService {
 public:
  bool initialize(std::wstring* error);
  bool applyFromConfig(std::wstring* error);
  bool restoreSystemDesktop(std::wstring* error);
  bool shutdown(std::wstring* error);

  // false：配置文件存在但解析失败；此时禁止写回，避免覆盖用户数据。
  bool configReady() const { return configReady_; }

  AppConfig& config() { return config_; }
  const AppConfig& config() const { return config_; }

  ConfigStore& store() { return store_; }
  AuthService& auth() { return auth_; }
  Win32Desktop& desktop() { return desktop_; }
  Autostart& autostart() { return autostart_; }

 private:
  AppConfig config_;
  ConfigStore store_;
  AuthService auth_;
  Win32Desktop desktop_;
  Wallpaper wallpaper_;
  Autostart autostart_;
  bool configReady_ = false;
};

}  // namespace family_shell
