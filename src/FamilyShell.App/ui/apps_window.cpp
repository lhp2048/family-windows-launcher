#include "ui/apps_window.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

#include <commctrl.h>

#include "mx/ui.h"
#include "ui/shell_popup_menu.h"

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
constexpr int kMinCellW = 100;
constexpr UINT_PTR kAppsSubclassId = 42;
constexpr UINT kMsgAutoHide = WM_APP + 77;
constexpr UINT_PTR kAppsAutoHideTimerId = 9101;
constexpr UINT_PTR kAppsFgPollTimerId = 9102;
// Match window switcher; longer grace used to drop early WA_INACTIVE entirely.
constexpr DWORD kAppsAutoHideGraceMs = 300;

AppsWindowCallbacks g_cb = {};
std::unique_ptr<mx::ui::Window> g_window;
class AppsGrid;
AppsGrid* g_grid = nullptr;
mx::ui::Button* g_tab_fav = nullptr;
mx::ui::Button* g_tab_all = nullptr;
mx::ui::Button* g_tab_custom = nullptr;
mx::ui::Button* g_load_btn = nullptr;
mx::ui::Button* g_add_btn = nullptr;
mx::ui::Label* g_status = nullptr;
DWORD g_apps_shown_tick = 0;

void TryAutoHideApps(HWND hwnd);
void StopAppsAutoHideTimers(HWND hwnd);

struct IconPixels {
  int size = 0;
  std::vector<uint8_t> bgra;
};
std::map<std::wstring, IconPixels> g_icon_pixels;
std::map<std::wstring, std::unique_ptr<mx::Image>> g_icon_images;

mx::RectF R(float x, float y, float w, float h) {
  return mx::RectF{x, y, w, h};
}

mx::RectF R(int x, int y, int w, int h) {
  return R(static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
           static_cast<float>(h));
}

bool Contains(const mx::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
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

mx::Image* CachedIconImage(mx::Canvas& canvas, const std::wstring& path,
                                 int size) {
  const IconPixels* px = CachedIconPixels(path, size);
  if (!px) {
    return nullptr;
  }
  auto it = g_icon_images.find(path);
  if (it != g_icon_images.end() && it->second && !it->second->empty()) {
    return it->second.get();
  }
  auto img = std::make_unique<mx::Image>();
  if (!img->CreateFromBgra(canvas, static_cast<UINT>(size), static_cast<UINT>(size),
                           px->bgra.data(), static_cast<UINT>(size * 4))) {
    return nullptr;
  }
  mx::Image* raw = img.get();
  g_icon_images[path] = std::move(img);
  return raw;
}

void ClearIconGpuCache() {
  g_icon_images.clear();
}

mx::ui::Button* MakeHeaderButton(const wchar_t* label, float w, float h,
                                 std::function<void()> on_click,
                                 const wchar_t* tip = nullptr) {
  auto* btn = new mx::ui::Button();
  btn->text(label).preferred_size(w, h).on_click(std::move(on_click));
  if (tip && tip[0]) {
    btn->tooltip(tip);
  }
  return btn;
}

void StyleTabButton(mx::ui::Button* btn, bool active) {
  if (!btn) {
    return;
  }
  btn->variant(active ? mx::ui::ButtonVariant::Primary
                      : mx::ui::ButtonVariant::Secondary);
}

void SyncHeaderUi() {
  const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
  StyleTabButton(g_tab_fav, tab == kAppsTabFav);
  StyleTabButton(g_tab_all, tab == kAppsTabSystem);
  StyleTabButton(g_tab_custom, tab == kAppsTabCustom);

  const bool loading = g_cb.is_loading && g_cb.is_loading();
  if (g_load_btn) {
    g_load_btn->set_visible(tab == kAppsTabSystem);
    g_load_btn->set_enabled(tab == kAppsTabSystem && !loading);
    g_load_btn->variant(mx::ui::ButtonVariant::Primary);
  }
  if (g_add_btn) {
    g_add_btn->set_visible(tab == kAppsTabCustom);
  }
  if (g_status) {
    g_status->color(mx::ui::Theme::Active().text_muted);
    std::wstring status;
    if (g_cb.get_status) {
      g_cb.get_status(&status);
    }
    g_status->text(status);
  }
}

void StopAppsAutoHideTimers(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  KillTimer(hwnd, kAppsAutoHideTimerId);
  KillTimer(hwnd, kAppsFgPollTimerId);
}

void TryAutoHideApps(HWND hwnd) {
  if (!hwnd || !IsWindowVisible(hwnd) || IsShellPopupMenuOpen()) {
    return;
  }
  const DWORD elapsed = GetTickCount() - g_apps_shown_tick;
  if (elapsed < kAppsAutoHideGraceMs) {
    SetTimer(hwnd, kAppsAutoHideTimerId, kAppsAutoHideGraceMs - elapsed + 10, nullptr);
    return;
  }
  HWND fg = GetForegroundWindow();
  if (fg == hwnd) {
    return;
  }
  if (fg && (GetWindow(fg, GW_OWNER) == hwnd || IsChild(hwnd, fg))) {
    return;
  }
  HideAppsWindow();
}

LRESULT CALLBACK AppsWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                 UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    if (action == WA_INACTIVE && !minimized) {
      // Always schedule; grace is handled in TryAutoHideApps (do not drop the event).
      PostMessageW(hwnd, kMsgAutoHide, 0, 0);
    }
  } else if (msg == kMsgAutoHide) {
    TryAutoHideApps(hwnd);
    return 0;
  } else if (msg == WM_TIMER) {
    if (wparam == kAppsAutoHideTimerId) {
      KillTimer(hwnd, kAppsAutoHideTimerId);
      TryAutoHideApps(hwnd);
      return 0;
    }
    if (wparam == kAppsFgPollTimerId) {
      // Covers "shown but never activated" (SetForegroundWindow failed): no WA_INACTIVE.
      TryAutoHideApps(hwnd);
      return 0;
    }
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

class AppsGrid : public mx::ui::UserControl {
 public:
  AppsGrid() {
    set_focusable(true);
    wants_mouse_wheel(true);
    fill_width().fill_height().weight(1.f);
  }

  ~AppsGrid() override {
    if (g_grid == this) {
      g_grid = nullptr;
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

  void RequestRepaint() {
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void Paint(mx::Canvas& canvas) override {
    const float w = bounds_.w;
    const float h = bounds_.h;
    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.window_bg);

    // Clip to this control's bounds. Column's default clip_children only clips to
    // the Column itself (full client), so scrolled cells can still paint over the header.
    canvas.PushAxisAlignedClip(bounds_);

    ContentMetrics m = ComputeMetrics();
    const size_t count = ItemCount();

    if (count == 0 && !(g_cb.is_loading && g_cb.is_loading())) {
      const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
      const wchar_t* tip = L"暂无应用，可点击「加载」刷新";
      if (tab == kAppsTabFav) {
        tip = L"暂无常用应用，到「系统」或「自定义」右键加入常用";
      } else if (tab == kAppsTabCustom) {
        tip = L"暂无自定义应用，点击「添加」或空白处右键添加";
      }
      canvas.DrawText(tip, R(bounds_.x + 40.f, bounds_.y + 24.f, w - 80.f, h - 48.f),
                      th.text_muted, 14.f, th.font_ui.c_str(),
                      mx::TextHAlign::Center);
    }

    for (size_t i = 0; i < count; ++i) {
      mx::RectF cell = CellRect(static_cast<int>(i), m);
      if (cell.y + cell.h < bounds_.y || cell.y > bounds_.y + h) {
        continue;
      }
      DrawCell(canvas, static_cast<int>(i), cell);
    }

    DrawScrollbar(canvas);
    canvas.PopAxisAlignedClip();
  }

  void OnMouseDown(const mx::ui::MouseEvent& event) override {
    const float x = event.x;
    const float y = event.y;

    if (event.button == mx::ui::MouseButton::Left) {
      mx::RectF thumb;
      if (ScrollThumbRect(&thumb) &&
          Contains(R(thumb.x - 2.f, thumb.y, thumb.w + 4.f, thumb.h), x, y)) {
        scroll_drag_ = true;
        scroll_drag_from_y_ = static_cast<int>(y);
        scroll_drag_from_pos_ = scroll_y_;
        return;
      }
      mx::RectF track;
      ScrollTrackRect(&track);
      mx::RectF page_thumb;
      if (ScrollMax() > 0 && ScrollThumbRect(&page_thumb) &&
          Contains(R(track.x - 2.f, track.y, track.w + 4.f, track.h), x, y)) {
        if (y < page_thumb.y) {
          ScrollBy(-static_cast<int>(track.h));
        } else if (y >= page_thumb.y + page_thumb.h) {
          ScrollBy(static_cast<int>(track.h));
        }
        return;
      }

      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        RequestRepaint();
      }
      return;
    }

    if (event.button == mx::ui::MouseButton::Right) {
      const int idx = HitItem(x, y);
      if (idx >= 0) {
        selected_ = idx;
        RequestRepaint();
        ShowContextMenu(static_cast<int>(x), static_cast<int>(y), idx);
      } else {
        const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
        if (tab == kAppsTabCustom) {
          ShowBlankContextMenu(static_cast<int>(x), static_cast<int>(y));
        }
      }
    }
  }

  void OnMouseUp(const mx::ui::MouseEvent& event) override {
    if (scroll_drag_) {
      scroll_drag_ = false;
      RequestRepaint();
      return;
    }
    if (event.button != mx::ui::MouseButton::Left) {
      return;
    }
    const int idx = HitItem(event.x, event.y);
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

  void OnMouseMove(const mx::ui::MouseEvent& event) override {
    if (scroll_drag_) {
      mx::RectF track;
      ScrollTrackRect(&track);
      mx::RectF thumb;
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
    if (hot != hover_) {
      hover_ = hot;
      RequestRepaint();
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (hover_ != -1) {
      hover_ = -1;
      RequestRepaint();
    }
  }

  void OnMouseWheel(const mx::ui::MouseEvent& e) override {
    ScrollBy(-(e.wheel_delta / WHEEL_DELTA) * 48);
  }

  void OnKey(const mx::ui::KeyEvent& e) override {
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
    UserControl::OnDeviceLost();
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

    // Fixed cell width; fewer icons leave empty space (do not stretch cells).
    m.cell_w = kMinCellW;
    const int max_cols = (std::max)(1, area_w / m.cell_w);
    m.cols = max_cols;
    if (count > 0 && count < m.cols) {
      m.cols = count;
    }
    if (m.cols < 1) {
      m.cols = 1;
    }

    const int rows = count > 0 ? (count + m.cols - 1) / m.cols : 0;
    const int grid_w = m.cols * m.cell_w;
    const int grid_h = rows * m.cell_h;
    m.start_x = (area_w - grid_w) / 2;
    const int avail_h =
        static_cast<int>(Height()) - kContentTopPad - kContentBottomPad;
    int pad_y = 0;
    if (rows > 0 && grid_h < avail_h) {
      pad_y = (avail_h - grid_h) / 2;
    }
    m.start_y = kContentTopPad + pad_y - scroll_y_;
    return m;
  }

  int ContentHeight() const {
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    const int rows = count > 0 ? (count + m.cols - 1) / m.cols : 0;
    const int grid_h = rows * m.cell_h;
    const int padded = kContentTopPad + grid_h + kContentBottomPad;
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

  void ScrollTrackRect(mx::RectF* out) const {
    *out = R(bounds_.x + Width() - kScrollMargin - kScrollW,
             bounds_.y + kContentTopPad, static_cast<float>(kScrollW),
             Height() - kContentTopPad - kContentBottomPad);
  }

  bool ScrollThumbRect(mx::RectF* out) const {
    const int max_pos = ScrollMax();
    mx::RectF track;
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

  mx::RectF CellRect(int index, const ContentMetrics& m) const {
    const int col = index % m.cols;
    const int row = index / m.cols;
    return R(bounds_.x + m.start_x + col * m.cell_w + 6,
             bounds_.y + m.start_y + row * m.cell_h + 4, static_cast<float>(m.cell_w - 12),
             static_cast<float>(m.cell_h - 8));
  }

  int HitItem(float x, float y) const {
    ContentMetrics m = ComputeMetrics();
    const int count = static_cast<int>(ItemCount());
    for (int i = 0; i < count; ++i) {
      if (Contains(CellRect(i, m), x, y)) {
        return i;
      }
    }
    return -1;
  }

  RECT CellAnchorScreen(int index) const {
    HWND hwnd = g_window ? g_window->hwnd() : nullptr;
    RECT empty = {};
    if (!hwnd || !g_window) {
      return empty;
    }
    ContentMetrics m = ComputeMetrics();
    const mx::RectF cell = CellRect(index, m);
    // Match DrawCell icon placement; bounds are client DIP (see PinScreenRect).
    const float icon_cx = cell.x + cell.w * 0.5f;
    const float icon_cy = cell.y + 8.f + static_cast<float>(kIconSize) * 0.5f;
    const float dpi = g_window->dpi();
    POINT pt = {static_cast<LONG>(mx::PxFromDip(icon_cx, dpi)),
                static_cast<LONG>(mx::PxFromDip(icon_cy, dpi))};
    ClientToScreen(hwnd, &pt);
    empty.left = pt.x - 20;
    empty.top = pt.y - 20;
    empty.right = pt.x + 20;
    empty.bottom = pt.y + 20;
    return empty;
  }

  void LaunchIndex(int index) {
    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }
    if (g_cb.on_launch) {
      g_cb.on_launch(path, CellAnchorScreen(index));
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
    const mx::RectF cell = CellRect(selected_, m);
    const float view_top = bounds_.y + kContentTopPad;
    const float view_bottom = bounds_.y + Height() - kContentBottomPad;
    if (cell.y < view_top) {
      scroll_y_ -= static_cast<int>(view_top - cell.y);
    } else if (cell.y + cell.h > view_bottom) {
      scroll_y_ += static_cast<int>(cell.y + cell.h - view_bottom);
    }
    ClampScroll();
  }

  void ShowBlankContextMenu(int x, int y) {
    HWND hwnd = g_window ? g_window->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    POINT pt = {x, y};
    ClientToScreen(hwnd, &pt);
    std::vector<ShellPopupItem> items;
    items.push_back({L"添加应用", [] {
                       if (g_cb.on_add_custom_app) {
                         g_cb.on_add_custom_app();
                       }
                     }});
    ShowShellPopupMenu(hwnd, pt, std::move(items));
  }

  void ShowContextMenu(int x, int y, int index) {
    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }
    HWND hwnd = g_window ? g_window->hwnd() : nullptr;
    if (!hwnd) {
      return;
    }
    POINT pt = {x, y};
    ClientToScreen(hwnd, &pt);

    const bool fav = g_cb.is_favorite && g_cb.is_favorite(path);
    std::vector<ShellPopupItem> items;
    items.push_back({L"打开", [path, index, this] {
                       if (g_cb.on_launch) {
                         g_cb.on_launch(path, CellAnchorScreen(index));
                       }
                     }});
    items.push_back({fav ? L"取消常用" : L"加入常用", [this, path] {
                       if (g_cb.on_toggle_favorite) {
                         g_cb.on_toggle_favorite(path);
                       }
                       const int count = static_cast<int>(ItemCount());
                       if (selected_ >= count) {
                         selected_ = count - 1;
                       }
                       ClampScroll();
                       SyncHeaderUi();
                       RequestRepaint();
                     }});
    const bool pinned = g_cb.is_taskbar_pinned && g_cb.is_taskbar_pinned(path);
    items.push_back({pinned ? L"取消固定" : L"添加到任务栏", [path] {
                       if (g_cb.on_toggle_taskbar_pin) {
                         g_cb.on_toggle_taskbar_pin(path);
                       }
                     }});
    const int tab = g_cb.get_tab ? g_cb.get_tab() : kAppsTabFav;
    if (tab == kAppsTabCustom) {
      items.push_back({L"", {}, true});
      items.push_back({L"编辑", [path] {
                         if (g_cb.on_edit_custom_app) {
                           g_cb.on_edit_custom_app(path);
                         }
                       }});
      items.push_back({L"删除", [this, path] {
                         if (g_cb.on_remove_custom_app) {
                           g_cb.on_remove_custom_app(path);
                         }
                         const int count = static_cast<int>(ItemCount());
                         if (selected_ >= count) {
                           selected_ = count - 1;
                         }
                         ClampScroll();
                         SyncHeaderUi();
                         RequestRepaint();
                       }});
    }
    ShowShellPopupMenu(hwnd, pt, std::move(items));
  }

  void DrawScrollbar(mx::Canvas& canvas) {
    const auto& th = mx::ui::Theme::Active();
    mx::RectF track;
    ScrollTrackRect(&track);
    canvas.FillRect(track, th.scroll_track);
    mx::RectF thumb;
    if (!ScrollThumbRect(&thumb)) {
      return;
    }
    canvas.FillRect(thumb, scroll_drag_ ? th.border : th.scroll_thumb);
  }

  void DrawCell(mx::Canvas& canvas, int index, const mx::RectF& cell) {
    const auto& th = mx::ui::Theme::Active();
    const bool hot = (index == hover_);
    const bool sel = (index == selected_);
    if (hot || sel) {
      canvas.FillRect(cell, sel ? th.accent_soft : th.surface_alt);
    }
    if (sel) {
      canvas.DrawRect(cell, th.border_focus);
    }

    std::wstring title;
    std::wstring path;
    if (!g_cb.item_at || !g_cb.item_at(static_cast<size_t>(index), &title, &path)) {
      return;
    }

    const float ix = cell.x + (cell.w - kIconSize) / 2.f;
    const float iy = cell.y + 8.f;
    mx::Image* img = CachedIconImage(canvas, path, kIconSize);
    if (img && !img->empty()) {
      canvas.DrawImage(*img, R(ix, iy, static_cast<float>(kIconSize),
                               static_cast<float>(kIconSize)));
    } else {
      canvas.FillRect(R(ix, iy, static_cast<float>(kIconSize), static_cast<float>(kIconSize)),
                      th.surface_alt);
    }

    const float text_top = cell.y + 8.f + kIconSize + 4.f;
    const float text_h = (std::max)(16.f, cell.y + cell.h - text_top - 4.f);
    canvas.DrawText(title, R(cell.x + 4.f, text_top, cell.w - 8.f, text_h),
                    sel ? th.text : th.text_muted,
                    10.f, th.font_ui.c_str(), mx::TextHAlign::Center);
  }

  int scroll_y_ = 0;
  int hover_ = -1;
  int selected_ = -1;
  bool scroll_drag_ = false;
  int scroll_drag_from_y_ = 0;
  int scroll_drag_from_pos_ = 0;
  DWORD last_click_ticks_ = 0;
  int last_click_index_ = -1;
};

void OnTabClicked(int tab) {
  if (g_cb.set_tab) {
    g_cb.set_tab(tab);
  }
  if (g_grid) {
    g_grid->ResetInteraction();
  }
  SyncHeaderUi();
  if (g_window) {
    g_window->Invalidate();
  }
}

void EnsureWindow(bool force_recreate) {
  mx::async::EnsureUiProxy();

  if (force_recreate && g_window) {
    if (g_window->hwnd()) {
      RemoveWindowSubclass(g_window->hwnd(), AppsWndSubclass, kAppsSubclassId);
    }
    g_window.reset();
    g_grid = nullptr;
    g_tab_fav = nullptr;
    g_tab_all = nullptr;
    g_load_btn = nullptr;
    g_status = nullptr;
  } else if (g_window) {
    HWND existing = g_window->hwnd();
    if (existing && IsWindow(existing)) {
      return;
    }
    g_window.reset();
    g_grid = nullptr;
    g_tab_fav = nullptr;
    g_tab_all = nullptr;
    g_load_btn = nullptr;
    g_status = nullptr;
  }

  g_window = std::make_unique<mx::ui::Window>();
  g_window->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  opt.corner_radius = 8.f;
  opt.border_width = 1.f;
  if (!g_window->Create(L"Family Shell Apps", kAppsW, kAppsH, opt)) {
    g_window.reset();
    return;
  }
  g_window->set_theme("dark");
  StyleAppsWindow(g_window->hwnd());

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().fill_height();

  class HeaderBar : public mx::ui::Row {
   public:
    void Paint(mx::Canvas& canvas) override {
      canvas.FillRect(bounds(), mx::ui::Theme::Active().window_bg);
      mx::ui::Row::Paint(canvas);
    }
  };

  auto* header = new HeaderBar();
  header->padding(24.f, 12.f, 24.f, 12.f)
      .spacing(8.f)
      .v_align(mx::ui::Align::Center)
      .fill_width()
      .fixed_height(static_cast<float>(kHeaderH));

  g_tab_fav = MakeHeaderButton(L"常用", 72.f, 32.f, [] { OnTabClicked(kAppsTabFav); },
                               L"常用应用");
  g_tab_all = MakeHeaderButton(L"系统", 72.f, 32.f, [] { OnTabClicked(kAppsTabSystem); },
                               L"系统扫描的应用");
  g_tab_custom =
      MakeHeaderButton(L"自定义", 72.f, 32.f, [] { OnTabClicked(kAppsTabCustom); },
                       L"手动添加的应用");
  header->AddChild(std::unique_ptr<mx::ui::Button>(g_tab_fav));
  header->AddChild(std::unique_ptr<mx::ui::Button>(g_tab_all));
  header->AddChild(std::unique_ptr<mx::ui::Button>(g_tab_custom));

  g_status = new mx::ui::Label();
  g_status->text(L"")
      .font_size(13.f)
      .align(mx::ui::TextAlign::Right)
      .fill_width()
      .weight(1.f)
      .fixed_height(32.f);
  header->AddChild(std::unique_ptr<mx::ui::Label>(g_status));

  g_add_btn = MakeHeaderButton(
      L"添加", 76.f, 32.f,
      [] {
        if (g_cb.on_add_custom_app) {
          g_cb.on_add_custom_app();
        }
      },
      L"添加自定义应用");
  header->AddChild(std::unique_ptr<mx::ui::Button>(g_add_btn));

  g_load_btn = MakeHeaderButton(
      L"加载", 76.f, 32.f,
      [] {
        if (g_cb.on_load) {
          g_cb.on_load();
        }
        SyncHeaderUi();
        if (g_window) {
          g_window->ShowToast(
              MakeAppToast(L"正在刷新应用列表", mx::ui::ToastVariant::Info, 1.5f));
          g_window->Invalidate();
        }
      },
      L"重新扫描开始菜单 (F5)");
  g_load_btn->accelerator("F5");
  header->AddChild(std::unique_ptr<mx::ui::Button>(g_load_btn));

  root->AddChild(std::unique_ptr<mx::ui::Row>(header));

  auto grid = std::make_unique<AppsGrid>();
  g_grid = grid.get();
  root->AddChild(std::move(grid));

  g_window->SetRoot(std::move(root));
  g_window->SetFocusNode(g_grid);
  g_window->AddAccelerator("Esc", [] {
    HideAppsWindow();
  });
  SyncHeaderUi();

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

  // Create(w,h) is DIP; use the HWND's physical size for centering (not DIP constants).
  HWND hwnd = g_window->hwnd();
  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  const int ww = wr.right - wr.left;
  const int wh = wr.bottom - wr.top;
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  const int x = (sx - ww) / 2;
  const int y = (sy - wh) / 2;

  g_apps_shown_tick = GetTickCount();
  StopAppsAutoHideTimers(hwnd);
  LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TOPMOST);
  SetWindowPos(hwnd, HWND_TOPMOST, x, y, 0, 0,
               SWP_NOSIZE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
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
  // Poll FG while open: task strip is WS_EX_NOACTIVATE, and FG steal may fail.
  SetTimer(hwnd, kAppsFgPollTimerId, 200, nullptr);

  SyncHeaderUi();
  if (g_grid) {
    g_window->SetFocusNode(g_grid);
    g_grid->RequestRepaint();
  }
  InvalidateRect(hwnd, nullptr, FALSE);
  UpdateWindow(hwnd);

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
    StopAppsAutoHideTimers(g_window->hwnd());
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  if (g_grid) {
    g_grid->ResetInteraction();
  }
}

void RefreshAppsWindow() {
  g_icon_pixels.clear();
  ClearIconGpuCache();
  SyncHeaderUi();
  if (g_grid) {
    g_grid->ClampScroll();
    g_grid->RequestRepaint();
  } else if (g_window) {
    g_window->Invalidate();
  }
}

bool IsAppsWindowVisible() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

bool ShowAppsToast(const std::wstring& text, AppToastKind kind) {
  if (!IsAppsWindowVisible()) {
    return false;
  }
  g_window->ShowToast(MakeAppToast(text, kind));
  return true;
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
  g_grid = nullptr;
  g_tab_fav = nullptr;
  g_tab_all = nullptr;
  g_load_btn = nullptr;
  g_status = nullptr;
  g_window.reset();
}

}  // namespace ui
}  // namespace family_shell
