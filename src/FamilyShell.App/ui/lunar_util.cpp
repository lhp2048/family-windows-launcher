#include "ui/lunar_util.h"

namespace family_shell {
namespace ui {
namespace {

// Bit-packed lunar data for 1900..2100 (common Hong Kong Observatory style).
// Bits: leap month size | 12 month sizes | leap month index | days of Spring Festival offset...
// Layout used by daysInLunarMonth / leapMonth helpers below.
const unsigned int kLunarInfo[] = {
    0x04bd8, 0x04ae0, 0x0a570, 0x054d5, 0x0d260, 0x0d950, 0x16554, 0x056a0, 0x09ad0,
    0x055d2, 0x04ae0, 0x0a5b6, 0x0a4d0, 0x0d250, 0x1d255, 0x0b540, 0x0d6a0, 0x0ada2,
    0x095b0, 0x14977, 0x04970, 0x0a4b0, 0x0b4b5, 0x06a50, 0x06d40, 0x1ab54, 0x02b60,
    0x09570, 0x052f2, 0x04970, 0x06566, 0x0d4a0, 0x0ea50, 0x06e95, 0x05ad0, 0x02b60,
    0x186e3, 0x092e0, 0x1c8d7, 0x0c950, 0x0d4a0, 0x1d8a6, 0x0b550, 0x056a0, 0x1a5b4,
    0x025d0, 0x092d0, 0x0d2b2, 0x0a950, 0x0b557, 0x06ca0, 0x0b550, 0x15355, 0x04da0,
    0x0a5b0, 0x14573, 0x052b0, 0x0a9a8, 0x0e950, 0x06aa0, 0x0aea6, 0x0ab50, 0x04b60,
    0x0aae4, 0x0a570, 0x05260, 0x0f263, 0x0d950, 0x05b57, 0x056a0, 0x096d0, 0x04dd5,
    0x04ad0, 0x0a4d0, 0x0d4d4, 0x0d250, 0x0d558, 0x0b540, 0x0b6a0, 0x195a6, 0x095b0,
    0x049b0, 0x0a974, 0x0a4b0, 0x0b27a, 0x06a50, 0x06d40, 0x0af46, 0x0ab60, 0x09570,
    0x04af5, 0x04970, 0x064b0, 0x074a3, 0x0ea50, 0x06b58, 0x05ac0, 0x0ab60, 0x096d5,
    0x092e0, 0x0c960, 0x0d954, 0x0d4a0, 0x0da50, 0x07552, 0x056a0, 0x0abb7, 0x025d0,
    0x092d0, 0x0cab5, 0x0a950, 0x0b4a0, 0x0baa4, 0x0ad50, 0x055d9, 0x04ba0, 0x0a5b0,
    0x15176, 0x052b0, 0x0a930, 0x07954, 0x06aa0, 0x0ad50, 0x05b52, 0x04b60, 0x0a6e6,
    0x0a4e0, 0x0d260, 0x0ea65, 0x0d530, 0x05aa0, 0x076a3, 0x096d0, 0x04afb, 0x04ad0,
    0x0a4d0, 0x1d0b6, 0x0d250, 0x0d520, 0x0dd45, 0x0b5a0, 0x056d0, 0x055b2, 0x049b0,
    0x0a577, 0x0a4b0, 0x0aa50, 0x1b255, 0x06d20, 0x0ada0, 0x14b63, 0x09370, 0x049f8,
    0x04970, 0x064b0, 0x168a6, 0x0ea50, 0x06b20, 0x1a6c4, 0x0aae0, 0x0a2e0, 0x0d2e3,
    0x0c960, 0x0d557, 0x0d4a0, 0x0da50, 0x05d55, 0x056a0, 0x0a6d0, 0x055d4, 0x052d0,
    0x0a9b8, 0x0a950, 0x0b4a0, 0x0b6a6, 0x0ad50, 0x055a0, 0x0aba4, 0x0a5b0, 0x052b0,
    0x0b273, 0x06930, 0x07337, 0x06aa0, 0x0ad50, 0x14b55, 0x04b60, 0x0a570, 0x054e4,
    0x0d160, 0x0e968, 0x0d520, 0x0daa0, 0x16aa6, 0x056d0, 0x04ae0, 0x0a9d4, 0x0a2d0,
    0x0d150, 0x0f252, 0x0d520};

const int kLunarBaseYear = 1900;
const int kLunarLastYear = 2100;

const wchar_t* kMonthNames[] = {L"正月", L"二月", L"三月", L"四月", L"五月", L"六月",
                                L"七月", L"八月", L"九月", L"十月", L"冬月", L"腊月"};

const wchar_t* kDayNames[] = {
    L"初一", L"初二", L"初三", L"初四", L"初五", L"初六", L"初七", L"初八", L"初九", L"初十",
    L"十一", L"十二", L"十三", L"十四", L"十五", L"十六", L"十七", L"十八", L"十九", L"二十",
    L"廿一", L"廿二", L"廿三", L"廿四", L"廿五", L"廿六", L"廿七", L"廿八", L"廿九", L"三十"};

const wchar_t* kWeekdays[] = {L"周日", L"周一", L"周二", L"周三", L"周四", L"周五", L"周六"};

const wchar_t* kSolarTerms[] = {
    L"小寒", L"大寒", L"立春", L"雨水", L"惊蛰", L"春分", L"清明", L"谷雨",
    L"立夏", L"小满", L"芒种", L"夏至", L"小暑", L"大暑", L"立秋", L"处暑",
    L"白露", L"秋分", L"寒露", L"霜降", L"立冬", L"小雪", L"大雪", L"冬至"};

// Century coefficients for solar-term day-of-month (寿星公式, 20/21 century).
const double kTermC20[] = {6.11,  20.84, 4.6295, 19.4599, 6.3826, 21.4155, 5.59,   20.888,
                           6.318, 21.86,  6.5,    22.2,    7.928,  23.65,   8.35,   23.95,
                           8.44,  23.822, 9.098,  24.218,  8.218,  23.08,   7.9,    22.6};
const double kTermC21[] = {5.4055, 20.12, 3.87,  18.73, 5.63,  20.646, 4.81,  20.1,
                           5.52,   21.04, 5.678, 21.37, 7.108, 22.83,  7.5,   23.13,
                           7.646,  23.042, 8.318, 23.438, 7.438, 22.36,  7.18,  21.94};

bool YearInRange(int year) {
  return year >= kLunarBaseYear && year <= kLunarLastYear;
}

unsigned int LunarBits(int year) {
  return kLunarInfo[year - kLunarBaseYear];
}

int LeapMonth(int year) {
  return static_cast<int>(LunarBits(year) & 0xf);
}

int LeapDays(int year) {
  if (LeapMonth(year) == 0) {
    return 0;
  }
  return (LunarBits(year) & 0x10000) ? 30 : 29;
}

int DaysInLunarMonth(int year, int month) {
  return (LunarBits(year) & (0x10000 >> month)) ? 30 : 29;
}

int DaysInLunarYear(int year) {
  int sum = 348;
  for (unsigned int i = 0x8000; i > 0x8; i >>= 1) {
    sum += (LunarBits(year) & i) ? 1 : 0;
  }
  return sum + LeapDays(year);
}

// Days from 1900-01-31 (春节前公历基准) to solar y-m-d.
int SolarOffsetDays(int y, int m, int d) {
  static const int kMonthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int offset = 0;
  for (int i = kLunarBaseYear; i < y; ++i) {
    offset += 365;
    if ((i % 4 == 0 && i % 100 != 0) || (i % 400 == 0)) {
      offset += 1;
    }
  }
  for (int i = 1; i < m; ++i) {
    offset += kMonthDays[i - 1];
    if (i == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) {
      offset += 1;
    }
  }
  offset += d - 1;
  // 1900-01-31 is day 30 from 1900-01-01 (0-based day 30).
  return offset - 30;
}

bool SolarToLunar(int y, int m, int d, int* lunar_year, int* lunar_month, int* lunar_day,
                  bool* is_leap) {
  if (!YearInRange(y) || !lunar_year || !lunar_month || !lunar_day || !is_leap) {
    return false;
  }
  int offset = SolarOffsetDays(y, m, d);
  if (offset < 0) {
    return false;
  }

  int i_year = kLunarBaseYear;
  int days_year = 0;
  for (; i_year < kLunarLastYear + 1; ++i_year) {
    days_year = DaysInLunarYear(i_year);
    if (offset < days_year) {
      break;
    }
    offset -= days_year;
  }
  if (i_year > kLunarLastYear) {
    return false;
  }

  const int leap = LeapMonth(i_year);
  *is_leap = false;
  int i_month = 1;
  int days_month = 0;
  for (; i_month < 13; ++i_month) {
    if (leap > 0 && i_month == (leap + 1) && !*is_leap) {
      --i_month;
      *is_leap = true;
      days_month = LeapDays(i_year);
    } else {
      days_month = DaysInLunarMonth(i_year, i_month);
    }

    if (offset < days_month) {
      break;
    }
    offset -= days_month;

    if (*is_leap && i_month == leap + 1) {
      *is_leap = false;
    }
  }

  if (i_month > 12) {
    return false;
  }

  *lunar_year = i_year;
  *lunar_month = i_month;
  *lunar_day = offset + 1;
  return true;
}

int SolarTermDayOfMonth(int year, int term_index) {
  if (term_index < 0 || term_index > 23) {
    return 0;
  }
  const int century = year / 100;
  const double* c = (century == 19) ? kTermC20 : kTermC21;
  const int y = year % 100;
  const int leap_corr = y / 4;
  return static_cast<int>(y * 0.2422 + c[term_index]) - leap_corr;
}

}  // namespace

const wchar_t* WeekdayShort(WORD day_of_week) {
  if (day_of_week > 6) {
    return L"";
  }
  return kWeekdays[day_of_week];
}

std::wstring FormatLunarMonthDay(int year, int month, int day) {
  int ly = 0;
  int lm = 0;
  int ld = 0;
  bool leap = false;
  if (!SolarToLunar(year, month, day, &ly, &lm, &ld, &leap)) {
    return std::wstring();
  }
  if (lm < 1 || lm > 12 || ld < 1 || ld > 30) {
    return std::wstring();
  }
  std::wstring out;
  if (leap) {
    out += L"闰";
  }
  out += kMonthNames[lm - 1];
  out += kDayNames[ld - 1];
  return out;
}

std::wstring FormatLunarCellLabel(int year, int month, int day) {
  const std::wstring term = SolarTermName(year, month, day);
  if (!term.empty()) {
    return term;
  }
  int ly = 0;
  int lm = 0;
  int ld = 0;
  bool leap = false;
  if (!SolarToLunar(year, month, day, &ly, &lm, &ld, &leap)) {
    return std::wstring();
  }
  if (lm < 1 || lm > 12 || ld < 1 || ld > 30) {
    return std::wstring();
  }
  if (ld == 1) {
    std::wstring out;
    if (leap) {
      out += L"闰";
    }
    out += kMonthNames[lm - 1];
    return out;
  }
  return kDayNames[ld - 1];
}

std::wstring SolarTermName(int year, int month, int day) {
  if (month < 1 || month > 12) {
    return std::wstring();
  }
  // Two terms per month: indices (month-1)*2 and (month-1)*2+1
  const int base = (month - 1) * 2;
  for (int i = 0; i < 2; ++i) {
    const int idx = base + i;
    if (SolarTermDayOfMonth(year, idx) == day) {
      return kSolarTerms[idx];
    }
  }
  return std::wstring();
}

}  // namespace ui
}  // namespace family_shell
