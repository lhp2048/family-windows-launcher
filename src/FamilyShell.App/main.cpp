#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <gdiplus.h>

#include "family_shell/desktop_shell_service.h"
#include "family_shell/json_util.h"
#include "family_shell/start_menu_enumerator.h"
#include "ui/task_strip.h"
#include "ui/apps_window.h"
#include "ui/alert_box.h"
#include "ui/password_prompt.h"
#include "ui/settings_window.h"
#include "ui/modal_loop.h"
#include "ui/auralite_smoke.h"
#include "view_framework/focus/accelerator_handler.h"
#include "message_framework/message_loop.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_APPLY_SHELL_UI = WM_APP + 2;
constexpr UINT WM_APPS_SCAN_DONE = WM_APP + 3;
constexpr UINT WM_SHOW_APPS = WM_APP + 4;
constexpr UINT WM_AURALITE_SMOKE = WM_APP + 5;
constexpr UINT_PTR kTimerClock = 2;
constexpr UINT_PTR kTimerShellUi = 3;
constexpr int kTrayId = 1;
constexpr int kStripClockW = 168;
constexpr int kStripBatteryIconW = 8;
constexpr int kStripBatteryColW = 30;
constexpr int kStripBatteryPctH = 15;
constexpr int kStripBatteryPad = 8;
constexpr int kChipGap = 6;
constexpr int kChipPad = 6;
constexpr int kAppsHeaderH = 56;
constexpr int kAppsScrollW = 6;
constexpr int kAppsScrollMargin = 6;
constexpr int kAppsIconSize = 48;  // logical px @ 96 DPI
constexpr int kAppsCellPad = 64;   // logical: icon top/gap + text block
constexpr int kAppsTabFav = 0;
constexpr int kAppsTabAll = 1;
constexpr int kCmdAppsOpen = 4101;
constexpr int kCmdAppsFav = 4102;
int g_stripH = 48;

int MeasureSystemTaskbarHeight() {
  APPBARDATA abd = {};
  abd.cbSize = sizeof(abd);
  if (SHAppBarMessage(ABM_GETTASKBARPOS, &abd)) {
    const int w = abd.rc.right - abd.rc.left;
    const int h = abd.rc.bottom - abd.rc.top;
    const int edge = (h > 0 && h <= w) ? h : w;
    if (edge >= 24 && edge <= 120) {
      return edge;
    }
  }
  HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (tray) {
    RECT rc = {};
    if (GetWindowRect(tray, &rc)) {
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      const int edge = (h > 0 && h <= w) ? h : w;
      if (edge >= 24 && edge <= 120) {
        return edge;
      }
    }
  }
  return 48;
}

int ChipSide() {
  const int side = g_stripH - kChipPad * 2;
  return side > 20 ? side : g_stripH;
}

family_shell::DesktopShellService g_service;
NOTIFYICONDATAW g_tray = {};
HWND g_host = nullptr;
HWND g_apps = nullptr;
HWND g_taskStrip = nullptr;
HWND g_stripTooltip = nullptr;
HWND g_dialogOwner = nullptr;
HFONT g_fontUi = nullptr;
HFONT g_fontClock = nullptr;
HFONT g_fontDate = nullptr;
HFONT g_fontBattery = nullptr;
HFONT g_fontIcon = nullptr;
int g_dialogOpen = 0;
bool g_authPromptOpen = false;
DWORD g_mainThreadId = 0;
bool g_settingsUnlocked = false;
bool g_appsScanLoading = false;
unsigned g_appsScanGen = 0;
int g_appsScrollY = 0;
bool g_appsScrollDrag = false;
int g_appsScrollDragFromY = 0;
int g_appsScrollDragFromPos = 0;
int g_appsTab = kAppsTabFav;
int g_appsHover = -1;
int g_appsSelected = -1;
bool g_appsMouseTracked = false;
std::wstring g_appsStatus;
std::map<std::wstring, HICON> g_iconCache;
int g_iconCachePx = 0;
HBITMAP g_appsBackBmp = nullptr;
int g_appsBackW = 0;
int g_appsBackH = 0;
HBITMAP g_stripBackBmp = nullptr;
int g_stripBackW = 0;
int g_stripBackH = 0;

void ApplyShellUi();
void ShowSettings(HWND owner);
void ClearIconCache();
void InvalidateAppsScan();
void ApplyScannedShortcuts(const std::vector<family_shell::ShortcutEntry>& scanned);
void StartAppsScan();
void HandleAppsScanDone(unsigned gen, std::vector<family_shell::ShortcutEntry>* items);
void UpdateAppsScroll(HWND hwnd);
void AppsScrollBy(HWND hwnd, int delta);
void AppsScrollSet(HWND hwnd, int pos);
void FillRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill);
void StrokeRoundRect(HDC hdc, const RECT& r, int radius, COLORREF color, float width);
void DrawPopupBorder(HDC hdc, const RECT& rc, COLORREF color);
void DrawAppsScrollbar(HWND hwnd, HDC hdc);
void AppsEnsureSelectionVisible(HWND hwnd);
void AppsShowContextMenu(HWND hwnd, int x, int y, int index);
bool IsFavoritePath(const std::wstring& path);
void ToggleFavorite(const family_shell::ShortcutEntry& sc);
const std::vector<family_shell::ShortcutEntry>& AppsVisibleList();
void AppsResetInteraction();
void AppsInvalidate(HWND hwnd);
void ShowAppsWindow();
void EnsurePasswordSet();

enum ChipId { kChipApps = 0, kChipSettings = 1, kChipCount = 2 };

HWND DialogOwner() {
  if (g_dialogOwner && IsWindow(g_dialogOwner)) {
    return g_dialogOwner;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FamilyShellDialogOwner";
    RegisterClassW(&wc);
    registered = true;
  }
  g_dialogOwner =
      CreateWindowExW(0, L"FamilyShellDialogOwner", L"Family Shell", WS_OVERLAPPED, CW_USEDEFAULT,
                      CW_USEDEFAULT, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  return g_dialogOwner;
}

struct DialogSession {
  DialogSession() {
    ++g_dialogOpen;
    ReleaseCapture();
  }
  ~DialogSession() {
    if (g_dialogOpen > 0) {
      --g_dialogOpen;
    }
  }
};

void ForceForeground(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  ShowWindow(hwnd, SW_SHOWNORMAL);
  SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  BringWindowToTop(hwnd);
  SetForegroundWindow(hwnd);
}

void WaitFiltered(HANDLE doneEvent) {
  for (;;) {
    DWORD wr = MsgWaitForMultipleObjects(1, &doneEvent, FALSE, INFINITE, QS_ALLINPUT);
    if (wr == WAIT_OBJECT_0) {
      break;
    }
    if (wr == WAIT_OBJECT_0 + 1) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_COMMAND || msg.message == WM_TRAY || msg.message == WM_SYSCOMMAND) {
          continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
    }
  }
}

struct AlertUiState {
  std::wstring text;
  UINT type = 0;
  int result = IDCANCEL;
  bool done = false;
  int hotBtn = -1;
  bool hasCancel = false;
};

void AlertBtnRects(HWND hwnd, bool hasCancel, RECT* okRc, RECT* cancelRc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int bw = 100;
  const int bh = 34;
  const int gap = 14;
  const int y = rc.bottom - 56;
  if (!hasCancel) {
    const int x0 = (rc.right - bw) / 2;
    if (okRc) {
      *okRc = {x0, y, x0 + bw, y + bh};
    }
    if (cancelRc) {
      *cancelRc = {};
    }
    return;
  }
  const int total = bw * 2 + gap;
  const int x0 = (rc.right - total) / 2;
  if (okRc) {
    *okRc = {x0, y, x0 + bw, y + bh};
  }
  if (cancelRc) {
    *cancelRc = {x0 + bw + gap, y, x0 + bw + gap + bw, y + bh};
  }
}

constexpr COLORREF kPopupBg = RGB(14, 16, 20);
constexpr COLORREF kPopupBorder = RGB(92, 110, 136);

void DrawAlertUi(HWND hwnd, HDC hdc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(kPopupBg);
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  auto* st = reinterpret_cast<AlertUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  HFONT old = g_fontUi ? static_cast<HFONT>(SelectObject(hdc, g_fontUi)) : nullptr;
  SetBkMode(hdc, TRANSPARENT);

  COLORREF accent = RGB(70, 140, 220);
  const wchar_t* mark = L"i";
  if (st) {
    if (st->type & MB_ICONERROR) {
      accent = RGB(200, 80, 80);
      mark = L"!";
    } else if (st->type & MB_ICONWARNING) {
      accent = RGB(210, 160, 60);
      mark = L"!";
    }
  }

  RECT badge = {(rc.right - 36) / 2, 28, (rc.right - 36) / 2 + 36, 64};
  FillRoundRect(hdc, badge, 18, accent);
  SetTextColor(hdc, RGB(255, 255, 255));
  DrawTextW(hdc, mark, -1, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  SetTextColor(hdc, RGB(220, 228, 236));
  RECT msg = {36, 80, rc.right - 36, rc.bottom - 80};
  DrawTextW(hdc, st ? st->text.c_str() : L"", -1, &msg,
            DT_CENTER | DT_VCENTER | DT_WORDBREAK);

  RECT okRc = {}, cancelRc = {};
  const bool hasCancel = st && st->hasCancel;
  AlertBtnRects(hwnd, hasCancel, &okRc, &cancelRc);
  const bool hotOk = st && st->hotBtn == 0;
  const bool hotCancel = st && st->hotBtn == 1;
  FillRoundRect(hdc, okRc, 6, hotOk ? RGB(48, 110, 170) : RGB(36, 90, 140));
  SetTextColor(hdc, RGB(235, 240, 245));
  DrawTextW(hdc, L"确定", -1, &okRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if (hasCancel) {
    FillRoundRect(hdc, cancelRc, 6, hotCancel ? RGB(50, 56, 66) : RGB(36, 40, 48));
    DrawTextW(hdc, L"取消", -1, &cancelRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }

  if (old) {
    SelectObject(hdc, old);
  }
  DrawPopupBorder(hdc, rc, kPopupBorder);
}

LRESULT CALLBACK AlertWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* st = reinterpret_cast<AlertUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_CREATE: {
      auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lParam);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      HDC mem = CreateCompatibleDC(hdc);
      HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
      HGDIOBJ old = SelectObject(mem, bmp);
      DrawAlertUi(hwnd, mem);
      BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old);
      DeleteObject(bmp);
      DeleteDC(mem);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!st) {
        break;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      RECT okRc = {}, cancelRc = {};
      AlertBtnRects(hwnd, st->hasCancel, &okRc, &cancelRc);
      int hot = -1;
      if (x >= okRc.left && x < okRc.right && y >= okRc.top && y < okRc.bottom) {
        hot = 0;
      } else if (st->hasCancel && x >= cancelRc.left && x < cancelRc.right && y >= cancelRc.top &&
                 y < cancelRc.bottom) {
        hot = 1;
      }
      if (hot != st->hotBtn) {
        st->hotBtn = hot;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!st) {
        break;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      RECT okRc = {}, cancelRc = {};
      AlertBtnRects(hwnd, st->hasCancel, &okRc, &cancelRc);
      if (x >= okRc.left && x < okRc.right && y >= okRc.top && y < okRc.bottom) {
        st->result = IDOK;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      if (st->hasCancel && x >= cancelRc.left && x < cancelRc.right && y >= cancelRc.top &&
          y < cancelRc.bottom) {
        st->result = IDCANCEL;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        if (st) {
          st->result = st->hasCancel ? IDCANCEL : IDOK;
          st->done = true;
        }
        DestroyWindow(hwnd);
        return 0;
      }
      if (wParam == VK_RETURN) {
        if (st) {
          st->result = IDOK;
          st->done = true;
        }
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st) {
        st->result = st->hasCancel ? IDCANCEL : IDOK;
        st->done = true;
      }
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunDarkAlert(const wchar_t* text, UINT type) {
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = AlertWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FamilyShellAlert";
    wc.hbrBackground = nullptr;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    registered = true;
  }

  AlertUiState state;
  state.text = text ? text : L"";
  state.type = type;
  state.hasCancel = ((type & MB_TYPEMASK) == MB_OKCANCEL) || ((type & MB_TYPEMASK) == MB_YESNO);

  const int w = 360;
  const int h = 220;
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"FamilyShellAlert", L"提示",
                             WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr,
                             GetModuleHandleW(nullptr), &state);
  if (!dlg) {
    return IDCANCEL;
  }
  ForceForeground(dlg);
  MSG msg;
  while (!state.done && IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return state.result;
}

struct AlertThreadArgs {
  std::wstring text;
  UINT type = 0;
  int result = 0;
  HANDLE doneEvent = nullptr;
};

DWORD WINAPI AlertThreadMain(LPVOID param) {
  auto* args = static_cast<AlertThreadArgs*>(param);
  args->result = RunDarkAlert(args->text.c_str(), args->type);
  SetEvent(args->doneEvent);
  return 0;
}

int AlertBox(const wchar_t* text, UINT type) {
  DialogSession session;
  return family_shell::ui::ShowAlertBox(text, type);
}

struct PasswordPromptState {
  std::wstring title;
  std::wstring* out = nullptr;
  bool done = false;
  bool ok = false;
  int hotBtn = -1;  // 0=ok 1=cancel
};

void PasswordEditRect(HWND hwnd, RECT* out);

HFONT g_fontPassword = nullptr;
WNDPROC g_passwordEditPrev = nullptr;
HBITMAP g_passwordCaretBmp = nullptr;

int PasswordEditContentHeight(HWND edit) {
  HDC hdc = GetDC(edit);
  if (!hdc) {
    return 22;
  }
  HFONT font = reinterpret_cast<HFONT>(SendMessageW(edit, WM_GETFONT, 0, 0));
  HFONT old = font ? static_cast<HFONT>(SelectObject(hdc, font)) : nullptr;
  TEXTMETRICW tm = {};
  GetTextMetricsW(hdc, &tm);
  SIZE sz = {};
  GetTextExtentPoint32W(hdc, L"\x25CF", 1, &sz);
  if (old) {
    SelectObject(hdc, old);
  }
  ReleaseDC(edit, hdc);
  int h = tm.tmHeight;
  if (sz.cy > h) {
    h = sz.cy;
  }
  return h > 0 ? h : 22;
}

HBITMAP EnsurePasswordCaretBitmap(int width, int height) {
  if (g_passwordCaretBmp) {
    DeleteObject(g_passwordCaretBmp);
    g_passwordCaretBmp = nullptr;
  }
  HDC screen = GetDC(nullptr);
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bmp && bits) {
    auto* px = static_cast<COLORREF*>(bits);
    const int n = width * height;
    for (int i = 0; i < n; ++i) {
      px[i] = RGB(210, 220, 230);
    }
  }
  ReleaseDC(nullptr, screen);
  g_passwordCaretBmp = bmp;
  return bmp;
}

void PasswordEditInstallCaret(HWND edit) {
  // Caret height must match glyph height. A near-full-control caret is top-anchored
  // by EDIT and therefore looks vertically off-center.
  int h = PasswordEditContentHeight(edit);
  if (h < 14) {
    h = 18;
  }
  const int w = 2;
  HBITMAP bmp = EnsurePasswordCaretBitmap(w, h);
  CreateCaret(edit, bmp, w, h);
  ShowCaret(edit);
}

void PasswordEditLayoutInField(HWND dlg, HWND edit) {
  if (!dlg || !edit) {
    return;
  }
  RECT field = {};
  PasswordEditRect(dlg, &field);
  const int fieldW = field.right - field.left;
  const int fieldH = field.bottom - field.top;
  // Single-line EDIT ignores EM_SETRECT; center a font-sized edit inside the chrome.
  int editH = PasswordEditContentHeight(edit) + 2;
  if (editH > fieldH - 4) {
    editH = fieldH - 4;
  }
  if (editH < 16) {
    editH = fieldH - 4;
  }
  const int editW = fieldW - 8;
  const int editX = field.left + 4;
  const int editY = field.top + (fieldH - editH) / 2;
  SetWindowPos(edit, nullptr, editX, editY, editW, editH, SWP_NOZORDER);
}

LRESULT CALLBACK PasswordEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_SETFOCUS: {
      const LRESULT r = CallWindowProcW(g_passwordEditPrev, hwnd, msg, wParam, lParam);
      PasswordEditInstallCaret(hwnd);
      const int len = GetWindowTextLengthW(hwnd);
      SendMessageW(hwnd, EM_SETSEL, len, len);
      return r;
    }
    case WM_KILLFOCUS:
      DestroyCaret();
      break;
    case WM_LBUTTONDOWN:
    case WM_KEYDOWN:
    case WM_CHAR: {
      const LRESULT r = CallWindowProcW(g_passwordEditPrev, hwnd, msg, wParam, lParam);
      if (GetFocus() == hwnd) {
        PasswordEditInstallCaret(hwnd);
      }
      return r;
    }
    default:
      break;
  }
  return CallWindowProcW(g_passwordEditPrev, hwnd, msg, wParam, lParam);
}

void PasswordBtnRects(HWND hwnd, RECT* okRc, RECT* cancelRc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int bw = 100;
  const int bh = 34;
  const int gap = 16;
  const int total = bw * 2 + gap;
  const int x0 = (rc.right - total) / 2;
  const int y = rc.bottom - 56;
  if (okRc) {
    okRc->left = x0;
    okRc->top = y;
    okRc->right = x0 + bw;
    okRc->bottom = y + bh;
  }
  if (cancelRc) {
    cancelRc->left = x0 + bw + gap;
    cancelRc->top = y;
    cancelRc->right = x0 + bw + gap + bw;
    cancelRc->bottom = y + bh;
  }
}

void PasswordEditRect(HWND hwnd, RECT* out) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int ew = 280;
  const int eh = 40;
  out->left = (rc.right - ew) / 2;
  out->top = 84;
  out->right = out->left + ew;
  out->bottom = out->top + eh;
}

void DrawPasswordUi(HWND hwnd, HDC hdc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(kPopupBg);
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  auto* st = reinterpret_cast<PasswordPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  HFONT old = g_fontUi ? static_cast<HFONT>(SelectObject(hdc, g_fontUi)) : nullptr;
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(230, 236, 242));
  RECT title = {0, 28, rc.right, 60};
  DrawTextW(hdc, (st && !st->title.empty()) ? st->title.c_str() : L"解锁设置", -1, &title,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  RECT field = {};
  PasswordEditRect(hwnd, &field);
  FillRoundRect(hdc, field, 8, RGB(28, 32, 38));
  HPEN pen = CreatePen(PS_SOLID, 1, RGB(58, 68, 82));
  HGDIOBJ oldPen = SelectObject(hdc, pen);
  HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
  RoundRect(hdc, field.left, field.top, field.right, field.bottom, 8, 8);
  SelectObject(hdc, oldBr);
  SelectObject(hdc, oldPen);
  DeleteObject(pen);

  RECT okRc = {}, cancelRc = {};
  PasswordBtnRects(hwnd, &okRc, &cancelRc);
  const bool hotOk = st && st->hotBtn == 0;
  const bool hotCancel = st && st->hotBtn == 1;
  FillRoundRect(hdc, okRc, 6, hotOk ? RGB(48, 110, 170) : RGB(36, 90, 140));
  FillRoundRect(hdc, cancelRc, 6, hotCancel ? RGB(50, 56, 66) : RGB(36, 40, 48));
  SetTextColor(hdc, RGB(235, 240, 245));
  DrawTextW(hdc, L"确定", -1, &okRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  DrawTextW(hdc, L"取消", -1, &cancelRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if (old) {
    SelectObject(hdc, old);
  }
  DrawPopupBorder(hdc, rc, kPopupBorder);
}

void PasswordAccept(HWND hwnd) {
  auto* st = reinterpret_cast<PasswordPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  wchar_t buf[256] = {};
  GetDlgItemTextW(hwnd, 1001, buf, 256);
  if (st && st->out) {
    *st->out = buf;
  }
  if (st) {
    st->ok = true;
    st->done = true;
  }
  DestroyWindow(hwnd);
}

void PasswordCancel(HWND hwnd) {
  auto* st = reinterpret_cast<PasswordPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (st) {
    st->ok = false;
    st->done = true;
  }
  DestroyWindow(hwnd);
}

LRESULT CALLBACK PasswordWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* st = reinterpret_cast<PasswordPromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_CREATE: {
      auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lParam);
      st = reinterpret_cast<PasswordPromptState*>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
      if (!g_fontPassword) {
        g_fontPassword =
            CreateFontW(22, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
      }
      HWND edit = CreateWindowExW(0, L"EDIT", L"",
                                  WS_CHILD | WS_VISIBLE | ES_PASSWORD | ES_CENTER | ES_AUTOHSCROLL |
                                      WS_TABSTOP,
                                  0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(1001), cs->hInstance,
                                  nullptr);
      if (edit) {
        HFONT font = g_fontPassword ? g_fontPassword : g_fontUi;
        if (font) {
          SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        }
        SendMessageW(edit, EM_SETPASSWORDCHAR, 0x25CF, 0);  // ●
        SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(14, 14));
        g_passwordEditPrev = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PasswordEditProc)));
      }
      return 0;
    }
    case WM_SIZE: {
      if (HWND edit = GetDlgItem(hwnd, 1001)) {
        PasswordEditLayoutInField(hwnd, edit);
      }
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      HDC mem = CreateCompatibleDC(hdc);
      HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
      HGDIOBJ old = SelectObject(mem, bmp);
      DrawPasswordUi(hwnd, mem);
      BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old);
      DeleteObject(bmp);
      DeleteDC(mem);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_CTLCOLOREDIT: {
      HDC hdcEdit = reinterpret_cast<HDC>(wParam);
      SetTextColor(hdcEdit, RGB(236, 242, 248));
      SetBkColor(hdcEdit, RGB(28, 32, 38));
      static HBRUSH brush = CreateSolidBrush(RGB(28, 32, 38));
      return reinterpret_cast<LRESULT>(brush);
    }
    case WM_MOUSEMOVE: {
      if (!st) {
        break;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      RECT okRc = {}, cancelRc = {};
      PasswordBtnRects(hwnd, &okRc, &cancelRc);
      int hot = -1;
      if (x >= okRc.left && x < okRc.right && y >= okRc.top && y < okRc.bottom) {
        hot = 0;
      } else if (x >= cancelRc.left && x < cancelRc.right && y >= cancelRc.top &&
                 y < cancelRc.bottom) {
        hot = 1;
      }
      if (hot != st->hotBtn) {
        st->hotBtn = hot;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      RECT okRc = {}, cancelRc = {};
      PasswordBtnRects(hwnd, &okRc, &cancelRc);
      if (x >= okRc.left && x < okRc.right && y >= okRc.top && y < okRc.bottom) {
        PasswordAccept(hwnd);
        return 0;
      }
      if (x >= cancelRc.left && x < cancelRc.right && y >= cancelRc.top && y < cancelRc.bottom) {
        PasswordCancel(hwnd);
        return 0;
      }
      return 0;
    }
    case WM_COMMAND:
      break;
    case WM_CLOSE:
      PasswordCancel(hwnd);
      return 0;
    case WM_DESTROY:
      if (g_passwordCaretBmp) {
        DeleteObject(g_passwordCaretBmp);
        g_passwordCaretBmp = nullptr;
      }
      break;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

struct PasswordThreadArgs {
  std::wstring title;
  std::wstring result;
  bool ok = false;
  HANDLE doneEvent = nullptr;
};

DWORD WINAPI PasswordThreadMain(LPVOID param) {
  auto* args = static_cast<PasswordThreadArgs*>(param);
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = PasswordWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FamilyShellPassword";
    wc.hbrBackground = nullptr;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    registered = true;
  }

  PasswordPromptState state;
  state.title = args->title;
  state.out = &args->result;
  const int w = 400;
  const int h = 220;
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"FamilyShellPassword",
                             args->title.c_str(), WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr,
                             nullptr, GetModuleHandleW(nullptr), &state);
  if (!dlg) {
    SetEvent(args->doneEvent);
    return 1;
  }
  SendMessageW(dlg, WM_SIZE, 0, 0);
  ForceForeground(dlg);
  if (HWND edit = GetDlgItem(dlg, 1001)) {
    SetFocus(edit);
    const int len = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, len, len);
  }
  MSG msg;
  while (!state.done && IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
      PasswordCancel(dlg);
      continue;
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
      PasswordAccept(dlg);
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  args->ok = state.ok;
  SetEvent(args->doneEvent);
  return 0;
}

bool PromptPassword(HWND /*owner*/, const wchar_t* title, std::wstring* out) {
  if (g_authPromptOpen) {
    return false;
  }
  g_authPromptOpen = true;
  DialogSession session;
  const bool ok = family_shell::ui::ShowPasswordPrompt(title, out);
  g_authPromptOpen = false;
  return ok;
}

bool RequireAuth(HWND owner, const wchar_t* title) {
  if (!g_service.auth().hasPassword(g_service.config())) {
    AlertBox(L"请先设置管理密码。", MB_OK | MB_ICONWARNING);
    return false;
  }
  std::wstring pwd;
  if (!PromptPassword(owner, title, &pwd)) {
    return false;
  }
  if (!g_service.auth().verify(g_service.config(), pwd)) {
    AlertBox(L"密码错误。", MB_OK | MB_ICONERROR);
    return false;
  }
  return true;
}

void SaveConfig() {
  // 配置未成功加载时禁止写回，防止把 favorites 等用户数据冲成空。
  if (!g_service.configReady()) {
    return;
  }
  std::wstring err;
  g_service.store().save(g_service.store().defaultConfigPath(), g_service.config(), &err);
}

void ApplyAndSave() {
  std::wstring err;
  g_service.applyFromConfig(&err);
  ApplyShellUi();
}

void EnsurePasswordSet() {
  if (g_service.auth().hasPassword(g_service.config())) {
    return;
  }
  std::wstring err;
  if (g_service.auth().setPassword(&g_service.config(), L"1234", &err)) {
    SaveConfig();
  }
}

void AddShortcut(HWND owner) {
  wchar_t file[MAX_PATH] = {};
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = owner ? owner : DialogOwner();
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrFilter = L"Programs\0*.exe;*.lnk\0All\0*.*\0";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (!GetOpenFileNameW(&ofn)) {
    return;
  }
  family_shell::ShortcutEntry sc;
  sc.path = file;
  const wchar_t* base = wcsrchr(file, L'\\');
  sc.title = base ? (base + 1) : file;
  g_service.config().shortcuts.push_back(sc);
  SaveConfig();
  family_shell::ui::RefreshAppsWindow();
}

void LaunchShortcut(const family_shell::ShortcutEntry& sc) {
  ShellExecuteW(nullptr, L"open", sc.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void ClearIconCache() {
  for (auto& kv : g_iconCache) {
    if (kv.second) {
      DestroyIcon(kv.second);
    }
  }
  g_iconCache.clear();
  g_iconCachePx = 0;
}

void ClearAppsBackbuffer() {
  if (g_appsBackBmp) {
    DeleteObject(g_appsBackBmp);
    g_appsBackBmp = nullptr;
  }
  g_appsBackW = 0;
  g_appsBackH = 0;
}

void ClearStripBackbuffer() {
  if (g_stripBackBmp) {
    DeleteObject(g_stripBackBmp);
    g_stripBackBmp = nullptr;
  }
  g_stripBackW = 0;
  g_stripBackH = 0;
}

HBITMAP EnsureStripBackbuffer(HDC hdc, int w, int h) {
  if (w <= 0 || h <= 0) {
    return nullptr;
  }
  if (g_stripBackBmp && g_stripBackW == w && g_stripBackH == h) {
    return g_stripBackBmp;
  }
  ClearStripBackbuffer();
  g_stripBackBmp = CreateCompatibleBitmap(hdc, w, h);
  g_stripBackW = w;
  g_stripBackH = h;
  return g_stripBackBmp;
}

HBITMAP EnsureAppsBackbuffer(HDC hdc, int w, int h) {
  if (w <= 0 || h <= 0) {
    return nullptr;
  }
  if (g_appsBackBmp && g_appsBackW == w && g_appsBackH == h) {
    return g_appsBackBmp;
  }
  ClearAppsBackbuffer();
  g_appsBackBmp = CreateCompatibleBitmap(hdc, w, h);
  g_appsBackW = w;
  g_appsBackH = h;
  return g_appsBackBmp;
}

int WindowDpi(HWND hwnd) {
  if (hwnd && IsWindow(hwnd)) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static auto pGetDpiForWindow = reinterpret_cast<GetDpiForWindowFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (pGetDpiForWindow) {
      const UINT dpi = pGetDpiForWindow(hwnd);
      if (dpi > 0) {
        return static_cast<int>(dpi);
      }
    }
  }
  HDC screen = GetDC(nullptr);
  const int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
  if (screen) {
    ReleaseDC(nullptr, screen);
  }
  return dpi > 0 ? dpi : 96;
}

int ScaleForDpi(int px, int dpi) {
  return MulDiv(px, dpi, 96);
}

int AppsIconSizePx(HWND hwnd) {
  return ScaleForDpi(kAppsIconSize, WindowDpi(hwnd));
}

int AppsCellHPx(HWND hwnd) {
  return AppsIconSizePx(hwnd) + ScaleForDpi(kAppsCellPad, WindowDpi(hwnd));
}

HICON LoadIconAtSize(const std::wstring& path, int size) {
  if (path.empty() || size <= 0) {
    return nullptr;
  }

  // Extract at exact draw size; draw with DrawIconEx (no DIB flip / crop).
  HICON icon = nullptr;
  if (SUCCEEDED(SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, static_cast<UINT>(size))) &&
      icon) {
    return icon;
  }
  icon = nullptr;
  UINT iconId = 0;
  if (PrivateExtractIconsW(path.c_str(), 0, size, size, &icon, &iconId, 1, 0) > 0 && icon) {
    return icon;
  }

  SHFILEINFOW sfi = {};
  if (!SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX)) {
    return nullptr;
  }
  IImageList* iml = nullptr;
  // Prefer 48px system list (filled). Avoid SHIL_JUMBO corner-padding.
  if (FAILED(SHGetImageList(SHIL_EXTRALARGE, IID_IImageList, reinterpret_cast<void**>(&iml))) ||
      !iml) {
    if (FAILED(SHGetImageList(SHIL_LARGE, IID_IImageList, reinterpret_cast<void**>(&iml))) || !iml) {
      return nullptr;
    }
  }
  HICON raw = nullptr;
  iml->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &raw);
  iml->Release();
  if (!raw) {
    return nullptr;
  }
  if (size == 48 || size == 32) {
    return raw;
  }
  HICON scaled = static_cast<HICON>(CopyImage(raw, IMAGE_ICON, size, size, 0));
  DestroyIcon(raw);
  return scaled;
}

HICON IconForPath(const std::wstring& path, int size) {
  if (size != g_iconCachePx) {
    ClearIconCache();
    g_iconCachePx = size;
  }
  auto it = g_iconCache.find(path);
  if (it != g_iconCache.end()) {
    return it->second;
  }

  std::wstring iconPath = path;
  const std::wstring target = family_shell::ResolveShortcutTarget(path);
  if (!target.empty()) {
    iconPath = target;
  }

  HICON icon = LoadIconAtSize(iconPath, size);
  if (!icon && iconPath != path) {
    icon = LoadIconAtSize(path, size);
  }
  if (icon) {
    g_iconCache[path] = icon;
  }
  return icon;
}

void ApplyScannedShortcuts(const std::vector<family_shell::ShortcutEntry>& scanned) {
  std::vector<family_shell::ShortcutEntry> all = scanned;
  family_shell::FilterToApplicationShortcuts(&all);
  family_shell::DeduplicateShortcuts(&all);

  // 全部：用扫描结果整表替换本地列表
  g_service.config().shortcuts = all;

  // 常用：始终保留配置中的用户选择；仅按 path 刷新 title。
  // 不要对 favorites 做 Filter/按目标去重，否则可能整表被清掉并写回空数组。
  auto& favs = g_service.config().favorites;
  for (auto& fav : favs) {
    for (const auto& sc : all) {
      if (_wcsicmp(fav.path.c_str(), sc.path.c_str()) == 0) {
        if (!sc.title.empty()) {
          fav.title = sc.title;
        }
        break;
      }
    }
  }
}

void InvalidateAppsScan() {
  ++g_appsScanGen;
  g_appsScanLoading = false;
  g_appsStatus.clear();
}

void StartAppsScan() {
  if (g_appsScanLoading) {
    return;
  }
  g_appsScanLoading = true;
  g_appsStatus = L"正在扫描开始菜单…";
  const unsigned gen = ++g_appsScanGen;
  family_shell::ui::RefreshAppsWindow();

  std::thread([gen]() {
    auto* items = new std::vector<family_shell::ShortcutEntry>();
    *items = family_shell::EnumerateStartMenuShortcuts();
    HWND target = (g_host && IsWindow(g_host)) ? g_host : nullptr;
    if (target) {
      if (!PostMessageW(target, WM_APPS_SCAN_DONE, static_cast<WPARAM>(gen),
                        reinterpret_cast<LPARAM>(items))) {
        delete items;
      }
    } else {
      delete items;
    }
  }).detach();
}

void HandleAppsScanDone(unsigned gen, std::vector<family_shell::ShortcutEntry>* items) {
  if (!items || gen != g_appsScanGen) {
    delete items;
    return;
  }
  ApplyScannedShortcuts(*items);
  delete items;
  ClearIconCache();
  SaveConfig();
  g_appsScanLoading = false;
  g_appsScrollY = 0;
  g_appsSelected = -1;
  g_appsHover = -1;
  if (g_service.config().shortcuts.empty()) {
    g_appsStatus = L"未找到开始菜单应用";
  } else {
    wchar_t buf[64];
    swprintf_s(buf, L"已加载 %u 项",
               static_cast<unsigned>(g_service.config().shortcuts.size()));
    g_appsStatus = buf;
  }
  family_shell::ui::RefreshAppsWindow();
}

void AppsInvalidate(HWND hwnd) {
  if (hwnd && IsWindow(hwnd)) {
    InvalidateRect(hwnd, nullptr, FALSE);
  }
}

void AppsResetInteraction() {
  g_appsHover = -1;
  g_appsSelected = -1;
  g_appsScrollY = 0;
}

const std::vector<family_shell::ShortcutEntry>& AppsVisibleList() {
  if (g_appsTab == kAppsTabFav) {
    return g_service.config().favorites;
  }
  return g_service.config().shortcuts;
}

bool IsFavoritePath(const std::wstring& path) {
  for (const auto& fav : g_service.config().favorites) {
    if (_wcsicmp(fav.path.c_str(), path.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

void ToggleFavorite(const family_shell::ShortcutEntry& sc) {
  auto& favs = g_service.config().favorites;
  for (auto it = favs.begin(); it != favs.end(); ++it) {
    if (_wcsicmp(it->path.c_str(), sc.path.c_str()) == 0) {
      favs.erase(it);
      SaveConfig();
      return;
    }
  }
  favs.push_back(sc);
  SaveConfig();
}

void AppsLoadButtonRect(HWND hwnd, RECT* out) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  out->left = rc.right - 100;
  out->top = 12;
  out->right = rc.right - 24;
  out->bottom = 44;
}

void AppsTabRect(int tab, RECT* out) {
  const int w = 72;
  const int gap = 8;
  out->left = 24 + tab * (w + gap);
  out->top = 12;
  out->right = out->left + w;
  out->bottom = 44;
}

bool HitAppsLoad(HWND hwnd, int x, int y) {
  if (g_appsTab != kAppsTabAll || g_appsScanLoading) {
    return false;
  }
  RECT btn = {};
  AppsLoadButtonRect(hwnd, &btn);
  return x >= btn.left && x < btn.right && y >= btn.top && y < btn.bottom;
}

int HitAppsTab(int x, int y) {
  for (int t = 0; t < 2; ++t) {
    RECT r = {};
    AppsTabRect(t, &r);
    if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
      return t;
    }
  }
  return -1;
}

void AppsContentMetrics(HWND hwnd, int* outCols, int* outCellW, int* outCellH, int* outStartX,
                        int* outStartY) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int count = static_cast<int>(AppsVisibleList().size());
  const int gutter = kAppsScrollMargin * 2 + kAppsScrollW + 8;
  const int areaW = (rc.right > gutter) ? (rc.right - gutter) : rc.right;
  const int cellH = AppsCellHPx(hwnd);

  int cols = 6;
  if (count > 0 && count < 6) {
    // Single-row catalogues look balanced when column count matches item count.
    cols = count;
  }
  if (cols < 1) {
    cols = 1;
  }

  int cellW = (areaW > 40) ? (areaW / 6) : 100;
  if (count > 0 && count < 6) {
    // Prefer a comfortable tile width, then center the short row.
    cellW = cellW > 120 ? cellW : 120;
    if (cellW * cols > areaW && cols > 0) {
      cellW = areaW / cols;
    }
  } else {
    cellW = (areaW > 40) ? (areaW / cols) : 100;
  }

  const int rows = count > 0 ? (count + cols - 1) / cols : 0;
  const int gridW = cols * cellW;
  const int gridH = rows * cellH;
  const int startX = (areaW - gridW) / 2;
  const int availH = rc.bottom - kAppsHeaderH;
  int padY = 0;
  if (rows > 0 && gridH + 16 < availH) {
    padY = (availH - gridH) / 2;
  }
  const int startY = kAppsHeaderH + padY - g_appsScrollY;

  if (outCols) {
    *outCols = cols;
  }
  if (outCellW) {
    *outCellW = cellW;
  }
  if (outCellH) {
    *outCellH = cellH;
  }
  if (outStartX) {
    *outStartX = startX;
  }
  if (outStartY) {
    *outStartY = startY;
  }
}

int AppsContentHeight(HWND hwnd) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  int cols = 6;
  int cellH = AppsCellHPx(hwnd);
  AppsContentMetrics(hwnd, &cols, nullptr, &cellH, nullptr, nullptr);
  const int count = static_cast<int>(AppsVisibleList().size());
  const int rows = count > 0 ? (count + cols - 1) / cols : 0;
  const int gridH = rows * cellH;
  const int availH = rc.bottom - kAppsHeaderH;
  // When content fits, report viewport-sized height so scroll stays disabled.
  if (gridH + 16 <= availH) {
    return rc.bottom;
  }
  return kAppsHeaderH + gridH + 16;
}

int AppsScrollMax(HWND hwnd) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int contentH = AppsContentHeight(hwnd);
  return (contentH > rc.bottom) ? (contentH - rc.bottom) : 0;
}

void AppsScrollTrackRect(HWND hwnd, RECT* out) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  out->left = rc.right - kAppsScrollMargin - kAppsScrollW;
  out->top = kAppsHeaderH + 10;
  out->right = rc.right - kAppsScrollMargin;
  out->bottom = rc.bottom - 10;
}

bool AppsScrollThumbRect(HWND hwnd, RECT* out) {
  const int maxPos = AppsScrollMax(hwnd);
  if (maxPos <= 0) {
    return false;
  }
  RECT track = {};
  AppsScrollTrackRect(hwnd, &track);
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int trackH = track.bottom - track.top;
  if (trackH <= 0) {
    return false;
  }
  const int contentH = AppsContentHeight(hwnd);
  int thumbH = static_cast<int>((static_cast<long long>(trackH) * rc.bottom) / contentH);
  if (thumbH < 28) {
    thumbH = 28;
  }
  if (thumbH > trackH) {
    thumbH = trackH;
  }
  const int travel = trackH - thumbH;
  const int thumbY =
      track.top + ((maxPos > 0 && travel > 0) ? (g_appsScrollY * travel) / maxPos : 0);
  out->left = track.left;
  out->top = thumbY;
  out->right = track.right;
  out->bottom = thumbY + thumbH;
  return true;
}

void UpdateAppsScroll(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  const int maxPos = AppsScrollMax(hwnd);
  if (g_appsScrollY < 0) {
    g_appsScrollY = 0;
  }
  if (g_appsScrollY > maxPos) {
    g_appsScrollY = maxPos;
  }
}

void AppsScrollSet(HWND hwnd, int pos) {
  const int maxPos = AppsScrollMax(hwnd);
  if (pos < 0) {
    pos = 0;
  }
  if (pos > maxPos) {
    pos = maxPos;
  }
  if (pos == g_appsScrollY) {
    return;
  }
  g_appsScrollY = pos;
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  rc.top = kAppsHeaderH;
  InvalidateRect(hwnd, &rc, FALSE);
}

void AppsScrollBy(HWND hwnd, int delta) {
  AppsScrollSet(hwnd, g_appsScrollY + delta);
}

void DrawAppsScrollbar(HWND hwnd, HDC hdc) {
  RECT thumb = {};
  if (!AppsScrollThumbRect(hwnd, &thumb)) {
    return;
  }
  RECT track = {};
  AppsScrollTrackRect(hwnd, &track);
  FillRoundRect(hdc, track, 3, RGB(22, 24, 28));
  const COLORREF thumbColor = g_appsScrollDrag ? RGB(78, 86, 98) : RGB(52, 58, 68);
  FillRoundRect(hdc, thumb, 3, thumbColor);
}

int HitShortcut(HWND hwnd, int x, int y) {
  if (y < kAppsHeaderH) {
    return -1;
  }
  RECT track = {};
  AppsScrollTrackRect(hwnd, &track);
  if (x >= track.left - 4) {
    return -1;
  }
  int cols = 0, cellW = 0, cellH = 0, startX = 0, startY = 0;
  AppsContentMetrics(hwnd, &cols, &cellW, &cellH, &startX, &startY);
  const auto& items = AppsVisibleList();
  for (size_t i = 0; i < items.size(); ++i) {
    const int col = static_cast<int>(i % cols);
    const int row = static_cast<int>(i / cols);
    RECT cell = {startX + col * cellW, startY + row * cellH, startX + (col + 1) * cellW,
                 startY + (row + 1) * cellH};
    if (x >= cell.left && x < cell.right && y >= cell.top && y < cell.bottom) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool HitAppsClose(HWND, int, int) {
  return false;
}

void AppsEnsureSelectionVisible(HWND hwnd) {
  if (g_appsSelected < 0) {
    return;
  }
  int cols = 6, cellH = AppsCellHPx(hwnd), startY = 0;
  AppsContentMetrics(hwnd, &cols, nullptr, &cellH, nullptr, &startY);
  if (cols <= 0) {
    return;
  }
  const int row = g_appsSelected / cols;
  // Reconstruct unscrolled top of this row.
  const int padY = startY - kAppsHeaderH + g_appsScrollY;
  const int top = kAppsHeaderH + padY + row * cellH;
  const int bottom = top + cellH;
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int viewTop = kAppsHeaderH + g_appsScrollY;
  const int viewBottom = rc.bottom + g_appsScrollY;
  if (top < viewTop) {
    AppsScrollSet(hwnd, top - kAppsHeaderH);
  } else if (bottom > viewBottom) {
    AppsScrollSet(hwnd, bottom - rc.bottom);
  }
}

void AppsShowContextMenu(HWND hwnd, int x, int y, int index) {
  const auto& items = AppsVisibleList();
  if (index < 0 || index >= static_cast<int>(items.size())) {
    return;
  }
  const auto& sc = items[static_cast<size_t>(index)];
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kCmdAppsOpen, L"打开");
  const UINT favFlags = MF_STRING | (IsFavoritePath(sc.path) ? MF_CHECKED : MF_UNCHECKED);
  AppendMenuW(menu, favFlags, kCmdAppsFav, L"常用");
  POINT pt = {x, y};
  ClientToScreen(hwnd, &pt);
  const int cmd =
      TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
  DestroyMenu(menu);
  if (cmd == kCmdAppsOpen) {
    LaunchShortcut(sc);
  } else if (cmd == kCmdAppsFav) {
    ToggleFavorite(sc);
    if (g_appsTab == kAppsTabFav) {
      if (g_appsSelected >= static_cast<int>(AppsVisibleList().size())) {
        g_appsSelected = static_cast<int>(AppsVisibleList().size()) - 1;
      }
      UpdateAppsScroll(hwnd);
    }
    AppsInvalidate(hwnd);
  }
}

void DrawAppsHeader(HWND hwnd, HDC hdc, const RECT& rc) {
  RECT header = {0, 0, rc.right, kAppsHeaderH};
  HBRUSH bg = CreateSolidBrush(RGB(14, 16, 20));
  FillRect(hdc, &header, bg);
  DeleteObject(bg);

  SetBkMode(hdc, TRANSPARENT);

  const wchar_t* labels[2] = {L"常用", L"全部"};
  for (int t = 0; t < 2; ++t) {
    RECT tabRc = {};
    AppsTabRect(t, &tabRc);
    const bool on = (g_appsTab == t);
    FillRoundRect(hdc, tabRc, 6, on ? RGB(36, 90, 140) : RGB(28, 32, 38));
    SetTextColor(hdc, on ? RGB(235, 240, 245) : RGB(150, 158, 168));
    DrawTextW(hdc, labels[t], -1, &tabRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }

  if (g_appsTab == kAppsTabAll) {
    RECT loadRc = {};
    AppsLoadButtonRect(hwnd, &loadRc);
    FillRoundRect(hdc, loadRc, 6, g_appsScanLoading ? RGB(40, 44, 52) : RGB(36, 90, 140));
    SetTextColor(hdc, g_appsScanLoading ? RGB(140, 148, 156) : RGB(230, 236, 242));
    DrawTextW(hdc, L"加载", -1, &loadRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (!g_appsStatus.empty()) {
      RECT status = {180, 12, loadRc.left - 12, 44};
      SetTextColor(hdc, RGB(150, 160, 170));
      DrawTextW(hdc, g_appsStatus.c_str(), -1, &status,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
  }
}

void DrawApps(HWND hwnd, HDC hdc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(kPopupBg);
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  HFONT old = g_fontUi ? static_cast<HFONT>(SelectObject(hdc, g_fontUi)) : nullptr;
  SetBkMode(hdc, TRANSPARENT);

  int cols = 0, cellW = 0, cellH = 0, startX = 0, startY = 0;
  AppsContentMetrics(hwnd, &cols, &cellW, &cellH, &startX, &startY);
  const auto& items = AppsVisibleList();

  HRGN clip = CreateRectRgn(0, kAppsHeaderH, rc.right, rc.bottom);
  SelectClipRgn(hdc, clip);

  if (items.empty() && !g_appsScanLoading) {
    RECT empty = {40, kAppsHeaderH, rc.right - 40, rc.bottom};
    SetTextColor(hdc, RGB(120, 130, 140));
    const wchar_t* tip = (g_appsTab == kAppsTabFav)
                             ? L"暂无常用应用，到「全部」右键加入常用"
                             : (g_appsScanLoading ? L"正在扫描开始菜单…"
                                                  : L"暂无应用，可点击「加载」刷新");
    DrawTextW(hdc, tip, -1, &empty, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
  }

  for (size_t i = 0; i < items.size(); ++i) {
    const int col = static_cast<int>(i % cols);
    const int row = static_cast<int>(i / cols);
    RECT cell = {startX + col * cellW + 6, startY + row * cellH + 4, startX + (col + 1) * cellW - 6,
                 startY + (row + 1) * cellH - 4};
    if (cell.bottom < kAppsHeaderH || cell.top > rc.bottom) {
      continue;
    }

    const bool hot = (static_cast<int>(i) == g_appsHover);
    const bool sel = (static_cast<int>(i) == g_appsSelected);
    if (hot || sel) {
      const COLORREF fill = sel ? RGB(32, 58, 92) : RGB(40, 48, 58);
      FillRoundRect(hdc, cell, 8, fill);
    }
    if (sel) {
      StrokeRoundRect(hdc, cell, 8, RGB(70, 140, 220), 1.5f);
    }

    const int iconSize = AppsIconSizePx(hwnd);
    HICON icon = IconForPath(items[i].path, iconSize);
    if (icon) {
      const int ix = (cell.left + cell.right - iconSize) / 2;
      const int iy = cell.top + ScaleForDpi(8, WindowDpi(hwnd));
      DrawIconEx(hdc, ix, iy, icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    }

    const int textTop = cell.top + ScaleForDpi(8, WindowDpi(hwnd)) + iconSize + ScaleForDpi(4, WindowDpi(hwnd));
    RECT textRc = {cell.left + 4, textTop, cell.right - 4, cell.bottom - 4};
    SetTextColor(hdc, sel ? RGB(230, 238, 248) : RGB(200, 210, 220));
    DrawTextW(hdc, items[i].title.c_str(), -1, &textRc,
              DT_CENTER | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
  }

  SelectClipRgn(hdc, nullptr);
  DeleteObject(clip);

  DrawAppsScrollbar(hwnd, hdc);
  DrawAppsHeader(hwnd, hdc, rc);

  if (old) {
    SelectObject(hdc, old);
  }
  DrawPopupBorder(hdc, rc, kPopupBorder);
}

void ShowAppsWindow() {
  family_shell::ui::ShowAppsWindow();
  g_apps = family_shell::ui::GetAppsWindowHwnd();
}

void HideAppsWindow() {
  family_shell::ui::HideAppsWindow();
  g_apps = family_shell::ui::GetAppsWindowHwnd();
}

void InstallAppsWindowBridge() {
  family_shell::ui::AppsWindowCallbacks cb = {};
  cb.on_prepare_show = []() {
    const size_t before = g_service.config().shortcuts.size();
    family_shell::FilterToApplicationShortcuts(&g_service.config().shortcuts);
    family_shell::DeduplicateShortcuts(&g_service.config().shortcuts);
    if (g_service.config().shortcuts.size() != before) {
      SaveConfig();
      ClearIconCache();
    }
    if (g_appsTab == kAppsTabAll && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    }
  };
  cb.get_tab = []() { return g_appsTab; };
  cb.set_tab = [](int tab) {
    if (tab != kAppsTabFav && tab != kAppsTabAll) {
      return;
    }
    if (g_appsTab == tab) {
      return;
    }
    g_appsTab = tab;
    AppsResetInteraction();
    if (g_appsTab == kAppsTabAll && !g_service.config().shortcuts.empty()) {
      wchar_t buf[64];
      swprintf_s(buf, L"已加载 %u 项",
                 static_cast<unsigned>(g_service.config().shortcuts.size()));
      g_appsStatus = buf;
    } else if (g_appsTab == kAppsTabFav) {
      g_appsStatus.clear();
    }
  };
  cb.is_loading = []() { return g_appsScanLoading; };
  cb.get_status = [](std::wstring* out) {
    if (out) {
      *out = g_appsStatus;
    }
  };
  cb.item_count = []() { return AppsVisibleList().size(); };
  cb.item_at = [](size_t index, std::wstring* title, std::wstring* path) -> bool {
    const auto& items = AppsVisibleList();
    if (index >= items.size()) {
      return false;
    }
    if (title) {
      *title = items[index].title;
    }
    if (path) {
      *path = items[index].path;
    }
    return true;
  };
  cb.icon_for_path = [](const std::wstring& path, int size) -> HICON {
    return IconForPath(path, size);
  };
  cb.on_load = []() { StartAppsScan(); };
  cb.on_launch = [](const std::wstring& path) {
    for (const auto& sc : AppsVisibleList()) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        LaunchShortcut(sc);
        return;
      }
    }
    family_shell::ShortcutEntry sc;
    sc.path = path;
    LaunchShortcut(sc);
  };
  cb.on_toggle_favorite = [](const std::wstring& path) {
    for (const auto& sc : AppsVisibleList()) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleFavorite(sc);
        return;
      }
    }
    for (const auto& sc : g_service.config().shortcuts) {
      if (_wcsicmp(sc.path.c_str(), path.c_str()) == 0) {
        ToggleFavorite(sc);
        return;
      }
    }
  };
  cb.is_favorite = [](const std::wstring& path) { return IsFavoritePath(path); };
  cb.on_hide = []() {
    if (g_appsScanLoading) {
      InvalidateAppsScan();
    }
    g_appsHover = -1;
  };
  family_shell::ui::SetAppsWindowCallbacks(cb);
}

void AppsSwitchTab(HWND hwnd, int tab) {
  (void)hwnd;
  if (tab != kAppsTabFav && tab != kAppsTabAll) {
    return;
  }
  if (g_appsTab == tab) {
    return;
  }
  g_appsTab = tab;
  AppsResetInteraction();
  if (g_appsTab == kAppsTabAll && !g_service.config().shortcuts.empty()) {
    wchar_t buf[64];
    swprintf_s(buf, L"已加载 %u 项",
               static_cast<unsigned>(g_service.config().shortcuts.size()));
    g_appsStatus = buf;
  } else if (g_appsTab == kAppsTabFav) {
    g_appsStatus.clear();
  }
  family_shell::ui::RefreshAppsWindow();
}

void AppsMoveSelection(HWND hwnd, int dCol, int dRow) {
  const auto& items = AppsVisibleList();
  if (items.empty()) {
    return;
  }
  int cols = 6;
  AppsContentMetrics(hwnd, &cols, nullptr, nullptr, nullptr, nullptr);
  if (cols <= 0) {
    cols = 6;
  }
  int idx = g_appsSelected;
  if (idx < 0) {
    idx = 0;
  } else {
    const int col = idx % cols;
    const int row = idx / cols;
    int nc = col + dCol;
    int nr = row + dRow;
    if (nc < 0) {
      nc = 0;
    }
    if (nc >= cols) {
      nc = cols - 1;
    }
    if (nr < 0) {
      nr = 0;
    }
    idx = nr * cols + nc;
    if (idx >= static_cast<int>(items.size())) {
      idx = static_cast<int>(items.size()) - 1;
    }
  }
  g_appsSelected = idx;
  AppsEnsureSelectionVisible(hwnd);
  AppsInvalidate(hwnd);
}

LRESULT CALLBACK AppsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      ClearAppsBackbuffer();
      UpdateAppsScroll(hwnd);
      AppsInvalidate(hwnd);
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (w > 0 && h > 0) {
        HDC memDc = CreateCompatibleDC(hdc);
        HBITMAP memBmp = EnsureAppsBackbuffer(hdc, w, h);
        HGDIOBJ oldBmp = memBmp ? SelectObject(memDc, memBmp) : nullptr;
        DrawApps(hwnd, memDc);
        BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
        if (oldBmp) {
          SelectObject(memDc, oldBmp);
        }
        DeleteDC(memDc);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
      AppsScrollBy(hwnd, -(delta / WHEEL_DELTA) * 48);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!g_appsMouseTracked) {
        TRACKMOUSEEVENT tme = {};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
        g_appsMouseTracked = true;
      }
      if (g_appsScrollDrag) {
        RECT track = {};
        AppsScrollTrackRect(hwnd, &track);
        RECT thumb = {};
        if (!AppsScrollThumbRect(hwnd, &thumb)) {
          return 0;
        }
        const int travel = (track.bottom - track.top) - (thumb.bottom - thumb.top);
        const int maxPos = AppsScrollMax(hwnd);
        if (travel <= 0 || maxPos <= 0) {
          return 0;
        }
        const int y = GET_Y_LPARAM(lParam);
        const int dy = y - g_appsScrollDragFromY;
        const int next = g_appsScrollDragFromPos + (dy * maxPos) / travel;
        AppsScrollSet(hwnd, next);
        return 0;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      const int hot = HitShortcut(hwnd, x, y);
      if (hot != g_appsHover) {
        g_appsHover = hot;
        AppsInvalidate(hwnd);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      g_appsMouseTracked = false;
      if (g_appsHover != -1) {
        g_appsHover = -1;
        AppsInvalidate(hwnd);
      }
      return 0;
    case WM_LBUTTONDOWN: {
      SetFocus(hwnd);
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      RECT thumb = {};
      if (AppsScrollThumbRect(hwnd, &thumb) && x >= thumb.left - 2 && x < thumb.right + 2 &&
          y >= thumb.top && y < thumb.bottom) {
        g_appsScrollDrag = true;
        g_appsScrollDragFromY = y;
        g_appsScrollDragFromPos = g_appsScrollY;
        SetCapture(hwnd);
        AppsInvalidate(hwnd);
        return 0;
      }
      RECT track = {};
      AppsScrollTrackRect(hwnd, &track);
      if (AppsScrollMax(hwnd) > 0 && x >= track.left - 2 && x < track.right + 2 &&
          y >= track.top && y < track.bottom) {
        RECT th = {};
        AppsScrollThumbRect(hwnd, &th);
        const int page = (track.bottom - track.top);
        if (y < th.top) {
          AppsScrollBy(hwnd, -page);
        } else if (y >= th.bottom) {
          AppsScrollBy(hwnd, page);
        }
        return 0;
      }
      const int tab = HitAppsTab(x, y);
      if (tab >= 0) {
        AppsSwitchTab(hwnd, tab);
        return 0;
      }
      if (HitAppsClose(hwnd, x, y) || HitAppsLoad(hwnd, x, y)) {
        return 0;
      }
      const int idx = HitShortcut(hwnd, x, y);
      if (idx >= 0) {
        g_appsSelected = idx;
        AppsInvalidate(hwnd);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (g_appsScrollDrag) {
        g_appsScrollDrag = false;
        ReleaseCapture();
        AppsInvalidate(hwnd);
        return 0;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      if (HitAppsClose(hwnd, x, y)) {
        HideAppsWindow();
        return 0;
      }
      if (HitAppsLoad(hwnd, x, y)) {
        StartAppsScan();
        return 0;
      }
      return 0;
    }
    case WM_LBUTTONDBLCLK: {
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      const int idx = HitShortcut(hwnd, x, y);
      if (idx >= 0) {
        g_appsSelected = idx;
        LaunchShortcut(AppsVisibleList()[static_cast<size_t>(idx)]);
      }
      return 0;
    }
    case WM_RBUTTONUP: {
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      const int idx = HitShortcut(hwnd, x, y);
      if (idx >= 0) {
        g_appsSelected = idx;
        AppsInvalidate(hwnd);
        AppsShowContextMenu(hwnd, x, y, idx);
      }
      return 0;
    }
    case WM_CAPTURECHANGED:
      g_appsScrollDrag = false;
      return 0;
    case WM_APPS_SCAN_DONE: {
      HandleAppsScanDone(static_cast<unsigned>(wParam),
                         reinterpret_cast<std::vector<family_shell::ShortcutEntry>*>(lParam));
      return 0;
    }
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        HideAppsWindow();
        return 0;
      }
      if (wParam == VK_LEFT) {
        AppsMoveSelection(hwnd, -1, 0);
        return 0;
      }
      if (wParam == VK_RIGHT) {
        AppsMoveSelection(hwnd, 1, 0);
        return 0;
      }
      if (wParam == VK_UP) {
        AppsMoveSelection(hwnd, 0, -1);
        return 0;
      }
      if (wParam == VK_DOWN) {
        AppsMoveSelection(hwnd, 0, 1);
        return 0;
      }
      if (wParam == VK_RETURN) {
        if (g_appsSelected >= 0 &&
            g_appsSelected < static_cast<int>(AppsVisibleList().size())) {
          LaunchShortcut(AppsVisibleList()[static_cast<size_t>(g_appsSelected)]);
        }
        return 0;
      }
      if (wParam == VK_PRIOR) {
        AppsScrollBy(hwnd, -200);
        return 0;
      }
      if (wParam == VK_NEXT) {
        AppsScrollBy(hwnd, 200);
        return 0;
      }
      break;
    case WM_CLOSE:
      HideAppsWindow();
      return 0;
    case WM_DESTROY:
      ClearIconCache();
      ClearAppsBackbuffer();
      break;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void FormatClockLines(std::wstring* timeLine, std::wstring* dateLine) {
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  wchar_t tbuf[32];
  wchar_t dbuf[32];
  swprintf_s(tbuf, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
  swprintf_s(dbuf, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
  if (timeLine) {
    *timeLine = tbuf;
  }
  if (dateLine) {
    *dateLine = dbuf;
  }
}

struct PowerUiState {
  bool present;
  bool charging;
  int percent;
};

bool QueryPowerUiState(PowerUiState* out) {
  if (!out) {
    return false;
  }
  out->present = false;
  out->charging = false;
  out->percent = 0;

  SYSTEM_POWER_STATUS sps = {};
  if (!GetSystemPowerStatus(&sps)) {
    return false;
  }
  // BATTERY_FLAG_NO_BATTERY
  if ((sps.BatteryFlag & 128) != 0) {
    return true;
  }
  if (sps.BatteryLifePercent > 100) {
    return true;
  }
  out->present = true;
  out->percent = static_cast<int>(sps.BatteryLifePercent);
  out->charging = (sps.ACLineStatus == 1) || ((sps.BatteryFlag & 8) != 0);
  return true;
}

int BatteryStripReserve(bool present) {
  if (!present) {
    return 0;
  }
  return kStripBatteryPad + kStripBatteryColW;
}

COLORREF BatteryFillColor(const PowerUiState& power) {
  if (power.charging) {
    return RGB(64, 210, 150);
  }
  if (power.percent <= 10) {
    return RGB(220, 72, 72);
  }
  if (power.percent <= 20) {
    return RGB(220, 150, 64);
  }
  return RGB(110, 186, 120);
}

void DrawChargingBolt(HDC hdc, const RECT& rc) {
  if (rc.right <= rc.left || rc.bottom <= rc.top) {
    return;
  }
  // Small MDL2 lightning above the battery (not full chip icon size).
  const int px = (std::max)(10, static_cast<int>(rc.bottom - rc.top) - 1);
  HFONT boltFont =
      CreateFontW(px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");
  if (!boltFont) {
    boltFont =
        CreateFontW(px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                    DEFAULT_PITCH | FF_DONTCARE, L"Segoe Fluent Icons");
  }
  if (boltFont) {
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 210, 64));
    HFONT old = static_cast<HFONT>(SelectObject(hdc, boltFont));
    RECT textRc = rc;
    DrawTextW(hdc, L"\xE945", -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, old);
    DeleteObject(boltFont);
    return;
  }

  Gdiplus::Graphics g(hdc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  const float x = static_cast<float>(rc.left);
  const float y = static_cast<float>(rc.top);
  const float w = static_cast<float>(rc.right - rc.left);
  const float h = static_cast<float>(rc.bottom - rc.top);
  const float cx = x + w * 0.5f;
  const float cy = y + h * 0.5f;
  Gdiplus::PointF pts[6];
  pts[0] = Gdiplus::PointF(cx + w * 0.12f, cy - h * 0.38f);
  pts[1] = Gdiplus::PointF(cx - w * 0.16f, cy + h * 0.04f);
  pts[2] = Gdiplus::PointF(cx + w * 0.04f, cy + h * 0.04f);
  pts[3] = Gdiplus::PointF(cx - w * 0.12f, cy + h * 0.38f);
  pts[4] = Gdiplus::PointF(cx + w * 0.16f, cy - h * 0.04f);
  pts[5] = Gdiplus::PointF(cx - w * 0.04f, cy - h * 0.04f);
  Gdiplus::SolidBrush bolt(Gdiplus::Color(255, 255, 210, 64));
  g.FillPolygon(&bolt, pts, 6);
}

void DrawVerticalBattery(HDC hdc, const RECT& iconRc, const PowerUiState& power) {
  if (iconRc.right <= iconRc.left || iconRc.bottom <= iconRc.top) {
    return;
  }
  Gdiplus::Graphics g(hdc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

  const float x = static_cast<float>(iconRc.left);
  const float y = static_cast<float>(iconRc.top);
  const float w = static_cast<float>(iconRc.right - iconRc.left);
  const float h = static_cast<float>(iconRc.bottom - iconRc.top);
  const float tipH = (std::max)(2.0f, h * 0.08f);
  const float tipW = (std::max)(4.0f, w * 0.45f);
  const float bodyTop = y + tipH;
  const float bodyH = h - tipH;
  const float radius = 2.0f;

  const COLORREF fillRgb = BatteryFillColor(power);
  const Gdiplus::Color outline =
      power.charging ? Gdiplus::Color(255, 255, 200, 72) : Gdiplus::Color(255, 170, 178, 190);
  const Gdiplus::Color fill(255, GetRValue(fillRgb), GetGValue(fillRgb), GetBValue(fillRgb));

  // Tip (positive terminal).
  Gdiplus::SolidBrush tipBrush(outline);
  g.FillRectangle(&tipBrush, x + (w - tipW) * 0.5f, y, tipW, tipH + 1.0f);

  // Body outline.
  Gdiplus::RectF body(x + 0.5f, bodyTop + 0.5f, w - 1.0f, bodyH - 1.0f);
  Gdiplus::GraphicsPath bodyPath;
  {
    const float d = radius * 2.0f;
    bodyPath.AddArc(body.X, body.Y, d, d, 180.0f, 90.0f);
    bodyPath.AddArc(body.GetRight() - d, body.Y, d, d, 270.0f, 90.0f);
    bodyPath.AddArc(body.GetRight() - d, body.GetBottom() - d, d, d, 0.0f, 90.0f);
    bodyPath.AddArc(body.X, body.GetBottom() - d, d, d, 90.0f, 90.0f);
    bodyPath.CloseFigure();
  }
  Gdiplus::Pen outlinePen(outline, power.charging ? 1.6f : 1.2f);
  g.DrawPath(&outlinePen, &bodyPath);

  // Level fill from bottom.
  const float inset = 1.8f;
  const float innerH = (std::max)(0.0f, bodyH - inset * 2.0f);
  const float levelH = innerH * (static_cast<float>((std::max)(0, (std::min)(100, power.percent))) / 100.0f);
  if (levelH > 0.5f) {
    Gdiplus::RectF level(x + inset, bodyTop + bodyH - inset - levelH, w - inset * 2.0f, levelH);
    Gdiplus::SolidBrush levelBrush(fill);
    g.FillRectangle(&levelBrush, level);
  }
}

void DrawBatteryStripInfo(HDC hdc, const RECT& stripRc, const PowerUiState& power) {
  if (!power.present) {
    return;
  }
  const int colRight = stripRc.right - kStripBatteryPad;
  const int colLeft = colRight - kStripBatteryColW;
  const int pctTop = stripRc.bottom - 1 - kStripBatteryPctH;
  const int boltH = power.charging ? 11 : 0;
  const int iconBottom = pctTop - 2;
  const int iconTop = stripRc.top + 2 + boltH;
  const int iconLeft = colLeft + (kStripBatteryColW - kStripBatteryIconW) / 2;
  RECT iconRc = {iconLeft, iconTop, iconLeft + kStripBatteryIconW, iconBottom};
  if (iconRc.bottom - iconRc.top < 10) {
    iconRc.bottom = iconRc.top + 10;
  }
  if (power.charging) {
    RECT boltRc = {colLeft, stripRc.top + 1, colRight, stripRc.top + 1 + boltH};
    DrawChargingBolt(hdc, boltRc);
  }
  DrawVerticalBattery(hdc, iconRc, power);

  wchar_t pct[16];
  swprintf_s(pct, L"%d%%", power.percent);
  RECT pctRc = {colLeft, pctTop, colRight, stripRc.bottom - 1};
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, power.charging ? RGB(255, 210, 96) : RGB(200, 208, 218));
  HFONT old = nullptr;
  if (g_fontBattery) {
    old = static_cast<HFONT>(SelectObject(hdc, g_fontBattery));
  } else if (g_fontDate) {
    old = static_cast<HFONT>(SelectObject(hdc, g_fontDate));
  }
  DrawTextW(hdc, pct, -1, &pctRc, DT_CENTER | DT_TOP | DT_SINGLELINE);
  if (old) {
    SelectObject(hdc, old);
  }
}

bool g_chipHot[kChipCount] = {};
bool g_chipPressed[kChipCount] = {};
int g_chipCapture = -1;

RECT ChipRect(int chip) {
  const int side = ChipSide();
  const int y = (g_stripH - side) / 2;
  const int x = kChipPad + chip * (side + kChipGap);
  RECT r = {x, y, x + side, y + side};
  return r;
}

int ChipsLeftExtent() {
  return kChipPad + kChipCount * ChipSide() + (kChipCount - 1) * kChipGap + 12;
}

void FillRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill) {
  if (r.right <= r.left || r.bottom <= r.top) {
    return;
  }
  Gdiplus::Graphics g(hdc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
  Gdiplus::SolidBrush brush(
      Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
  const float rad = static_cast<float>((std::max)(0, radius));
  Gdiplus::RectF rf(static_cast<float>(r.left) + 0.5f, static_cast<float>(r.top) + 0.5f,
                    static_cast<float>(r.right - r.left) - 1.0f,
                    static_cast<float>(r.bottom - r.top) - 1.0f);
  if (rad <= 0.5f) {
    g.FillRectangle(&brush, rf);
    return;
  }
  const float d = rad * 2.0f;
  Gdiplus::GraphicsPath path;
  path.AddArc(rf.X, rf.Y, d, d, 180.0f, 90.0f);
  path.AddArc(rf.GetRight() - d, rf.Y, d, d, 270.0f, 90.0f);
  path.AddArc(rf.GetRight() - d, rf.GetBottom() - d, d, d, 0.0f, 90.0f);
  path.AddArc(rf.X, rf.GetBottom() - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
  g.FillPath(&brush, &path);
}

void StrokeRoundRect(HDC hdc, const RECT& r, int radius, COLORREF color, float width) {
  if (r.right <= r.left || r.bottom <= r.top) {
    return;
  }
  Gdiplus::Graphics g(hdc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
  Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)),
                   width);
  const float rad = static_cast<float>((std::max)(0, radius));
  Gdiplus::RectF rf(static_cast<float>(r.left) + width * 0.5f,
                    static_cast<float>(r.top) + width * 0.5f,
                    static_cast<float>(r.right - r.left) - width,
                    static_cast<float>(r.bottom - r.top) - width);
  if (rad <= 0.5f) {
    g.DrawRectangle(&pen, rf);
    return;
  }
  const float d = rad * 2.0f;
  Gdiplus::GraphicsPath path;
  path.AddArc(rf.X, rf.Y, d, d, 180.0f, 90.0f);
  path.AddArc(rf.GetRight() - d, rf.Y, d, d, 270.0f, 90.0f);
  path.AddArc(rf.GetRight() - d, rf.GetBottom() - d, d, d, 0.0f, 90.0f);
  path.AddArc(rf.X, rf.GetBottom() - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
  g.DrawPath(&pen, &path);
}

void DrawPopupBorder(HDC hdc, const RECT& rc, COLORREF color) {
  HBRUSH br = CreateSolidBrush(color);
  FrameRect(hdc, &rc, br);
  DeleteObject(br);
}

void DrawChip(HDC hdc, int chip) {
  const RECT r = ChipRect(chip);
  COLORREF fill = RGB(48, 54, 64);
  if (g_chipPressed[chip]) {
    fill = RGB(58, 110, 188);
  } else if (g_chipHot[chip]) {
    fill = RGB(62, 70, 84);
  }
  const int radius = (r.right - r.left) >= 36 ? 8 : 6;
  FillRoundRect(hdc, r, radius, fill);

  // Segoe MDL2: ViewAll / Settings
  const wchar_t* glyph = (chip == kChipSettings) ? L"\xE713" : L"\xE71D";
  const wchar_t* fallback = (chip == kChipSettings) ? L"设置" : L"应用";
  const bool useIcon = (g_fontIcon != nullptr);

  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(230, 236, 244));
  HFONT font = useIcon ? g_fontIcon : g_fontUi;
  HFONT old = font ? static_cast<HFONT>(SelectObject(hdc, font)) : nullptr;
  RECT textRc = r;
  DrawTextW(hdc, useIcon ? glyph : fallback, -1, &textRc,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if (old) {
    SelectObject(hdc, old);
  }
}

void EnsureStripTooltips(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (g_stripTooltip && IsWindow(g_stripTooltip)) {
    DestroyWindow(g_stripTooltip);
    g_stripTooltip = nullptr;
  }
  g_stripTooltip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr,
                                   WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, hwnd,
                                   nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!g_stripTooltip) {
    return;
  }
  SetWindowPos(g_stripTooltip, HWND_TOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  SendMessageW(g_stripTooltip, TTM_SETMAXTIPWIDTH, 0, 200);

  const wchar_t* tips[2] = {L"应用", L"设置"};
  for (int i = 0; i < kChipCount; ++i) {
    TOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_SUBCLASS;
    ti.hwnd = hwnd;
    ti.uId = static_cast<UINT_PTR>(i);
    ti.rect = ChipRect(i);
    ti.lpszText = const_cast<wchar_t*>(tips[i]);
    SendMessageW(g_stripTooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
  }
}

void DrawTaskStrip(HWND hwnd, HDC hdc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(RGB(22, 24, 28));
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  HPEN pen = CreatePen(PS_SOLID, 1, RGB(40, 44, 52));
  HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
  MoveToEx(hdc, 0, 0, nullptr);
  LineTo(hdc, rc.right, 0);
  SelectObject(hdc, oldPen);
  DeleteObject(pen);

  DrawChip(hdc, kChipApps);
  DrawChip(hdc, kChipSettings);

  PowerUiState power = {};
  QueryPowerUiState(&power);
  const int batteryReserve = BatteryStripReserve(power.present);

  SetBkMode(hdc, TRANSPARENT);
  HFONT old = g_fontUi ? static_cast<HFONT>(SelectObject(hdc, g_fontUi)) : nullptr;

  std::wstring timeLine;
  std::wstring dateLine;
  FormatClockLines(&timeLine, &dateLine);
  const int clockRight = rc.right - 14 - batteryReserve;
  RECT clockRc = {clockRight - kStripClockW + 14, 3, clockRight, rc.bottom / 2 + 1};
  RECT dateRc = {clockRight - kStripClockW + 2, rc.bottom / 2 - 1, clockRight, rc.bottom - 4};
  if (g_fontClock) {
    SelectObject(hdc, g_fontClock);
  }
  SetTextColor(hdc, RGB(236, 240, 246));
  DrawTextW(hdc, timeLine.c_str(), -1, &clockRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  if (g_fontDate) {
    SelectObject(hdc, g_fontDate);
  }
  SetTextColor(hdc, RGB(188, 196, 206));
  DrawTextW(hdc, dateLine.c_str(), -1, &dateRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  if (old) {
    SelectObject(hdc, old);
  }

  DrawBatteryStripInfo(hdc, rc, power);
}

int HitChip(int x, int y) {
  for (int i = 0; i < kChipCount; ++i) {
    const RECT r = ChipRect(i);
    if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
      return i;
    }
  }
  return -1;
}

void InvalidateChip(HWND hwnd, int chip) {
  if (chip < 0 || chip >= kChipCount) {
    return;
  }
  RECT r = ChipRect(chip);
  InflateRect(&r, 2, 2);
  InvalidateRect(hwnd, &r, FALSE);
}

LRESULT CALLBACK TaskStripProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE:
      SetTimer(hwnd, kTimerClock, 1000, nullptr);
      EnsureStripTooltips(hwnd);
      return 0;
    case WM_MOUSEMOVE: {
      TRACKMOUSEEVENT tme = {};
      tme.cbSize = sizeof(tme);
      tme.dwFlags = TME_LEAVE;
      tme.hwndTrack = hwnd;
      TrackMouseEvent(&tme);
      const int hot = HitChip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      for (int i = 0; i < kChipCount; ++i) {
        const bool now = (hot == i);
        if (now != g_chipHot[i]) {
          g_chipHot[i] = now;
          InvalidateChip(hwnd, i);
        }
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      for (int i = 0; i < kChipCount; ++i) {
        if (g_chipHot[i] || g_chipPressed[i]) {
          g_chipHot[i] = false;
          g_chipPressed[i] = false;
          InvalidateChip(hwnd, i);
        }
      }
      g_chipCapture = -1;
      return 0;
    case WM_LBUTTONDOWN: {
      const int chip = HitChip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      if (chip >= 0) {
        g_chipCapture = chip;
        g_chipPressed[chip] = true;
        SetCapture(hwnd);
        InvalidateChip(hwnd, chip);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const int inside = HitChip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      const int pressed = g_chipCapture;
      if (GetCapture() == hwnd) {
        ReleaseCapture();
      }
      for (int i = 0; i < kChipCount; ++i) {
        g_chipPressed[i] = false;
        InvalidateChip(hwnd, i);
      }
      g_chipCapture = -1;
      if (pressed >= 0 && pressed == inside) {
        if (pressed == kChipApps) {
          ShowAppsWindow();
        } else if (pressed == kChipSettings) {
          ShowSettings(hwnd);
        }
      }
      return 0;
    }
    case WM_TIMER:
      if (wParam == kTimerClock) {
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        const int reserve = BatteryStripReserve(true);
        RECT clockArea = {rc.right - kStripClockW - reserve - 24, 0, rc.right, rc.bottom};
        InvalidateRect(hwnd, &clockArea, FALSE);
      }
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (w > 0 && h > 0) {
        HDC memDc = CreateCompatibleDC(hdc);
        HBITMAP memBmp = EnsureStripBackbuffer(hdc, w, h);
        HBITMAP oldBmp = memBmp
                             ? static_cast<HBITMAP>(SelectObject(memDc, memBmp))
                             : nullptr;
        DrawTaskStrip(hwnd, memDc);
        BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
        if (oldBmp) {
          SelectObject(memDc, oldBmp);
        }
        DeleteDC(memDc);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_CLOSE:
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void DestroyTaskStrip() {
  family_shell::ui::HideTaskStrip();
  g_taskStrip = nullptr;
}

void EnsureTaskStrip(HINSTANCE hi) {
  (void)hi;
  if (g_mainThreadId != 0 && GetCurrentThreadId() != g_mainThreadId) {
    return;
  }
  const int sx = GetSystemMetrics(SM_CXSCREEN);
  const int sy = GetSystemMetrics(SM_CYSCREEN);
  if (g_stripH < 24) {
    g_stripH = MeasureSystemTaskbarHeight();
  }
  family_shell::ui::TaskStripCallbacks cb = {};
  cb.on_apps = []() {
    if (g_host && IsWindow(g_host)) {
      PostMessageW(g_host, WM_SHOW_APPS, 0, 0);
    } else {
      ShowAppsWindow();
    }
  };
  cb.on_settings = []() { ShowSettings(DialogOwner()); };
  cb.on_terminal = []() {
    // Prefer Windows Terminal; fall back to cmd. Start in user profile.
    wchar_t home[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    const wchar_t* cwd = (n > 0 && n < MAX_PATH) ? home : nullptr;
    HINSTANCE wt = NULL;
    if (cwd) {
      wchar_t args[MAX_PATH + 16];
      swprintf_s(args, L"-d \"%s\"", home);
      wt = ShellExecuteW(nullptr, L"open", L"wt.exe", args, cwd, SW_SHOWNORMAL);
    } else {
      wt = ShellExecuteW(nullptr, L"open", L"wt.exe", nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (reinterpret_cast<INT_PTR>(wt) <= 32) {
      ShellExecuteW(nullptr, L"open", L"cmd.exe", nullptr, cwd, SW_SHOWNORMAL);
    }
  };
  cb.on_explorer = []() {
    ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
  };
  cb.on_task_manager = []() {
    ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
  };
  cb.on_system_settings = []() {
    ShellExecuteW(nullptr, L"open", L"ms-settings:", nullptr, nullptr, SW_SHOWNORMAL);
  };
  family_shell::ui::ShowTaskStrip(sx, sy, g_stripH, cb);
  g_taskStrip = family_shell::ui::GetTaskStripHwnd();
}

void ApplyShellUi() {
  if (g_mainThreadId != 0 && GetCurrentThreadId() != g_mainThreadId) {
    if (g_host && IsWindow(g_host)) {
      SendMessageW(g_host, WM_APPLY_SHELL_UI, 0, 0);
    }
    return;
  }

  HINSTANCE hi = GetModuleHandleW(nullptr);
  const bool custom = (g_service.config().taskbarMode == "custom");

  // Keep config + system taskbar in sync with the selected mode.
  g_service.config().hideTaskbar = custom;

  if (custom) {
    // Measure while the system tray is still visible, then hide it and show ours.
    if (!(g_taskStrip && IsWindow(g_taskStrip)) && !family_shell::ui::IsTaskStripVisible()) {
      g_stripH = MeasureSystemTaskbarHeight();
    }
    g_service.desktop().hideTaskbar(true);
    EnsureTaskStrip(hi);
  } else {
    DestroyTaskStrip();
    g_service.desktop().hideTaskbar(false);
  }

  if (family_shell::ui::IsAppsWindowVisible()) {
    family_shell::ui::RefreshAppsWindow();
  }
}

struct SettingsUiState {
  bool hideIcons = true;
  bool blackWallpaper = false;
  bool disableDesktopContext = true;
  bool autostart = false;
  bool restoreOnExit = true;
  bool taskbarCustom = true;
  int hotRow = -1;
  int hotBtn = -1;
};

enum SettingsRowId {
  kSetHideIcons = 0,
  kSetTaskbarSys = 1,
  kSetTaskbarCustom = 2,
  kSetBlackWall = 3,
  kSetNoCtx = 4,
  kSetAutostart = 5,
  kSetRestore = 6,
  kSetRowCount = 7
};

enum SettingsBtnId {
  kSetBtnApply = 0,
  kSetBtnRestoreDesk = 1,
  kSetBtnAddShortcut = 2,
  kSetBtnClose = 3,
  kSetBtnExit = 4,
  kSetBtnCount = 5
};

void SettingsRowRect(HWND hwnd, int row, RECT* out) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int rowH = 40;
  const int contentW = 400;
  const int x0 = (rc.right - contentW) / 2;
  const int y0 = 64;
  out->left = x0;
  out->top = y0 + row * rowH;
  out->right = x0 + contentW;
  out->bottom = out->top + rowH - 4;
}

void SettingsBtnRect(HWND hwnd, int btn, RECT* out) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int bw = 120;
  const int bh = 34;
  const int gap = 10;
  const int rowGap = 10;
  // Row0: 应用 / 恢复桌面 / 添加快捷方式
  // Row1: 关闭 / 退出
  const int row = (btn >= 3) ? 1 : 0;
  const int col = (btn >= 3) ? (btn - 3) : btn;
  const int cols = (row == 0) ? 3 : 2;
  const int total = bw * cols + gap * (cols - 1);
  const int x0 = (rc.right - total) / 2;
  const int yBase = rc.bottom - 20 - bh * 2 - rowGap;
  out->left = x0 + col * (bw + gap);
  out->top = yBase + row * (bh + rowGap);
  out->right = out->left + bw;
  out->bottom = out->top + bh;
}

bool SettingsRowChecked(const SettingsUiState& st, int row) {
  switch (row) {
    case kSetHideIcons:
      return st.hideIcons;
    case kSetTaskbarSys:
      return !st.taskbarCustom;
    case kSetTaskbarCustom:
      return st.taskbarCustom;
    case kSetBlackWall:
      return st.blackWallpaper;
    case kSetNoCtx:
      return st.disableDesktopContext;
    case kSetAutostart:
      return st.autostart;
    case kSetRestore:
      return st.restoreOnExit;
    default:
      return false;
  }
}

void SettingsToggleRow(SettingsUiState* st, int row) {
  if (!st) {
    return;
  }
  switch (row) {
    case kSetHideIcons:
      st->hideIcons = !st->hideIcons;
      break;
    case kSetTaskbarSys:
      st->taskbarCustom = false;
      break;
    case kSetTaskbarCustom:
      st->taskbarCustom = true;
      break;
    case kSetBlackWall:
      st->blackWallpaper = !st->blackWallpaper;
      break;
    case kSetNoCtx:
      st->disableDesktopContext = !st->disableDesktopContext;
      break;
    case kSetAutostart:
      st->autostart = !st->autostart;
      break;
    case kSetRestore:
      st->restoreOnExit = !st->restoreOnExit;
      break;
    default:
      break;
  }
}

const wchar_t* SettingsRowLabel(int row) {
  switch (row) {
    case kSetHideIcons:
      return L"隐藏桌面图标";
    case kSetTaskbarSys:
      return L"任务栏：系统";
    case kSetTaskbarCustom:
      return L"任务栏：自研";
    case kSetBlackWall:
      return L"黑色桌面背景";
    case kSetNoCtx:
      return L"禁用桌面右键菜单";
    case kSetAutostart:
      return L"开机自启动";
    case kSetRestore:
      return L"退出时恢复系统桌面";
    default:
      return L"";
  }
}

const wchar_t* SettingsBtnLabel(int btn) {
  switch (btn) {
    case kSetBtnApply:
      return L"应用";
    case kSetBtnRestoreDesk:
      return L"恢复桌面";
    case kSetBtnAddShortcut:
      return L"添加快捷方式";
    case kSetBtnClose:
      return L"关闭";
    case kSetBtnExit:
      return L"退出应用";
    default:
      return L"";
  }
}

void DrawSettingsUi(HWND hwnd, HDC hdc) {
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  HBRUSH bg = CreateSolidBrush(kPopupBg);
  FillRect(hdc, &rc, bg);
  DeleteObject(bg);

  auto* st = reinterpret_cast<SettingsUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  HFONT old = g_fontUi ? static_cast<HFONT>(SelectObject(hdc, g_fontUi)) : nullptr;
  SetBkMode(hdc, TRANSPARENT);

  SetTextColor(hdc, RGB(230, 236, 242));
  RECT title = {0, 20, rc.right, 52};
  DrawTextW(hdc, L"设置", -1, &title, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  for (int i = 0; i < kSetRowCount; ++i) {
    RECT row = {};
    SettingsRowRect(hwnd, i, &row);
    const bool hot = st && st->hotRow == i;
    const bool on = st && SettingsRowChecked(*st, i);
    if (hot) {
      FillRoundRect(hdc, row, 6, RGB(28, 34, 42));
    }
    // Toggle chip
    RECT chip = {row.left + 8, row.top + 8, row.left + 28, row.bottom - 8};
    FillRoundRect(hdc, chip, 4, on ? RGB(36, 90, 140) : RGB(40, 44, 52));
    if (on) {
      SetTextColor(hdc, RGB(235, 240, 245));
      DrawTextW(hdc, L"✓", -1, &chip, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SetTextColor(hdc, RGB(210, 218, 226));
    RECT text = {row.left + 40, row.top, row.right - 8, row.bottom};
    DrawTextW(hdc, SettingsRowLabel(i), -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }

  for (int b = 0; b < kSetBtnCount; ++b) {
    RECT br = {};
    SettingsBtnRect(hwnd, b, &br);
    const bool hot = st && st->hotBtn == b;
    COLORREF fill = RGB(36, 40, 48);
    if (b == kSetBtnApply) {
      fill = hot ? RGB(48, 110, 170) : RGB(36, 90, 140);
    } else if (b == kSetBtnExit) {
      fill = hot ? RGB(160, 60, 60) : RGB(130, 48, 48);
    } else if (hot) {
      fill = RGB(50, 56, 66);
    }
    FillRoundRect(hdc, br, 6, fill);
    SetTextColor(hdc, RGB(235, 240, 245));
    DrawTextW(hdc, SettingsBtnLabel(b), -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }

  if (old) {
    SelectObject(hdc, old);
  }
  DrawPopupBorder(hdc, rc, kPopupBorder);
}

void SettingsApplyFromUi(HWND hwnd) {
  auto* st = reinterpret_cast<SettingsUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!st) {
    return;
  }
  auto& c = g_service.config();
  c.hideIcons = st->hideIcons;
  c.taskbarMode = st->taskbarCustom ? "custom" : "system";
  c.blackWallpaper = st->blackWallpaper;
  c.disableDesktopContext = st->disableDesktopContext;
  c.autostart = st->autostart;
  c.restoreOnExit = st->restoreOnExit;
  ApplyAndSave();
  AlertBox(L"已应用。", MB_OK | MB_ICONINFORMATION);
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto* st = reinterpret_cast<SettingsUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_CREATE: {
      auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lParam);
      auto* state = reinterpret_cast<SettingsUiState*>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      HDC mem = CreateCompatibleDC(hdc);
      HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
      HGDIOBJ old = SelectObject(mem, bmp);
      DrawSettingsUi(hwnd, mem);
      BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old);
      DeleteObject(bmp);
      DeleteDC(mem);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!st) {
        break;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      int hotRow = -1;
      int hotBtn = -1;
      for (int i = 0; i < kSetRowCount; ++i) {
        RECT r = {};
        SettingsRowRect(hwnd, i, &r);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
          hotRow = i;
          break;
        }
      }
      for (int b = 0; b < kSetBtnCount; ++b) {
        RECT r = {};
        SettingsBtnRect(hwnd, b, &r);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
          hotBtn = b;
          break;
        }
      }
      if (hotRow != st->hotRow || hotBtn != st->hotBtn) {
        st->hotRow = hotRow;
        st->hotBtn = hotBtn;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!st) {
        break;
      }
      const int x = GET_X_LPARAM(lParam);
      const int y = GET_Y_LPARAM(lParam);
      for (int i = 0; i < kSetRowCount; ++i) {
        RECT r = {};
        SettingsRowRect(hwnd, i, &r);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
          SettingsToggleRow(st, i);
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
      }
      for (int b = 0; b < kSetBtnCount; ++b) {
        RECT r = {};
        SettingsBtnRect(hwnd, b, &r);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
          if (b == kSetBtnApply) {
            SettingsApplyFromUi(hwnd);
          } else if (b == kSetBtnRestoreDesk) {
            std::wstring err;
            g_service.restoreSystemDesktop(&err);
            AlertBox(L"已恢复系统桌面。", MB_OK | MB_ICONINFORMATION);
          } else if (b == kSetBtnAddShortcut) {
            AddShortcut(hwnd);
          } else if (b == kSetBtnClose) {
            DestroyWindow(hwnd);
          } else if (b == kSetBtnExit) {
            if (AlertBox(L"确定退出 Family Shell？", MB_OKCANCEL | MB_ICONWARNING) == IDOK) {
              DestroyWindow(hwnd);
              if (g_host && IsWindow(g_host)) {
                PostMessageW(g_host, WM_CLOSE, 0, 0);
              }
            }
          }
          return 0;
        }
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      g_settingsUnlocked = false;
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

struct SettingsThreadArgs {
  HANDLE doneEvent = nullptr;
};

DWORD WINAPI SettingsThreadMain(LPVOID param) {
  auto* args = static_cast<SettingsThreadArgs*>(param);
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = SettingsWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FamilyShellSettings";
    wc.hbrBackground = nullptr;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    registered = true;
  }

  SettingsUiState state;
  auto& c = g_service.config();
  state.hideIcons = c.hideIcons;
  state.blackWallpaper = c.blackWallpaper;
  state.disableDesktopContext = c.disableDesktopContext;
  state.autostart = c.autostart;
  state.restoreOnExit = c.restoreOnExit;
  state.taskbarCustom = (c.taskbarMode == "custom");

  const int w = 480;
  const int h = 460;
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
  const int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"FamilyShellSettings", L"设置",
                             WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr,
                             GetModuleHandleW(nullptr), &state);
  if (dlg) {
    ForceForeground(dlg);
    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  SetEvent(args->doneEvent);
  return 0;
}

void InstallSettingsWindowBridge() {
  family_shell::ui::SettingsWindowCallbacks cb = {};
  cb.load_state = [](family_shell::ui::SettingsState* out) {
    if (!out) {
      return;
    }
    const auto& c = g_service.config();
    out->hide_icons = c.hideIcons;
    out->black_wallpaper = c.blackWallpaper;
    out->disable_desktop_context = c.disableDesktopContext;
    out->autostart = c.autostart;
    out->restore_on_exit = c.restoreOnExit;
    out->taskbar_custom = (c.taskbarMode == "custom");
  };
  cb.on_apply = [](const family_shell::ui::SettingsState& st) {
    auto& c = g_service.config();
    c.hideIcons = st.hide_icons;
    c.taskbarMode = st.taskbar_custom ? "custom" : "system";
    c.blackWallpaper = st.black_wallpaper;
    c.disableDesktopContext = st.disable_desktop_context;
    c.autostart = st.autostart;
    c.restoreOnExit = st.restore_on_exit;
    ApplyAndSave();
    AlertBox(L"已应用。", MB_OK | MB_ICONINFORMATION);
  };
  cb.on_restore_desktop = []() {
    std::wstring err;
    g_service.restoreSystemDesktop(&err);
    AlertBox(L"已恢复系统桌面。", MB_OK | MB_ICONINFORMATION);
  };
  cb.on_add_shortcut = []() { AddShortcut(DialogOwner()); };
  cb.on_exit_app = []() {
    if (AlertBox(L"确定退出 Family Shell？", MB_OKCANCEL | MB_ICONWARNING) == IDOK) {
      family_shell::ui::QuitModalLoop();
      if (g_host && IsWindow(g_host)) {
        PostMessageW(g_host, WM_CLOSE, 0, 0);
      }
    }
  };
  cb.on_closed = []() { g_settingsUnlocked = false; };
  family_shell::ui::SetSettingsWindowCallbacks(cb);
}

void ShowSettings(HWND owner) {
  if (!RequireAuth(owner, L"解锁设置")) {
    return;
  }
  g_settingsUnlocked = true;
  DialogSession session;
  family_shell::ui::ShowSettingsWindow();
}

void SetupTray(HWND hwnd) {
  ZeroMemory(&g_tray, sizeof(g_tray));
  g_tray.cbSize = sizeof(g_tray);
  g_tray.hWnd = hwnd;
  g_tray.uID = kTrayId;
  g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  g_tray.uCallbackMessage = WM_TRAY;
  g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(g_tray.szTip, L"Family Shell");
  Shell_NotifyIconW(NIM_ADD, &g_tray);
}

void RemoveTray() {
  Shell_NotifyIconW(NIM_DELETE, &g_tray);
}

void ShowTrayMenu(HWND hwnd) {
  if (g_authPromptOpen || g_dialogOpen > 0) {
    return;
  }
  POINT pt;
  GetCursorPos(&pt);
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, 4001, L"打开应用入口");
  AppendMenuW(menu, MF_STRING, 4002, L"打开设置");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, 4003, L"恢复系统桌面");
  AppendMenuW(menu, MF_STRING, 4004, L"退出程序");
  SetForegroundWindow(hwnd);
  const int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y,
                                 0, hwnd, nullptr);
  DestroyMenu(menu);
  if (cmd == 4001) {
    PostMessageW(hwnd, WM_SHOW_APPS, 0, 0);
  } else if (cmd == 4002) {
    ShowSettings(hwnd);
  } else if (cmd == 4003) {
    if (RequireAuth(hwnd, L"恢复系统桌面")) {
      std::wstring err;
      g_service.restoreSystemDesktop(&err);
    }
  } else if (cmd == 4004) {
    if (RequireAuth(hwnd, L"退出程序")) {
      DestroyWindow(hwnd);
    }
  }
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE:
      SetTimer(hwnd, kTimerShellUi, 2000, nullptr);
      return 0;
    case WM_TIMER:
      if (wParam == kTimerShellUi) {
        // Runtime heal: keep the visible taskbar matched to current mode.
        ApplyShellUi();
      }
      return 0;
    case WM_APPLY_SHELL_UI:
      ApplyShellUi();
      return 0;
    case WM_SHOW_APPS:
      ShowAppsWindow();
      return 0;
    case WM_AURALITE_SMOKE:
      family_shell::ui::ShowAuraliteSmokeWindow();
      return 0;
    case WM_APPS_SCAN_DONE:
      HandleAppsScanDone(static_cast<unsigned>(wParam),
                         reinterpret_cast<std::vector<family_shell::ShortcutEntry>*>(lParam));
      return 0;
    case WM_TRAY:
      if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
        ShowTrayMenu(hwnd);
      } else if (lParam == WM_LBUTTONDBLCLK) {
        PostMessageW(hwnd, WM_SHOW_APPS, 0, 0);
      }
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd, kTimerShellUi);
      RemoveTray();
      DestroyTaskStrip();
      family_shell::ui::DestroyAppsWindow();
      g_apps = nullptr;
      if (g_fontUi) {
        DeleteObject(g_fontUi);
        g_fontUi = nullptr;
      }
      if (g_fontPassword) {
        DeleteObject(g_fontPassword);
        g_fontPassword = nullptr;
      }
      if (g_fontClock) {
        DeleteObject(g_fontClock);
        g_fontClock = nullptr;
      }
      if (g_fontDate) {
        DeleteObject(g_fontDate);
        g_fontDate = nullptr;
      }
      if (g_fontBattery) {
        DeleteObject(g_fontBattery);
        g_fontBattery = nullptr;
      }
      if (g_fontIcon) {
        DeleteObject(g_fontIcon);
        g_fontIcon = nullptr;
      }
      if (g_dialogOwner && IsWindow(g_dialogOwner)) {
        DestroyWindow(g_dialogOwner);
        g_dialogOwner = nullptr;
      }
      {
        std::wstring err;
        g_service.shutdown(&err);
      }
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int) {
  g_mainThreadId = GetCurrentThreadId();
  using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
  auto pSetDpiCtx = reinterpret_cast<SetDpiCtxFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
  if (!pSetDpiCtx || !pSetDpiCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
    SetProcessDPIAware();
  }

  // AuraLite requires MessageLoopForUI; bootstrap runtime (AtExit + GDI+ + ResourceBundle).
  family_shell::ui::InitAuraRuntime();
  {
    MessageLoop message_loop(MessageLoop::TYPE_UI);

    HRESULT ole_hr = OleInitialize(nullptr);
    (void)ole_hr;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);
    DialogOwner();

    std::wstring err;
    // Capture system tray height before initialize may hide it (custom mode default).
    g_stripH = MeasureSystemTaskbarHeight();
    g_service.initialize(&err);
    EnsurePasswordSet();

    g_fontUi = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_fontClock = CreateFontW(18, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_fontDate = CreateFontW(17, 0, 0, 0, 500, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_fontBattery = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const int iconPx = (std::max)(16, ChipSide() * 11 / 20);
    auto tryIconFont = [&](const wchar_t* face) -> HFONT {
      HFONT f = CreateFontW(iconPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, face);
      if (!f) {
        return nullptr;
      }
      HDC screen = GetDC(nullptr);
      HFONT old = static_cast<HFONT>(SelectObject(screen, f));
      wchar_t actual[LF_FACESIZE] = {};
      GetTextFaceW(screen, LF_FACESIZE, actual);
      SelectObject(screen, old);
      ReleaseDC(nullptr, screen);
      if (_wcsicmp(actual, face) != 0) {
        DeleteObject(f);
        return nullptr;
      }
      return f;
    };
    g_fontIcon = tryIconFont(L"Segoe MDL2 Assets");
    if (!g_fontIcon) {
      g_fontIcon = tryIconFont(L"Segoe Fluent Icons");
    }

    WNDCLASSW hostWc = {};
    hostWc.lpfnWndProc = HostProc;
    hostWc.hInstance = hi;
    hostWc.lpszClassName = L"FamilyShellHost";
    RegisterClassW(&hostWc);
    HWND host = CreateWindowExW(0, L"FamilyShellHost", L"Family Shell Host", WS_OVERLAPPED, 0, 0, 0,
                                0, nullptr, nullptr, hi, nullptr);
    g_host = host;
    SetupTray(host);

    InstallAppsWindowBridge();
    InstallSettingsWindowBridge();

    ApplyShellUi();
    StartAppsScan();

    // Task 0: empty auralite::ui window on the Shell MessageLoop (no Application::Run).
    PostMessageW(host, WM_AURALITE_SMOKE, 0, 0);

    view::AcceleratorHandler handler;
    MessageLoopForUI::current()->Run(&handler);

    family_shell::ui::DestroyAuraliteSmokeWindow();
    family_shell::ui::DestroyAppsWindow();
    g_apps = nullptr;
    DestroyTaskStrip();
    if (SUCCEEDED(ole_hr)) {
      OleUninitialize();
    }
  }
  family_shell::ui::ShutdownAuraRuntime();
  return 0;
}
