#pragma once

#include <string>
#include <windows.h>

namespace family_shell {
namespace ui {

// Short weekday: 周日 … 周六 (SYSTEMTIME.wDayOfWeek: 0=Sun).
const wchar_t* WeekdayShort(WORD day_of_week);

// Lunar month+day like 腊月廿八 / 闰四月初一. Empty on failure.
std::wstring FormatLunarMonthDay(int year, int month, int day);

// Calendar cell short label: solar term if any; else month name on 初一; else day name.
std::wstring FormatLunarCellLabel(int year, int month, int day);

// Solar term name if (year,month,day) is a term day; otherwise empty.
std::wstring SolarTermName(int year, int month, int day);

}  // namespace ui
}  // namespace family_shell
