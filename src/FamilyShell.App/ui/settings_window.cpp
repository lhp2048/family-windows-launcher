#include "ui/settings_window.h"

#include <functional>
#include <memory>

#include "mx/ui.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kSetW = 480;
constexpr int kSetH = 520;

SettingsWindowCallbacks g_cb = {};
mx::ui::Window* g_settings_win = nullptr;

mx::ui::Checkbox* MakeToggle(const wchar_t* label, bool initial, bool* target) {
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

void StyleTab(mx::ui::Button* btn, bool active) {
  if (!btn) {
    return;
  }
  btn->variant(active ? mx::ui::ButtonVariant::Primary
                      : mx::ui::ButtonVariant::Secondary);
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

bool ShowSettingsToast(const std::wstring& text, AppToastKind kind) {
  if (!g_settings_win || !g_settings_win->hwnd() ||
      !IsWindowVisible(g_settings_win->hwnd())) {
    return false;
  }
  auto toast = std::make_unique<mx::ui::Toast>();
  mx::ui::ToastVariant v = mx::ui::ToastVariant::Info;
  if (kind == AppToastKind::Success) {
    v = mx::ui::ToastVariant::Success;
  } else if (kind == AppToastKind::Danger) {
    v = mx::ui::ToastVariant::Danger;
  }
  toast->text(text).variant(v).duration_sec(2.2f);
  g_settings_win->ShowToast(std::move(toast));
  return true;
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
  window.set_theme("dark");
  g_settings_win = &window;

  bool advanced_unlocked = false;
  int active_tab = 0;  // 0 general, 1 advanced

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().fill_height();

  auto* bar = new mx::ui::TitleBar();
  bar->title(L"设置").close(true).minimize(false).maximize(false);
  root->AddChild(std::unique_ptr<mx::ui::TitleBar>(bar));

  auto* body = new mx::ui::Column();
  body->padding(20.f, 16.f, 20.f, 16.f).spacing(10.f).fill_width().fill_height();

  auto* tab_row = new mx::ui::Row();
  tab_row->spacing(8.f).fill_width().fixed_height(36.f).v_align(
      mx::ui::Align::Center);

  auto* tab_general = new mx::ui::Button();
  tab_general->text(L"常规")
      .preferred_size(88.f, 32.f)
      .variant(mx::ui::ButtonVariant::Primary);
  auto* tab_advanced = new mx::ui::Button();
  tab_advanced->text(L"高级")
      .preferred_size(88.f, 32.f)
      .variant(mx::ui::ButtonVariant::Secondary);
  tab_row->AddChild(std::unique_ptr<mx::ui::Button>(tab_general));
  tab_row->AddChild(std::unique_ptr<mx::ui::Button>(tab_advanced));
  body->AddChild(std::unique_ptr<mx::ui::Row>(tab_row));

  // --- General page ---
  auto* general = new mx::ui::Column();
  general->spacing(8.f).fill_width().fill_height();
  general->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"开机自启动", state.autostart, &state.autostart)));
  general->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"隐藏桌面图标", state.hide_icons, &state.hide_icons)));
  general->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"黑色桌面背景", state.black_wallpaper, &state.black_wallpaper)));
  general->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"禁用桌面右键菜单", state.disable_desktop_context,
      &state.disable_desktop_context)));

  // --- Advanced page ---
  auto* advanced = new mx::ui::Column();
  advanced->spacing(8.f).fill_width().fill_height();
  advanced->set_visible(false);

  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(
      MakeToggle(L"退出时恢复系统桌面", state.restore_on_exit,
                 &state.restore_on_exit)));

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
  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_sys));
  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_custom));

  auto* adv_row1 = new mx::ui::Row();
  adv_row1->spacing(10.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(36.f);
  adv_row1->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"恢复桌面", 132.f, 32.f, mx::ui::ButtonVariant::Secondary, [] {
        if (g_cb.on_restore_desktop) {
          g_cb.on_restore_desktop();
        }
      })));
  adv_row1->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"添加快捷方式", 132.f, 32.f, mx::ui::ButtonVariant::Secondary, [] {
        if (g_cb.on_add_shortcut) {
          g_cb.on_add_shortcut();
        }
      })));
  advanced->AddChild(std::unique_ptr<mx::ui::Row>(adv_row1));

  body->AddChild(std::unique_ptr<mx::ui::Column>(general));
  body->AddChild(std::unique_ptr<mx::ui::Column>(advanced));

  auto show_tab = [&window, &advanced_unlocked, &active_tab, general, advanced,
                   tab_general, tab_advanced](int tab) {
    if (tab == 1) {
      if (!advanced_unlocked) {
        if (!g_cb.on_require_auth || !g_cb.on_require_auth(L"解锁高级设置")) {
          return;
        }
        advanced_unlocked = true;
      }
    }
    active_tab = tab;
    general->set_visible(tab == 0);
    advanced->set_visible(tab == 1);
    StyleTab(tab_general, tab == 0);
    StyleTab(tab_advanced, tab == 1);
    window.Invalidate();
  };

  tab_general->on_click([show_tab] { show_tab(0); });
  tab_advanced->on_click([show_tab] { show_tab(1); });

  auto apply_fn = [&window, &state] {
    if (g_cb.on_apply) {
      g_cb.on_apply(state);
    }
    auto toast = std::make_unique<mx::ui::Toast>();
    toast->text(L"设置已应用")
        .variant(mx::ui::ToastVariant::Success)
        .duration_sec(2.f);
    window.ShowToast(std::move(toast));
  };

  auto* footer = new mx::ui::Row();
  footer->spacing(10.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(36.f);
  auto* apply_btn = MakeButton(L"应用", 120.f, 32.f, mx::ui::ButtonVariant::Primary,
                               apply_fn);
  apply_btn->is_default(true).accelerator("Ctrl+S").tooltip(L"应用设置 (Ctrl+S)");
  footer->AddChild(std::unique_ptr<mx::ui::Button>(apply_btn));
  footer->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"关闭", 120.f, 32.f, mx::ui::ButtonVariant::Secondary,
      [&window] { window.EndModal(IDCANCEL); })));
  footer->AddChild(std::unique_ptr<mx::ui::Button>(MakeButton(
      L"关闭应用", 120.f, 32.f, mx::ui::ButtonVariant::Danger,
      [&advanced_unlocked] {
        if (!advanced_unlocked) {
          if (!g_cb.on_require_auth || !g_cb.on_require_auth(L"关闭应用")) {
            return;
          }
          advanced_unlocked = true;
        }
        if (g_cb.on_exit_app) {
          g_cb.on_exit_app();
        }
      })));
  body->AddChild(std::unique_ptr<mx::ui::Row>(footer));

  root->AddChild(std::unique_ptr<mx::ui::Column>(body));
  window.SetRoot(std::move(root));
  window.AddAccelerator("Ctrl+S", apply_fn);
  window.RunModal();
  g_settings_win = nullptr;
  if (g_cb.on_closed) {
    g_cb.on_closed();
  }
}

}  // namespace ui
}  // namespace family_shell
