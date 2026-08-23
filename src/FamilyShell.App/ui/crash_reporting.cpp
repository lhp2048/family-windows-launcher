#include "ui/crash_reporting.h"

#include <windows.h>
#include <dbghelp.h>
#include <shlobj.h>

#include <cstdio>
#include <string>

#pragma comment(lib, "Dbghelp.lib")

namespace family_shell {
namespace ui {
namespace {

LPTOP_LEVEL_EXCEPTION_FILTER g_prev_filter = nullptr;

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

std::wstring CrashesDir() { return JoinPath(AppDataFamilyShellDir(), L"crashes"); }

std::wstring BuildDumpPath() {
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  wchar_t name[128] = {};
  swprintf_s(name, L"FamilyShell-%04d%02d%02d-%02d%02d%02d-%lu.dmp", st.wYear,
             st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
             GetCurrentProcessId());
  return JoinPath(CrashesDir(), name);
}

bool WriteMinidump(EXCEPTION_POINTERS* ep) {
  const std::wstring dir = CrashesDir();
  if (!EnsureDir(AppDataFamilyShellDir()) || !EnsureDir(dir)) {
    return false;
  }

  const std::wstring path = BuildDumpPath();
  HANDLE file =
      CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }

  MINIDUMP_EXCEPTION_INFORMATION mei = {};
  MINIDUMP_EXCEPTION_INFORMATION* mei_ptr = nullptr;
  if (ep) {
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;
    mei_ptr = &mei;
  }

  const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                    MiniDumpWithDataSegs, mei_ptr, nullptr, nullptr);
  CloseHandle(file);
  return ok != FALSE;
}

LONG WINAPI CrashExceptionFilter(EXCEPTION_POINTERS* ep) {
  WriteMinidump(ep);
  if (g_prev_filter) {
    return g_prev_filter(ep);
  }
  return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

void InstallCrashMinidumpHandler() {
  if (g_prev_filter) {
    return;
  }
  g_prev_filter = SetUnhandledExceptionFilter(CrashExceptionFilter);
}

}  // namespace ui
}  // namespace family_shell
