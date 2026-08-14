#include "family_shell/config_store.h"

#include "family_shell/json_util.h"

#include <windows.h>

#include <shlobj.h>

#include <fstream>
#include <string>
#include <vector>

namespace family_shell {
namespace {

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
  if (a.empty()) {
    return b;
  }
  if (a.back() == L'\\' || a.back() == L'/') {
    return a + b;
  }
  return a + L"\\" + b;
}

std::wstring AppDataFamilyShellDir() {
  wchar_t appData[MAX_PATH] = {};
  if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData))) {
    return L"";
  }
  return JoinPath(appData, L"FamilyShell");
}

bool EnsureDir(const std::wstring& dir) {
  if (dir.empty()) {
    return false;
  }
  DWORD attr = GetFileAttributesW(dir.c_str());
  if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
    return true;
  }
  return CreateDirectoryW(dir.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

std::wstring DirtyFlagPath() {
  return JoinPath(AppDataFamilyShellDir(), L"dirty.flag");
}

bool ReadFileUtf8(const std::wstring& path, std::string* out, std::wstring* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    if (error) {
      *error = L"Cannot open config for read";
    }
    return false;
  }
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool WriteFileUtf8(const std::wstring& path, const std::string& data, std::wstring* error) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    if (error) {
      *error = L"Cannot open config for write";
    }
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return static_cast<bool>(out);
}

}  // namespace

std::wstring ConfigStore::defaultConfigPath() {
  return JoinPath(AppDataFamilyShellDir(), L"config.json");
}

bool ConfigStore::load(const std::wstring& path, AppConfig* out, std::wstring* error) {
  if (!out) {
    return false;
  }
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
    *out = AppConfig();
    return true;
  }
  std::string json;
  if (!ReadFileUtf8(path, &json, error)) {
    return false;
  }
  if (json.empty()) {
    *out = AppConfig();
    return true;
  }
  return json_util::ParseAppConfig(json, out, error);
}

bool ConfigStore::save(const std::wstring& path, const AppConfig& config, std::wstring* error) {
  std::wstring dir = AppDataFamilyShellDir();
  if (!EnsureDir(dir)) {
    if (error) {
      *error = L"Cannot create FamilyShell AppData directory";
    }
    return false;
  }
  // If path is under a custom dir, ensure its parent exists for non-default paths.
  size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos) {
    EnsureDir(path.substr(0, slash));
  }
  return WriteFileUtf8(path, json_util::SerializeAppConfig(config), error);
}

bool ConfigStore::loadDirtyFlag(bool* dirty) const {
  if (!dirty) {
    return false;
  }
  *dirty = (GetFileAttributesW(DirtyFlagPath().c_str()) != INVALID_FILE_ATTRIBUTES);
  return true;
}

bool ConfigStore::saveDirtyFlag(bool dirty) const {
  std::wstring dir = AppDataFamilyShellDir();
  if (!EnsureDir(dir)) {
    return false;
  }
  std::wstring path = DirtyFlagPath();
  if (dirty) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
      return false;
    }
    CloseHandle(h);
    return true;
  }
  DeleteFileW(path.c_str());
  return true;
}

}  // namespace family_shell
