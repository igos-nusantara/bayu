// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_ISLAND_ISLAND_CALENDAR_H_
#define BAYU_SHELL_ISLAND_ISLAND_CALENDAR_H_

#include <vector>

namespace bayu::shell {

// One cell of the idle hub's mini-calendar date grid. `day` is 0 for a blank
// padding cell (before the 1st or after the month's last day); otherwise it is
// the day of the month, with `isToday` marking the current day.
struct IslandCalendarDay
{
    int year = 0;
    int month = 0; // 1-12
    int day = 0;   // 1-31, or 0 for a blank padding cell
    bool isToday = false;
    bool isBlank() const { return day == 0; }
};

// The mini-calendar for one month: a 6-row × 7-column grid (42 cells) so every
// month fits a whole number of weeks, with blank cells padding the first and
// last weeks. Pure calendar maths — no locale, no window — so a test can check
// the grid, the month navigation, leap years and the today highlight without
// a scene. The view localises the month/year and weekday names through ICU
// (base::Locale) separately.
struct IslandCalendarMonth
{
    int year = 0;
    int month = 0; // 1-12
    int daysInMonth = 0;
    // 42 entries, row-major, Sunday-first: the leading blanks push the 1st to
    // its weekday, the trailing blanks pad the last week.
    std::vector<IslandCalendarDay> days;

    bool valid() const { return days.size() == 42 && daysInMonth >= 28 && daysInMonth <= 31; }
};

// The days in a month, leap-year aware: February has 29 in a leap year.
// Gregorian rule — divisible by 4, except centuries unless divisible by 400.
inline int islandDaysInMonth(int year, int month)
{
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && leap)
        return 29;
    return kDays[month - 1];
}

// The weekday (0 = Sunday … 6 = Saturday) the 1st of `year`/`month` falls on,
// by Tomohiko Sakamoto's algorithm with the day-of-month fixed at 1. Pure, so
// tests can check it against known dates without a calendar library.
inline int islandFirstWeekday(int year, int month)
{
    static constexpr int kTable[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year;
    if (month < 3)
        --y; // January and February count as the previous year's 13th/14th month.
    // +1 is the day of the month (the 1st); 0 = Sunday.
    return (y + y / 4 - y / 100 + y / 400 + kTable[month - 1] + 1) % 7;
}

// Builds the mini-calendar for `year`/`month` (1-12), highlighting `today`.
// The grid is always 42 cells (6 weeks) so the layout never jumps between
// months of different lengths.
inline IslandCalendarMonth islandCalendarMonth(int year, int month, int todayYear, int todayMonth, int todayDay)
{
    IslandCalendarMonth result;
    result.year = year;
    result.month = month;
    result.daysInMonth = islandDaysInMonth(year, month);
    result.days.resize(42);

    const int firstWeekday = islandFirstWeekday(year, month);
    for (int i = 0; i < 42; ++i) {
        const int dayNumber = i - firstWeekday + 1;
        IslandCalendarDay &cell = result.days[i];
        if (dayNumber < 1 || dayNumber > result.daysInMonth) {
            cell.day = 0; // blank padding
            continue;
        }
        cell.year = year;
        cell.month = month;
        cell.day = dayNumber;
        cell.isToday = year == todayYear && month == todayMonth && dayNumber == todayDay;
    }
    return result;
}

// Navigates to the previous / next month's grid, carrying a today highlight.
// The year rolls over across the December/January boundary.
inline IslandCalendarMonth islandCalendarPrev(const IslandCalendarMonth &m, int todayYear, int todayMonth,
                                              int todayDay)
{
    int year = m.year;
    int month = m.month - 1;
    if (month < 1) {
        month = 12;
        --year;
    }
    return islandCalendarMonth(year, month, todayYear, todayMonth, todayDay);
}

inline IslandCalendarMonth islandCalendarNext(const IslandCalendarMonth &m, int todayYear, int todayMonth,
                                              int todayDay)
{
    int year = m.year;
    int month = m.month + 1;
    if (month > 12) {
        month = 1;
        ++year;
    }
    return islandCalendarMonth(year, month, todayYear, todayMonth, todayDay);
}

} // namespace bayu::shell

#endif // BAYU_SHELL_ISLAND_ISLAND_CALENDAR_H_