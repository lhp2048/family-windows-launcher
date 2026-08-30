#include "family_shell/usage_control.h"

#include <windows.h>
#include <shlwapi.h>

#include "family_shell/start_menu_enumerator.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#pragma comment(lib, "Shlwapi.lib")

namespace family_shell {
namespace {

std::string NarrowPath(const std::wstring& w) {
  if (w.empty()) {
    return std::string();
  }
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                              nullptr, nullptr);
  if (n <= 0) {
    return std::string();
  }
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr,
                      nullptr);
  for (size_t i = 0; i < s.size(); ++i) {
    s[i] = static_cast<char>(::tolower(static_cast<unsigned char>(s[i])));
  }
  return s;
}

std::wstring WidenUtf8(const std::string& u8) {
  if (u8.empty()) {
    return std::wstring();
  }
  int n = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), static_cast<int>(u8.size()), nullptr, 0);
  if (n <= 0) {
    return std::wstring();
  }
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), static_cast<int>(u8.size()), &w[0], n);
  return w;
}

std::wstring ResolveLnk(const std::wstring& path) {
  const size_t n = path.size();
  if (n < 4) {
    return path;
  }
  std::wstring ext = path.substr(n - 4);
  for (size_t i = 0; i < ext.size(); ++i) {
    ext[i] = static_cast<wchar_t>(::towlower(ext[i]));
  }
  if (ext != L".lnk") {
    return path;
  }
  // Need COM; caller should have Ole/CoInitialize on UI thread.
  const std::wstring target = ResolveShortcutTarget(path);
  return target.empty() ? path : target;
}

}  // namespace

std::string NormalizeUsageAppId(const std::wstring& path_or_lnk) {
  if (path_or_lnk.empty()) {
    return std::string();
  }
  std::wstring path = ResolveLnk(path_or_lnk);
  wchar_t full[MAX_PATH] = {};
  DWORD n = GetFullPathNameW(path.c_str(), MAX_PATH, full, nullptr);
  if (n == 0 || n >= MAX_PATH) {
    return NarrowPath(path);
  }
  return NarrowPath(full);
}

void CanonicalizeUsageAppIds(UsageControlConfig* cfg) {
  if (!cfg) {
    return;
  }
  auto canon = [](std::string* id) {
    if (!id || id->empty()) {
      return;
    }
    const std::string next = NormalizeUsageAppId(WidenUtf8(*id));
    if (!next.empty()) {
      *id = next;
    }
  };
  for (size_t i = 0; i < cfg->bindings.size(); ++i) {
    canon(&cfg->bindings[i].appId);
  }
  for (size_t i = 0; i < cfg->dayStats.size(); ++i) {
    canon(&cfg->dayStats[i].appId);
  }
  for (size_t i = 0; i < cfg->catalog.size(); ++i) {
    const std::string id = NormalizeUsageAppId(cfg->catalog[i].path);
    if (!id.empty()) {
      cfg->catalog[i].path = WidenUtf8(id);
    }
  }
}

int LocalMinutesNow() {
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  return static_cast<int>(st.wHour) * 60 + static_cast<int>(st.wMinute);
}

std::string LocalDayString() {
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  char buf[16];
  sprintf_s(buf, "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
  return std::string(buf);
}

bool UsageInAnyWindow(int minutes_now, const std::vector<UsageTimeWindow>& windows) {
  if (windows.empty()) {
    return true;
  }
  for (size_t i = 0; i < windows.size(); ++i) {
    const UsageTimeWindow& w = windows[i];
    if (minutes_now >= w.startMinutes && minutes_now < w.endMinutes) {
      return true;
    }
  }
  return false;
}

const UsagePolicy* FindUsagePolicy(const UsageControlConfig& cfg, const std::string& id) {
  for (size_t i = 0; i < cfg.policies.size(); ++i) {
    if (cfg.policies[i].id == id) {
      return &cfg.policies[i];
    }
  }
  return nullptr;
}

const UsageBinding* FindUsageBinding(const UsageControlConfig& cfg, const std::string& app_id) {
  for (size_t i = 0; i < cfg.bindings.size(); ++i) {
    if (cfg.bindings[i].appId == app_id) {
      return &cfg.bindings[i];
    }
  }
  return nullptr;
}

UsageBinding* FindUsageBindingMutable(UsageControlConfig* cfg, const std::string& app_id) {
  if (!cfg) {
    return nullptr;
  }
  for (size_t i = 0; i < cfg->bindings.size(); ++i) {
    if (cfg->bindings[i].appId == app_id) {
      return &cfg->bindings[i];
    }
  }
  return nullptr;
}

UsageDayStat* FindOrCreateDayStat(UsageControlConfig* cfg, const std::string& app_id,
                                  const std::string& day) {
  if (!cfg) {
    return nullptr;
  }
  for (size_t i = 0; i < cfg->dayStats.size(); ++i) {
    if (cfg->dayStats[i].appId == app_id && cfg->dayStats[i].day == day) {
      return &cfg->dayStats[i];
    }
  }
  UsageDayStat s;
  s.appId = app_id;
  s.day = day;
  cfg->dayStats.push_back(s);
  return &cfg->dayStats.back();
}

std::string EffectiveMeterMode(const UsageControlConfig& cfg, const UsagePolicy& policy) {
  if (policy.meterMode.empty() || policy.meterMode == "default") {
    return cfg.defaultMeter.empty() ? "foreground" : cfg.defaultMeter;
  }
  return policy.meterMode;
}

int EffectiveDailyLimit(const UsagePolicy& policy, const UsageDayStat* stat) {
  int bonus = stat ? stat->bonusMinutes : 0;
  return policy.dailyLimitMinutes + bonus;
}

const UsageDayStat* FindDayStat(const UsageControlConfig& cfg, const std::string& app_id,
                                const std::string& day) {
  for (size_t i = 0; i < cfg.dayStats.size(); ++i) {
    if (cfg.dayStats[i].appId == app_id && cfg.dayStats[i].day == day) {
      return &cfg.dayStats[i];
    }
  }
  return nullptr;
}

int UsageUsedMinutesToday(const UsageControlConfig& cfg, const std::string& app_id,
                          const std::string& day) {
  const UsageBinding* b = FindUsageBinding(cfg, app_id);
  const UsageDayStat* st = FindDayStat(cfg, app_id, day);
  if (!st) {
    return 0;
  }
  std::string meter = "foreground";
  if (b) {
    const UsagePolicy* p = FindUsagePolicy(cfg, b->policyId);
    if (p) {
      meter = EffectiveMeterMode(cfg, *p);
    }
  }
  const int sec = (meter == "process") ? st->processSeconds : st->foregroundSeconds;
  if (sec > 0) {
    return sec / 60;
  }
  return st->usedMinutes;
}

void SyncUsageUsedMinutes(UsageControlConfig* cfg, const std::string& day) {
  if (!cfg) {
    return;
  }
  for (size_t i = 0; i < cfg->bindings.size(); ++i) {
    UsageDayStat* st = nullptr;
    for (size_t j = 0; j < cfg->dayStats.size(); ++j) {
      if (cfg->dayStats[j].appId == cfg->bindings[i].appId && cfg->dayStats[j].day == day) {
        st = &cfg->dayStats[j];
        break;
      }
    }
    if (st) {
      st->usedMinutes = UsageUsedMinutesToday(*cfg, cfg->bindings[i].appId, day);
    }
  }
}

bool HasTempAccess(const UsageDayStat* st, int minutes_now) {
  return st && st->tempAccessUntilMinutes > minutes_now;
}

UsageBlockReason GetUsageBlockReason(const UsageControlConfig& cfg, const std::string& app_id,
                                     int minutes_now, const std::string& day) {
  const UsageBinding* b = FindUsageBinding(cfg, app_id);
  if (!b || !b->enabled) {
    return kUsageBlockNone;
  }
  const UsagePolicy* p = FindUsagePolicy(cfg, b->policyId);
  if (!p) {
    return kUsageBlockNone;
  }
  const UsageDayStat* st = FindDayStat(cfg, app_id, day);
  const bool in_window =
      UsageInAnyWindow(minutes_now, p->windows) || HasTempAccess(st, minutes_now);
  if (!in_window) {
    return kUsageBlockOutsideWindow;
  }
  const int used = UsageUsedMinutesToday(cfg, app_id, day);
  if (used >= EffectiveDailyLimit(*p, st)) {
    return kUsageBlockQuotaExhausted;
  }
  return kUsageBlockNone;
}

bool IsUsageBlocked(const UsageControlConfig& cfg, const std::string& app_id, int minutes_now,
                    const std::string& day) {
  return GetUsageBlockReason(cfg, app_id, minutes_now, day) != kUsageBlockNone;
}

bool IsUsageBlockedForPath(const UsageControlConfig& cfg, const std::wstring& path) {
  const std::string app_id = NormalizeUsageAppId(path);
  if (app_id.empty()) {
    return false;
  }
  return IsUsageBlocked(cfg, app_id, LocalMinutesNow(), LocalDayString());
}

std::wstring UsageDisplayNameForAppId(const UsageControlConfig& cfg,
                                      const std::string& app_id) {
  if (app_id.empty()) {
    return L"该应用";
  }
  for (size_t i = 0; i < cfg.catalog.size(); ++i) {
    if (NormalizeUsageAppId(cfg.catalog[i].path) == app_id && !cfg.catalog[i].title.empty()) {
      return cfg.catalog[i].title;
    }
  }
  const std::wstring path = WidenUtf8(app_id);
  if (path.empty()) {
    return L"该应用";
  }
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash + 1 < path.size()) {
    return path.substr(slash + 1);
  }
  return path;
}

void GrantUsageBonus(UsageControlConfig* cfg, const std::string& app_id, int bonus_minutes) {
  if (!cfg || app_id.empty() || bonus_minutes <= 0) {
    return;
  }
  UsageDayStat* st = FindOrCreateDayStat(cfg, app_id, LocalDayString());
  if (st) {
    st->bonusMinutes += bonus_minutes;
  }
}

void GrantUsageTempAccess(UsageControlConfig* cfg, const std::string& app_id, int minutes_now,
                          int extra_minutes) {
  if (!cfg || app_id.empty() || extra_minutes <= 0 || minutes_now < 0) {
    return;
  }
  UsageDayStat* st = FindOrCreateDayStat(cfg, app_id, LocalDayString());
  if (!st) {
    return;
  }
  int base = minutes_now;
  if (st->tempAccessUntilMinutes > base) {
    base = st->tempAccessUntilMinutes;
  }
  int until = base + extra_minutes;
  if (until > 24 * 60) {
    until = 24 * 60;
  }
  st->tempAccessUntilMinutes = until;
}

}  // namespace family_shell
