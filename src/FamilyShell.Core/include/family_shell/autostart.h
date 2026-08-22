#pragma once

#include <string>

namespace family_shell {

class Autostart {
 public:
  static constexpr const wchar_t* kRunValueName = L"FamilyShell";

  bool isEnabled() const;
  bool setEnabled(bool enabled, const std::wstring& exePath, std::wstring* error);
};

}  // namespace family_shell
