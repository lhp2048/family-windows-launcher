#include "ui/shell_popup_menu.h"

#include <algorithm>
#include <memory>

#include "auralite/canvas.h"
#include "auralite/ui/button.h"
#include "auralite/ui/column.h"
#include "auralite/ui/popup_host.h"
#include "auralite/ui/theme.h"

namespace family_shell {
namespace ui {
namespace {

auralite::ui::PopupHost g_popup;

class MenuSeparator : public auralite::ui::Node {
 public:
  MenuSeparator() {
    fill_width();
    fixed_height(9.f);
  }

  auralite::ui::SizeF Measure(float max_w, float max_h) override {
    return ResolveSize(max_w, max_h, max_w, 9.f);
  }

  void Paint(auralite::Canvas& canvas) override {
    if (!visible()) {
      return;
    }
    const auto& t = auralite::ui::Theme::Active();
    const float y = bounds().y + bounds().h * 0.5f - 0.5f;
    const float x = bounds().x + 8.f;
    const float w = (std::max)(0.f, bounds().w - 16.f);
    canvas.FillRect(auralite::RectF{x, y, w, 1.f}, t.divider);
  }
};

std::unique_ptr<auralite::ui::Node> MakeSeparator() {
  return std::unique_ptr<auralite::ui::Node>(new MenuSeparator());
}

std::unique_ptr<auralite::ui::Button> MakeItem(const std::wstring& label,
                                              std::function<void()> on_click) {
  auto* btn = new auralite::ui::Button();
  btn->text(label)
      .font_size(13.f)
      .text_align(auralite::TextHAlign::Left)
      .corner_radius(4.f)
      .variant(auralite::ui::ButtonVariant::Secondary)
      .on_click(g_popup.WrapDismiss(std::move(on_click)));
  btn->fill_width().fixed_height(28.f);
  return std::unique_ptr<auralite::ui::Button>(btn);
}

}  // namespace

void ShowShellPopupMenu(HWND owner, POINT screen_pt,
                        std::vector<ShellPopupItem> items,
                        ShellPopupAlign align) {
  if (!owner || items.empty()) {
    return;
  }

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(4.f)
      .spacing(0.f)
      .fixed_width(200.f)
      .hug_height()
      .bg(auralite::ui::Theme::Active().surface);

  for (auto& item : items) {
    if (item.separator) {
      root->AddChild(MakeSeparator());
      continue;
    }
    if (item.label.empty()) {
      continue;
    }
    root->AddChild(MakeItem(item.label, std::move(item.on_click)));
  }

  if (root->children().empty()) {
    return;
  }

  auralite::ui::PopupShowOptions opts;
  if (align == ShellPopupAlign::BottomLeft) {
    opts.placement = auralite::ui::PopupPlacement::kBottomLeftAtPoint;
    // Custom task strip sits outside the work area; clamp to full monitor.
    opts.clamp_to_monitor = true;
  }

  SetForegroundWindow(owner);
  g_popup.Show(owner, screen_pt, std::move(root), opts);
}

bool IsShellPopupMenuOpen() { return g_popup.is_open(); }

void DismissShellPopupMenu() { g_popup.Dismiss(); }

}  // namespace ui
}  // namespace family_shell
