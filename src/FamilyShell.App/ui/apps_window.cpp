#include "ui/apps_window.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "base/at_exit.h"
#include "gfx/canvas.h"
#include "gfx/color.h"
#include "gfx/font.h"
#include "gfx/rect.h"
#include "view_framework/app/event.h"
#include "view_framework/app/keyboard_codes_win.h"
#include "view_framework/view.h"
#include "view_framework/widget/widget_win.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kAppsW = 780;
constexpr int kAppsH = 560;
constexpr int kHeaderH = 56;
constexpr int kContentTopPad = 12;
constexpr int kContentBottomPad = 24;
constexpr int kScrollW = 6;
constexpr int kScrollMargin = 6;
constexpr int kIconSize = 48;
constexpr int kCellPad = 64;
constexpr int kCmdOpen = 4101;
constexpr int kCmdFav = 4102;

AppsWindowCallbacks g_cb = {};
view::WidgetWin* g_widget = NULL;
class AppsView;
AppsView* g_view = NULL;
bool g_in_context_menu = false;

gfx::Rect TabRect(int tab) {
  const int w = 72;
  const int gap = 8;
  return gfx::Rect(24 + tab * (w + gap), 12, w, 32);
}

gfx::Rect LoadRect(int width) {
  return gfx::Rect(width - 100, 12, 76, 32);
}

class AppsView : public view::View {
 public:
  AppsView()
      : scroll_y_(0),
        hover_(-1),
        selected_(-1),
        scroll_drag_(false),
        scroll_drag_from_y_(0),
        scroll_drag_from_pos_(0),
        last_click_ticks_(0),
        last_click_index_(-1) {
    SetFocusable(true);
  }

  virtual ~AppsView() {
    if (g_view == this) {
      g_view = NULL;
    }
  }

  void ResetInteraction() {
    hover_ = -1;
    selected_ = -1;
    scroll_y_ = 0;
    scroll_drag_ = false;
  }

  void ClampScroll() {
    const int max_pos = ScrollMax();
    if (scroll_y_ < 0) {
      scroll_y_ = 0;
    }
    if (scroll_y_ > max_pos) {
      scroll_y_ = max_pos;
    }
  }

  virtual void Paint(gfx::Canvas* canvas) {
    const gfx::Rect lb = GetLocalBounds(false);
    canvas->FillRectInt(gfx::Color(14, 16, 20), 0, 0, lb.width(), lb.height());

    ContentMetrics m = ComputeMetrics();
    const size_t count = ItemCount();

    if (count == 0 && !(g_cb.is_loading && g_cb.is_loading())) {
      gfx::Font tip_font(L"Segoe UI", 14);
      const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
      const wchar_t* tip = (tab == kAppsTabFav)
                               ? L"暂无常用应用，到「全部」右键加入常用"
                               : L"暂无应用，可点击「加载」刷新";
      canvas->DrawStringInt(tip, tip_font, gfx::Color(120, 130, 140), 40, kHeaderH,
                            lb.width() - 80, lb.height() - kHeaderH,
                            gfx::Canvas::TEXT_ALIGN_CENTER);
    }

    // Icons + labels + hover all via GDI on the platform HDC. Mixing GDI+ text
    // after EndPlatformPaint can fail to show under AuraLite's canvas.
    HDC hdc = canvas->BeginPlatformPaint();
    if (hdc) {
      HRGN clip = CreateRectRgn(0, kHeaderH, lb.width(), lb.height() - kContentBottomPad);
      SelectClipRgn(hdc, clip);
      SetBkMode(hdc, TRANSPARENT);
      HFONT title_font =
          CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                      DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
      HFONT old_font = title_font ? static_cast<HFONT>(SelectObject(hdc, title_font)) : NULL;
      for (size_t i = 0; i < count; ++i) {
        gfx::Rect cell = CellRect(static_cast<int>(i), m);
        if (cell.bottom() < kHeaderH || cell.y() > lb.height() - kContentBottomPad) {
          continue;
        }
        DrawCellGdi(hdc, static_cast<int>(i), cell);
      }
      if (old_font) {
        SelectObject(hdc, old_font);
      }
      if (title_font) {
        DeleteObject(title_font);
      }
      SelectClipRgn(hdc, NULL);
      DeleteObject(clip);
      canvas->EndPlatformPaint(hdc);
    }

    DrawScrollbar(canvas);
    DrawHeader(canvas);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, lb.width(), 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, lb.height() - 1, lb.width(), 1);
    canvas->FillRectInt(gfx::Color(92, 110, 136), 0, 0, 1, lb.height());
    canvas->FillRectInt(gfx::Color(92, 110, 136), lb.width() - 1, 0, 1, lb.height());
  }

  virtual bool OnMousePressed(const view::MouseEvent& event) {
    RequestFocus();
    const int x = event.x();
    const int y = event.y();

    if (event.IsLeftMouseButton()) {
      gfx::Rect thumb;
      if (ScrollThumbRect(&thumb) && x >= thumb.x() - 2 && x < thumb.right() + 2 &&
          y >= thumb.y() && y < thumb.bottom()) {
        scroll_drag_ = true;
        scroll_drag_from_y_ = y;
        scroll_drag_from_pos_ = scroll_y_;
        return true;
      }
      gfx::Rect track;
      ScrollTrackRect(&track);
      gfx::Rect page_thumb;
      if (ScrollMax() > 0 && ScrollThumbRect(&page_thumb) && x >= track.x() - 2 &&
          x < track.right() + 2 && y >= track.y() && y < track.bottom()) {
        if (y < page_thumb.y()) {
          ScrollBy(-(track.height()));
        } else if (y >= page_thumb.bottom()) {
          ScrollBy(track.height());
        }
        return true;
      }

      for (int t = 0; t < 2; ++t) {
        if (TabRect(t).Contains(x, y)) {
          if (g_cb.set_tab) {
            g_cb.set_tab(t);
          }
          ResetInteraction();
          SchedulePaint();
          return true;
        }
      }
      if (HitLoad(x, y)) {
        return true;
      }
      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        SchedulePaint();
      }
      return true;
    }

    if (event.IsRightMouseButton()) {
      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        SchedulePaint();
        ShowContextMenu(x, y, idx);
      }
      return true;
    }
    return false;
  }

  virtual void OnMouseReleased(const view::MouseEvent& event, bool canceled) {
    if (scroll_drag_) {
      scroll_drag_ = false;
      SchedulePaint();
      return;
    }
    if (canceled || !event.IsLeftMouseButton()) {
      return;
    }
    const int x = event.x();
    const int y = event.y();
    if (HitLoad(x, y)) {
      if (g_cb.on_load) {
        g_cb.on_load();
      }
      SchedulePaint();
      return;
    }
    const int idx = HitItem(x, y);
    if (idx >= 0) {
      const DWORD now = GetTickCount();
      const bool is_dbl =
          (idx == last_click_index_) &&
          (now - last_click_ticks_ <= static_cast<DWORD>(GetDoubleClickTime()));
      last_click_ticks_ = now;
      last_click_index_ = idx;
      selected_ = idx;
      if (is_dbl) {
        LaunchIndex(idx);
      }
      SchedulePaint();
    }
  }

  virtual void OnMouseMoved(const view::MouseEvent& event) {
    if (scroll_drag_) {
      gfx::Rect track;
      ScrollTrackRect(&track);
      gfx::Rect thumb;
      if (!ScrollThumbRect(&thumb)) {
        return;
      }
      const int travel = track.height() - thumb.height();
      const int max_pos = ScrollMax();
      if (travel <= 0 || max_pos <= 0) {
        return;
      }
      const int dy = event.y() - scroll_drag_from_y_;
      scroll_y_ = scroll_drag_from_pos_ + (dy * max_pos) / travel;
      ClampScroll();
      SchedulePaint();
      return;
    }
    const int hot = HitItem(event.x(), event.y());
    if (hot != hover_) {
      hover_ = hot;
      SchedulePaint();
    }
  }

  virtual void OnMouseExited(const view::MouseEvent& event) {
    (void)event;
    if (hover_ != -1) {
      hover_ = -1;
      SchedulePaint();
    }
  }

  virtual bool OnMouseWheel(const view::MouseWheelEvent& e) {
    ScrollBy(-(e.GetOffset() / WHEEL_DELTA) * 48);
    return true;
  }

  virtual bool OnKeyPressed(const view::KeyEvent& e) {
    const int key = e.GetKeyCode();
    if (key == view::VKEY_ESCAPE) {
      HideAppsWindow();
      return true;
    }
    if (key == view::VKEY_LEFT) {
      MoveSelection(-1, 0);
      return true;
    }
    if (key == view::VKEY_RIGHT) {
      MoveSelection(1, 0);
      return true;
    }
    if (key == view::VKEY_UP) {
      MoveSelection(0, -1);
      return true;
    }
    if (key == view::VKEY_DOWN) {
      MoveSelection(0, 1);
      return true;
    }
    if (key == view::VKEY_RETURN) {
      if (selected_ >= 0) {
        LaunchIndex(selected_);
      }
      return true;
    }
    if (key == view::VKEY_PRIOR) {
      ScrollBy(-200);
      return true;
    }
    if (key == view::VKEY_NEXT) {
      ScrollBy(200);
      return true;
    }
    return false;
  }

 private:
  struct ContentMetrics {
    int cols;
    int cell_w;
    int cell_h;
    int start_x;
    int start_y;
  };

  size_t ItemCount() const {
    return g_cb.item_count ? g_cb.item_count() : 0;
  }

  ContentMetrics ComputeMetrics() const {
    ContentMetrics m = {};
    const gfx::Rect lb = GetLocalBounds(false);
    const int count = static_cast<int>(ItemCount());
    const int gutter = kScrollMargin * 2 + kScrollW + 8;
    const int area_w = (lb.width() > gutter) ? (lb.width() - gutter) : lb.width();
    m.cell_h = kIconSize + kCellPad;

    m.cols = 6;
    if (count > 0 && count < 6) {
      m.cols = count;
    }
    if (m.cols < 1) {
      m.cols = 1;
    }

    m.cell_w = (area_w > 40) ? (area_w / 6) : 100;
    if (count > 0 && count < 6) {
      m.cell_w = m.cell_w > 120 ? m.cell_w : 120;
      if (m.cell_w * m.cols > area_w && m.cols > 0) {
        m.cell_w = area_w / m.cols;
      }
    } else {
      m.cell_w = (area_w > 40) ? (area_w / m.cols) : 100;
    }

    const int rows = count > 0 ? (count + m.cols - 1) / m.cols : 0;
    const int grid_w = m.cols * m.cell_w;
    const int grid_h = rows * m.cell_h;
    m.start_x = (area_w - grid_w) / 2;
    const int avail_h = lb.height() - kHeaderH - kContentTopPad - kContentBottomPad;
    int pad_y = 0;
    if (rows > 0 && grid_h < avail_h) {
      pad_y = (avail_h - grid_h) / 2;
    }
    m.start_y = kHeaderH + kContentTopPad + pad_y - scroll_y_;
    return m;
  }

  int ContentHeight() const {
    const gfx::Rect lb = GetLocalBounds(false);
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    const int rows = count > 0 ? (count + m.cols - 1) / m.cols : 0;
    const int grid_h = rows * m.cell_h;
    const int padded =
        kHeaderH + kContentTopPad + grid_h + kContentBottomPad;
    if (padded <= lb.height()) {
      return lb.height();
    }
    return padded;
  }

  int ScrollMax() const {
    const int content_h = ContentHeight();
    const int h = height();
    return (content_h > h) ? (content_h - h) : 0;
  }

  void ScrollTrackRect(gfx::Rect* out) const {
    *out = gfx::Rect(width() - kScrollMargin - kScrollW, kHeaderH + kContentTopPad, kScrollW,
                     height() - kHeaderH - kContentTopPad - kContentBottomPad);
  }

  bool ScrollThumbRect(gfx::Rect* out) const {
    const int max_pos = ScrollMax();
    gfx::Rect track;
    ScrollTrackRect(&track);
    if (max_pos <= 0 || track.height() <= 0) {
      return false;
    }
    const int content_h = ContentHeight();
    int thumb_h = track.height() * height() / content_h;
    if (thumb_h < 24) {
      thumb_h = 24;
    }
    if (thumb_h > track.height()) {
      thumb_h = track.height();
    }
    const int travel = track.height() - thumb_h;
    const int top =
        track.y() + ((max_pos > 0 && travel > 0) ? (scroll_y_ * travel) / max_pos : 0);
    *out = gfx::Rect(track.x(), top, track.width(), thumb_h);
    return true;
  }

  void ScrollBy(int delta) {
    scroll_y_ += delta;
    ClampScroll();
    SchedulePaint();
  }

  gfx::Rect CellRect(int index, const ContentMetrics& m) const {
    const int col = index % m.cols;
    const int row = index / m.cols;
    return gfx::Rect(m.start_x + col * m.cell_w + 6, m.start_y + row * m.cell_h + 4,
                     m.cell_w - 12, m.cell_h - 8);
  }

  int HitItem(int x, int y) const {
    if (y < kHeaderH) {
      return -1;
    }
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    for (int i = 0; i < count; ++i) {
      if (CellRect(i, m).Contains(x, y)) {
        return i;
      }
    }
    return -1;
  }

  bool HitLoad(int x, int y) const {
    const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
    if (tab != kAppsTabAll || (g_cb.is_loading && g_cb.is_loading())) {
      return false;
    }
    return LoadRect(width()).Contains(x, y);
  }

  void LaunchIndex(int index) {
    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }
    if (g_cb.on_launch) {
      g_cb.on_launch(path);
    }
  }

  void MoveSelection(int dx, int dy) {
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    if (count <= 0 || m.cols <= 0) {
      return;
    }
    int idx = selected_;
    if (idx < 0) {
      idx = 0;
    } else {
      const int col = idx % m.cols;
      const int row = idx / m.cols;
      int ncol = col + dx;
      int nrow = row + dy;
      if (ncol < 0) {
        ncol = 0;
      }
      if (ncol >= m.cols) {
        ncol = m.cols - 1;
      }
      if (nrow < 0) {
        nrow = 0;
      }
      idx = nrow * m.cols + ncol;
      if (idx >= count) {
        idx = count - 1;
      }
    }
    selected_ = idx;
    EnsureSelectionVisible();
    SchedulePaint();
  }

  void EnsureSelectionVisible() {
    if (selected_ < 0) {
      return;
    }
    ContentMetrics m = ComputeMetrics();
    if (m.cols <= 0) {
      return;
    }
    const gfx::Rect cell = CellRect(selected_, m);
    const int view_top = kHeaderH + kContentTopPad;
    const int view_bottom = height() - kContentBottomPad;
    if (cell.y() < view_top) {
      scroll_y_ -= (view_top - cell.y());
    } else if (cell.bottom() > view_bottom) {
      scroll_y_ += (cell.bottom() - view_bottom);
    }
    ClampScroll();
  }

  void ShowContextMenu(int x, int y, int index) {
    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kCmdOpen, L"打开");
    const bool fav = g_cb.is_favorite && g_cb.is_favorite(path);
    AppendMenuW(menu, MF_STRING | (fav ? MF_CHECKED : MF_UNCHECKED), kCmdFav, L"常用");
    POINT pt = {x, y};
    HWND hwnd = g_widget ? g_widget->GetNativeView() : NULL;
    if (hwnd) {
      ClientToScreen(hwnd, &pt);
    }
    g_in_context_menu = true;
    const int cmd =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    g_in_context_menu = false;
    DestroyMenu(menu);
    if (cmd == kCmdOpen) {
      if (g_cb.on_launch) {
        g_cb.on_launch(path);
      }
    } else if (cmd == kCmdFav) {
      if (g_cb.on_toggle_favorite) {
        g_cb.on_toggle_favorite(path);
      }
      const int count = static_cast<int>(ItemCount());
      if (selected_ >= count) {
        selected_ = count - 1;
      }
      ClampScroll();
      SchedulePaint();
    }
  }

  void DrawHeader(gfx::Canvas* canvas) {
    const int w = width();
    canvas->FillRectInt(gfx::Color(14, 16, 20), 0, 0, w, kHeaderH);
    gfx::Font ui(L"Segoe UI", 13);
    const wchar_t* labels[2] = {L"常用", L"全部"};
    const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
    for (int t = 0; t < 2; ++t) {
      const gfx::Rect r = TabRect(t);
      const bool on = (tab == t);
      canvas->FillRectInt(on ? gfx::Color(36, 90, 140) : gfx::Color(28, 32, 38), r.x(), r.y(),
                          r.width(), r.height());
      canvas->DrawStringInt(labels[t], ui, on ? gfx::Color(235, 240, 245) : gfx::Color(150, 158, 168),
                            r.x(), r.y(), r.width(), r.height(), gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    if (tab == kAppsTabAll) {
      const gfx::Rect load = LoadRect(w);
      const bool loading = g_cb.is_loading && g_cb.is_loading();
      canvas->FillRectInt(loading ? gfx::Color(40, 44, 52) : gfx::Color(36, 90, 140), load.x(),
                          load.y(), load.width(), load.height());
      canvas->DrawStringInt(L"加载", ui,
                            loading ? gfx::Color(140, 148, 156) : gfx::Color(230, 236, 242),
                            load.x(), load.y(), load.width(), load.height(),
                            gfx::Canvas::TEXT_ALIGN_CENTER);
      if (g_cb.get_status) {
        std::wstring status;
        g_cb.get_status(&status);
        if (!status.empty()) {
          canvas->DrawStringInt(status, ui, gfx::Color(150, 160, 170), 180, 12, load.x() - 192, 32,
                                gfx::Canvas::TEXT_ALIGN_RIGHT);
        }
      }
    }
  }

  void DrawScrollbar(gfx::Canvas* canvas) {
    gfx::Rect track;
    ScrollTrackRect(&track);
    canvas->FillRectInt(gfx::Color(28, 32, 38), track.x(), track.y(), track.width(), track.height());
    gfx::Rect thumb;
    if (!ScrollThumbRect(&thumb)) {
      return;
    }
    canvas->FillRectInt(scroll_drag_ ? gfx::Color(78, 86, 98) : gfx::Color(52, 58, 68), thumb.x(),
                        thumb.y(), thumb.width(), thumb.height());
  }

  void DrawCellGdi(HDC hdc, int index, const gfx::Rect& cell) {
    const bool hot = (index == hover_);
    const bool sel = (index == selected_);
    if (hot || sel) {
      HBRUSH fill = CreateSolidBrush(sel ? RGB(32, 58, 92) : RGB(40, 48, 58));
      RECT fr = {cell.x(), cell.y(), cell.right(), cell.bottom()};
      FillRect(hdc, &fr, fill);
      DeleteObject(fill);
    }
    if (sel) {
      HPEN pen = CreatePen(PS_SOLID, 1, RGB(70, 140, 220));
      HPEN old = static_cast<HPEN>(SelectObject(hdc, pen));
      HBRUSH null_br = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
      HBRUSH old_br = static_cast<HBRUSH>(SelectObject(hdc, null_br));
      Rectangle(hdc, cell.x(), cell.y(), cell.right(), cell.bottom());
      SelectObject(hdc, old_br);
      SelectObject(hdc, old);
      DeleteObject(pen);
    }

    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }
    if (g_cb.icon_for_path) {
      HICON icon = g_cb.icon_for_path(path, kIconSize);
      if (icon) {
        const int ix = cell.x() + (cell.width() - kIconSize) / 2;
        const int iy = cell.y() + 8;
        DrawIconEx(hdc, ix, iy, icon, kIconSize, kIconSize, 0, NULL, DI_NORMAL);
      }
    }

    const int text_top = cell.y() + 8 + kIconSize + 4;
    RECT text_rc = {cell.x() + 4, text_top, cell.right() - 4, cell.bottom() - 4};
    SetTextColor(hdc, sel ? RGB(230, 238, 248) : RGB(200, 210, 220));
    DrawTextW(hdc, title.c_str(), -1, &text_rc,
              DT_CENTER | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
  }

  int scroll_y_;
  int hover_;
  int selected_;
  bool scroll_drag_;
  int scroll_drag_from_y_;
  int scroll_drag_from_pos_;
  DWORD last_click_ticks_;
  int last_click_index_;
};

class AppsWidgetWin : public view::WidgetWin {
 public:
  virtual void OnActivate(UINT action, BOOL minimized, HWND window) {
    view::WidgetWin::OnActivate(action, minimized, window);
    if (action == WA_INACTIVE && !minimized && !g_in_context_menu) {
      // Defer hide so deactivate from our own menus/dialogs settles first.
      PostMessageW(GetNativeView(), WM_APP + 77, 0, 0);
    }
  }

  virtual LRESULT OnWndProc(UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == WM_APP + 77) {
      if (!g_in_context_menu && IsVisible()) {
        HideAppsWindow();
      }
      return 0;
    }
    return view::WidgetWin::OnWndProc(message, w_param, l_param);
  }
};

void EnsureWidget() {
  if (g_widget) {
    return;
  }
  AppsWidgetWin* w = new AppsWidgetWin();
  w->set_window_style(WS_POPUP | WS_CLIPCHILDREN);
  w->set_window_ex_style(WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
  w->set_delete_on_destroy(true);
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  const int x = (sx - kAppsW) / 2;
  const int y = (sy - kAppsH) / 2;
  w->Init(NULL, gfx::Rect(x, y, kAppsW, kAppsH));
  AppsView* view = new AppsView();
  w->SetContentsView(view);
  g_widget = w;
  g_view = view;
}

}  // namespace

void SetAppsWindowCallbacks(const AppsWindowCallbacks& cb) {
  g_cb = cb;
}

void ShowAppsWindow() {
  if (g_cb.on_prepare_show) {
    g_cb.on_prepare_show();
  }
  EnsureWidget();
  if (!g_widget) {
    return;
  }
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  g_widget->SetBounds(gfx::Rect((sx - kAppsW) / 2, (sy - kAppsH) / 2, kAppsW, kAppsH));
  g_widget->SetAlwaysOnTop(true);
  g_widget->Show();
  HWND hwnd = g_widget->GetNativeView();
  if (hwnd) {
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
  }
  if (g_view) {
    g_view->RequestFocus();
    g_view->SchedulePaint();
  }
}

void HideAppsWindow() {
  if (g_cb.on_hide) {
    g_cb.on_hide();
  }
  if (g_widget) {
    g_widget->Hide();
  }
  if (g_view) {
    g_view->ResetInteraction();
  }
}

void RefreshAppsWindow() {
  if (g_view) {
    g_view->ClampScroll();
    g_view->SchedulePaint();
  }
}

bool IsAppsWindowVisible() {
  return g_widget != NULL && g_widget->IsVisible();
}

HWND GetAppsWindowHwnd() {
  return g_widget ? g_widget->GetNativeView() : NULL;
}

void DestroyAppsWindow() {
  if (!g_widget) {
    g_view = NULL;
    return;
  }
  view::WidgetWin* w = g_widget;
  g_widget = NULL;
  g_view = NULL;
  w->CloseNow();
}

}  // namespace ui
}  // namespace family_shell
