#pragma once

#include <cstddef>
#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

enum {
  kAppsTabFav = 0,
  kAppsTabAll = 1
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
  void (*on_launch)(const std::wstring& path);
  void (*on_toggle_favorite)(const std::wstring& path);
  bool (*is_favorite)(const std::wstring& path);
  void (*on_hide)();
};

void SetAppsWindowCallbacks(const AppsWindowCallbacks& cb);
void ShowAppsWindow();
void HideAppsWindow();
void RefreshAppsWindow();
bool IsAppsWindowVisible();
HWND GetAppsWindowHwnd();
void DestroyAppsWindow();

}  // namespace ui
}  // namespace family_shell
