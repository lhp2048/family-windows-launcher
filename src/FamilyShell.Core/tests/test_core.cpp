#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "family_shell/auth_service.h"
#include "family_shell/config_store.h"
#include "family_shell/json_util.h"

#include <iostream>
#include <string>

int wmain() {
  int failed = 0;
  family_shell::AppConfig cfg;
  family_shell::AuthService auth;

  std::wstring err;
  if (!auth.setPassword(&cfg, L"test-pass-1234", &err)) {
    std::wcout << L"FAIL setPassword: " << err << L"\n";
    ++failed;
  }
  if (!auth.verify(cfg, L"test-pass-1234")) {
    std::wcout << L"FAIL verify good password\n";
    ++failed;
  }
  if (auth.verify(cfg, L"wrong")) {
    std::wcout << L"FAIL verify should reject\n";
    ++failed;
  }

  std::string json = family_shell::json_util::SerializeAppConfig(cfg);
  family_shell::AppConfig cfg2;
  if (!family_shell::json_util::ParseAppConfig(json, &cfg2, &err)) {
    std::wcout << L"FAIL parse: " << err << L"\n";
    ++failed;
  }
  if (!auth.verify(cfg2, L"test-pass-1234")) {
    std::wcout << L"FAIL verify after json roundtrip\n";
    ++failed;
  }

  family_shell::ConfigStore store;
  std::wstring path = store.defaultConfigPath() + L".test.json";
  cfg2.shortcuts.push_back({L"Notepad", L"C:\\Windows\\notepad.exe"});
  if (!store.save(path, cfg2, &err)) {
    std::wcout << L"FAIL save: " << err << L"\n";
    ++failed;
  }
  family_shell::AppConfig cfg3;
  if (!store.load(path, &cfg3, &err)) {
    std::wcout << L"FAIL load: " << err << L"\n";
    ++failed;
  }
  if (cfg3.shortcuts.size() != 1 || cfg3.shortcuts[0].title != L"Notepad") {
    std::wcout << L"FAIL shortcut roundtrip\n";
    ++failed;
  }
  DeleteFileW(path.c_str());

  if (failed == 0) {
    std::wcout << L"PASS all core tests\n";
    return 0;
  }
  std::wcout << L"FAILED " << failed << L" checks\n";
  return 1;
}
