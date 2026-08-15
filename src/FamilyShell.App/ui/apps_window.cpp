#include "ui/apps_window.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <vector>

#include "base/at_exit.h"
#include "base/basic_types.h"
#include "gfx/bitmap.h"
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
DWORD g_apps_shown_tick = 0;
std::map<std::wstring, gfx::Bitmap> g_icon_bitmaps;

gfx::Rect TabRect(int tab) {
  const int w = 72;
  const int gap = 8;
  return gfx::Rect(24 + tab * (w + gap), 12, w, 32);
}

gfx::Rect LoadRect(int width) {
  return gfx::Rect(width - 100, 12, 76, 32);
}

// HICON → premul BGRA for CanvasD2D::DrawBitmapInt (no BeginPlatformPaint).
gfx::Bitmap BitmapFromHIcon(HICON icon, int size) {
  if (!icon || size <= 0) {
    return gfx::Bitmap();
  }

  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = size;
  bmi.bmiHeader.biHeight = -size;  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* bits = NULL;
  HDC screen = GetDC(NULL);
  HDC dc = CreateCompatibleDC(screen);
  HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
  ReleaseDC(NULL, screen);
  if (!dc || !dib || !bits) {
    if (dib) {
      DeleteObject(dib);
    }
    if (dc) {
      DeleteDC(dc);
    }
    return gfx::Bitmap();
  }

  HGDIOBJ old = SelectObject(dc, dib);
  memset(bits, 0, static_cast<size_t>(size) * static_cast<size_t>(size) * 4);
  DrawIconEx(dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL);
  SelectObject(dc, old);

  const int stride = size * 4;
  std::vector<uint8> pixels(static_cast<size_t>(stride) * static_cast<size_t>(size));
  memcpy(&pixels[0], bits, pixels.size());
  DeleteDC(dc);
  DeleteObject(dib);

  // DrawIconEx often leaves alpha=0 on BI_RGB; promote opaque RGB and premul.
  for (size_t i = 0; i < pixels.size(); i += 4) {
    uint8 b = pixels[i + 0];
    uint8 g = pixels[i + 1];
    uint8 r = pixels[i + 2];
    uint8 a = pixels[i + 3];
    if (a == 0 && (b | g | r) != 0) {
      a = 255;
    }
    pixels[i + 0] = static_cast<uint8>((b * a) / 255);
    pixels[i + 1] = static_cast<uint8>((g * a) / 255);
    pixels[i + 2] = static_cast<uint8>((r * a) / 255);
    pixels[i + 3] = a;
  }

  return gfx::Bitmap::CreateFromPixels(size, size, stride, pixels);
}

const gfx::Bitmap& CachedIconBitmap(const std::wstring& path, int size) {
  static const gfx::Bitmap kEmpty;
  if (path.empty() || size <= 0 || !g_cb.icon_for_path) {
    return kEmpty;
  }
  std::map<std::wstring, gfx::Bitmap>::iterator it = g_icon_bitmaps.find(path);
  if (it != g_icon_bitmaps.end()) {
    return it->second;
  }
  HICON icon = g_cb.icon_for_path(path, size);
  if (!icon) {
    return kEmpty;
  }
  gfx::Bitmap bmp = BitmapFromHIcon(icon, size);
  if (bmp.IsNull()) {
    return kEmpty;
  }
  // Keep PlatformBitmap alive so D2D's single-slot cache cannot confuse
  // freed heap addresses across icons during one Paint.
  g_icon_bitmaps[path] = bmp;
  return g_icon_bitmaps[path];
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
      gfx::Font tip_font(L"Microsoft YaHei UI", 14);
      const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
      const wchar_t* tip = (tab == kAppsTabFav)
                               ? L"暂无常用应用，到「全部」右键加入常用"
                               : L"暂无应用，可点击「加载」刷新";
      canvas->DrawStringInt(tip, tip_font, gfx::Color(120, 130, 140), 40, kHeaderH,
                            lb.width() - 80, lb.height() - kHeaderH,
                            gfx::Canvas::TEXT_ALIGN_CENTER);
    }

    // Canvas-only cells. BeginPlatformPaint mid-WM_PAINT resets the D2D
    // render-target transform and was blanking the apps window after D2D migrate.
    gfx::Font title_font(L"Microsoft YaHei UI", 10);
    for (size_t i = 0; i < count; ++i) {
      gfx::Rect cell = CellRect(static_cast<int>(i), m);
      if (cell.bottom() < kHeaderH || cell.y() > lb.height() - kContentBottomPad) {
        continue;
      }
      DrawCellCanvas(canvas, static_cast<int>(i), cell, title_font);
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

  void DrawCellCanvas(gfx::Canvas* canvas, int index, const gfx::Rect& cell,
                      const gfx::Font& title_font) {
    const bool hot = (index == hover_);
    const bool sel = (index == selected_);
    if (hot || sel) {
      canvas->FillRectInt(sel ? gfx::Color(32, 58, 92) : gfx::Color(40, 48, 58), cell.x(),
                          cell.y(), cell.width(), cell.height());
    }
    if (sel) {
      canvas->DrawRectInt(gfx::Color(70, 140, 220), cell.x(), cell.y(), cell.width(),
                          cell.height());
    }

    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }

    const int ix = cell.x() + (cell.width() - kIconSize) / 2;
    const int iy = cell.y() + 8;
    const gfx::Bitmap& bmp = CachedIconBitmap(path, kIconSize);
    if (!bmp.IsNull()) {
      canvas->DrawBitmapInt(bmp, ix, iy);
    } else {
      canvas->FillRectInt(gfx::Color(40, 44, 52), ix, iy, kIconSize, kIconSize);
    }

    const int text_top = cell.y() + 8 + kIconSize + 4;
    canvas->DrawStringInt(title, title_font,
                          sel ? gfx::Color(230, 238, 248) : gfx::Color(200, 210, 220),
                          cell.x() + 4, text_top, cell.width() - 8,
                          (std::max)(16, cell.bottom() - text_top - 4),
                          gfx::Canvas::TEXT_ALIGN_CENTER);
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
      // Opening from the NOACTIVATE strip / deferred PostTask can deliver a
      // spurious deactivate; ignore briefly after show.
      if (GetTickCount() - g_apps_shown_tick < 500) {
        return;
      }
      PostMessageW(GetNativeView(), WM_APP + 77, 0, 0);
    }
  }

  virtual LRESULT OnWndProc(UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == WM_APP + 77) {
      if (!g_in_context_menu && IsVisible()) {
        if (GetTickCount() - g_apps_shown_tick < 500) {
          return 0;
        }
        HideAppsWindow();
      }
      return 0;
    }
    return view::WidgetWin::OnWndProc(message, w_param, l_param);
  }
};

void LogApps(const wchar_t* msg) {
  wchar_t path[MAX_PATH] = {};
  if (!GetTempPathW(MAX_PATH, path)) {
    return;
  }
  wcscat_s(path, L"familyshell_apps.log");
  FILE* f = NULL;
  if (_wfopen_s(&f, path, L"a, ccs=UTF-8") != 0 || !f) {
    return;
  }
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  fwprintf(f, L"%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
           msg ? msg : L"");
  fclose(f);
}

void EnsureWidget(bool force_recreate) {
  if (force_recreate && g_widget) {
    view::WidgetWin* old = g_widget;
    g_widget = NULL;
    g_view = NULL;
    old->CloseNow();
  } else if (g_widget) {
    HWND existing = g_widget->GetNativeView();
    if (existing && IsWindow(existing)) {
      return;
    }
    g_widget = NULL;
    g_view = NULL;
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
  wchar_t buf[128];
  swprintf_s(buf, L"EnsureWidget hwnd=%p", g_widget->GetNativeView());
  LogApps(buf);
}

}  // namespace

void SetAppsWindowCallbacks(const AppsWindowCallbacks& cb) {
  g_cb = cb;
}

void ShowAppsWindow() {
  LogApps(L"ShowAppsWindow enter");
  if (g_cb.on_prepare_show) {
    g_cb.on_prepare_show();
  }
  // Always recreate: reused HWND after D2D migrate was ending up invisible /
  // unpainted even when ShowWindow succeeded.
  EnsureWidget(true);
  if (!g_widget) {
    LogApps(L"ShowAppsWindow: no widget");
    return;
  }
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  const int x = (sx - kAppsW) / 2;
  const int y = (sy - kAppsH) / 2;
  g_widget->SetBounds(gfx::Rect(x, y, kAppsW, kAppsH));

  HWND hwnd = g_widget->GetNativeView();
  if (!hwnd || !IsWindow(hwnd)) {
    LogApps(L"ShowAppsWindow: hwnd invalid after create");
    return;
  }

  g_apps_shown_tick = GetTickCount();
  LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TOPMOST);
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, kAppsW, kAppsH,
               SWP_SHOWWINDOW | SWP_FRAMECHANGED);
  ShowWindow(hwnd, SW_SHOWNORMAL);
  BringWindowToTop(hwnd);

  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  SetForegroundWindow(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
  SetActiveWindow(hwnd);
  SetFocus(hwnd);

  InvalidateRect(hwnd, NULL, FALSE);
  UpdateWindow(hwnd);
  RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);

  if (g_view) {
    g_view->RequestFocus();
    g_view->SchedulePaint();
  }

  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  wchar_t buf[256];
  swprintf_s(buf,
             L"ShowAppsWindow done hwnd=%p visible=%d fg=%d rect=(%d,%d)-(%d,%d)", hwnd,
             IsWindowVisible(hwnd) ? 1 : 0, (GetForegroundWindow() == hwnd) ? 1 : 0, wr.left,
             wr.top, wr.right, wr.bottom);
  LogApps(buf);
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
  // Shortcuts/fav changes may remap paths; drop decoded bitmaps so icons reload.
  g_icon_bitmaps.clear();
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
  g_icon_bitmaps.clear();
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
