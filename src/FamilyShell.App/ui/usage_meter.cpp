#include "ui/usage_meter.h"

#include <windows.h>
#include <tlhelp32.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace family_shell {
namespace ui {
namespace {

const int kMaxCreditGapSec = 180;
const int kMaxCreditAddSec = 300;

struct ProcSnap {
  std::string appId;
  int todaySeconds = 0;
  unsigned long long createQ = 0;
};

struct ProcAcc {
  int seconds = 0;
  unsigned long long creditedUntil = 0;
  unsigned long long createQ = 0;
};

std::map<std::string, ProcAcc> g_procAcc;
std::string g_meterDay;

unsigned long long FileTimeQ(const FILETIME& ft) {
  ULARGE_INTEGER v;
  v.LowPart = ft.dwLowDateTime;
  v.HighPart = ft.dwHighDateTime;
  return v.QuadPart;
}

FILETIME LocalMidnightUtc() {
  SYSTEMTIME localNow = {};
  GetLocalTime(&localNow);
  SYSTEMTIME localMid = localNow;
  localMid.wHour = 0;
  localMid.wMinute = 0;
  localMid.wSecond = 0;
  localMid.wMilliseconds = 0;
  SYSTEMTIME utcMid = {};
  if (!TzSpecificLocalTimeToSystemTime(nullptr, &localMid, &utcMid)) {
    FILETIME zero = {};
    return zero;
  }
  FILETIME midnight = {};
  SystemTimeToFileTime(&utcMid, &midnight);
  return midnight;
}

int TodaySecondsFromCreate(const FILETIME& create, const FILETIME& now,
                           const FILETIME& midnight) {
  const unsigned long long cr = FileTimeQ(create);
  const unsigned long long nw = FileTimeQ(now);
  const unsigned long long mid = FileTimeQ(midnight);
  unsigned long long start = cr;
  if (mid > start) {
    start = mid;
  }
  if (nw <= start) {
    return 0;
  }
  const unsigned long long sec = (nw - start) / 10000000ULL;
  if (sec > 2147483647ULL) {
    return 2147483647;
  }
  return static_cast<int>(sec);
}

void CreditProcessAcc(ProcAcc* acc, int snapshotTodaySeconds, unsigned long long createQ,
                      unsigned long long nowQ) {
  unsigned long long dtSec = 0;
  if (acc->creditedUntil > 0 && nowQ > acc->creditedUntil) {
    dtSec = (nowQ - acc->creditedUntil) / 10000000ULL;
  }
  if (acc->creditedUntil == 0) {
    if (acc->seconds < snapshotTodaySeconds) {
      acc->seconds = snapshotTodaySeconds;
    }
  } else if (createQ == acc->createQ ||
             dtSec <= static_cast<unsigned long long>(kMaxCreditGapSec)) {
    int add = static_cast<int>(dtSec);
    if (dtSec > static_cast<unsigned long long>(kMaxCreditAddSec)) {
      add = kMaxCreditAddSec;
    }
    acc->seconds += add;
  } else {
    acc->seconds += snapshotTodaySeconds;
  }
  if (acc->seconds < snapshotTodaySeconds) {
    acc->seconds = snapshotTodaySeconds;
  }
  acc->creditedUntil = nowQ;
  acc->createQ = createQ;
}

bool CaptureBoundProcesses(std::map<std::string, ProcSnap>* byId) {
  byId->clear();
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) {
    return false;
  }
  PROCESSENTRY32W pe = {};
  pe.dwSize = sizeof(pe);
  if (!Process32FirstW(snap, &pe)) {
    CloseHandle(snap);
    return true;
  }
  FILETIME nowFt;
  GetSystemTimeAsFileTime(&nowFt);
  const FILETIME midnightFt = LocalMidnightUtc();
  const DWORD self = GetCurrentProcessId();
  do {
    if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4 || pe.th32ProcessID == self) {
      continue;
    }
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
    if (!h) {
      continue;
    }
    FILETIME createFt = {};
    FILETIME exitFt = {};
    FILETIME kernelFt = {};
    FILETIME userFt = {};
    if (!GetProcessTimes(h, &createFt, &exitFt, &kernelFt, &userFt)) {
      CloseHandle(h);
      continue;
    }
    wchar_t pathW[4096];
    DWORD n = static_cast<DWORD>(sizeof(pathW) / sizeof(pathW[0]));
    std::string appId;
    if (QueryFullProcessImageNameW(h, 0, pathW, &n) && n > 0) {
      appId = NormalizeUsageAppId(pathW);
    }
    CloseHandle(h);
    if (appId.empty()) {
      continue;
    }
    ProcSnap row;
    row.appId = appId;
    row.createQ = FileTimeQ(createFt);
    row.todaySeconds = TodaySecondsFromCreate(createFt, nowFt, midnightFt);
    std::map<std::string, ProcSnap>::iterator it = byId->find(appId);
    if (it == byId->end()) {
      (*byId)[appId] = row;
    } else if (row.todaySeconds > it->second.todaySeconds) {
      it->second = row;
    }
  } while (Process32NextW(snap, &pe));
  CloseHandle(snap);
  return true;
}

bool RgnIsEmpty(HRGN rgn) {
  if (!rgn) {
    return true;
  }
  RECT box = {};
  const int kind = GetRgnBox(rgn, &box);
  if (kind == NULLREGION || kind == ERROR) {
    return true;
  }
  return box.right <= box.left || box.bottom <= box.top;
}

bool IsDesktopWallpaperHwnd(HWND hwnd) {
  wchar_t cls[128];
  cls[0] = 0;
  GetClassNameW(hwnd, cls, 128);
  return wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0;
}

bool IsShellChromeHwnd(HWND hwnd) {
  wchar_t cls[128];
  cls[0] = 0;
  GetClassNameW(hwnd, cls, 128);
  return wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

bool ShouldCreditForegroundHwnd(HWND hwnd) {
  if (GetWindow(hwnd, GW_OWNER) != nullptr) {
    return false;
  }
  if (GetAncestor(hwnd, GA_ROOT) != hwnd) {
    return false;
  }
  const LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  if (ex & WS_EX_TOOLWINDOW) {
    return false;
  }
  if (ex & WS_EX_NOACTIVATE) {
    return false;
  }
  if (IsDesktopWallpaperHwnd(hwnd) || IsShellChromeHwnd(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == GetCurrentProcessId()) {
    return false;
  }
  return true;
}

bool AppIdFromPid(DWORD pid, std::string* appIdOut) {
  if (!appIdOut || pid == 0 || pid == 4 || pid == GetCurrentProcessId()) {
    return false;
  }
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) {
    return false;
  }
  wchar_t pathW[4096];
  DWORD n = static_cast<DWORD>(sizeof(pathW) / sizeof(pathW[0]));
  std::string appId;
  if (QueryFullProcessImageNameW(h, 0, pathW, &n) && n > 0) {
    appId = NormalizeUsageAppId(pathW);
  }
  CloseHandle(h);
  if (appId.empty()) {
    return false;
  }
  *appIdOut = appId;
  return true;
}

struct FgMonitor {
  HRGN remaining = nullptr;
};

struct FgEnumCtx {
  std::vector<FgMonitor>* mons = nullptr;
  std::set<std::string>* ids = nullptr;
  HRGN hit = nullptr;
};

BOOL CALLBACK FgAddMonitor(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
  std::vector<FgMonitor>* mons = reinterpret_cast<std::vector<FgMonitor>*>(lp);
  MONITORINFO mi;
  ZeroMemory(&mi, sizeof(mi));
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(mon, &mi)) {
    return TRUE;
  }
  FgMonitor m;
  m.remaining = CreateRectRgnIndirect(&mi.rcWork);
  if (m.remaining) {
    mons->push_back(m);
  }
  return TRUE;
}

BOOL CALLBACK FgEnumWindows(HWND hwnd, LPARAM lp) {
  FgEnumCtx* ctx = reinterpret_cast<FgEnumCtx*>(lp);
  if (!ctx || !ctx->mons || !ctx->ids || !ctx->hit) {
    return FALSE;
  }
  bool allFull = true;
  for (size_t i = 0; i < ctx->mons->size(); ++i) {
    if (!RgnIsEmpty((*ctx->mons)[i].remaining)) {
      allFull = false;
      break;
    }
  }
  if (allFull) {
    return FALSE;
  }
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
    return TRUE;
  }
  RECT wr = {};
  if (!GetWindowRect(hwnd, &wr)) {
    return TRUE;
  }
  if (wr.right <= wr.left || wr.bottom <= wr.top) {
    return TRUE;
  }
  HRGN winRgn = CreateRectRgnIndirect(&wr);
  if (!winRgn) {
    return TRUE;
  }
  const bool cover = !IsDesktopWallpaperHwnd(hwnd);
  bool credited = false;
  for (size_t i = 0; i < ctx->mons->size(); ++i) {
    HRGN rem = (*ctx->mons)[i].remaining;
    if (RgnIsEmpty(rem)) {
      continue;
    }
    const int hitKind = CombineRgn(ctx->hit, rem, winRgn, RGN_AND);
    if (hitKind != NULLREGION && hitKind != ERROR) {
      if (!credited && ShouldCreditForegroundHwnd(hwnd)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        std::string appId;
        if (AppIdFromPid(pid, &appId)) {
          ctx->ids->insert(appId);
          credited = true;
        }
      }
      if (cover) {
        CombineRgn(rem, rem, winRgn, RGN_DIFF);
      }
    }
  }
  DeleteObject(winRgn);
  return TRUE;
}

void CollectForegroundAppIds(std::set<std::string>* ids) {
  ids->clear();
  std::vector<FgMonitor> mons;
  EnumDisplayMonitors(nullptr, nullptr, FgAddMonitor, reinterpret_cast<LPARAM>(&mons));
  if (mons.empty()) {
    return;
  }
  HRGN hit = CreateRectRgn(0, 0, 0, 0);
  if (!hit) {
    for (size_t i = 0; i < mons.size(); ++i) {
      if (mons[i].remaining) {
        DeleteObject(mons[i].remaining);
      }
    }
    return;
  }
  FgEnumCtx ctx;
  ctx.mons = &mons;
  ctx.ids = ids;
  ctx.hit = hit;
  EnumWindows(FgEnumWindows, reinterpret_cast<LPARAM>(&ctx));
  DeleteObject(hit);
  for (size_t i = 0; i < mons.size(); ++i) {
    if (mons[i].remaining) {
      DeleteObject(mons[i].remaining);
    }
  }
}

}  // namespace

bool CreditUsageMeters(UsageControlConfig* usage, int foreground_add_seconds) {
  if (!usage || usage->bindings.empty()) {
    return false;
  }
  const std::string day = LocalDayString();
  if (g_meterDay != day) {
    g_procAcc.clear();
    g_meterDay = day;
  }

  std::map<std::string, ProcSnap> running;
  CaptureBoundProcesses(&running);

  FILETIME nowFt;
  GetSystemTimeAsFileTime(&nowFt);
  const unsigned long long nowQ = FileTimeQ(nowFt);

  std::set<std::string> fgIds;
  if (foreground_add_seconds > 0) {
    CollectForegroundAppIds(&fgIds);
  }

  bool dirty = false;
  for (size_t i = 0; i < usage->bindings.size(); ++i) {
    const UsageBinding& b = usage->bindings[i];
    if (!b.enabled || b.appId.empty()) {
      continue;
    }
    std::map<std::string, ProcSnap>::const_iterator rit = running.find(b.appId);
    const bool procHit = rit != running.end();
    const bool fgHit =
        foreground_add_seconds > 0 && fgIds.find(b.appId) != fgIds.end();
    if (!procHit && !fgHit) {
      continue;
    }
    UsageDayStat* st = FindOrCreateDayStat(usage, b.appId, day);
    if (!st) {
      continue;
    }

    if (procHit) {
      ProcAcc& acc = g_procAcc[b.appId];
      if (acc.creditedUntil == 0) {
        acc.seconds = st->processSeconds;
      }
      CreditProcessAcc(&acc, rit->second.todaySeconds, rit->second.createQ, nowQ);
      if (st->processSeconds != acc.seconds) {
        st->processSeconds = acc.seconds;
        dirty = true;
      }
    }

    if (fgHit) {
      st->foregroundSeconds += foreground_add_seconds;
      dirty = true;
    }
  }

  SyncUsageUsedMinutes(usage, day);
  return dirty;
}

}  // namespace ui
}  // namespace family_shell
