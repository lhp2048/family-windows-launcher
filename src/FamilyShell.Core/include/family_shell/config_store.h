#pragma once

#include "family_shell/config.h"

#include <string>

namespace family_shell {

class ConfigStore {
 public:
  // %AppData%\FamilyShell\config.json
  static std::wstring defaultConfigPath();

  bool load(const std::wstring& path, AppConfig* out, std::wstring* error);
  bool save(const std::wstring& path, const AppConfig& config, std::wstring* error);

  bool loadDirtyFlag(bool* dirty) const;
  bool saveDirtyFlag(bool dirty) const;
};

}  // namespace family_shell
