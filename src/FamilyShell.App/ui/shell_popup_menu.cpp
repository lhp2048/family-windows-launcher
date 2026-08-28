#include "ui/shell_popup_menu.h"

#include <algorithm>
#include <memory>

#include "mx/ui.h"
#include "ui/display_sync.h"

namespace family_shell {
namespace ui {
namespace {

mx::ui::PopupHost g_popup;

class MenuSeparator : public mx::ui::Node {
 public:
  MenuSeparator() {
    fill_width();
    fixed_height(9.f);
  }

  mx::ui::SizeF Measure(float max_w, float max_h) override {
    return ResolveSize(max_w, max_h, max_w, 9.f);
  }

  void Paint(mx::Canvas& canvas) override {
    if (!visible()) {
      return;
    }
    const auto& t = mx::ui::Theme::Active();
    const float y = bounds().y + bounds().h * 0.5f - 0.5f;
    const float x = bounds().x + 8.f;
    const float w = (std::max)(0.f, bounds().w - 16.f);
    canvas.FillRect(mx::RectF{x, y, w, 1.f}, t.divider);
  }
};

std::unique_ptr<mx::ui::Node> MakeSeparator() {
  return std::unique_ptr<mx::ui::Node>(new MenuSeparator());
}

std::unique_ptr<mx::ui::Button> MakeItem(const std::wstring& label,
                                        std::function<void()> on_click, bool enabled) {
  auto* btn = new mx::ui::Button();
  btn->text(label)
      .font_size(13.f)
      .text_align(mx::TextHAlign::Left)
      .corner_radius(4.f)
      .variant(mx::ui::ButtonVariant::Secondary);
  if (enabled) {
    btn->on_click(g_popup.WrapDismiss(std::move(on_click)));
  } else {
    btn->set_enabled(false);
  }
  btn->fill_width().fixed_height(28.f);
  return std::unique_ptr<mx::ui::Button>(btn);
}

}  // namespace

void ShowShellPopupMenu(HWND owner, POINT screen_pt,
                        std::vector<ShellPopupItem> items,
                        ShellPopupAlign align) {
  if (!owner || items.empty() || IsDisplayTopologyUnstable()) {
    return;
  }

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(4.f)
      .spacing(0.f)
      .fixed_width(200.f)
      .hug_height()
      .bg(mx::ui::Theme::Active().surface);

  for (auto& item : items) {
    if (item.separator) {
      root->AddChild(MakeSeparator());
      continue;
    }
    if (item.label.empty()) {
      continue;
    }
    root->AddChild(MakeItem(item.label, std::move(item.on_click), item.enabled));
  }

  if (root->children().empty()) {
    return;
  }

  mx::ui::PopupShowOptions opts;
  if (align == ShellPopupAlign::BottomLeft) {
    opts.placement = mx::ui::PopupPlacement::kBottomLeftAtPoint;
    // Custom task strip sits outside the work area; clamp to full monitor.
    opts.clamp_to_monitor = true;
  }

  // Do not SetForegroundWindow(owner) first — that toggles WM_NCACTIVATE and
  // flashes the hidden system caption on frameless hosts. PopupHost activates
  // the menu HWND itself.
  g_popup.Show(owner, screen_pt, std::move(root), opts);
}

bool IsShellPopupMenuOpen() { return g_popup.is_open(); }

void DismissShellPopupMenu() {
  if (g_popup.is_open()) {
    g_popup.Dismiss();
  }
}

}  // namespace ui
}  // namespace family_shell
