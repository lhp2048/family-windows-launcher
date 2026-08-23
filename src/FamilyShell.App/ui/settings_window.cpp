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
  g_settings_win->ShowToast(MakeAppToast(text, kind));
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

  bool protected_unlocked = false;
  int active_tab = 0;  // 0 general, 1 advanced, 2 taskbar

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
  auto* tab_taskbar = new mx::ui::Button();
  tab_taskbar->text(L"任务栏")
      .preferred_size(88.f, 32.f)
      .variant(mx::ui::ButtonVariant::Secondary);
  tab_row->AddChild(std::unique_ptr<mx::ui::Button>(tab_general));
  tab_row->AddChild(std::unique_ptr<mx::ui::Button>(tab_advanced));
  tab_row->AddChild(std::unique_ptr<mx::ui::Button>(tab_taskbar));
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
  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_sys));
  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(task_custom));

  auto* running_apps = new mx::ui::Checkbox();
  running_apps->text(L"显示运行中应用")
      .font_size(14.f)
      .checked(state.taskbar_show_running_apps);
  running_apps->fill_width().fixed_height(34.f);
  running_apps->on_changed([&state, running_apps](bool on) {
    if (!state.taskbar_custom) {
      running_apps->checked(state.taskbar_show_running_apps);
      return;
    }
    state.taskbar_show_running_apps = on;
  });
  advanced->AddChild(std::unique_ptr<mx::ui::Checkbox>(running_apps));

  auto sync_running_apps_ui = [running_apps, &state]() {
    if (state.taskbar_custom) {
      running_apps->text(L"显示运行中应用");
    } else {
      running_apps->text(L"显示运行中应用（需自研任务栏）");
      running_apps->checked(state.taskbar_show_running_apps);
    }
  };
  sync_running_apps_ui();

  task_sys->on_changed([&state, task_sys, task_custom, sync_running_apps_ui](bool on) {
    if (on) {
      state.taskbar_custom = false;
      task_custom->checked(false);
    } else if (!state.taskbar_custom) {
      task_sys->checked(true);
    }
    sync_running_apps_ui();
  });
  task_custom->on_changed([&state, task_sys, task_custom, sync_running_apps_ui](bool on) {
    if (on) {
      state.taskbar_custom = true;
      task_sys->checked(false);
    } else if (state.taskbar_custom) {
      task_custom->checked(true);
    }
    sync_running_apps_ui();
  });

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

  // --- Taskbar tray page (password) ---
  auto* taskbar = new mx::ui::Column();
  taskbar->spacing(8.f).fill_width().fill_height();
  taskbar->set_visible(false);
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"设置", state.taskbar_tray.showSettings, &state.taskbar_tray.showSettings)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"应用窗口", state.taskbar_tray.showApps, &state.taskbar_tray.showApps)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"窗口视图", state.taskbar_tray.showWindows, &state.taskbar_tray.showWindows)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"显示桌面", state.taskbar_tray.showDesktop, &state.taskbar_tray.showDesktop)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"WiFi", state.taskbar_tray.showWifi, &state.taskbar_tray.showWifi)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"扬声器", state.taskbar_tray.showVolume, &state.taskbar_tray.showVolume)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"时间", state.taskbar_tray.showClock, &state.taskbar_tray.showClock)));
  taskbar->AddChild(std::unique_ptr<mx::ui::Checkbox>(MakeToggle(
      L"电池", state.taskbar_tray.showBattery, &state.taskbar_tray.showBattery)));

  body->AddChild(std::unique_ptr<mx::ui::Column>(general));
  body->AddChild(std::unique_ptr<mx::ui::Column>(advanced));
  body->AddChild(std::unique_ptr<mx::ui::Column>(taskbar));

  auto show_tab = [&window, &protected_unlocked, &active_tab, general, advanced,
                   taskbar, tab_general, tab_advanced, tab_taskbar](int tab) {
    if (tab == 1 || tab == 2) {
      if (!protected_unlocked) {
        const wchar_t* title =
            tab == 1 ? L"解锁高级设置" : L"解锁任务栏设置";
        if (!g_cb.on_require_auth || !g_cb.on_require_auth(title)) {
          return;
        }
        protected_unlocked = true;
      }
    }
    active_tab = tab;
    general->set_visible(tab == 0);
    advanced->set_visible(tab == 1);
    taskbar->set_visible(tab == 2);
    StyleTab(tab_general, tab == 0);
    StyleTab(tab_advanced, tab == 1);
    StyleTab(tab_taskbar, tab == 2);
    window.Invalidate();
  };

  tab_general->on_click([show_tab] { show_tab(0); });
  tab_advanced->on_click([show_tab] { show_tab(1); });
  tab_taskbar->on_click([show_tab] { show_tab(2); });

  auto apply_fn = [&window, &state] {
    if (g_cb.on_apply) {
      g_cb.on_apply(state);
    }
    window.ShowToast(
        MakeAppToast(L"设置已应用", mx::ui::ToastVariant::Success, 2.f));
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
      [&protected_unlocked] {
        if (!protected_unlocked) {
          if (!g_cb.on_require_auth || !g_cb.on_require_auth(L"关闭应用")) {
            return;
          }
          protected_unlocked = true;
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
