#pragma once

#include "family_shell/config.h"

#include <string>

namespace family_shell {

class AuthService {
 public:
  bool hasPassword(const AppConfig& config) const;

  // First-run: set password into config (caller must save).
  bool setPassword(AppConfig* config, const std::wstring& password, std::wstring* error);

  bool verify(const AppConfig& config, const std::wstring& password) const;

  bool changePassword(AppConfig* config,
                      const std::wstring& oldPassword,
                      const std::wstring& newPassword,
                      std::wstring* error);

  // Requires elevated Windows admin; clears hash then setPassword.
  bool resetPasswordAsAdmin(AppConfig* config,
                            const std::wstring& newPassword,
                            std::wstring* error);
};

}  // namespace family_shell
