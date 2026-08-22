#include "ui/alert_box.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "mx/ui.h"
#include "mx/ui/text_layout.h"

namespace family_shell {
namespace ui {
namespace {

constexpr float kIconSize = 48.f;
constexpr float kTitleBarH = 36.f;
constexpr float kBodyPad = 24.f;
constexpr float kBodySpacing = 16.f;
constexpr float kBtnRowH = 40.f;
constexpr float kMinInnerW = 280.f;
constexpr float kMaxInnerW = 440.f;
constexpr float kMinWinH = 168.f;
constexpr float kMaxWinH = 520.f;

enum class AlertIconKind { Info, Warning, Error };

class AlertStatusIcon : public mx::ui::Node {
 public:
  AlertStatusIcon& kind(AlertIconKind k) {
    kind_ = k;
    return *this;
  }

  mx::ui::SizeF Measure(float max_w, float max_h) override {
    return ResolveSize(max_w, max_h, kIconSize, kIconSize);
  }

  void Paint(mx::Canvas& canvas) override {
    if (!visible()) {
      return;
    }
    const auto& th = mx::ui::Theme::Active();
    mx::ColorF fill = th.accent;
    if (kind_ == AlertIconKind::Warning) {
      fill = th.warning;
    } else if (kind_ == AlertIconKind::Error) {
      fill = th.danger;
    }

    const float s = (std::min)(bounds_.w, bounds_.h);
    const float cx = bounds_.x + bounds_.w * 0.5f;
    const float cy = bounds_.y + bounds_.h * 0.5f;
    const float r = s * 0.5f;
    canvas.FillEllipse(mx::RectF{cx - r, cy - r, s, s}, fill);

    const mx::ColorF ink = th.text_on_accent;
    if (kind_ == AlertIconKind::Info) {
      const float dot = s * 0.12f;
      canvas.FillEllipse(
          mx::RectF{cx - dot * 0.5f, cy - s * 0.28f, dot, dot}, ink);
      canvas.FillRect(
          mx::RectF{cx - s * 0.055f, cy - s * 0.08f, s * 0.11f, s * 0.36f}, ink);
    } else if (kind_ == AlertIconKind::Warning) {
      canvas.FillRect(
          mx::RectF{cx - s * 0.055f, cy - s * 0.28f, s * 0.11f, s * 0.34f}, ink);
      const float dot = s * 0.12f;
      canvas.FillEllipse(
          mx::RectF{cx - dot * 0.5f, cy + s * 0.14f, dot, dot}, ink);
    } else {
      const float stroke = (std::max)(2.5f, s * 0.1f);
      const float o = s * 0.22f;
      canvas.DrawLine(cx - o, cy - o, cx + o, cy + o, ink, stroke);
      canvas.DrawLine(cx + o, cy - o, cx - o, cy + o, ink, stroke);
    }
  }

 private:
  AlertIconKind kind_ = AlertIconKind::Info;
};

float PreferInnerWidth(const std::wstring& msg, float font_size,
                      const wchar_t* font) {
  std::vector<std::wstring> paras;
  {
    std::wstring cur;
    for (size_t i = 0; i < msg.size(); ++i) {
      if (msg[i] == L'\n') {
        paras.push_back(cur);
        cur.clear();
      } else {
        cur.push_back(msg[i]);
      }
    }
    paras.push_back(cur);
  }
  float longest = 0.f;
  for (size_t i = 0; i < paras.size(); ++i) {
    if (paras[i].empty()) {
      continue;
    }
    const float w = mx::MeasureUiTextWidth(paras[i], font_size, font) + 8.f;
    if (w > longest) {
      longest = w;
    }
  }
  if (longest < kMinInnerW) {
    return kMinInnerW;
  }
  if (longest > kMaxInnerW) {
    return kMaxInnerW;
  }
  return longest;
}

void PlaceAlertHwnd(HWND hwnd, HWND owner, int pw, int ph) {
  if (!hwnd) {
    return;
  }
  int x = 0;
  int y = 0;
  HMONITOR mon = nullptr;
  bool center_owner = owner && IsWindow(owner);
  if (center_owner) {
    RECT orc = {};
    GetWindowRect(owner, &orc);
    const int ow = orc.right - orc.left;
    const int oh = orc.bottom - orc.top;
    if (ow < 32 || oh < 32) {
      center_owner = false;
    } else {
      x = orc.left + (ow - pw) / 2;
      y = orc.top + (oh - ph) / 2;
      mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    }
  }
  if (!center_owner) {
    POINT pt = {};
    GetCursorPos(&pt);
    mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  }
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (mon && GetMonitorInfoW(mon, &mi)) {
    const RECT& work = mi.rcWork;
    if (!center_owner) {
      x = work.left + (work.right - work.left - pw) / 2;
      y = work.top + (work.bottom - work.top - ph) / 2;
    }
    if (x + pw > work.right) {
      x = work.right - pw;
    }
    if (y + ph > work.bottom) {
      y = work.bottom - ph;
    }
    if (x < work.left) {
      x = work.left;
    }
    if (y < work.top) {
      y = work.top;
    }
  }
  SetWindowPos(hwnd, HWND_TOP, x, y, pw, ph, SWP_FRAMECHANGED);
}

}  // namespace

int ShowAlertBox(HWND owner, const wchar_t* text, UINT type) {
  mx::async::EnsureUiProxy();

  const bool has_cancel =
      ((type & MB_TYPEMASK) == MB_OKCANCEL) || ((type & MB_TYPEMASK) == MB_YESNO);
  const std::wstring msg = text ? text : L"";

  // Family Shell runs dark; measure with active theme font.
  const auto& th = mx::ui::Theme::Active();
  const float font_size = 13.f;
  const float inner_w = PreferInnerWidth(msg, font_size, th.font_ui.c_str());
  const float win_w = inner_w + kBodyPad * 2.f;

  // Provisional height; resized after Measure.
  const int provisional_h =
      static_cast<int>(kTitleBarH + kBodyPad * 2.f + kIconSize + kBodySpacing +
                       48.f + kBodySpacing + kBtnRowH);

  mx::ui::Window window;
  if (!window.Create(L"Family Shell", static_cast<int>(std::lround(win_w)),
                     provisional_h,
                     mx::ui::Window::WindowOptions::Dialog(owner))) {
    return IDCANCEL;
  }
  window.set_theme("dark");

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().hug_height();

  auto* bar = new mx::ui::TitleBar();
  bar->title(L"提示").close(true).minimize(false).maximize(false);
  root->AddChild(std::unique_ptr<mx::ui::TitleBar>(bar));

  auto* body_col = new mx::ui::Column();
  body_col->padding(kBodyPad)
      .spacing(kBodySpacing)
      .fill_width()
      .hug_height();

  AlertIconKind icon_kind = AlertIconKind::Info;
  if (type & MB_ICONERROR) {
    icon_kind = AlertIconKind::Error;
  } else if (type & MB_ICONWARNING) {
    icon_kind = AlertIconKind::Warning;
  }

  auto* badge_row = new mx::ui::Row();
  badge_row->h_align(mx::ui::Align::Center).fill_width().fixed_height(kIconSize);
  auto* badge = new AlertStatusIcon();
  badge->kind(icon_kind).fixed_width(kIconSize).fixed_height(kIconSize);
  badge_row->AddChild(std::unique_ptr<AlertStatusIcon>(badge));
  body_col->AddChild(std::unique_ptr<mx::ui::Row>(badge_row));

  auto* body = new mx::ui::Label();
  body->text(msg)
      .font_size(font_size)
      .align(mx::ui::TextAlign::Center)
      .wrap(true)
      .fill_width()
      .hug_height();
  body_col->AddChild(std::unique_ptr<mx::ui::Label>(body));

  auto* row = new mx::ui::Row();
  row->spacing(14.f)
      .h_align(mx::ui::Align::Center)
      .fill_width()
      .fixed_height(kBtnRowH);

  auto* ok = new mx::ui::Button();
  ok->text(L"确定")
      .preferred_size(100.f, 34.f)
      .is_default(true)
      .on_click([&] { window.EndModal(IDOK); });
  row->AddChild(std::unique_ptr<mx::ui::Button>(ok));

  if (has_cancel) {
    auto* cancel = new mx::ui::Button();
    cancel->text(L"取消")
        .preferred_size(100.f, 34.f)
        .variant(mx::ui::ButtonVariant::Secondary)
        .on_click([&] { window.EndModal(IDCANCEL); });
    row->AddChild(std::unique_ptr<mx::ui::Button>(cancel));
  }

  body_col->AddChild(std::unique_ptr<mx::ui::Row>(row));
  root->AddChild(std::unique_ptr<mx::ui::Column>(body_col));

  const mx::ui::SizeF need = root->Measure(win_w, 0.f);
  float win_h = need.h;
  if (win_h < kMinWinH) {
    win_h = kMinWinH;
  }
  if (win_h > kMaxWinH) {
    win_h = kMaxWinH;
  }

  window.SetRoot(std::move(root));
  window.SetFocusNode(ok);

  const float dpi = window.dpi();
  const int pw =
      static_cast<int>(std::ceil(mx::PxFromDip(win_w, dpi)));
  const int ph =
      static_cast<int>(std::ceil(mx::PxFromDip(win_h, dpi)));
  PlaceAlertHwnd(window.hwnd(), owner, pw, ph);
  window.RequestLayout();

  return window.RunModal();
}

}  // namespace ui
}  // namespace family_shell
