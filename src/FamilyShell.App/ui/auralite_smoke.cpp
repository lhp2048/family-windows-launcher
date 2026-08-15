#include "ui/auralite_smoke.h"

#include <memory>
#include <windows.h>

#include "auralite/async/awaiters.h"
#include "auralite/ui/column.h"
#include "auralite/ui/label.h"
#include "auralite/ui/window.h"

namespace family_shell {
namespace ui {
namespace {

std::unique_ptr<auralite::ui::Window> g_smoke_window;

}  // namespace

void ShowAuraliteSmokeWindow() {
  auralite::async::EnsureUiProxy();
  if (g_smoke_window && g_smoke_window->hwnd() &&
      IsWindow(g_smoke_window->hwnd())) {
    ShowWindow(g_smoke_window->hwnd(), SW_SHOWNORMAL);
    SetForegroundWindow(g_smoke_window->hwnd());
    return;
  }

  g_smoke_window = std::make_unique<auralite::ui::Window>();
  if (!g_smoke_window->Create(L"Family Shell — auralite::ui smoke", 420, 240)) {
    g_smoke_window.reset();
    MessageBoxW(nullptr, L"auralite::ui::Window Create failed", L"Family Shell",
                MB_ICONERROR);
    return;
  }

  auto root = std::make_unique<auralite::ui::Column>();
  root->padding(24.f).spacing(12.f);
  auto* title = new auralite::ui::Label();
  title->text(L"auralite::ui 空窗冒烟").font_size(18.f);
  root->AddChild(std::unique_ptr<auralite::ui::Node>(title));
  auto* tip = new auralite::ui::Label();
  tip->text(L"MessageLoop 由 Family Shell 持有；未调用 Application::Run")
      .font_size(13.f);
  root->AddChild(std::unique_ptr<auralite::ui::Node>(tip));
  g_smoke_window->SetRoot(std::move(root));

  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  SetWindowPos(g_smoke_window->hwnd(), HWND_TOP, (sx - 420) / 2, (sy - 240) / 2, 420,
               240, SWP_SHOWWINDOW);
  ShowWindow(g_smoke_window->hwnd(), SW_SHOWNORMAL);
}

void DestroyAuraliteSmokeWindow() {
  g_smoke_window.reset();
}

}  // namespace ui
}  // namespace family_shell
