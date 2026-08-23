#pragma once

#include "ui/app_toast.h"

#include <cstddef>
#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

enum {
  kAppsTabFav = 0,
  kAppsTabSystem = 1,  // scanned start-menu apps (formerly "全部")
  kAppsTabCustom = 2,
  // Legacy alias
  kAppsTabAll = kAppsTabSystem
};

struct AppsWindowCallbacks {
  void (*on_prepare_show)();
  int (*get_tab)();
  void (*set_tab)(int tab);
  bool (*is_loading)();
  void (*get_status)(std::wstring* out);
  size_t (*item_count)();
  bool (*item_at)(size_t index, std::wstring* title, std::wstring* path);
  HICON (*icon_for_path)(const std::wstring& path, int size);
  void (*on_load)();
  void (*on_launch)(const std::wstring& path, const RECT& anchor_screen);
  void (*on_toggle_favorite)(const std::wstring& path);
  bool (*is_favorite)(const std::wstring& path);
  void (*on_toggle_taskbar_pin)(const std::wstring& path);
  bool (*is_taskbar_pinned)(const std::wstring& path);
  void (*on_add_custom_app)();
  void (*on_edit_custom_app)(const std::wstring& path);
  void (*on_remove_custom_app)(const std::wstring& path);
  void (*on_hide)();
};

void SetAppsWindowCallbacks(const AppsWindowCallbacks& cb);
void ShowAppsWindow();
void HideAppsWindow();
void RefreshAppsWindow();
bool IsAppsWindowVisible();
HWND GetAppsWindowHwnd();
void DestroyAppsWindow();

bool ShowAppsToast(const std::wstring& text, AppToastKind kind);

}  // namespace ui
}  // namespace family_shell
