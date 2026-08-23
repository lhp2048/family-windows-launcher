#include "ui/process_bootstrap.h"

#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>

#pragma comment(lib, "Shlwapi.lib")

namespace family_shell {
namespace ui {
namespace {

constexpr wchar_t kAppMutex[] = L"Local\\FamilyShell.App";
constexpr wchar_t kWatchdogMutex[] = L"Local\\FamilyShell.Watchdog";
constexpr wchar_t kWatchdogExe[] = L"FamilyShell.Watchdog.exe";
constexpr wchar_t kArgWatchdog[] = L"--watchdog";
constexpr wchar_t kArgSpawnedByWatchdog[] = L"--spawned-by-watchdog";

HANDLE g_app_mutex = nullptr;

bool HasCommandLineArg(LPCWSTR arg) {
  if (!arg) {
    return false;
  }
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) {
    return false;
  }
  bool found = false;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && _wcsicmp(argv[i], arg) == 0) {
      found = true;
      break;
    }
  }
  LocalFree(argv);
  return found;
}

bool IsWatchdogRunning() {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kWatchdogMutex);
  if (!mutex) {
    return false;
  }
  CloseHandle(mutex);
  return true;
}

bool ResolveSiblingExe(const wchar_t* exe_name, wchar_t* out, DWORD out_chars) {
  if (!exe_name || !out || out_chars < MAX_PATH) {
    return false;
  }
  const DWORD n = GetModuleFileNameW(nullptr, out, out_chars);
  if (n == 0 || n >= out_chars) {
    return false;
  }
  PathRemoveFileSpecW(out);
  if (!PathAppendW(out, exe_name)) {
    return false;
  }
  return GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}

bool SpawnWatchdog() {
  wchar_t path[MAX_PATH] = {};
  if (!ResolveSiblingExe(kWatchdogExe, path, MAX_PATH)) {
    return false;
  }

  wchar_t cmdline[MAX_PATH + 8] = {};
  wcscpy_s(cmdline, path);

  STARTUPINFOW si = {};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi = {};
  if (!CreateProcessW(path, cmdline, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                      &pi)) {
    return false;
  }
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return true;
}

void ActivateExistingInstance() {
  HWND hwnd = FindWindowW(L"FamilyShellHost", nullptr);
  if (!hwnd) {
    return;
  }
  if (IsIconic(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
  }
  SetForegroundWindow(hwnd);
}

}  // namespace

bool AcquireAppSingleInstance() {
  g_app_mutex = CreateMutexW(nullptr, TRUE, kAppMutex);
  if (!g_app_mutex) {
    return false;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    ActivateExistingInstance();
    CloseHandle(g_app_mutex);
    g_app_mutex = nullptr;
    return false;
  }
  return true;
}

void ReleaseAppSingleInstance() {
  if (g_app_mutex) {
    CloseHandle(g_app_mutex);
    g_app_mutex = nullptr;
  }
}

void EnsureWatchdogCompanion() {
  if (HasCommandLineArg(kArgSpawnedByWatchdog)) {
    return;
  }
#if defined(NDEBUG)
  if (IsWatchdogRunning()) {
    return;
  }
  SpawnWatchdog();
#else
  if (!HasCommandLineArg(kArgWatchdog)) {
    return;
  }
  if (IsWatchdogRunning()) {
    return;
  }
  SpawnWatchdog();
#endif
}

}  // namespace ui
}  // namespace family_shell
