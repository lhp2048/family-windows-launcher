#include "ui/settings_window.h"

#include <functional>
#include <memory>
#include <windows.h>
#include <commctrl.h>

#include "auralite/async/awaiters.h"
#include "auralite/ui/button.h"
#include "auralite/ui/checkbox.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/row.h"
#include "auralite/ui/window.h"
#include "ui/modal_loop.h"

#pragma comment(lib, "Comctl32.lib")

namespace family_shell {
namespace ui {
namespace {

constexpr int kSetW = 480;
constexpr int kSetH = 460;

SettingsWindowCallbacks g_cb = {};

LRESULT CALLBACK DialogEscSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                   UINT_PTR, DWORD_PTR) {
  if (msg == WM_KEYDOWN && wparam == VK_ESCAPE) {
    QuitModalLoop();
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void StyleDialogWindow(HWND hwnd, int w, int h) {
  if (!hwnd) {
    return;
  }
  LONG style = GetWindowLongW(hwnd, GWL_STYLE);
  style &= ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
             WS_MAXIMIZEBOX | WS_SYSMENU);
  style |= WS_POPUP | WS_CLIPCHILDREN;
  SetWindowLongW(hwnd, GWL_STYLE, style);
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TOPMOST;
  ex &= ~WS_EX_TOOLWINDOW;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_NOACTIVATE);
  SetWindowSubclass(hwnd, DialogEscSubclass, 1, 0);
}

void ActivateDialogHwnd(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  AllowSetForegroundWindow(ASFW_ANY);
  ShowWindow(hwnd, SW_SHOWNORMAL);
  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  SetActiveWindow(hwnd);
  SetFocus(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
}

auralite::ui::Checkbox* MakeToggle(const wchar_t* label, bool initial,
                                   bool* target) {
  auto* box = new auralite::ui::Checkbox();
  box->text(label).font_size(14.f).checked(initial).on_changed(
      [target](bool on) { *target = on; });
  box->fill_width().fixed_height(34.f);
  return box;
}

auralite::ui::Button* MakeButton(const wchar_t* label, float w, float h,
                                 auralite::ColorF bg, auralite::ColorF hover,
                                 auralite::ColorF pressed,
                                 std::function<void()> on_click) {
  auto* btn = new auralite::ui::Button();
  btn->text(label)
      .preferred_size(w, h)
      .bg(bg)
      .bg_hover(hover)
      .bg_pressed(pressed)
      .text_color(auralite::ColorF::FromRgb(235, 240, 245))
      .on_click(std::move(on_click));
  return btn;
}

}  // namespace

void SetSettingsWindowCallbacks(const SettingsWindowCallbacks& cb) {
  g_cb = cb;
}

void ShowSettingsWindow() {
  auralite::async::EnsureUiProxy();

  SettingsState state = {};
  if (g_cb.load_state) {
    g_cb.load_state(&state);
  }

  auralite::ui::Window window;
  window.set_quit_on_close(false);
  if (!window.Create(L"Family Shell", kSetW, kSetH)) {
    return;
  }
  StyleDialogWindow(window.hwnd(), kSetW, kSetH);

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(10.f).fill_width().fill_height();

  auto* title = new auralite::ui::Label();
  title->text(L"设置")
      .font_size(18.f)
      .align(auralite::ui::TextAlign::Center)
      .preferred_height(28.f)
      .fill_width();
  root->AddChild(std::unique_ptr<auralite::ui::Label>(title));

  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(
      MakeToggle(L"隐藏桌面图标", state.hide_icons, &state.hide_icons)));
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(
      MakeToggle(L"黑色桌面背景", state.black_wallpaper, &state.black_wallpaper)));
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(MakeToggle(
      L"禁用桌面右键菜单", state.disable_desktop_context,
      &state.disable_desktop_context)));
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(
      MakeToggle(L"开机自启动", state.autostart, &state.autostart)));
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(
      MakeToggle(L"退出时恢复系统桌面", state.restore_on_exit, &state.restore_on_exit)));

  auto* task_sys = new auralite::ui::Checkbox();
  auto* task_custom = new auralite::ui::Checkbox();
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
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(task_sys));
  root->AddChild(std::unique_ptr<auralite::ui::Checkbox>(task_custom));

  const auralite::ColorF accent = auralite::ColorF::FromRgb(36, 90, 140);
  const auralite::ColorF accent_h = auralite::ColorF::FromRgb(48, 110, 170);
  const auralite::ColorF accent_p = auralite::ColorF::FromRgb(28, 70, 120);
  const auralite::ColorF muted = auralite::ColorF::FromRgb(36, 40, 48);
  const auralite::ColorF muted_h = auralite::ColorF::FromRgb(50, 56, 66);
  const auralite::ColorF muted_p = auralite::ColorF::FromRgb(28, 32, 38);
  const auralite::ColorF danger = auralite::ColorF::FromRgb(130, 48, 48);
  const auralite::ColorF danger_h = auralite::ColorF::FromRgb(160, 60, 60);
  const auralite::ColorF danger_p = auralite::ColorF::FromRgb(100, 36, 36);

  auto* row1 = new auralite::ui::Row();
  row1->spacing(10.f).main_align(auralite::ui::Align::Center).fill_width().fixed_height(36.f);
  row1->AddChild(std::unique_ptr<auralite::ui::Button>(MakeButton(
      L"应用", 132.f, 32.f, accent, accent_h, accent_p, [&state] {
        if (g_cb.on_apply) {
          g_cb.on_apply(state);
        }
      })));
  row1->AddChild(std::unique_ptr<auralite::ui::Button>(MakeButton(
      L"恢复桌面", 132.f, 32.f, muted, muted_h, muted_p, [] {
        if (g_cb.on_restore_desktop) {
          g_cb.on_restore_desktop();
        }
      })));
  row1->AddChild(std::unique_ptr<auralite::ui::Button>(MakeButton(
      L"添加快捷方式", 132.f, 32.f, muted, muted_h, muted_p, [] {
        if (g_cb.on_add_shortcut) {
          g_cb.on_add_shortcut();
        }
      })));
  root->AddChild(std::unique_ptr<auralite::ui::Row>(row1));

  auto* row2 = new auralite::ui::Row();
  row2->spacing(10.f).main_align(auralite::ui::Align::Center).fill_width().fixed_height(36.f);
  row2->AddChild(std::unique_ptr<auralite::ui::Button>(MakeButton(
      L"关闭", 132.f, 32.f, muted, muted_h, muted_p, [] { QuitModalLoop(); })));
  row2->AddChild(std::unique_ptr<auralite::ui::Button>(MakeButton(
      L"退出应用", 132.f, 32.f, danger, danger_h, danger_p, [] {
        if (g_cb.on_exit_app) {
          g_cb.on_exit_app();
        }
      })));
  root->AddChild(std::unique_ptr<auralite::ui::Row>(row2));

  window.SetRoot(std::move(root));

  ActivateDialogHwnd(window.hwnd());
  RunModalLoop(window.hwnd());
  RemoveWindowSubclass(window.hwnd(), DialogEscSubclass, 1);

  if (g_cb.on_closed) {
    g_cb.on_closed();
  }
}

}  // namespace ui
}  // namespace family_shell
