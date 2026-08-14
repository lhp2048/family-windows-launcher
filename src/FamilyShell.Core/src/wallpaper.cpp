#include "family_shell/wallpaper.h"

#include <windows.h>

#include <string>

namespace family_shell {
namespace {

std::wstring& PreviousWallpaper() {
  static std::wstring path;
  return path;
}

bool& HasPrevious() {
  static bool v = false;
  return v;
}

COLORREF& PreviousColor() {
  static COLORREF c = 0;
  return c;
}

std::wstring BlackBmpPath() {
  wchar_t temp[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, temp);
  return std::wstring(temp) + L"FamilyShell_black.bmp";
}

bool WriteBlackBmp(const std::wstring& path) {
  // 1x1 24-bit BMP, black pixel
  BITMAPFILEHEADER bfh = {};
  BITMAPINFOHEADER bih = {};
  bih.biSize = sizeof(BITMAPINFOHEADER);
  bih.biWidth = 1;
  bih.biHeight = 1;
  bih.biPlanes = 1;
  bih.biBitCount = 24;
  bih.biCompression = BI_RGB;
  const DWORD padRow = 4;  // 3 bytes + 1 pad
  bih.biSizeImage = padRow;
  bfh.bfType = 0x4D42;
  bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
  bfh.bfSize = bfh.bfOffBits + padRow;

  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  WriteFile(h, &bfh, sizeof(bfh), &written, nullptr);
  WriteFile(h, &bih, sizeof(bih), &written, nullptr);
  BYTE row[4] = {0, 0, 0, 0};
  WriteFile(h, row, 4, &written, nullptr);
  CloseHandle(h);
  return true;
}

}  // namespace

bool Wallpaper::applySolidBlack() {
  if (!HasPrevious()) {
    wchar_t current[MAX_PATH] = {};
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, current, 0);
    PreviousWallpaper() = current;
    PreviousColor() = GetSysColor(COLOR_DESKTOP);
    HasPrevious() = true;
  }

  std::wstring bmp = BlackBmpPath();
  if (!WriteBlackBmp(bmp)) {
    return false;
  }

  INT colors[1] = {COLOR_DESKTOP};
  COLORREF values[1] = {RGB(0, 0, 0)};
  SetSysColors(1, colors, values);

  return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, const_cast<wchar_t*>(bmp.c_str()),
                               SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != 0;
}

bool Wallpaper::restorePrevious() {
  if (!HasPrevious()) {
    return true;
  }
  INT colors[1] = {COLOR_DESKTOP};
  COLORREF values[1] = {PreviousColor()};
  SetSysColors(1, colors, values);

  std::wstring path = PreviousWallpaper();
  BOOL ok = SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0,
                                  path.empty() ? const_cast<wchar_t*>(L"") : const_cast<wchar_t*>(path.c_str()),
                                  SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
  HasPrevious() = false;
  PreviousWallpaper().clear();
  return ok != 0;
}

}  // namespace family_shell
