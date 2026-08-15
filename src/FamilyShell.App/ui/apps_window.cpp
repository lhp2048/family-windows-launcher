#include "ui/apps_window.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

#include <commctrl.h>

#include "auralite/async/awaiters.h"
#include "auralite/canvas.h"
#include "auralite/ui/node.h"
#include "auralite/ui/window.h"

#pragma comment(lib, "Comctl32.lib")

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
constexpr UINT_PTR kAppsSubclassId = 42;
constexpr UINT kMsgAutoHide = WM_APP + 77;

AppsWindowCallbacks g_cb = {};
std::unique_ptr<auralite::ui::Window> g_window;
class AppsPanel;
AppsPanel* g_panel = nullptr;
bool g_in_context_menu = false;
DWORD g_apps_shown_tick = 0;

struct IconPixels {
  int size = 0;
  std::vector<uint8_t> bgra;
};
std::map<std::wstring, IconPixels> g_icon_pixels;
std::map<std::wstring, std::unique_ptr<auralite::Image>> g_icon_images;

auralite::RectF R(float x, float y, float w, float h) {
  return auralite::RectF{x, y, w, h};
}

auralite::RectF R(int x, int y, int w, int h) {
  return R(static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
           static_cast<float>(h));
}

bool Contains(const auralite::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

auralite::RectF TabRect(int tab) {
  const float w = 72.f;
  const float gap = 8.f;
  return R(24.f + tab * (w + gap), 12.f, w, 32.f);
}

auralite::RectF LoadRect(float width) {
  return R(width - 100.f, 12.f, 76.f, 32.f);
}

std::vector<uint8_t> BgraFromHIcon(HICON icon, int size) {
  std::vector<uint8_t> empty;
  if (!icon || size <= 0) {
    return empty;
  }

  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = size;
  bmi.bmiHeader.biHeight = -size;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  HDC screen = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen);
  HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  ReleaseDC(nullptr, screen);
  if (!dc || !dib || !bits) {
    if (dib) {
      DeleteObject(dib);
    }
    if (dc) {
      DeleteDC(dc);
    }
    return empty;
  }

  HGDIOBJ old = SelectObject(dc, dib);
  memset(bits, 0, static_cast<size_t>(size) * static_cast<size_t>(size) * 4);
  DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
  SelectObject(dc, old);

  const int stride = size * 4;
  std::vector<uint8_t> pixels(static_cast<size_t>(stride) * static_cast<size_t>(size));
  memcpy(pixels.data(), bits, pixels.size());
  DeleteDC(dc);
  DeleteObject(dib);

  for (size_t i = 0; i < pixels.size(); i += 4) {
    uint8_t b = pixels[i + 0];
    uint8_t g = pixels[i + 1];
    uint8_t r = pixels[i + 2];
    uint8_t a = pixels[i + 3];
    if (a == 0 && (b | g | r) != 0) {
      a = 255;
    }
    pixels[i + 0] = static_cast<uint8_t>((b * a) / 255);
    pixels[i + 1] = static_cast<uint8_t>((g * a) / 255);
    pixels[i + 2] = static_cast<uint8_t>((r * a) / 255);
    pixels[i + 3] = a;
  }
  return pixels;
}

const IconPixels* CachedIconPixels(const std::wstring& path, int size) {
  if (path.empty() || size <= 0 || !g_cb.icon_for_path) {
    return nullptr;
  }
  auto it = g_icon_pixels.find(path);
  if (it != g_icon_pixels.end() && it->second.size == size && !it->second.bgra.empty()) {
    return &it->second;
  }
  HICON icon = g_cb.icon_for_path(path, size);
  if (!icon) {
    return nullptr;
  }
  IconPixels entry;
  entry.size = size;
  entry.bgra = BgraFromHIcon(icon, size);
  if (entry.bgra.empty()) {
    return nullptr;
  }
  g_icon_pixels[path] = std::move(entry);
  g_icon_images.erase(path);
  return &g_icon_pixels[path];
}

auralite::Image* CachedIconImage(auralite::Canvas& canvas, const std::wstring& path,
                                 int size) {
  const IconPixels* px = CachedIconPixels(path, size);
  if (!px) {
    return nullptr;
  }
  auto it = g_icon_images.find(path);
  if (it != g_icon_images.end() && it->second && !it->second->empty()) {
    return it->second.get();
  }
  auto img = std::make_unique<auralite::Image>();
  if (!img->CreateFromBgra(canvas, static_cast<UINT>(size), static_cast<UINT>(size),
                           px->bgra.data(), static_cast<UINT>(size * 4))) {
    return nullptr;
  }
  auralite::Image* raw = img.get();
  g_icon_images[path] = std::move(img);
  return raw;
}

void ClearIconGpuCache() {
  g_icon_images.clear();
}

LRESULT CALLBACK AppsWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    if (action == WA_INACTIVE && !minimized && !g_in_context_menu) {
      if (GetTickCount() - g_apps_shown_tick >= 500) {
        PostMessageW(hwnd, kMsgAutoHide, 0, 0);
      }
    }
  } else if (msg == kMsgAutoHide) {
    if (!g_in_context_menu && IsWindowVisible(hwnd)) {
      if (GetTickCount() - g_apps_shown_tick >= 500) {
        HideAppsWindow();
      }
    }
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void StyleAppsWindow(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  LONG style = GetWindowLongW(hwnd, GWL_STYLE);
  style &= ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
             WS_MAXIMIZEBOX | WS_SYSMENU);
  style |= WS_POPUP | WS_CLIPCHILDREN;
  SetWindowLongW(hwnd, GWL_STYLE, style);
  LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  SetWindowLongW(hwnd, GWL_EXSTYLE, ex);
  SetWindowSubclass(hwnd, AppsWndSubclass, kAppsSubclassId, 0);
}

void LogApps(const wchar_t* msg) {
  wchar_t path[MAX_PATH] = {};
  if (!GetTempPathW(MAX_PATH, path)) {
    return;
  }
  wcscat_s(path, L"familyshell_apps.log");
  FILE* f = nullptr;
  if (_wfopen_s(&f, path, L"a, ccs=UTF-8") != 0 || !f) {
    return;
  }
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  fwprintf(f, L"%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
           msg ? msg : L"");
  fclose(f);
}

class AppsPanel : public auralite::ui::Node {
 public:
  AppsPanel() {
    set_focusable(true);
    fill_width().fill_height();
  }

  ~AppsPanel() override {
    if (g_panel == this) {
      g_panel = nullptr;
    }
  }

  void ResetInteraction() {
    hover_ = -1;
    hot_tab_ = -1;
    hot_load_ = false;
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

  void RequestRepaint() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  auralite::ui::SizeF Measure(float max_w, float max_h) override {
    return ResolveSize(max_w, max_h, max_w, max_h);
  }

  void Paint(auralite::Canvas& canvas) override {
    const float w = bounds_.w;
    const float h = bounds_.h;
    canvas.FillRect(bounds_, auralite::ColorF::FromRgb(14, 16, 20));

    ContentMetrics m = ComputeMetrics();
    const size_t count = ItemCount();

    if (count == 0 && !(g_cb.is_loading && g_cb.is_loading())) {
      const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
      const wchar_t* tip = (tab == kAppsTabFav)
                               ? L"暂无常用应用，到「全部」右键加入常用"
                               : L"暂无应用，可点击「加载」刷新";
      canvas.DrawText(tip,
                      R(bounds_.x + 40.f, bounds_.y + kHeaderH, w - 80.f, h - kHeaderH),
                      auralite::ColorF::FromRgb(120, 130, 140), 14.f, L"Microsoft YaHei UI",
                      auralite::TextHAlign::Center);
    }

    for (size_t i = 0; i < count; ++i) {
      auralite::RectF cell = CellRect(static_cast<int>(i), m);
      if (cell.y + cell.h < bounds_.y + kHeaderH ||
          cell.y > bounds_.y + h - kContentBottomPad) {
        continue;
      }
      DrawCell(canvas, static_cast<int>(i), cell);
    }

    DrawScrollbar(canvas);
    DrawHeader(canvas);
    const auto border = auralite::ColorF::FromRgb(92, 110, 136);
    canvas.FillRect(R(bounds_.x, bounds_.y, w, 1.f), border);
    canvas.FillRect(R(bounds_.x, bounds_.y + h - 1.f, w, 1.f), border);
    canvas.FillRect(R(bounds_.x, bounds_.y, 1.f, h), border);
    canvas.FillRect(R(bounds_.x + w - 1.f, bounds_.y, 1.f, h), border);
  }

  void OnMouseDown(const auralite::ui::MouseEvent& event) override {
    const float x = event.x;
    const float y = event.y;

    if (event.button == auralite::ui::MouseButton::Left) {
      auralite::RectF thumb;
      if (ScrollThumbRect(&thumb) && Contains(R(thumb.x - 2.f, thumb.y, thumb.w + 4.f, thumb.h),
                                             x, y)) {
        scroll_drag_ = true;
        scroll_drag_from_y_ = static_cast<int>(y);
        scroll_drag_from_pos_ = scroll_y_;
        return;
      }
      auralite::RectF track;
      ScrollTrackRect(&track);
      auralite::RectF page_thumb;
      if (ScrollMax() > 0 && ScrollThumbRect(&page_thumb) &&
          Contains(R(track.x - 2.f, track.y, track.w + 4.f, track.h), x, y)) {
        if (y < page_thumb.y) {
          ScrollBy(-static_cast<int>(track.h));
        } else if (y >= page_thumb.y + page_thumb.h) {
          ScrollBy(static_cast<int>(track.h));
        }
        return;
      }

      for (int t = 0; t < 2; ++t) {
        auralite::RectF tab = TabRect(t);
        tab.x += bounds_.x;
        tab.y += bounds_.y;
        if (Contains(tab, x, y)) {
          if (g_cb.set_tab) {
            g_cb.set_tab(t);
          }
          ResetInteraction();
          RequestRepaint();
          return;
        }
      }
      if (HitLoad(x, y)) {
        return;
      }
      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        RequestRepaint();
      }
      return;
    }

    if (event.button == auralite::ui::MouseButton::Right) {
      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        RequestRepaint();
        ShowContextMenu(static_cast<int>(x), static_cast<int>(y), idx);
      }
    }
  }

  void OnMouseUp(const auralite::ui::MouseEvent& event) override {
    if (scroll_drag_) {
      scroll_drag_ = false;
      RequestRepaint();
      return;
    }
    if (event.button != auralite::ui::MouseButton::Left) {
      return;
    }
    const float x = event.x;
    const float y = event.y;
    if (HitLoad(x, y)) {
      if (g_cb.on_load) {
        g_cb.on_load();
      }
      RequestRepaint();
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
      RequestRepaint();
    }
  }

  void OnMouseMove(const auralite::ui::MouseEvent& event) override {
    if (scroll_drag_) {
      auralite::RectF track;
      ScrollTrackRect(&track);
      auralite::RectF thumb;
      if (!ScrollThumbRect(&thumb)) {
        return;
      }
      const int travel = static_cast<int>(track.h - thumb.h);
      const int max_pos = ScrollMax();
      if (travel <= 0 || max_pos <= 0) {
        return;
      }
      const int dy = static_cast<int>(event.y) - scroll_drag_from_y_;
      scroll_y_ = scroll_drag_from_pos_ + (dy * max_pos) / travel;
      ClampScroll();
      RequestRepaint();
      return;
    }
    const int hot = HitItem(event.x, event.y);
    const int tab = HitTab(event.x, event.y);
    const bool load = HitLoad(event.x, event.y);
    if (hot != hover_ || tab != hot_tab_ || load != hot_load_) {
      hover_ = hot;
      hot_tab_ = tab;
      hot_load_ = load;
      RequestRepaint();
    }
  }

  void OnMouseLeave(const auralite::ui::MouseEvent&) override {
    if (hover_ != -1 || hot_tab_ != -1 || hot_load_) {
      hover_ = -1;
      hot_tab_ = -1;
      hot_load_ = false;
      RequestRepaint();
    }
  }

  bool WantsMouseWheel() const override { return true; }

  void OnMouseWheel(const auralite::ui::MouseEvent& e) override {
    ScrollBy(-(e.wheel_delta / WHEEL_DELTA) * 48);
  }

  void OnKey(const auralite::ui::KeyEvent& e) override {
    if (!e.down) {
      return;
    }
    if (e.vk == VK_ESCAPE) {
      HideAppsWindow();
      return;
    }
    if (e.vk == VK_LEFT) {
      MoveSelection(-1, 0);
      return;
    }
    if (e.vk == VK_RIGHT) {
      MoveSelection(1, 0);
      return;
    }
    if (e.vk == VK_UP) {
      MoveSelection(0, -1);
      return;
    }
    if (e.vk == VK_DOWN) {
      MoveSelection(0, 1);
      return;
    }
    if (e.vk == VK_RETURN) {
      if (selected_ >= 0) {
        LaunchIndex(selected_);
      }
      return;
    }
    if (e.vk == VK_PRIOR) {
      ScrollBy(-200);
      return;
    }
    if (e.vk == VK_NEXT) {
      ScrollBy(200);
    }
  }

  void OnDeviceLost() override {
    ClearIconGpuCache();
    Node::OnDeviceLost();
  }

 private:
  struct ContentMetrics {
    int cols = 1;
    int cell_w = 100;
    int cell_h = kIconSize + kCellPad;
    int start_x = 0;
    int start_y = 0;
  };

  float Width() const { return bounds_.w; }
  float Height() const { return bounds_.h; }

  size_t ItemCount() const {
    return g_cb.item_count ? g_cb.item_count() : 0;
  }

  ContentMetrics ComputeMetrics() const {
    ContentMetrics m = {};
    const int count = static_cast<int>(ItemCount());
    const int gutter = kScrollMargin * 2 + kScrollW + 8;
    const int area_w =
        (Width() > gutter) ? (static_cast<int>(Width()) - gutter) : static_cast<int>(Width());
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
    const int avail_h =
        static_cast<int>(Height()) - kHeaderH - kContentTopPad - kContentBottomPad;
    int pad_y = 0;
    if (rows > 0 && grid_h < avail_h) {
      pad_y = (avail_h - grid_h) / 2;
    }
    m.start_y = kHeaderH + kContentTopPad + pad_y - scroll_y_;
    return m;
  }

  int ContentHeight() const {
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    const int rows = count > 0 ? (count + m.cols - 1) / m.cols : 0;
    const int grid_h = rows * m.cell_h;
    const int padded = kHeaderH + kContentTopPad + grid_h + kContentBottomPad;
    if (padded <= static_cast<int>(Height())) {
      return static_cast<int>(Height());
    }
    return padded;
  }

  int ScrollMax() const {
    const int content_h = ContentHeight();
    const int h = static_cast<int>(Height());
    return (content_h > h) ? (content_h - h) : 0;
  }

  void ScrollTrackRect(auralite::RectF* out) const {
    *out = R(bounds_.x + Width() - kScrollMargin - kScrollW,
             bounds_.y + kHeaderH + kContentTopPad, static_cast<float>(kScrollW),
             Height() - kHeaderH - kContentTopPad - kContentBottomPad);
  }

  bool ScrollThumbRect(auralite::RectF* out) const {
    const int max_pos = ScrollMax();
    auralite::RectF track;
    ScrollTrackRect(&track);
    if (max_pos <= 0 || track.h <= 0) {
      return false;
    }
    const int content_h = ContentHeight();
    int thumb_h = static_cast<int>(track.h) * static_cast<int>(Height()) / content_h;
    if (thumb_h < 24) {
      thumb_h = 24;
    }
    if (thumb_h > static_cast<int>(track.h)) {
      thumb_h = static_cast<int>(track.h);
    }
    const int travel = static_cast<int>(track.h) - thumb_h;
    const int top = static_cast<int>(track.y) +
                    ((max_pos > 0 && travel > 0) ? (scroll_y_ * travel) / max_pos : 0);
    *out = R(track.x, static_cast<float>(top), track.w, static_cast<float>(thumb_h));
    return true;
  }

  void ScrollBy(int delta) {
    scroll_y_ += delta;
    ClampScroll();
    RequestRepaint();
  }

  auralite::RectF CellRect(int index, const ContentMetrics& m) const {
    const int col = index % m.cols;
    const int row = index / m.cols;
    return R(bounds_.x + m.start_x + col * m.cell_w + 6,
             bounds_.y + m.start_y + row * m.cell_h + 4, static_cast<float>(m.cell_w - 12),
             static_cast<float>(m.cell_h - 8));
  }

  int HitItem(float x, float y) const {
    if (y < bounds_.y + kHeaderH) {
      return -1;
    }
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    for (int i = 0; i < count; ++i) {
      if (Contains(CellRect(i, m), x, y)) {
        return i;
      }
    }
    return -1;
  }

  int HitTab(float x, float y) const {
    for (int t = 0; t < 2; ++t) {
      auralite::RectF tab = TabRect(t);
      tab.x += bounds_.x;
      tab.y += bounds_.y;
      if (Contains(tab, x, y)) {
        return t;
      }
    }
    return -1;
  }

  bool HitLoad(float x, float y) const {
    const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
    if (tab != kAppsTabAll || (g_cb.is_loading && g_cb.is_loading())) {
      return false;
    }
    auralite::RectF load = LoadRect(Width());
    load.x += bounds_.x;
    load.y += bounds_.y;
    return Contains(load, x, y);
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
    RequestRepaint();
  }

  void EnsureSelectionVisible() {
    if (selected_ < 0) {
      return;
    }
    ContentMetrics m = ComputeMetrics();
    if (m.cols <= 0) {
      return;
    }
    const auralite::RectF cell = CellRect(selected_, m);
    const float view_top = bounds_.y + kHeaderH + kContentTopPad;
    const float view_bottom = bounds_.y + Height() - kContentBottomPad;
    if (cell.y < view_top) {
      scroll_y_ -= static_cast<int>(view_top - cell.y);
    } else if (cell.y + cell.h > view_bottom) {
      scroll_y_ += static_cast<int>(cell.y + cell.h - view_bottom);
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
    HWND hwnd = g_window ? g_window->hwnd() : nullptr;
    if (hwnd) {
      ClientToScreen(hwnd, &pt);
    }
    g_in_context_menu = true;
    const int cmd =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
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
      RequestRepaint();
    }
  }

  void DrawHeader(auralite::Canvas& canvas) {
    canvas.FillRect(R(bounds_.x, bounds_.y, Width(), static_cast<float>(kHeaderH)),
                    auralite::ColorF::FromRgb(14, 16, 20));
    const wchar_t* labels[2] = {L"常用", L"全部"};
    const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
    for (int t = 0; t < 2; ++t) {
      auralite::RectF r = TabRect(t);
      r.x += bounds_.x;
      r.y += bounds_.y;
      const bool on = (tab == t);
      const bool hot = (hot_tab_ == t);
      auralite::ColorF fill = auralite::ColorF::FromRgb(28, 32, 38);
      if (on) {
        fill = hot ? auralite::ColorF::FromRgb(48, 110, 170)
                   : auralite::ColorF::FromRgb(36, 90, 140);
      } else if (hot) {
        fill = auralite::ColorF::FromRgb(50, 56, 66);
      }
      canvas.FillRect(r, fill);
      canvas.DrawText(labels[t], r,
                      on || hot ? auralite::ColorF::FromRgb(235, 240, 245)
                                : auralite::ColorF::FromRgb(150, 158, 168),
                      13.f, L"Segoe UI", auralite::TextHAlign::Center);
    }
    if (tab == kAppsTabAll) {
      auralite::RectF load = LoadRect(Width());
      load.x += bounds_.x;
      load.y += bounds_.y;
      const bool loading = g_cb.is_loading && g_cb.is_loading();
      auralite::ColorF fill = auralite::ColorF::FromRgb(36, 90, 140);
      if (loading) {
        fill = auralite::ColorF::FromRgb(40, 44, 52);
      } else if (hot_load_) {
        fill = auralite::ColorF::FromRgb(48, 110, 170);
      }
      canvas.FillRect(load, fill);
      canvas.DrawText(L"加载", load,
                      loading ? auralite::ColorF::FromRgb(140, 148, 156)
                              : auralite::ColorF::FromRgb(230, 236, 242),
                      13.f, L"Segoe UI", auralite::TextHAlign::Center);
      if (g_cb.get_status) {
        std::wstring status;
        g_cb.get_status(&status);
        if (!status.empty()) {
          canvas.DrawText(status,
                          R(bounds_.x + 180.f, bounds_.y + 12.f, load.x - bounds_.x - 192.f, 32.f),
                          auralite::ColorF::FromRgb(150, 160, 170), 13.f, L"Segoe UI",
                          auralite::TextHAlign::Right);
        }
      }
    }
  }

  void DrawScrollbar(auralite::Canvas& canvas) {
    auralite::RectF track;
    ScrollTrackRect(&track);
    canvas.FillRect(track, auralite::ColorF::FromRgb(28, 32, 38));
    auralite::RectF thumb;
    if (!ScrollThumbRect(&thumb)) {
      return;
    }
    canvas.FillRect(thumb, scroll_drag_ ? auralite::ColorF::FromRgb(78, 86, 98)
                                        : auralite::ColorF::FromRgb(52, 58, 68));
  }

  void DrawCell(auralite::Canvas& canvas, int index, const auralite::RectF& cell) {
    const bool hot = (index == hover_);
    const bool sel = (index == selected_);
    if (hot || sel) {
      canvas.FillRect(cell, sel ? auralite::ColorF::FromRgb(32, 58, 92)
                                : auralite::ColorF::FromRgb(40, 48, 58));
    }
    if (sel) {
      canvas.DrawRect(cell, auralite::ColorF::FromRgb(70, 140, 220));
    }

    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }

    const float ix = cell.x + (cell.w - kIconSize) / 2.f;
    const float iy = cell.y + 8.f;
    auralite::Image* img = CachedIconImage(canvas, path, kIconSize);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, static_cast<float>(kIconSize),
                               static_cast<float>(kIconSize)));
    } else {
      canvas.FillRect(R(ix, iy, static_cast<float>(kIconSize), static_cast<float>(kIconSize)),
                      auralite::ColorF::FromRgb(40, 44, 52));
    }

    const float text_top = cell.y + 8.f + kIconSize + 4.f;
    const float text_h = (std::max)(16.f, cell.y + cell.h - text_top - 4.f);
    canvas.DrawText(title, R(cell.x + 4.f, text_top, cell.w - 8.f, text_h),
                    sel ? auralite::ColorF::FromRgb(230, 238, 248)
                        : auralite::ColorF::FromRgb(200, 210, 220),
                    10.f, L"Microsoft YaHei UI", auralite::TextHAlign::Center);
  }

  int scroll_y_ = 0;
  int hover_ = -1;
  int hot_tab_ = -1;
  bool hot_load_ = false;
  int selected_ = -1;
  bool scroll_drag_ = false;
  int scroll_drag_from_y_ = 0;
  int scroll_drag_from_pos_ = 0;
  DWORD last_click_ticks_ = 0;
  int last_click_index_ = -1;
};

void EnsureWindow(bool force_recreate) {
  auralite::async::EnsureUiProxy();

  if (force_recreate && g_window) {
    if (g_window->hwnd()) {
      RemoveWindowSubclass(g_window->hwnd(), AppsWndSubclass, kAppsSubclassId);
    }
    g_window.reset();
    g_panel = nullptr;
  } else if (g_window) {
    HWND existing = g_window->hwnd();
    if (existing && IsWindow(existing)) {
      return;
    }
    g_window.reset();
    g_panel = nullptr;
  }

  g_window = std::make_unique<auralite::ui::Window>();
  g_window->set_quit_on_close(false);
  if (!g_window->Create(L"Family Shell Apps", kAppsW, kAppsH)) {
    g_window.reset();
    return;
  }
  StyleAppsWindow(g_window->hwnd());

  auto panel = std::make_unique<AppsPanel>();
  g_panel = panel.get();
  g_window->SetRoot(std::move(panel));
  g_window->SetFocusNode(g_panel);

  wchar_t buf[128];
  swprintf_s(buf, L"EnsureWindow hwnd=%p", g_window->hwnd());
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
  EnsureWindow(true);
  if (!g_window || !g_window->hwnd()) {
    LogApps(L"ShowAppsWindow: no window");
    return;
  }

  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  const int x = (sx - kAppsW) / 2;
  const int y = (sy - kAppsH) / 2;
  HWND hwnd = g_window->hwnd();

  g_apps_shown_tick = GetTickCount();
  LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TOPMOST);
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, kAppsW, kAppsH,
               SWP_SHOWWINDOW | SWP_FRAMECHANGED);
  ShowWindow(hwnd, SW_SHOWNORMAL);
  BringWindowToTop(hwnd);

  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  SetForegroundWindow(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
  SetActiveWindow(hwnd);
  SetFocus(hwnd);

  if (g_panel) {
    g_window->SetFocusNode(g_panel);
    g_panel->RequestRepaint();
  }
  InvalidateRect(hwnd, nullptr, FALSE);
  UpdateWindow(hwnd);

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
  if (g_window && g_window->hwnd()) {
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  if (g_panel) {
    g_panel->ResetInteraction();
  }
}

void RefreshAppsWindow() {
  g_icon_pixels.clear();
  ClearIconGpuCache();
  if (g_panel) {
    g_panel->ClampScroll();
    g_panel->RequestRepaint();
  }
}

bool IsAppsWindowVisible() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

HWND GetAppsWindowHwnd() {
  return g_window ? g_window->hwnd() : nullptr;
}

void DestroyAppsWindow() {
  g_icon_pixels.clear();
  ClearIconGpuCache();
  if (g_window && g_window->hwnd()) {
    RemoveWindowSubclass(g_window->hwnd(), AppsWndSubclass, kAppsSubclassId);
  }
  g_panel = nullptr;
  g_window.reset();
}

}  // namespace ui
}  // namespace family_shell
