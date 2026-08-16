#include "ui/alert_box.h"

#include <memory>
#include <string>

#include "auralite/async/awaiters.h"
#include "auralite/ui/button.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/row.h"
#include "auralite/ui/theme.h"
#include "auralite/ui/window.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kAlertW = 360;
constexpr int kAlertH = 220;

}  // namespace

int ShowAlertBox(HWND owner, const wchar_t* text, UINT type) {
  auralite::async::EnsureUiProxy();

  const bool has_cancel =
      ((type & MB_TYPEMASK) == MB_OKCANCEL) || ((type & MB_TYPEMASK) == MB_YESNO);

  auralite::ui::Window window;
  if (!window.Create(L"Family Shell", kAlertW, kAlertH,
                     auralite::ui::Window::WindowOptions::Dialog(owner))) {
    return IDCANCEL;
  }

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(16.f).fill_width().fill_height();

  const auto& t = auralite::ui::Theme::Active();
  auralite::ColorF accent = t.accent;
  const wchar_t* mark = L"i";
  if (type & MB_ICONERROR) {
    accent = t.danger;
    mark = L"!";
  } else if (type & MB_ICONWARNING) {
    accent = t.warning;
    mark = L"!";
  }

  auto* badge = new auralite::ui::Label();
  badge->text(mark)
      .font_size(18.f)
      .color(accent)
      .align(auralite::ui::TextAlign::Center)
      .preferred_height(36.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(badge));

  auto* body = new auralite::ui::Label();
  body->text(text ? text : L"")
      .font_size(13.f)
      .align(auralite::ui::TextAlign::Center)
      .fixed_height(72.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(body));

  auto* row = new auralite::ui::Row();
  row->spacing(14.f).h_align(auralite::ui::Align::Center).fill_width().fixed_height(40.f);

  auto* ok = new auralite::ui::Button();
  ok->text(L"确定")
      .preferred_size(100.f, 34.f)
      .on_click([&] { window.EndModal(IDOK); });
  row->AddChild(std::unique_ptr<auralite::ui::Button>(ok));

  if (has_cancel) {
    auto* cancel = new auralite::ui::Button();
    cancel->text(L"取消")
        .preferred_size(100.f, 34.f)
        .variant(auralite::ui::ButtonVariant::Secondary)
        .on_click([&] { window.EndModal(IDCANCEL); });
    row->AddChild(std::unique_ptr<auralite::ui::Button>(cancel));
  }

  root->AddChild(std::unique_ptr<auralite::ui::Row>(row));
  window.SetRoot(std::move(root));
  window.SetFocusNode(ok);
  return window.RunModal();
}

}  // namespace ui
}  // namespace family_shell
