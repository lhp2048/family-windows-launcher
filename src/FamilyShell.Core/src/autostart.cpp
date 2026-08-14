#include "family_shell/autostart.h"

#include <windows.h>

namespace family_shell {
namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

}  // namespace

bool Autostart::isEnabled() const {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
    return false;
  }
  DWORD type = 0;
  DWORD size = 0;
  LONG st = RegQueryValueExW(key, kRunValueName, nullptr, &type, nullptr, &size);
  RegCloseKey(key);
  return st == ERROR_SUCCESS && type == REG_SZ;
}

bool Autostart::setEnabled(bool enabled, const std::wstring& exePath, std::wstring* error) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
    if (error) {
      *error = L"Cannot open HKCU Run key";
    }
    return false;
  }
  LONG st = ERROR_SUCCESS;
  if (enabled) {
    if (exePath.empty()) {
      RegCloseKey(key);
      if (error) {
        *error = L"Executable path required for autostart";
      }
      return false;
    }
    std::wstring quoted = L"\"" + exePath + L"\"";
    st = RegSetValueExW(key, kRunValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(quoted.c_str()),
                        static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
  } else {
    st = RegDeleteValueW(key, kRunValueName);
    if (st == ERROR_FILE_NOT_FOUND) {
      st = ERROR_SUCCESS;
    }
  }
  RegCloseKey(key);
  if (st != ERROR_SUCCESS) {
    if (error) {
      *error = L"Failed to update autostart registry value";
    }
    return false;
  }
  return true;
}

}  // namespace family_shell
