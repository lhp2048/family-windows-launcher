#include "ui/add_app_dialog.h"

#include <commdlg.h>
#include <memory>
#include <string>

#include "mx/ui.h"

#pragma comment(lib, "comdlg32.lib")

namespace family_shell {
namespace ui {
namespace {

constexpr int kDlgW = 440;
// TitleBar (~40) + body padding/spacing + fields + footer; 320 clipped OK/Cancel.
constexpr int kDlgH = 400;

std::wstring TrimWs(std::wstring s) {
  while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) {
    s.erase(s.begin());
  }
  while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) {
    s.pop_back();
  }
  return s;
}

std::wstring FileNameFromPath(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  std::wstring name =
      (slash == std::wstring::npos) ? path : path.substr(slash + 1);
  const size_t dot = name.find_last_of(L'.');
  if (dot != std::wstring::npos && dot > 0) {
    name = name.substr(0, dot);
  }
  return name;
}

bool PathLooksValid(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }
  const DWORD attr = GetFileAttributesW(path.c_str());
  return attr != INVALID_FILE_ATTRIBUTES &&
         (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool BrowseForAppPath(HWND owner, std::wstring* path_out) {
  if (!path_out) {
    return false;
  }
  wchar_t file[MAX_PATH] = {};
  if (!path_out->empty() && path_out->size() < MAX_PATH) {
    wcsncpy_s(file, path_out->c_str(), _TRUNCATE);
  }
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner;
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter =
      L"应用程序 (*.exe;*.lnk)\0*.exe;*.lnk\0所有文件 (*.*)\0*.*\0";
  ofn.nFilterIndex = 1;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER |
              OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) {
    return false;
  }
  *path_out = file;
  return true;
}

}  // namespace

bool ShowAddAppDialog(HWND owner, const AddAppDialogInput& in,
                      AddAppDialogResult* out) {
  if (!out) {
    return false;
  }
  *out = AddAppDialogResult{};

  mx::async::EnsureUiProxy();

  mx::ui::Window window;
  if (!window.Create(L"Family Shell", kDlgW, kDlgH,
                     mx::ui::Window::WindowOptions::Dialog(owner))) {
    return false;
  }
  window.set_theme("dark");

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().fill_height();

  auto* bar = new mx::ui::TitleBar();
  bar->title(in.editing ? L"编辑应用" : L"添加应用")
      .close(true)
      .minimize(false)
      .maximize(false);
  root->AddChild(std::unique_ptr<mx::ui::TitleBar>(bar));

  auto* body = new mx::ui::Column();
  body->padding(20.f, 16.f, 20.f, 16.f).spacing(10.f).fill_width().fill_height();

  auto* name_lbl = new mx::ui::Label();
  name_lbl->text(L"名称")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  body->AddChild(std::unique_ptr<mx::ui::Label>(name_lbl));

  auto* name_f = new mx::ui::TextField();
  name_f->placeholder(L"显示名称")
      .font_size(14.f)
      .text(in.title)
      .fill_width()
      .fixed_height(36.f);
  body->AddChild(std::unique_ptr<mx::ui::TextField>(name_f));

  auto* path_lbl = new mx::ui::Label();
  path_lbl->text(L"路径")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  body->AddChild(std::unique_ptr<mx::ui::Label>(path_lbl));

  auto* path_row = new mx::ui::Row();
  path_row->spacing(8.f).fill_width().fixed_height(36.f).v_align(
      mx::ui::Align::Center);

  auto* path_f = new mx::ui::TextField();
  path_f->placeholder(L"例如 C:\\Program Files\\App\\app.exe")
      .font_size(13.f)
      .text(in.path)
      .fill_width()
      .weight(1.f)
      .fixed_height(36.f);
  path_row->AddChild(std::unique_ptr<mx::ui::TextField>(path_f));

  auto* browse_btn = new mx::ui::Button();
  browse_btn->text(L"浏览…")
      .font_size(13.f)
      .preferred_size(72.f, 36.f)
      .variant(mx::ui::ButtonVariant::Secondary)
      .on_click([&window, path_f, name_f] {
        std::wstring path = path_f->text();
        if (!BrowseForAppPath(window.hwnd(), &path)) {
          return;
        }
        path_f->text(path);
        if (TrimWs(name_f->text()).empty()) {
          name_f->text(FileNameFromPath(path));
        }
        window.Invalidate();
      });
  path_row->AddChild(std::unique_ptr<mx::ui::Button>(browse_btn));
  body->AddChild(std::unique_ptr<mx::ui::Row>(path_row));

  auto* fav_box = new mx::ui::Checkbox();
  fav_box->text(L"加入常用")
      .font_size(13.f)
      .checked(in.add_favorite)
      .fill_width()
      .fixed_height(32.f);
  body->AddChild(std::unique_ptr<mx::ui::Checkbox>(fav_box));

  auto* tip = new mx::ui::Label();
  tip->text(L"支持 .exe / .lnk；路径须存在。")
      .font_size(11.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  body->AddChild(std::unique_ptr<mx::ui::Label>(tip));

  auto* err = new mx::ui::Label();
  err->text(L"")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().danger)
      .fill_width()
      .fixed_height(20.f);
  body->AddChild(std::unique_ptr<mx::ui::Label>(err));

  auto* grow = new mx::ui::Label();
  grow->text(L"").fill_width().weight(1.f);
  body->AddChild(std::unique_ptr<mx::ui::Label>(grow));

  auto* actions = new mx::ui::Row();
  actions->spacing(8.f)
      .fill_width()
      .fixed_height(36.f)
      .h_align(mx::ui::Align::End)
      .v_align(mx::ui::Align::Center);

  auto try_ok = [&window, name_f, path_f, fav_box, err, out] {
    const std::wstring title = TrimWs(name_f->text());
    const std::wstring path = TrimWs(path_f->text());
    if (title.empty()) {
      err->text(L"请填写名称");
      window.SetFocusNode(name_f);
      window.Invalidate();
      return;
    }
    if (path.empty()) {
      err->text(L"请填写路径");
      window.SetFocusNode(path_f);
      window.Invalidate();
      return;
    }
    if (!PathLooksValid(path)) {
      err->text(L"路径无效或文件不存在");
      window.SetFocusNode(path_f);
      window.Invalidate();
      return;
    }
    out->title = title;
    out->path = path;
    out->add_favorite = fav_box->checked();
    window.EndModal(IDOK);
  };

  auto* ok_btn = new mx::ui::Button();
  ok_btn->text(L"确定")
      .font_size(13.f)
      .preferred_size(88.f, 36.f)
      .variant(mx::ui::ButtonVariant::Primary)
      .on_click(try_ok);
  actions->AddChild(std::unique_ptr<mx::ui::Button>(ok_btn));

  auto* cancel_btn = new mx::ui::Button();
  cancel_btn->text(L"取消")
      .font_size(13.f)
      .preferred_size(88.f, 36.f)
      .variant(mx::ui::ButtonVariant::Secondary)
      .on_click([&window] { window.EndModal(IDCANCEL); });
  actions->AddChild(std::unique_ptr<mx::ui::Button>(cancel_btn));
  body->AddChild(std::unique_ptr<mx::ui::Row>(actions));

  root->AddChild(std::unique_ptr<mx::ui::Column>(body));
  window.SetRoot(std::move(root));
  window.SetFocusNode(name_f);
  window.AddAccelerator("Esc", [&window] { window.EndModal(IDCANCEL); });
  window.AddAccelerator("Enter", try_ok);

  const int result = window.RunModal();
  return result == IDOK;
}

}  // namespace ui
}  // namespace family_shell
