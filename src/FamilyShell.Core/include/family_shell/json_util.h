#pragma once

#include "family_shell/config.h"

#include <string>

namespace family_shell {
namespace json_util {

bool ParseAppConfig(const std::string& json, AppConfig* out, std::wstring* error);
std::string SerializeAppConfig(const AppConfig& config);

std::string Narrow(const std::wstring& w);
std::wstring Widen(const std::string& s);

}  // namespace json_util
}  // namespace family_shell
