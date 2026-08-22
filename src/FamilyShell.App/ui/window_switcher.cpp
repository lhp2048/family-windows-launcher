#include "ui/window_switcher.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>

#include <dwmapi.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>

#include "family_shell/usage_control.h"
#include "mx/ui.h"
#include "message_framework/message_loop.h"
#include "message_framework/task.h"
#include "ui/apps_window.h"
#include "ui/calendar_popup.h"
#include "ui/settings_window.h"
#include "ui/task_strip.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "propsys.lib")

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace family_shell {
namespace ui {
namespace {

constexpr float kCardW = 180.f;
constexpr float kCardH = 148.f;
constexpr float kGap = 12.f;
constexpr int kCols = 3;
constexpr float kPad = 12.f;
constexpr float kHeaderH = 0.f;
constexpr float kThumbH = 110.f;
constexpr float kTitleH = 28.f;
constexpr float kStripGap = 6.f;
constexpr int kThumbPxW = 320;
constexpr int kThumbPxH = 200;
constexpr float kZoomW = 420.f;
constexpr float kZoomH = 290.f;
constexpr int kZoomPxW = 640;
constexpr int kZoomPxH = 400;
constexpr int kZoomGapPx = 10;
constexpr UINT_PTR kSwitcherSubclassId = 44;
constexpr UINT kMsgAutoHide = WM_APP + 78;
constexpr UINT_PTR kSwitcherAutoHideTimerId = 9201;
constexpr DWORD kSwitcherAutoHideGraceMs = 300;

struct WinEntry {
  HWND hwnd = nullptr;
  std::wstring title;
  std::unique_ptr<mx::Image> image;
};

std::unique_ptr<mx::ui::Window> g_window;
std::unique_ptr<mx::ui::Window> g_zoom;
class SwitcherPanel;
SwitcherPanel* g_panel = nullptr;
DWORD g_shown_tick = 0;
HWND g_zoom_target = nullptr;
std::wstring g_zoom_title;

void HideZoomPreview();
void ShowZoomPreview(HWND target, const std::wstring& title, const RECT& card_screen);
HWND ZoomHwnd();
void ScheduleHideSwitcher();
void ScheduleActivateAndClose(HWND target);
LRESULT CALLBACK SwitcherWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR);

mx::RectF R(float x, float y, float w, float h) {
  return mx::RectF{x, y, w, h};
}

bool Contains(const mx::RectF& r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

bool IsCloaked(HWND hwnd) {
  BOOL cloaked = FALSE;
  if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
    return false;
  }
  return cloaked != FALSE;
}

bool IsShellUiHwnd(HWND hwnd) {
  if (!hwnd) {
    return false;
  }
  if (hwnd == GetTaskStripHwnd()) {
    return true;
  }
  if (hwnd == GetAppsWindowHwnd()) {
    return true;
  }
  if (hwnd == SettingsWindowHwnd()) {
    return true;
  }
  if (g_window && hwnd == g_window->hwnd()) {
    return true;
  }
  if (hwnd == ZoomHwnd()) {
    return true;
  }
  return false;
}

bool IsAltTabCandidate(HWND hwnd) {
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
    return false;
  }
  if (IsShellUiHwnd(hwnd)) {
    return false;
  }
  if (GetWindow(hwnd, GW_OWNER) != nullptr) {
    return false;
  }
  const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (ex & WS_EX_TOOLWINDOW) {
    return false;
  }
  if (IsCloaked(hwnd)) {
    return false;
  }
  wchar_t title[512] = {};
  GetWindowTextW(hwnd, title, 512);
  if (title[0] == 0) {
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (!(style & WS_CAPTION) && !(style & WS_THICKFRAME)) {
      return false;
    }
  }
  return true;
}

BOOL CALLBACK EnumAltTabProc(HWND hwnd, LPARAM lp) {
  auto* out = reinterpret_cast<std::vector<WinEntry>*>(lp);
  if (IsAltTabCandidate(hwnd)) {
    WinEntry e;
    e.hwnd = hwnd;
    wchar_t title[512] = {};
    GetWindowTextW(hwnd, title, 512);
    e.title = title[0] ? title : L"(无标题)";
    out->push_back(std::move(e));
  }
  return TRUE;
}

struct AppIdEnumCtx {
  std::string app_id;
  std::vector<HWND>* out = nullptr;
};

struct AppPathEnumCtx {
  std::wstring path;
  std::string path_id;
  std::wstring package_family;
  std::wstring exe_leaf;
  std::wstring aumid;
  std::vector<HWND>* out = nullptr;
};

std::wstring PathForPid(DWORD pid) {
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) {
    return L"";
  }
  // WindowsApps paths often exceed MAX_PATH.
  std::wstring path(1024, L'\0');
  DWORD n = static_cast<DWORD>(path.size());
  if (!QueryFullProcessImageNameW(h, 0, &path[0], &n) || n == 0) {
    CloseHandle(h);
    return L"";
  }
  CloseHandle(h);
  path.resize(n);
  return path;
}

std::wstring FileLeaf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return (slash == std::wstring::npos) ? path : path.substr(slash + 1);
}

std::wstring PackageFamilyFromFullName(const std::wstring& full) {
  const size_t dd = full.find(L"__");
  if (dd == std::wstring::npos || dd + 2 >= full.size()) {
    return std::wstring();
  }
  const std::wstring publisher = full.substr(dd + 2);
  std::wstring left = full.substr(0, dd);
  const size_t arch = left.find_last_of(L'_');
  if (arch == std::wstring::npos) {
    return std::wstring();
  }
  left = left.substr(0, arch);
  const size_t ver = left.find_last_of(L'_');
  if (ver == std::wstring::npos) {
    return std::wstring();
  }
  left = left.substr(0, ver);
  if (left.empty() || publisher.empty()) {
    return std::wstring();
  }
  return left + L"_" + publisher;
}

std::wstring PackageFamilyFromPath(const std::wstring& path) {
  std::wstring lower = path;
  for (size_t i = 0; i < lower.size(); ++i) {
    lower[i] = static_cast<wchar_t>(towlower(lower[i]));
  }
  const std::wstring marker = L"\\windowsapps\\";
  const size_t pos = lower.find(marker);
  if (pos == std::wstring::npos) {
    return std::wstring();
  }
  const size_t name_start = pos + marker.size();
  const size_t name_end = path.find_first_of(L"\\/", name_start);
  if (name_end == std::wstring::npos || name_end <= name_start) {
    return std::wstring();
  }
  return PackageFamilyFromFullName(path.substr(name_start, name_end - name_start));
}

bool WindowAumid(HWND hwnd, std::wstring* out) {
  if (!hwnd || !out) {
    return false;
  }
  out->clear();
  IPropertyStore* store = nullptr;
  if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))) || !store) {
    return false;
  }
  PROPVARIANT pv;
  PropVariantInit(&pv);
  const HRESULT hr = store->GetValue(PKEY_AppUserModel_ID, &pv);
  store->Release();
  if (FAILED(hr) || pv.vt != VT_LPWSTR || !pv.pwszVal || !pv.pwszVal[0]) {
    PropVariantClear(&pv);
    return false;
  }
  *out = pv.pwszVal;
  PropVariantClear(&pv);
  return true;
}

std::string AppIdForWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return {};
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (!pid) {
    return {};
  }
  return NormalizeUsageAppId(PathForPid(pid));
}

bool WindowMatchesAppPath(HWND hwnd, const AppPathEnumCtx& c) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  const std::wstring proc = pid ? PathForPid(pid) : std::wstring();
  const std::string proc_id = proc.empty() ? std::string() : NormalizeUsageAppId(proc);

  if (!c.path_id.empty() && !proc_id.empty() && proc_id == c.path_id) {
    return true;
  }

  // Packaged apps: version folders change; match family + exe leaf.
  if (!c.package_family.empty()) {
    if (!proc.empty()) {
      const std::wstring fam = PackageFamilyFromPath(proc);
      if (!fam.empty() && _wcsicmp(fam.c_str(), c.package_family.c_str()) == 0) {
        if (c.exe_leaf.empty() ||
            _wcsicmp(FileLeaf(proc).c_str(), c.exe_leaf.c_str()) == 0) {
          return true;
        }
      }
    }
    // ApplicationFrameHost / window property carries AUMID Family!AppId.
    std::wstring wa;
    if (WindowAumid(hwnd, &wa)) {
      const std::wstring prefix = c.package_family + L"!";
      if (wa.size() > prefix.size() &&
          _wcsnicmp(wa.c_str(), prefix.c_str(), prefix.size()) == 0) {
        return true;
      }
    }
  }

  if (!c.aumid.empty()) {
    std::wstring wa;
    if (WindowAumid(hwnd, &wa) && _wcsicmp(wa.c_str(), c.aumid.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

BOOL CALLBACK EnumAppIdProc(HWND hwnd, LPARAM lp) {
  auto* c = reinterpret_cast<AppIdEnumCtx*>(lp);
  if (!IsAltTabCandidate(hwnd)) {
    return TRUE;
  }
  if (AppIdForWindow(hwnd) == c->app_id) {
    c->out->push_back(hwnd);
  }
  return TRUE;
}

BOOL CALLBACK EnumAppPathProc(HWND hwnd, LPARAM lp) {
  auto* c = reinterpret_cast<AppPathEnumCtx*>(lp);
  if (!IsAltTabCandidate(hwnd)) {
    return TRUE;
  }
  if (WindowMatchesAppPath(hwnd, *c)) {
    c->out->push_back(hwnd);
  }
  return TRUE;
}

void FillAppPathCtx(const std::wstring& path, AppPathEnumCtx* c) {
  if (!c) {
    return;
  }
  c->path = path;
  c->path_id = NormalizeUsageAppId(path);
  c->package_family = PackageFamilyFromPath(path);
  c->exe_leaf = FileLeaf(path);
  c->aumid.clear();
  // Prefer shell item AUMID when available.
  IShellItem2* item = nullptr;
  if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) &&
      item) {
    PROPVARIANT pv;
    PropVariantInit(&pv);
    if (SUCCEEDED(item->GetProperty(PKEY_AppUserModel_ID, &pv)) && pv.vt == VT_LPWSTR &&
        pv.pwszVal && pv.pwszVal[0]) {
      c->aumid = pv.pwszVal;
    }
    PropVariantClear(&pv);
    item->Release();
  }
}

void ActivateHwndImpl(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (IsIconic(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
  }
  HWND fg = GetForegroundWindow();
  DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  const DWORD cur_tid = GetCurrentThreadId();
  const bool attached =
      (fg_tid != 0 && fg_tid != cur_tid) && AttachThreadInput(cur_tid, fg_tid, TRUE);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
  if (attached) {
    AttachThreadInput(cur_tid, fg_tid, FALSE);
  }
}

class ActivateCloseTask : public Task {
 public:
  explicit ActivateCloseTask(HWND target) : target_(target) {}
  void Run() override {
    HideWindowSwitcher();
    ActivateHwndImpl(target_);
  }

 private:
  HWND target_;
};

class HideSwitcherTask : public Task {
 public:
  void Run() override { HideWindowSwitcher(); }
};

void ScheduleActivateAndClose(HWND target) {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new ActivateCloseTask(target));
  } else {
    HideWindowSwitcher();
    ActivateHwndImpl(target);
  }
}

void ScheduleHideSwitcher() {
  if (MessageLoop::current()) {
    MessageLoop::current()->PostTask(new HideSwitcherTask());
  } else {
    HideWindowSwitcher();
  }
}

float PanelContentWidth(size_t n) {
  int cols = static_cast<int>((std::min)(n, static_cast<size_t>(kCols)));
  if (cols < 1) {
    cols = 1;
  }
  return kPad * 2.f + static_cast<float>(cols) * kCardW +
         static_cast<float>(cols - 1) * kGap;
}

int RowsFor(size_t n) {
  if (n == 0) {
    return 1;
  }
  return static_cast<int>((n + static_cast<size_t>(kCols) - 1) /
                          static_cast<size_t>(kCols));
}

float ContentHeightDip(size_t n) {
  const int rows = RowsFor(n == 0 ? 1 : n);
  const float body = static_cast<float>(rows) * kCardH +
                     static_cast<float>((std::max)(0, rows - 1)) * kGap;
  return kHeaderH + kPad + body + kPad;
}

// Snapshot source HWND into premultiplied BGRA (top-down) for mx::Image.
bool CaptureWindowBgra(HWND hwnd, int out_w, int out_h, std::vector<uint8_t>* bgra) {
  if (!hwnd || !IsWindow(hwnd) || !bgra || out_w <= 0 || out_h <= 0) {
    return false;
  }

  RECT wr = {};
  GetWindowRect(hwnd, &wr);
  const int sw = (std::max)(1, static_cast<int>(wr.right - wr.left));
  const int sh = (std::max)(1, static_cast<int>(wr.bottom - wr.top));

  HDC src = GetWindowDC(hwnd);
  if (!src) {
    return false;
  }
  HDC mem = CreateCompatibleDC(src);
  HDC scaled = CreateCompatibleDC(src);
  if (!mem || !scaled) {
    if (mem) {
      DeleteDC(mem);
    }
    if (scaled) {
      DeleteDC(scaled);
    }
    ReleaseDC(hwnd, src);
    return false;
  }

  BITMAPINFO full_bmi = {};
  full_bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  full_bmi.bmiHeader.biWidth = sw;
  full_bmi.bmiHeader.biHeight = -sh;
  full_bmi.bmiHeader.biPlanes = 1;
  full_bmi.bmiHeader.biBitCount = 32;
  full_bmi.bmiHeader.biCompression = BI_RGB;
  void* full_bits = nullptr;
  HBITMAP full_dib =
      CreateDIBSection(mem, &full_bmi, DIB_RGB_COLORS, &full_bits, nullptr, 0);

  BITMAPINFO out_bmi = {};
  out_bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  out_bmi.bmiHeader.biWidth = out_w;
  out_bmi.bmiHeader.biHeight = -out_h;
  out_bmi.bmiHeader.biPlanes = 1;
  out_bmi.bmiHeader.biBitCount = 32;
  out_bmi.bmiHeader.biCompression = BI_RGB;
  void* out_bits = nullptr;
  HBITMAP out_dib =
      CreateDIBSection(scaled, &out_bmi, DIB_RGB_COLORS, &out_bits, nullptr, 0);

  if (!full_dib || !full_bits || !out_dib || !out_bits) {
    if (full_dib) {
      DeleteObject(full_dib);
    }
    if (out_dib) {
      DeleteObject(out_dib);
    }
    DeleteDC(mem);
    DeleteDC(scaled);
    ReleaseDC(hwnd, src);
    return false;
  }

  HGDIOBJ old_full = SelectObject(mem, full_dib);
  HGDIOBJ old_out = SelectObject(scaled, out_dib);

  BOOL printed = PrintWindow(hwnd, mem, 2);
  if (!printed) {
    printed = PrintWindow(hwnd, mem, 0);
  }
  if (!printed) {
    BitBlt(mem, 0, 0, sw, sh, src, 0, 0, SRCCOPY);
  }

  SetStretchBltMode(scaled, HALFTONE);
  StretchBlt(scaled, 0, 0, out_w, out_h, mem, 0, 0, sw, sh, SRCCOPY);

  bgra->resize(static_cast<size_t>(out_w * out_h * 4));
  auto* px = static_cast<uint8_t*>(out_bits);
  for (int i = 0; i < out_w * out_h; ++i) {
    (*bgra)[static_cast<size_t>(i * 4 + 0)] = px[i * 4 + 0];
    (*bgra)[static_cast<size_t>(i * 4 + 1)] = px[i * 4 + 1];
    (*bgra)[static_cast<size_t>(i * 4 + 2)] = px[i * 4 + 2];
    (*bgra)[static_cast<size_t>(i * 4 + 3)] = 255;
  }

  SelectObject(mem, old_full);
  SelectObject(scaled, old_out);
  DeleteObject(full_dib);
  DeleteObject(out_dib);
  DeleteDC(mem);
  DeleteDC(scaled);
  ReleaseDC(hwnd, src);
  return true;
}

HWND ZoomHwnd() {
  return g_zoom && g_zoom->hwnd() ? g_zoom->hwnd() : nullptr;
}

class ZoomPanel : public mx::ui::UserControl {
 public:
  ZoomPanel() {
    fill_width().fill_height();
    wants_mouse_wheel(false);
  }

  void SetContent(std::unique_ptr<mx::Image> image, std::wstring title, HWND target) {
    image_ = std::move(image);
    title_ = std::move(title);
    target_ = target;
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void Paint(mx::Canvas& canvas) override {
    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.surface);
    canvas.DrawRect(bounds_, th.accent, 2.f);
    const mx::RectF img_r =
        R(bounds_.x + 10.f, bounds_.y + 10.f, bounds_.w - 20.f, bounds_.h - 42.f);
    canvas.FillRect(img_r, th.window_bg);
    if (image_ && !image_->empty()) {
      canvas.DrawImage(*image_, img_r);
    }
    canvas.DrawText(title_,
                    R(bounds_.x + 10.f, bounds_.y + bounds_.h - 28.f, bounds_.w - 20.f, 22.f),
                    th.text, 13.f, th.font_ui.c_str(), mx::TextHAlign::Left);
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    // Close after leave; PostTask avoids destroying during dispatch.
    if (MessageLoop::current()) {
      MessageLoop::current()->PostTask(new HideZoomTask());
    } else {
      HideZoomPreview();
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left || !target_) {
      return;
    }
    ScheduleActivateAndClose(target_);
  }

 private:
  class HideZoomTask : public Task {
   public:
    void Run() override { HideZoomPreview(); }
  };

  std::unique_ptr<mx::Image> image_;
  std::wstring title_;
  HWND target_ = nullptr;
};

void HideZoomPreview() {
  g_zoom_target = nullptr;
  g_zoom_title.clear();
  if (!g_zoom) {
    return;
  }
  if (g_zoom->hwnd()) {
    ShowWindow(g_zoom->hwnd(), SW_HIDE);
  }
  g_zoom.reset();
}

void ShowZoomPreview(HWND target, const std::wstring& title, const RECT& card_screen) {
  if (!target || !IsWindow(target)) {
    HideZoomPreview();
    return;
  }
  if (g_zoom && g_zoom->hwnd() && IsWindowVisible(g_zoom->hwnd()) &&
      g_zoom_target == target) {
    return;
  }

  g_zoom_target = target;
  g_zoom_title = title;
  HideZoomPreview();  // reset window; restores cleared target below
  g_zoom_target = target;
  g_zoom_title = title;

  g_zoom = std::make_unique<mx::ui::Window>();
  g_zoom->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  if (!g_zoom->Create(L"Family Shell Zoom", static_cast<int>(kZoomW),
                      static_cast<int>(kZoomH), opt)) {
    g_zoom.reset();
    return;
  }
  g_zoom->set_theme("dark");
  LONG ex = GetWindowLongW(g_zoom->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
  SetWindowLongW(g_zoom->hwnd(), GWL_EXSTYLE, ex);

  class ZoomCapturePanel : public ZoomPanel {
   public:
    void Paint(mx::Canvas& canvas) override {
      if (!ready_) {
        ready_ = true;
        std::vector<uint8_t> bgra;
        if (CaptureWindowBgra(target_hwnd_, kZoomPxW, kZoomPxH, &bgra)) {
          auto img = std::make_unique<mx::Image>();
          if (img->CreateFromBgra(canvas, static_cast<UINT>(kZoomPxW),
                                  static_cast<UINT>(kZoomPxH), bgra.data(),
                                  static_cast<UINT>(kZoomPxW * 4))) {
            SetContent(std::move(img), title_text_, target_hwnd_);
          }
        } else {
          SetContent(nullptr, title_text_, target_hwnd_);
        }
      }
      ZoomPanel::Paint(canvas);
    }
    HWND target_hwnd_ = nullptr;
    std::wstring title_text_;
    bool ready_ = false;
  };

  auto panel = std::make_unique<ZoomCapturePanel>();
  panel->target_hwnd_ = target;
  panel->title_text_ = title;
  g_zoom->SetRoot(std::move(panel));

  const float dpi = g_zoom->dpi();
  const int pw = static_cast<int>(std::ceil(mx::PxFromDip(kZoomW, dpi)));
  const int ph = static_cast<int>(std::ceil(mx::PxFromDip(kZoomH, dpi)));

  // Always dock to the right of the switcher panel; Y follows the hovered card.
  RECT panel_rc = card_screen;
  if (g_window && g_window->hwnd() && IsWindow(g_window->hwnd())) {
    GetWindowRect(g_window->hwnd(), &panel_rc);
  }

  int x = panel_rc.right + kZoomGapPx;
  int y = card_screen.top;

  HMONITOR mon = MonitorFromRect(&panel_rc, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }
  if (x + pw > work.right) {
    x = work.right - pw;
  }
  if (x < work.left) {
    x = work.left;
  }
  if (y + ph > work.bottom) {
    y = work.bottom - ph;
  }
  if (y < work.top) {
    y = work.top;
  }

  SetWindowPos(g_zoom->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
  g_zoom->Invalidate();
}

class SwitcherPanel : public mx::ui::UserControl {
 public:
  SwitcherPanel() {
    set_focusable(true);
    wants_mouse_wheel(true);
    fill_width().fill_height();
  }

  ~SwitcherPanel() override {
    if (g_panel == this) {
      g_panel = nullptr;
    }
  }

  void SetEntries(std::vector<WinEntry> entries) {
    entries_ = std::move(entries);
    scroll_y_ = 0.f;
    hot_index_ = -1;
    capture_pending_ = true;
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

  void Paint(mx::Canvas& canvas) override {
    EnsureCaptures(canvas);

    const auto& th = mx::ui::Theme::Active();
    canvas.FillRect(bounds_, th.window_bg);

    if (entries_.empty()) {
      canvas.DrawText(L"暂无可见窗口",
                      R(bounds_.x + kPad, bounds_.y + kPad, bounds_.w - kPad * 2.f,
                        40.f),
                      th.text_muted, 13.f, th.font_ui.c_str(), mx::TextHAlign::Left);
      return;
    }

    canvas.PushAxisAlignedClip(R(bounds_.x, bounds_.y, bounds_.w, bounds_.h));

    for (size_t i = 0; i < entries_.size(); ++i) {
      const mx::RectF card = CardRect(static_cast<int>(i));
      if (card.y + card.h < bounds_.y + kHeaderH || card.y > bounds_.y + bounds_.h) {
        continue;
      }
      const bool hot = static_cast<int>(i) == hot_index_;
      canvas.FillRect(card, hot ? th.surface_alt : th.surface);
      canvas.DrawRect(card, hot ? th.accent : th.border, hot ? 2.f : 1.f);

      const mx::RectF thumb = ThumbRectInCard(card);
      canvas.FillRect(thumb, th.window_bg);
      if (entries_[i].image && !entries_[i].image->empty()) {
        canvas.DrawImage(*entries_[i].image, thumb);
      }

      const mx::RectF title =
          R(card.x + 8.f, card.y + kThumbH, card.w - 16.f, kTitleH);
      canvas.DrawText(entries_[i].title, title, th.text, 12.f, th.font_ui.c_str(),
                      mx::TextHAlign::Left);
    }

    canvas.PopAxisAlignedClip();
  }

  void OnMouseMove(const mx::ui::MouseEvent& e) override {
    const int hit = HitCard(e.x, e.y);
    if (hit != hot_index_) {
      hot_index_ = hit;
      if (host_window()) {
        host_window()->Invalidate();
      }
    }
    if (hit >= 0 && hit < static_cast<int>(entries_.size()) && host_window() &&
        host_window()->hwnd()) {
      const mx::RectF card = CardRect(hit);
      const float dpi = host_window()->dpi();
      POINT tl = {static_cast<LONG>(mx::PxFromDip(card.x, dpi)),
                  static_cast<LONG>(mx::PxFromDip(card.y, dpi))};
      POINT br = {static_cast<LONG>(mx::PxFromDip(card.x + card.w, dpi)),
                  static_cast<LONG>(mx::PxFromDip(card.y + card.h, dpi))};
      ClientToScreen(host_window()->hwnd(), &tl);
      ClientToScreen(host_window()->hwnd(), &br);
      RECT card_screen = {tl.x, tl.y, br.x, br.y};
      ShowZoomPreview(entries_[static_cast<size_t>(hit)].hwnd,
                      entries_[static_cast<size_t>(hit)].title, card_screen);
    } else if (hit < 0) {
      // Empty panel area — close zoom (moving onto zoom uses a different HWND).
      POINT pt = {};
      GetCursorPos(&pt);
      HWND under = WindowFromPoint(pt);
      if (under != ZoomHwnd()) {
        HideZoomPreview();
      }
    }
  }

  void OnMouseLeave(const mx::ui::MouseEvent&) override {
    if (hot_index_ != -1) {
      hot_index_ = -1;
      if (host_window()) {
        host_window()->Invalidate();
      }
    }
    // Leaving panel toward the zoom float: keep zoom until its own leave.
    POINT pt = {};
    GetCursorPos(&pt);
    if (WindowFromPoint(pt) != ZoomHwnd()) {
      HideZoomPreview();
    }
  }

  void OnMouseDown(const mx::ui::MouseEvent& e) override {
    if (e.button != mx::ui::MouseButton::Left) {
      return;
    }
    const int hit = HitCard(e.x, e.y);
    if (hit < 0 || hit >= static_cast<int>(entries_.size())) {
      return;
    }
    HWND target = entries_[static_cast<size_t>(hit)].hwnd;
    // Do not destroy this Window while MxUI is still dispatching mouse events.
    ScheduleActivateAndClose(target);
  }

  void OnMouseWheel(const mx::ui::MouseEvent& e) override {
    const float max_s = ScrollMax();
    if (max_s <= 0.f) {
      return;
    }
    scroll_y_ = (std::max)(
        0.f, (std::min)(max_s, scroll_y_ - (e.wheel_delta / 120.f) * 48.f));
    if (host_window()) {
      host_window()->Invalidate();
    }
  }

 private:
  void EnsureCaptures(mx::Canvas& canvas) {
    if (!capture_pending_) {
      return;
    }
    capture_pending_ = false;
    for (auto& e : entries_) {
      e.image.reset();
      if (!e.hwnd || !IsWindow(e.hwnd)) {
        continue;
      }
      std::vector<uint8_t> bgra;
      if (!CaptureWindowBgra(e.hwnd, kThumbPxW, kThumbPxH, &bgra)) {
        continue;
      }
      auto img = std::make_unique<mx::Image>();
      if (img->CreateFromBgra(canvas, static_cast<UINT>(kThumbPxW),
                              static_cast<UINT>(kThumbPxH), bgra.data(),
                              static_cast<UINT>(kThumbPxW * 4))) {
        e.image = std::move(img);
      }
    }
  }

  mx::RectF CardRect(int index) const {
    const int col = index % kCols;
    const int row = index / kCols;
    const float x = bounds_.x + kPad + static_cast<float>(col) * (kCardW + kGap);
    const float y = bounds_.y + kHeaderH + kPad +
                    static_cast<float>(row) * (kCardH + kGap) - scroll_y_;
    return R(x, y, kCardW, kCardH);
  }

  static mx::RectF ThumbRectInCard(const mx::RectF& card) {
    return R(card.x + 6.f, card.y + 6.f, card.w - 12.f, kThumbH - 12.f);
  }

  int HitCard(float x, float y) const {
    if (y < bounds_.y + kHeaderH) {
      return -1;
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
      if (Contains(CardRect(static_cast<int>(i)), x, y)) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  float ScrollMax() const {
    const float need = ContentHeightDip(entries_.size());
    return (std::max)(0.f, need - bounds_.h);
  }

  std::vector<WinEntry> entries_;
  float scroll_y_ = 0.f;
  int hot_index_ = -1;
  bool capture_pending_ = false;
};

void PlaceSwitcher(HWND strip_hwnd, const RECT& chip_screen, int width_dip,
                   int height_dip) {
  if (!g_window || !g_window->hwnd()) {
    return;
  }
  const float dpi = g_window->dpi();
  const int pw =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(width_dip), dpi)));
  const int ph =
      static_cast<int>(std::ceil(mx::PxFromDip(static_cast<float>(height_dip), dpi)));

  HMONITOR mon = MonitorFromWindow(strip_hwnd ? strip_hwnd : g_window->hwnd(),
                                   MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }

  int x = chip_screen.left;
  int y = chip_screen.top - ph - static_cast<int>(mx::PxFromDip(kStripGap, dpi));
  if (x + pw > work.right) {
    x = work.right - pw;
  }
  if (x < work.left) {
    x = work.left;
  }
  if (y < work.top) {
    y = work.top;
  }
  if (y + ph > chip_screen.top) {
    y = (std::max)(work.top, chip_screen.top - ph);
  }

  SetWindowPos(g_window->hwnd(), HWND_TOPMOST, x, y, pw, ph,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

int MaxPanelHeightDip(HWND strip_hwnd, const RECT& chip_screen) {
  HMONITOR mon =
      MonitorFromWindow(strip_hwnd ? strip_hwnd : nullptr, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
  if (mon && GetMonitorInfoW(mon, &mi)) {
    work = mi.rcWork;
  }
  const float dpi = g_window ? g_window->dpi() : mx::kDipDpi;
  const float gap_px = mx::PxFromDip(kStripGap, dpi);
  const float avail_px =
      (std::max)(0.f, static_cast<float>(chip_screen.top) -
                          static_cast<float>(work.top) - gap_px);
  return (std::max)(
      static_cast<int>(kHeaderH + kPad * 2.f + kCardH),
      static_cast<int>(std::floor(mx::DipFromPx(avail_px, dpi))));
}

void EnsureWindow() {
  if (g_window && g_window->hwnd() && IsWindow(g_window->hwnd())) {
    return;
  }
  g_window = std::make_unique<mx::ui::Window>();
  g_window->set_quit_on_close(false);
  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.topmost = true;
  opt.center_on_owner = false;
  opt.resizable = false;
  // No corner radius: SetWindowRgn + D2D is enough risk; keep rectangular.
  opt.corner_radius = 0.f;
  opt.border_width = 1.f;
  const int w = static_cast<int>(std::ceil(PanelContentWidth(kCols)));
  const int h = static_cast<int>(std::ceil(kHeaderH + kPad * 2.f + kCardH));
  if (!g_window->Create(L"Family Shell Windows", w, h, opt)) {
    g_window.reset();
    return;
  }
  g_window->set_theme("dark");

  LONG ex = GetWindowLongW(g_window->hwnd(), GWL_EXSTYLE);
  ex |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
  SetWindowLongW(g_window->hwnd(), GWL_EXSTYLE, ex);

  auto panel = std::make_unique<SwitcherPanel>();
  g_panel = panel.get();
  g_window->SetRoot(std::move(panel));
  g_window->SetFocusNode(g_panel);
  g_window->AddAccelerator("Esc", [] { ScheduleHideSwitcher(); });
  SetWindowSubclass(g_window->hwnd(), SwitcherWndSubclass, kSwitcherSubclassId, 0);
}

LRESULT CALLBACK SwitcherWndSubclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                     UINT_PTR, DWORD_PTR) {
  if (msg == WM_ACTIVATE) {
    const UINT action = LOWORD(wparam);
    const BOOL minimized = HIWORD(wparam);
    HWND other = reinterpret_cast<HWND>(lparam);
    if (action == WA_INACTIVE && !minimized) {
      if (other && other == ZoomHwnd()) {
        return 0;
      }
      // Always schedule; grace handled below (same pattern as apps window).
      PostMessageW(hwnd, kMsgAutoHide, 0, 0);
    }
  } else if (msg == kMsgAutoHide) {
    if (!IsWindowVisible(hwnd)) {
      return 0;
    }
    const DWORD elapsed = GetTickCount() - g_shown_tick;
    if (elapsed < kSwitcherAutoHideGraceMs) {
      SetTimer(hwnd, kSwitcherAutoHideTimerId,
               kSwitcherAutoHideGraceMs - elapsed + 10, nullptr);
      return 0;
    }
    HWND fg = GetForegroundWindow();
    if (fg != hwnd && fg != ZoomHwnd()) {
      ScheduleHideSwitcher();
    }
    return 0;
  } else if (msg == WM_TIMER && wparam == kSwitcherAutoHideTimerId) {
    KillTimer(hwnd, kSwitcherAutoHideTimerId);
    PostMessageW(hwnd, kMsgAutoHide, 0, 0);
    return 0;
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

class OpenSwitcherTask : public Task {
 public:
  OpenSwitcherTask(HWND strip, RECT chip, std::wstring filter_path = {})
      : strip_(strip), chip_(chip), filter_path_(std::move(filter_path)) {}
  void Run() override { OpenSwitcherNow(strip_, chip_, filter_path_); }

  static void OpenSwitcherNow(HWND strip_hwnd, const RECT& chip_screen,
                              const std::wstring& filter_path = {}) {
    if (IsWindowSwitcherOpen()) {
      HideWindowSwitcher();
      return;
    }
    if (IsCalendarPopupOpen()) {
      HideCalendarPopup();
    }
    EnsureWindow();
    if (!g_window || !g_window->hwnd()) {
      return;
    }

    std::vector<WinEntry> entries;
    if (filter_path.empty()) {
      EnumWindows(EnumAltTabProc, reinterpret_cast<LPARAM>(&entries));
    } else {
      std::vector<HWND> hwnds;
      AppPathEnumCtx ctx = {};
      FillAppPathCtx(filter_path, &ctx);
      ctx.out = &hwnds;
      EnumWindows(EnumAppPathProc, reinterpret_cast<LPARAM>(&ctx));
      for (HWND h : hwnds) {
        WinEntry e;
        e.hwnd = h;
        wchar_t title[512] = {};
        GetWindowTextW(h, title, 512);
        e.title = title[0] ? title : L"(无标题)";
        entries.push_back(std::move(e));
      }
      if (entries.empty()) {
        return;
      }
    }

    const int max_h = MaxPanelHeightDip(strip_hwnd, chip_screen);
    const int want_h = (std::min)(
        max_h, static_cast<int>(std::ceil(ContentHeightDip(entries.size()))));
    const int want_w =
        static_cast<int>(std::ceil(PanelContentWidth(entries.size())));

    PlaceSwitcher(strip_hwnd, chip_screen, want_w, want_h);
    if (g_panel) {
      g_panel->SetEntries(std::move(entries));
    }
    g_shown_tick = GetTickCount();
    g_window->Invalidate();
    SetForegroundWindow(g_window->hwnd());
  }

 private:
  HWND strip_;
  RECT chip_;
  std::wstring filter_path_;
};

}  // namespace

void ActivateHwnd(HWND hwnd) {
  ActivateHwndImpl(hwnd);
}

std::vector<HWND> EnumWindowsForAppPath(const std::wstring& path) {
  std::vector<HWND> out;
  if (path.empty()) {
    return out;
  }
  AppPathEnumCtx ctx = {};
  FillAppPathCtx(path, &ctx);
  ctx.out = &out;
  EnumWindows(EnumAppPathProc, reinterpret_cast<LPARAM>(&ctx));
  return out;
}

void ShowAppWindowPicker(HWND strip_hwnd, const RECT& anchor_screen,
                         const std::wstring& path) {
  if (path.empty()) {
    return;
  }
  if (IsWindowSwitcherOpen()) {
    HideWindowSwitcher();
  }
  if (!MessageLoop::current()) {
    OpenSwitcherTask::OpenSwitcherNow(strip_hwnd, anchor_screen, path);
    return;
  }
  MessageLoop::current()->PostTask(
      new OpenSwitcherTask(strip_hwnd, anchor_screen, path));
}

void HideWindowSwitcher() {
  HideZoomPreview();
  if (!g_window) {
    g_panel = nullptr;
    return;
  }
  if (g_window->hwnd()) {
    KillTimer(g_window->hwnd(), kSwitcherAutoHideTimerId);
    RemoveWindowSubclass(g_window->hwnd(), SwitcherWndSubclass, kSwitcherSubclassId);
    ShowWindow(g_window->hwnd(), SW_HIDE);
  }
  g_window.reset();
  g_panel = nullptr;
}

bool IsWindowSwitcherOpen() {
  return g_window && g_window->hwnd() && IsWindowVisible(g_window->hwnd());
}

void ToggleWindowSwitcher(HWND strip_hwnd, const RECT& chip_screen) {
  if (IsWindowSwitcherOpen()) {
    HideWindowSwitcher();
    return;
  }
  // Defer: opening a new MxUI window inside the strip's mouse handler re-enters
  // Win32/D2D and has crashed (0xC0000005).
  if (!MessageLoop::current()) {
    OpenSwitcherTask::OpenSwitcherNow(strip_hwnd, chip_screen);
    return;
  }
  MessageLoop::current()->PostTask(new OpenSwitcherTask(strip_hwnd, chip_screen));
}

}  // namespace ui
}  // namespace family_shell
