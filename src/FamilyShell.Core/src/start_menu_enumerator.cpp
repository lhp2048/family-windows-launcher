#include "family_shell/start_menu_enumerator.h"

#include <windows.h>
#include <shlobj.h>
#include <objbase.h>

#include <algorithm>
#include <string>

#pragma comment(lib, "ole32.lib")

namespace family_shell {
namespace {

constexpr int kMaxDepth = 4;
constexpr size_t kMaxEntries = 200;

struct ResolvedLink {
  std::wstring target;
  std::wstring args;
};

bool EndsWithIgnCase(const std::wstring& s, const wchar_t* suffix) {
  const size_t n = wcslen(suffix);
  if (s.size() < n) {
    return false;
  }
  return _wcsicmp(s.c_str() + (s.size() - n), suffix) == 0;
}

bool ContainsIgnCase(const std::wstring& hay, const wchar_t* needle) {
  if (!needle || !*needle) {
    return false;
  }
  const size_t nlen = wcslen(needle);
  if (hay.size() < nlen) {
    return false;
  }
  for (size_t i = 0; i + nlen <= hay.size(); ++i) {
    if (_wcsnicmp(hay.c_str() + i, needle, nlen) == 0) {
      return true;
    }
  }
  return false;
}

bool IsExecutableTarget(const std::wstring& path) {
  return EndsWithIgnCase(path, L".exe") || EndsWithIgnCase(path, L".bat") ||
         EndsWithIgnCase(path, L".cmd") || EndsWithIgnCase(path, L".com") ||
         EndsWithIgnCase(path, L".msc");
}

bool ShouldSkipByName(const std::wstring& name) {
  static const wchar_t* kSkip[] = {
      L"Uninstall",
      L"Help",
      L"Readme",
      L"Read Me",
      L"Documentation",
      L"Docs",
      L"Manual",
      L"Release Notes",
      L"What's New",
      L"Getting Started",
      L"Website",
      L"Web Site",
      L"Home Page",
      L"Online",
      L"EULA",
      L"License",
      L"Support",
      L"Safety Instructions",
      L"Visit",
      L"More Information",
      L"History",
      L"Changelog",
      // Chinese (escaped) — uninstall / help / docs / homepage / support / quick start
      L"\x5378\x8f7d",
      L"\x5e2e\x52a9",
      L"\x6587\x6863",
      L"\x624b\x518c",
      L"\x66f4\x65b0\x8bf4\x660e",
      L"\x5feb\x901f\x5165\x95e8",
      L"\x4e3b\x9875",
      L"\x8bb8\x53ef",
      L"\x6280\x672f\x652f\x6301",
      L"\x66f4\x591a\x4fe1\x606f",
      nullptr,
  };
  for (int i = 0; kSkip[i]; ++i) {
    if (ContainsIgnCase(name, kSkip[i])) {
      return true;
    }
  }
  return false;
}

bool ShouldSkipByTargetName(const std::wstring& target) {
  // Helpers that are rarely useful as launcher tiles.
  static const wchar_t* kSkipExe[] = {
      L"\\hh.exe",
      L"\\rundll32.exe",
      L"\\control.exe",
      L"\\SystemSettingsAdminFlows.exe",
      nullptr,
  };
  for (int i = 0; kSkipExe[i]; ++i) {
    if (ContainsIgnCase(target, kSkipExe[i])) {
      return true;
    }
  }
  return false;
}

bool LooksLikeFolderArgument(const std::wstring& args) {
  if (args.empty()) {
    return false;
  }
  size_t i = 0;
  while (i < args.size() && (args[i] == L' ' || args[i] == L'\t')) {
    ++i;
  }
  if (i >= args.size()) {
    return false;
  }
  if (ContainsIgnCase(args, L"shell:")) {
    return true;
  }
  if (args[i] == L'"') {
    ++i;
  }
  // Drive path or UNC → folder/document pin via explorer.
  if (i + 1 < args.size() && ((args[i] >= L'A' && args[i] <= L'Z') || (args[i] >= L'a' && args[i] <= L'z')) &&
      args[i + 1] == L':') {
    return true;
  }
  if (i + 1 < args.size() && args[i] == L'\\' && args[i + 1] == L'\\') {
    return true;
  }
  return false;
}

bool IsExplorerFolderShortcut(const std::wstring& target, const std::wstring& args) {
  const wchar_t* base = wcsrchr(target.c_str(), L'\\');
  const wchar_t* name = base ? (base + 1) : target.c_str();
  if (_wcsicmp(name, L"explorer.exe") != 0) {
    return false;
  }
  return LooksLikeFolderArgument(args);
}

ResolvedLink ResolveLink(const std::wstring& shortcutPath) {
  ResolvedLink out;
  if (shortcutPath.size() < 4 ||
      _wcsicmp(shortcutPath.c_str() + (shortcutPath.size() - 4), L".lnk") != 0) {
    return out;
  }

  IShellLinkW* shellLink = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&shellLink));
  if (FAILED(hr) || !shellLink) {
    return out;
  }

  IPersistFile* persist = nullptr;
  hr = shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
  if (SUCCEEDED(hr) && persist) {
    if (SUCCEEDED(persist->Load(shortcutPath.c_str(), STGM_READ))) {
      // Best-effort resolve without UI.
      shellLink->Resolve(nullptr, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH);
      wchar_t target[MAX_PATH] = {};
      WIN32_FIND_DATAW wfd = {};
      if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, &wfd, SLGP_RAWPATH)) && target[0]) {
        out.target = target;
      } else if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, &wfd, 0)) && target[0]) {
        out.target = target;
      }
      wchar_t args[1024] = {};
      if (SUCCEEDED(shellLink->GetArguments(args, 1024)) && args[0]) {
        out.args = args;
      }
    }
    persist->Release();
  }
  shellLink->Release();
  return out;
}

bool IsApplicationResolved(const ResolvedLink& link, const std::wstring& title) {
  if (ShouldSkipByName(title)) {
    return false;
  }
  if (link.target.empty()) {
    // No filesystem target (UWP / shell namespace) — skip for v1 launcher.
    return false;
  }

  const DWORD attrs = GetFileAttributesW(link.target.c_str());
  if (attrs != INVALID_FILE_ATTRIBUTES) {
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
      return false;
    }
  }

  if (!IsExecutableTarget(link.target)) {
    return false;
  }
  if (ShouldSkipByTargetName(link.target)) {
    return false;
  }
  if (IsExplorerFolderShortcut(link.target, link.args)) {
    return false;
  }

  // Uninstallers often named setup/uninstall even as exe.
  if (ShouldSkipByName(link.target)) {
    return false;
  }
  return true;
}

std::wstring TitleFromLnkFileName(const std::wstring& fileName) {
  if (EndsWithIgnCase(fileName, L".lnk")) {
    return fileName.substr(0, fileName.size() - 4);
  }
  return fileName;
}

std::wstring NormalizePathKey(const std::wstring& path) {
  if (path.empty()) {
    return path;
  }
  wchar_t longPath[MAX_PATH] = {};
  const DWORD n = GetLongPathNameW(path.c_str(), longPath, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    return longPath;
  }
  return path;
}

std::wstring DedupeKeyFor(const ShortcutEntry& sc) {
  const ResolvedLink link = ResolveLink(sc.path);
  if (!link.target.empty()) {
    // Include args so different launches of same exe can coexist when meaningful,
    // but strip for pure duplicates with empty/same args.
    std::wstring key = std::wstring(L"t:") + NormalizePathKey(link.target);
    if (!link.args.empty() && !LooksLikeFolderArgument(link.args)) {
      // Most app duplicates share empty args; ignore args for dedupe to collapse copies.
    }
    return key;
  }
  if (!sc.title.empty()) {
    return std::wstring(L"n:") + sc.title;
  }
  return std::wstring(L"p:") + sc.path;
}

bool KeyExistsIn(const std::vector<std::wstring>& keys, const std::wstring& key) {
  for (const auto& k : keys) {
    if (_wcsicmp(k.c_str(), key.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

void WalkDir(const std::wstring& dir, int depth, std::vector<ShortcutEntry>* out,
             std::vector<std::wstring>* keys) {
  if (!out || !keys || depth > kMaxDepth || out->size() >= kMaxEntries) {
    return;
  }

  const std::wstring pattern = dir + L"\\*";
  WIN32_FIND_DATAW fd = {};
  HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) {
    return;
  }

  do {
    if (out->size() >= kMaxEntries) {
      break;
    }
    if (fd.cFileName[0] == L'.' &&
        (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
      continue;
    }

    const std::wstring full = dir + L"\\" + fd.cFileName;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      // Startup folder is for autostart, not a launcher catalogue.
      if (_wcsicmp(fd.cFileName, L"Startup") == 0) {
        continue;
      }
      WalkDir(full, depth + 1, out, keys);
      continue;
    }
    if (!EndsWithIgnCase(fd.cFileName, L".lnk")) {
      continue;
    }

    ShortcutEntry sc;
    sc.path = full;
    sc.title = TitleFromLnkFileName(fd.cFileName);
    if (!IsApplicationShortcut(sc)) {
      continue;
    }
    const std::wstring key = DedupeKeyFor(sc);
    if (KeyExistsIn(*keys, key)) {
      continue;
    }
    keys->push_back(key);
    out->push_back(sc);
  } while (FindNextFileW(h, &fd));

  FindClose(h);
}

void AddRoot(int csidl, std::vector<ShortcutEntry>* out, std::vector<std::wstring>* keys) {
  wchar_t buf[MAX_PATH] = {};
  if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf)) || !buf[0]) {
    return;
  }
  WalkDir(buf, 0, out, keys);
}

}  // namespace

std::wstring ResolveShortcutTarget(const std::wstring& shortcutPath) {
  return ResolveLink(shortcutPath).target;
}

bool IsApplicationShortcut(const ShortcutEntry& shortcut) {
  if (ShouldSkipByName(shortcut.title) || ShouldSkipByName(shortcut.path)) {
    return false;
  }
  const ResolvedLink link = ResolveLink(shortcut.path);
  return IsApplicationResolved(link, shortcut.title);
}

void DeduplicateShortcuts(std::vector<ShortcutEntry>* shortcuts) {
  if (!shortcuts || shortcuts->empty()) {
    return;
  }
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool didInit = (initHr == S_OK || initHr == S_FALSE);

  std::vector<ShortcutEntry> unique;
  std::vector<std::wstring> keys;
  unique.reserve(shortcuts->size());
  keys.reserve(shortcuts->size());
  for (const auto& sc : *shortcuts) {
    const std::wstring key = DedupeKeyFor(sc);
    if (KeyExistsIn(keys, key)) {
      continue;
    }
    keys.push_back(key);
    unique.push_back(sc);
  }
  *shortcuts = std::move(unique);

  if (didInit) {
    CoUninitialize();
  }
}

void FilterToApplicationShortcuts(std::vector<ShortcutEntry>* shortcuts) {
  if (!shortcuts || shortcuts->empty()) {
    return;
  }
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool didInit = (initHr == S_OK || initHr == S_FALSE);

  std::vector<ShortcutEntry> kept;
  kept.reserve(shortcuts->size());
  for (const auto& sc : *shortcuts) {
    if (IsApplicationShortcut(sc)) {
      kept.push_back(sc);
    }
  }
  *shortcuts = std::move(kept);

  if (didInit) {
    CoUninitialize();
  }
}

std::vector<ShortcutEntry> EnumerateStartMenuShortcuts() {
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool didInit = (initHr == S_OK || initHr == S_FALSE);

  std::vector<ShortcutEntry> out;
  std::vector<std::wstring> keys;
  out.reserve(64);
  keys.reserve(64);
  AddRoot(CSIDL_PROGRAMS, &out, &keys);
  AddRoot(CSIDL_COMMON_PROGRAMS, &out, &keys);
  std::sort(out.begin(), out.end(), [](const ShortcutEntry& a, const ShortcutEntry& b) {
    return _wcsicmp(a.title.c_str(), b.title.c_str()) < 0;
  });

  if (didInit) {
    CoUninitialize();
  }
  return out;
}

}  // namespace family_shell
