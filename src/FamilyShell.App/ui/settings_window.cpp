#include "ui/settings_window.h"

#include <functional>
#include <memory>

#include "mx/async/awaiters.h"
#include "mx/ui/button.h"
#include "mx/ui/checkbox.h"
#include "mx/ui/column.h"
#include "mx/ui/label.h"
#include "mx/ui/row.h"
#include "mx/ui/window.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kSetW = 480;
constexpr int kSetH = 460;

SettingsWindowCallbacks g_cb = {};
mx::ui::Window* g_settings_win = nullptr;

mx::ui::Checkbox* MakeToggle(const wchar_t* label, bool initial,
                                   bool* target) {
  auto* box = new mx::ui::Checkbox();
  box->text(label).font_size(14.f).checked(initial).on_changed(
      [target](bool on) { *target = on; });
  box->fill_width().fixed_height(34.f);
  return box;
}

mx::ui::Button* MakeButton(const wchar_t* label, float w, float h,
                                 mx::ui::ButtonVariant kind,
                                 std::function<void()> on_click) {
  auto* btn = new mx::ui::Button();
  btn->text(label).preferred_size(w, h).variant(kind).on_click(std::move(on_click));
  return btn;
}

}  // namespace

void SetSettingsWindowCallbacks(const SettingsWindowCallbacks& cb) {
  g_cb = cb;
}

void CloseSettingsWindow() {
  if (g_settings_win) {
    g_settings_win->EndModal(IDCANCEL);
  }
}

HWND SettingsWindowHwnd() {
  return g_settings_win ? g_settings_win->hwnd() : nullptr;
}

void ShowSettingsWindow() {
  mx::async::EnsureUiProxy();

  SettingsState state = {};
  if (g_cb.load_state) {
    g_cb.load_state(&state);
  }

  mx::ui::Window window;
  if (!window.Create(L"Family Shell", kSetW, kSetH,
                     mx::ui::Window::WindowOptions::Dialog())) {
    return;
  }
  g_settings_win = &window;

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(24.f).spacing(10.f).fill_width().fill_height();

  auto* title = new mx::ui::Label();
  title->text(L"设置")
      .font_size(18.f)
      .align(mx::ui::TextAlign::Center)
      .preferred_height(28.f)
      .fill_width();
  root->AddChild(std::unique_ptr<mx::ui::Label>(title));

  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"隐藏桌面图标", state.hide_icons, &state.hide_icons)));
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"黑色桌面背景", state.black_wallpaper, &state.black_wallpaper)));
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"禁用桌面右键菜单", state.disable_desktop_context,
      &state.disable_desktop_context)));
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"开机自启动", state.autostart, &state.autostart)));
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"退出时恢复系统桌面", state.restore_on_exit, &state.restore_on_exit)));

  auto* task_sys = new mx::ui::Checkbox();
  auto* task_custom = new mx::ui::Checkbox();
  task_sys->text(L"任务栏：系统").font_size(14.f).checked(!state.taskbar_custom);
  task_sys->fill_width().fixed_height(34.f);
  task_custom->text(L"任务栏：自研").font_size(14.f).checked(state.taskbar_custom);
  task_custom->fill_width().fixed_height(34.f);
  task_sys->on_changed([&state, task_sys, task_custom](bool on) {
    if (on) {
      state.taskbar_custom = false;
      task_custom->checked(false);
    } else if (!state.taskbar_custom) {
      task_sys->checked(true);
    }
  });
  task_custom->on_changed([&state, task_sys, task_custom](bool on) {
    if (on) {
      state.taskbar_custom = true;
      task_sys->checked(false);
    } else if (state.taskbar_custom) {
      task_custom->checked(true);
    }
  });
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_sys));
  root->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_custom));

  auto* row1 = new mx::ui::Row();
  row1->spacing(10.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(36.f);
  row1->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"应用", 132.f, 32.f, mx::ui::ButtonVariant::Primary, [&state] {
        if (g_cb.on_apply) {
          g_cb.on_apply(state);
        }
      })));
  row1->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"恢复桌面", 132.f, 32.f, mx::ui::ButtonVariant::Secondary, [] {
        if (g_cb.on_restore_desktop) {
          g_cb.on_restore_desktop();
        }
      })));
  row1->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"添加快捷方式", 132.f, 32.f, mx::ui::ButtonVariant::Secondary, [] {
        if (g_cb.on_add_shortcut) {
          g_cb.on_add_shortcut();
        }
      })));
  root->AddChild(std::unique_ptr<mx::ui::Row>(row1));

  auto* row2 = new mx::ui::Row();
  row2->spacing(10.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(36.f);
  row2->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"关闭", 132.f, 32.f, mx::ui::ButtonVariant::Secondary,
      [&window] { window.EndModal(IDCANCEL); })));
  row2->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"退出应用", 132.f, 32.f, mx::ui::ButtonVariant::Danger, [] {
        if (g_cb.on_exit_app) {
          g_cb.on_exit_app();
        }
      })));
  root->AddChild(std::unique_ptr<mx::ui::Row>(row2));

  window.SetRoot(std::move(root));
  window.RunModal();
  g_settings_win = nullptr;
  if (g_cb.on_closed) {
    g_cb.on_closed();
  }
}

}  // namespace ui
}  // namespace family_shell
