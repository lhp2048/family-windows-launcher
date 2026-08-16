#include "ui/password_prompt.h"

#include <memory>
#include <string>

#include "auralite/async/awaiters.h"
#include "auralite/ui/button.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/row.h"
#include "auralite/ui/text_field.h"
#include "auralite/ui/window.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kPwdW = 360;
constexpr int kPwdH = 200;

}  // namespace

bool ShowPasswordPrompt(HWND owner, const wchar_t* title, std::wstring* out) {
  auralite::async::EnsureUiProxy();

  auralite::ui::Window window;
  if (!window.Create(L"Family Shell", kPwdW, kPwdH,
                     auralite::ui::Window::WindowOptions::Dialog(owner))) {
    return false;
  }

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(14.f).fill_width().fill_height();

  auto* heading = new auralite::ui::Label();
  heading->text(title ? title : L"Password")
      .font_size(14.f)
      .align(auralite::ui::TextAlign::Center)
      .preferred_height(28.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(heading));

  auto* field = new auralite::ui::TextField();
  field->password(true)
      .placeholder(L"")
      .font_size(15.f)
      .preferred_size(static_cast<float>(kPwdW - 72), 40.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::TextField>(field));

  auto finish_ok = [&] {
    if (out) {
      *out = field->text();
    }
    window.EndModal(IDOK);
  };
  auto finish_cancel = [&] { window.EndModal(IDCANCEL); };
  field->on_submit(finish_ok);

  auto* row = new auralite::ui::Row();
  row->spacing(14.f).h_align(auralite::ui::Align::Center).fill_width().fixed_height(40.f);

  auto* ok_btn = new auralite::ui::Button();
  ok_btn->text(L"确定")
      .preferred_size(100.f, 34.f)
      .on_click(finish_ok);
  row->AddChild(std::unique_ptr<auralite::ui::Button>(ok_btn));

  auto* cancel_btn = new auralite::ui::Button();
  cancel_btn->text(L"取消")
      .preferred_size(100.f, 34.f)
      .variant(auralite::ui::ButtonVariant::Secondary)
      .on_click(finish_cancel);
  row->AddChild(std::unique_ptr<auralite::ui::Button>(cancel_btn));

  root->AddChild(std::unique_ptr<auralite::ui::Row>(row));
  window.SetRoot(std::move(root));
  window.SetFocusNode(field);
  return window.RunModal() == IDOK;
}

}  // namespace ui
}  // namespace family_shell
