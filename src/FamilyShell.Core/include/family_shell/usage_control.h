#pragma once

#include <string>
#include <vector>

namespace family_shell {

// Minutes from local midnight [0, 24*60]. end may equal 24*60 for end-of-day.
struct UsageTimeWindow {
  int startMinutes = 0;
  int endMinutes = 24 * 60;
};

struct UsagePolicy {
  std::string id;
  std::wstring name;
  int dailyLimitMinutes = 60;
  // Empty = all day available.
  std::vector<UsageTimeWindow> windows;
  // "foreground" | "process" | "default" (use UsageControlConfig::defaultMeter)
  std::string meterMode = "default";
};

struct UsageBinding {
  // Stable id: normalized lowercase full exe path (narrow UTF-8).
  std::string appId;
  std::string policyId;
  bool enabled = true;
};

struct UsageDayStat {
  std::string appId;
  // Local calendar day "YYYY-MM-DD".
  std::string day;
  int usedMinutes = 0;
  // Wall-clock while the exe is alive (GetProcessTimes), seconds.
  int processSeconds = 0;
  // Visible covering windows (multi-monitor), seconds.
  int foregroundSeconds = 0;
  // Extra daily quota minutes (resets with the day).
  int bonusMinutes = 0;
  // Temporary open past schedule: allow until this minute-of-day (exclusive end),
  // same calendar day. -1 = none. Resets with the day.
  int tempAccessUntilMinutes = -1;
};

enum UsageBlockReason {
  kUsageBlockNone = 0,
  kUsageBlockOutsideWindow = 1,
  kUsageBlockQuotaExhausted = 2,
};

struct UsageCatalogApp {
  std::wstring title;
  std::wstring path;
  bool manual = false;
};

struct UsageControlConfig {
  std::string defaultMeter = "foreground";
  std::vector<UsagePolicy> policies;
  std::vector<UsageBinding> bindings;
  std::vector<UsageDayStat> dayStats;
  std::vector<UsageCatalogApp> catalog;
};

// Lowercase full path; resolves .lnk when possible. Empty on failure.
std::string NormalizeUsageAppId(const std::wstring& path_or_lnk);

// Rewrite stored .lnk ids to resolved exe paths (bindings / dayStats / catalog).
void CanonicalizeUsageAppIds(UsageControlConfig* cfg);

int LocalMinutesNow();
std::string LocalDayString();

bool UsageInAnyWindow(int minutes_now, const std::vector<UsageTimeWindow>& windows);

const UsagePolicy* FindUsagePolicy(const UsageControlConfig& cfg, const std::string& id);
const UsageBinding* FindUsageBinding(const UsageControlConfig& cfg, const std::string& app_id);
UsageBinding* FindUsageBindingMutable(UsageControlConfig* cfg, const std::string& app_id);
UsageDayStat* FindOrCreateDayStat(UsageControlConfig* cfg, const std::string& app_id,
                                  const std::string& day);

std::string EffectiveMeterMode(const UsageControlConfig& cfg, const UsagePolicy& policy);

int EffectiveDailyLimit(const UsagePolicy& policy, const UsageDayStat* stat);

// Minutes already used today for |app_id|, according to the binding's meter.
// Prefers processSeconds / foregroundSeconds; falls back to usedMinutes.
int UsageUsedMinutesToday(const UsageControlConfig& cfg, const std::string& app_id,
                          const std::string& day);

void SyncUsageUsedMinutes(UsageControlConfig* cfg, const std::string& day);

// Primary block reason (outside window takes priority over quota).
UsageBlockReason GetUsageBlockReason(const UsageControlConfig& cfg, const std::string& app_id,
                                     int minutes_now, const std::string& day);

// True if binding enabled and (over quota or outside windows).
bool IsUsageBlocked(const UsageControlConfig& cfg, const std::string& app_id,
                    int minutes_now, const std::string& day);

// Resolve app id from path/lnk and test current local day/time.
bool IsUsageBlockedForPath(const UsageControlConfig& cfg, const std::wstring& path);

// Human-readable label for toasts/overlays (catalog title, else exe file name).
std::wstring UsageDisplayNameForAppId(const UsageControlConfig& cfg,
                                      const std::string& app_id);

// Add to today's quota bonus (for "时长已用完").
void GrantUsageBonus(UsageControlConfig* cfg, const std::string& app_id, int bonus_minutes);

// Temporary open for |extra_minutes| from |minutes_now| (for "不在可用时段").
// Extends an existing temp window if already active.
void GrantUsageTempAccess(UsageControlConfig* cfg, const std::string& app_id, int minutes_now,
                          int extra_minutes);

}  // namespace family_shell
