#pragma once

#include <windows.h>

namespace family_shell {
namespace ui {

struct TaskStripCallbacks;

// WinEvent + debounced rebuild on |host| (primary task strip HWND).
void StartTaskbarWatcher(HWND host, const TaskStripCallbacks* cb);
void StopTaskbarWatcher();

// Route WM_APP / WM_TIMER from the primary strip subclass proc.
bool TaskbarWatcherHandleMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

}  // namespace ui
}  // namespace family_shell
