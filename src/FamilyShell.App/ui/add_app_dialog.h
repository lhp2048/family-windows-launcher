#pragma once

#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

struct AddAppDialogInput {
  std::wstring title;
  std::wstring path;
  bool add_favorite = false;
  // When true, dialog is edit mode (same fields; caption differs).
  bool editing = false;
};

struct AddAppDialogResult {
  std::wstring title;
  std::wstring path;
  bool add_favorite = false;
};

// Modal add/edit app dialog. Returns true on OK with |out| filled.
bool ShowAddAppDialog(HWND owner, const AddAppDialogInput& in,
                      AddAppDialogResult* out);

}  // namespace ui
}  // namespace family_shell
