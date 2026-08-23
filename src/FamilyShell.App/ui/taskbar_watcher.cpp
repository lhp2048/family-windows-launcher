#include "ui/taskbar_watcher.h"

#include "ui/task_strip.h"
#include "ui/taskbar_model.h"
#include "ui/window_switcher.h"

namespace family_shell {
namespace ui {
namespace {

constexpr UINT kWmTaskbarStructureDirty = WM_APP + 92;
constexpr UINT kWmTaskbarForegroundChanged = WM_APP + 93;
constexpr UINT_PTR kDebounceTimerId = 2;
constexpr UINT_PTR kFallbackTimerId = 1;
constexpr DWORD kFallbackRebuildMs = 2000;
constexpr UINT kDebounceMs = 150;

HWND g_watch_host = nullptr;
const TaskStripCallbacks* g_callbacks = nullptr;
HWINEVENTHOOK g_structure_hook = nullptr;
HWINEVENTHOOK g_foreground_hook = nullptr;
bool g_model_dirty = false;
DWORD g_last_rebuild_ms = 0;

void DoRebuild() {
  if (!g_callbacks) {
    return;
  }
  RebuildTaskbarModel(*g_callbacks);
  g_model_dirty = false;
  g_last_rebuild_ms = GetTickCount();
  InvalidateAllTaskStrips();
}

void ArmDebounceTimer() {
  if (!g_watch_host || !IsWindow(g_watch_host)) {
    return;
  }
  KillTimer(g_watch_host, kDebounceTimerId);
  SetTimer(g_watch_host, kDebounceTimerId, kDebounceMs, nullptr);
}

void MarkStructureDirty() {
  g_model_dirty = true;
  ArmDebounceTimer();
}

bool ShouldIgnoreStructureHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return true;
  }
  if (IsShellUiHwnd(hwnd) || IsTaskStripHwnd(hwnd)) {
    return true;
  }
  return false;
}

void CALLBACK StructureWinEvent(HWINEVENTHOOK /*hook*/, DWORD /*event*/, HWND hwnd,
                                LONG id_object, LONG id_child, DWORD /*thread*/,
                                DWORD /*time*/) {
  if (!g_watch_host || !IsWindow(g_watch_host)) {
    return;
  }
  if (id_object != OBJID_WINDOW && id_object != OBJID_CLIENT) {
    return;
  }
  if (id_child != CHILDID_SELF) {
    return;
  }
  if (ShouldIgnoreStructureHwnd(hwnd)) {
    return;
  }
  PostMessageW(g_watch_host, kWmTaskbarStructureDirty, 0, 0);
}

void CALLBACK ForegroundWinEvent(HWINEVENTHOOK /*hook*/, DWORD event, HWND /*hwnd*/,
                                 LONG /*id_object*/, LONG /*id_child*/, DWORD /*thread*/,
                                 DWORD /*time*/) {
  if (event != EVENT_SYSTEM_FOREGROUND || !g_watch_host || !IsWindow(g_watch_host)) {
    return;
  }
  PostMessageW(g_watch_host, kWmTaskbarForegroundChanged, 0, 0);
}

}  // namespace

void StartTaskbarWatcher(HWND host, const TaskStripCallbacks* cb) {
  StopTaskbarWatcher();
  if (!host || !cb) {
    return;
  }
  g_watch_host = host;
  g_callbacks = cb;
  g_model_dirty = false;
  g_last_rebuild_ms = GetTickCount();

  g_structure_hook =
      SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, nullptr, &StructureWinEvent,
                      0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  g_foreground_hook = SetWinEventHook(
      EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &ForegroundWinEvent, 0,
      0, WINEVENT_OUTOFCONTEXT);

  SetTimer(host, kFallbackTimerId, 1000, nullptr);
}

void StopTaskbarWatcher() {
  if (g_structure_hook) {
    UnhookWinEvent(g_structure_hook);
    g_structure_hook = nullptr;
  }
  if (g_foreground_hook) {
    UnhookWinEvent(g_foreground_hook);
    g_foreground_hook = nullptr;
  }
  if (g_watch_host && IsWindow(g_watch_host)) {
    KillTimer(g_watch_host, kDebounceTimerId);
    KillTimer(g_watch_host, kFallbackTimerId);
  }
  g_watch_host = nullptr;
  g_callbacks = nullptr;
  g_model_dirty = false;
}

bool TaskbarWatcherHandleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM /*lparam*/) {
  if (!g_watch_host || hwnd != g_watch_host) {
    return false;
  }

  if (msg == kWmTaskbarStructureDirty) {
    MarkStructureDirty();
    return true;
  }

  if (msg == kWmTaskbarForegroundChanged) {
    UpdateTaskbarForeground();
    InvalidateAllTaskStrips();
    return true;
  }

  if (msg == WM_TIMER && wparam == kDebounceTimerId) {
    KillTimer(hwnd, kDebounceTimerId);
    if (g_model_dirty) {
      DoRebuild();
    }
    return true;
  }

  if (msg == WM_TIMER && wparam == kFallbackTimerId) {
    const DWORD now = GetTickCount();
    const DWORD elapsed = now - g_last_rebuild_ms;
    if (g_model_dirty || elapsed > kFallbackRebuildMs) {
      DoRebuild();
    } else {
      UpdateTaskbarForeground();
      InvalidateAllTaskStrips();
    }
    return true;
  }

  return false;
}

}  // namespace ui
}  // namespace family_shell
