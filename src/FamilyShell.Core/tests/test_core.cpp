#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "family_shell/auth_service.h"
#include "family_shell/config_store.h"
#include "family_shell/json_util.h"
#include "family_shell/usage_control.h"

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

  family_shell::UsagePolicy pol;
  pol.id = "p1";
  pol.name = L"Test";
  pol.dailyLimitMinutes = 30;
  family_shell::UsageTimeWindow tw;
  tw.startMinutes = 8 * 60;
  tw.endMinutes = 9 * 60;
  pol.windows.push_back(tw);
  cfg.usage.policies.push_back(pol);
  family_shell::UsageBinding bind;
  bind.appId = "c:\\test\\app.exe";
  bind.policyId = "p1";
  bind.enabled = true;
  cfg.usage.bindings.push_back(bind);
  const std::string day = family_shell::LocalDayString();
  const int outside = 10 * 60;
  const int inside = 8 * 60 + 30;
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, outside, day)) {
    std::wcout << L"FAIL should block outside window\n";
    ++failed;
  }
  if (family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL should allow inside window with no usage\n";
    ++failed;
  }
  family_shell::UsageDayStat* st =
      family_shell::FindOrCreateDayStat(&cfg.usage, bind.appId, day);
  st->usedMinutes = 30;
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL should block at quota\n";
    ++failed;
  }
  if (family_shell::GetUsageBlockReason(cfg.usage, bind.appId, inside, day) !=
      family_shell::kUsageBlockQuotaExhausted) {
    std::wcout << L"FAIL quota reason\n";
    ++failed;
  }
  family_shell::GrantUsageBonus(&cfg.usage, bind.appId, 15);
  if (family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL bonus should unblock\n";
    ++failed;
  }
  if (family_shell::GetUsageBlockReason(cfg.usage, bind.appId, outside, day) !=
      family_shell::kUsageBlockOutsideWindow) {
    std::wcout << L"FAIL outside window reason\n";
    ++failed;
  }
  // Quota bonus must not unlock outside schedule.
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, outside, day)) {
    std::wcout << L"FAIL quota bonus should not bypass window\n";
    ++failed;
  }
  family_shell::GrantUsageTempAccess(&cfg.usage, bind.appId, outside, 15);
  if (family_shell::IsUsageBlocked(cfg.usage, bind.appId, outside + 5, day)) {
    std::wcout << L"FAIL temp access should unlock outside window\n";
    ++failed;
  }
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, outside + 20, day)) {
    std::wcout << L"FAIL temp access should expire\n";
    ++failed;
  }

  st->usedMinutes = 0;
  st->processSeconds = 3600;
  st->foregroundSeconds = 0;
  cfg.usage.policies[0].meterMode = "process";
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL process meter should use processSeconds\n";
    ++failed;
  }
  cfg.usage.policies[0].meterMode = "foreground";
  if (family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL foreground meter should ignore processSeconds\n";
    ++failed;
  }
  st->foregroundSeconds = 3600;
  if (!family_shell::IsUsageBlocked(cfg.usage, bind.appId, inside, day)) {
    std::wcout << L"FAIL foreground meter should use foregroundSeconds\n";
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
  if (cfg2.usage.policies.size() != 1 || cfg2.usage.bindings.size() != 1) {
    std::wcout << L"FAIL usage roundtrip\n";
    ++failed;
  }

  family_shell::ConfigStore store;
  std::wstring path = store.defaultConfigPath() + L".test.json";
  cfg2.shortcuts.push_back({L"Notepad", L"C:\\Windows\\notepad.exe"});
  cfg2.taskbarPins.push_back({L"Calc", L"C:\\Windows\\System32\\calc.exe"});
  cfg2.customApps.push_back({L"Paint", L"C:\\Windows\\System32\\mspaint.exe"});
  if (!store.save(path, cfg2, &err)) {
    std::wcout << L"FAIL save: " << err << L"\n";
    ++failed;
  }
  family_shell::AppConfig cfg3;
  if (!store.load(path, &cfg3, &err)) {
    std::wcout << L"FAIL load: " << err << L"\n";
    ++failed;
  }
  if (cfg3.taskbarPins.size() != 1 ||
      cfg3.taskbarPins[0].path != L"C:\\Windows\\System32\\calc.exe") {
    std::wcout << L"FAIL taskbarPins roundtrip\n";
    ++failed;
  }
  if (cfg3.customApps.size() != 1 ||
      cfg3.customApps[0].path != L"C:\\Windows\\System32\\mspaint.exe") {
    std::wcout << L"FAIL customApps roundtrip\n";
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
