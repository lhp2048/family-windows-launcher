#include "family_shell/desktop_shell_service.h"

#include <windows.h>
#include <shlwapi.h>

#pragma comment(lib, "Shlwapi.lib")

namespace family_shell {
namespace {

std::wstring CurrentExePath() {
  wchar_t buf[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return buf;
}

std::wstring PreferredLaunchPath() {
  wchar_t dir[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, dir, MAX_PATH);
  PathRemoveFileSpecW(dir);
  wchar_t watchdog[MAX_PATH] = {};
  wcscpy_s(watchdog, dir);
  PathAppendW(watchdog, L"FamilyShell.Watchdog.exe");
  if (GetFileAttributesW(watchdog) != INVALID_FILE_ATTRIBUTES) {
    return watchdog;
  }
  return CurrentExePath();
}

}  // namespace

bool DesktopShellService::initialize(std::wstring* error) {
  std::wstring path = store_.defaultConfigPath();
  if (!store_.load(path, &config_, error)) {
    configReady_ = false;
    return false;
  }
  configReady_ = true;

  bool dirty = false;
  store_.loadDirtyFlag(&dirty);
  if (dirty) {
    // Heal: restore desktop first, then re-apply desired config.
    desktop_.restoreAll();
    wallpaper_.restorePrevious();
    store_.saveDirtyFlag(false);
  }

  if (!applyFromConfig(error)) {
    return false;
  }
  return true;
}

bool DesktopShellService::applyFromConfig(std::wstring* error) {
  store_.saveDirtyFlag(true);

  // taskbarMode owns system taskbar visibility.
  if (config_.taskbarMode == "custom") {
    config_.hideTaskbar = true;
  } else {
    config_.taskbarMode = "system";
    config_.hideTaskbar = false;
  }

  if (!desktop_.hideDesktopIcons(config_.hideIcons)) {
    if (error) {
      *error = L"Failed to toggle desktop icons";
    }
    // continue best-effort
  }
  if (!desktop_.hideTaskbar(config_.hideTaskbar)) {
    if (error) {
      *error = L"Failed to toggle taskbar";
    }
  }
  if (config_.blackWallpaper) {
    if (!wallpaper_.applySolidBlack()) {
      if (error) {
        *error = L"Failed to apply black wallpaper";
      }
    }
  } else {
    wallpaper_.restorePrevious();
  }
  if (!desktop_.disableDesktopContextMenu(config_.disableDesktopContext)) {
    if (error) {
      *error = L"Failed to toggle desktop context menu policy";
    }
  }

  std::wstring autoErr;
  if (!autostart_.setEnabled(config_.autostart, PreferredLaunchPath(), &autoErr)) {
    if (error) {
      *error = autoErr;
    }
  }

  // 仅在配置已成功加载后写回，避免解析失败时用空 favorites 覆盖磁盘。
  if (!configReady_) {
    return true;
  }
  if (!store_.save(store_.defaultConfigPath(), config_, error)) {
    return false;
  }
  return true;
}

bool DesktopShellService::restoreSystemDesktop(std::wstring* error) {
  if (!desktop_.restoreAll()) {
    if (error) {
      *error = L"Failed to restore Win32 desktop state";
    }
  }
  wallpaper_.restorePrevious();
  store_.saveDirtyFlag(false);
  return true;
}

bool DesktopShellService::shutdown(std::wstring* error) {
  if (config_.restoreOnExit) {
    return restoreSystemDesktop(error);
  }
  // Keep desktop mutated; leave dirty flag so next launch can heal if needed.
  return true;
}

}  // namespace family_shell
