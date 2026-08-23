#include <windows.h>

#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <tlhelp32.h>

#include <cstdio>
#include <string>

#pragma comment(lib, "Shlwapi.lib")

namespace {

constexpr wchar_t kWatchdogMutex[] = L"Local\\FamilyShell.Watchdog";
constexpr wchar_t kAppMutex[] = L"Local\\FamilyShell.App";
constexpr wchar_t kAppExeName[] = L"FamilyShell.App.exe";
constexpr wchar_t kLogFileName[] = L"watchdog.log";
constexpr DWORD kRestartDelayMs = 2000;
constexpr DWORD kCleanExitCode = 0;
#if defined(_DEBUG)
constexpr wchar_t kAppSpawnArgs[] = L" --spawned-by-watchdog";
#else
constexpr wchar_t kAppSpawnArgs[] = L"";
#endif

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
  wchar_t app_data[MAX_PATH] = {};
  if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT,
                              app_data))) {
    return L"";
  }
  return JoinPath(app_data, L"FamilyShell");
}

bool EnsureDir(const std::wstring& dir) {
  if (dir.empty()) {
    return false;
  }
  const DWORD attr = GetFileAttributesW(dir.c_str());
  if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
    return true;
  }
  return CreateDirectoryW(dir.c_str(), nullptr) != 0 ||
         GetLastError() == ERROR_ALREADY_EXISTS;
}

void AppendWatchdogLog(const wchar_t* event, DWORD pid, DWORD exit_code, bool has_exit) {
  const std::wstring dir = AppDataFamilyShellDir();
  if (!EnsureDir(dir)) {
    return;
  }
  const std::wstring log_path = JoinPath(dir, kLogFileName);
  FILE* f = nullptr;
  if (_wfopen_s(&f, log_path.c_str(), L"a, ccs=UTF-8") != 0 || !f) {
    return;
  }
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  if (has_exit) {
    fwprintf(f, L"%04d-%02d-%02d %02d:%02d:%02d.%03d %s pid=%lu exit=0x%08lX\n",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
             st.wMilliseconds, event ? event : L"", pid, exit_code);
  } else {
    fwprintf(f, L"%04d-%02d-%02d %02d:%02d:%02d.%03d %s pid=%lu\n", st.wYear,
             st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
             event ? event : L"", pid);
  }
  fclose(f);
}

bool ResolveAppPath(wchar_t* out, DWORD out_chars) {
  if (!out || out_chars < MAX_PATH) {
    return false;
  }
  const DWORD n = GetModuleFileNameW(nullptr, out, out_chars);
  if (n == 0 || n >= out_chars) {
    return false;
  }
  PathRemoveFileSpecW(out);
  if (!PathAppendW(out, kAppExeName)) {
    return false;
  }
  return GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES;
}

bool IsAppAlreadyRunning() {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kAppMutex);
  if (!mutex) {
    return false;
  }
  CloseHandle(mutex);
  return true;
}

DWORD FindRunningAppPid() {
  DWORD pid = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) {
    return 0;
  }
  PROCESSENTRY32W pe = {};
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, kAppExeName) == 0) {
        pid = pe.th32ProcessID;
        break;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return pid;
}

HANDLE OpenRunningAppProcess(DWORD* out_pid) {
  if (out_pid) {
    *out_pid = 0;
  }
  const DWORD pid = FindRunningAppPid();
  if (!pid) {
    return nullptr;
  }
  HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!proc) {
    return nullptr;
  }
  if (out_pid) {
    *out_pid = pid;
  }
  return proc;
}

bool BuildAppCommandLine(const wchar_t* app_path, wchar_t* out, DWORD out_chars) {
  if (!app_path || !out || out_chars < 32) {
    return false;
  }
  const wchar_t* file = PathFindFileNameW(app_path);
  if (!file || !*file) {
    return false;
  }
  return SUCCEEDED(
      StringCchPrintfW(out, out_chars, L"\"%s\"%s", file, kAppSpawnArgs));
}

bool SpawnApp(const wchar_t* app_path, PROCESS_INFORMATION* pi) {
  if (!app_path || !pi) {
    return false;
  }
  wchar_t cmdline[MAX_PATH + 64] = {};
  if (!BuildAppCommandLine(app_path, cmdline, MAX_PATH + 64)) {
    return false;
  }

  wchar_t app_dir[MAX_PATH] = {};
  wcscpy_s(app_dir, app_path);
  PathRemoveFileSpecW(app_dir);

  STARTUPINFOW si = {};
  si.cb = sizeof(si);
  ZeroMemory(pi, sizeof(*pi));
  return CreateProcessW(app_path, cmdline, nullptr, nullptr, FALSE, 0, nullptr, app_dir, &si,
                        pi) != 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  HANDLE mutex = CreateMutexW(nullptr, TRUE, kWatchdogMutex);
  if (!mutex) {
    return 1;
  }
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(mutex);
    return 0;
  }

  wchar_t app_path[MAX_PATH] = {};
  if (!ResolveAppPath(app_path, MAX_PATH)) {
    MessageBoxW(nullptr,
                L"找不到 FamilyShell.App.exe。\n请确保看门狗与主程序在同一目录。",
                L"Family Shell", MB_ICONERROR | MB_OK);
    CloseHandle(mutex);
    return 1;
  }

  AppendWatchdogLog(L"watchdog_start", GetCurrentProcessId(), 0, false);

  for (;;) {
    HANDLE app_proc = nullptr;
    DWORD app_pid = 0;

    if (IsAppAlreadyRunning()) {
      app_proc = OpenRunningAppProcess(&app_pid);
      if (app_proc) {
        AppendWatchdogLog(L"app_attach", app_pid, 0, false);
      }
    }

    if (!app_proc) {
      PROCESS_INFORMATION pi = {};
      if (!SpawnApp(app_path, &pi)) {
        AppendWatchdogLog(L"spawn_failed", GetCurrentProcessId(), GetLastError(), true);
        MessageBoxW(nullptr, L"无法启动 Family Shell。", L"Family Shell",
                    MB_ICONERROR | MB_OK);
        break;
      }
      app_proc = pi.hProcess;
      app_pid = pi.dwProcessId;
      CloseHandle(pi.hThread);
      AppendWatchdogLog(L"app_start", app_pid, 0, false);
    }

    WaitForSingleObject(app_proc, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(app_proc, &exit_code);
    CloseHandle(app_proc);

    if (exit_code == kCleanExitCode) {
      AppendWatchdogLog(L"app_exit_clean", app_pid, exit_code, true);
      break;
    }

    AppendWatchdogLog(L"app_exit_crash", app_pid, exit_code, true);
    Sleep(kRestartDelayMs);
  }

  AppendWatchdogLog(L"watchdog_stop", GetCurrentProcessId(), 0, false);
  CloseHandle(mutex);
  return 0;
}
