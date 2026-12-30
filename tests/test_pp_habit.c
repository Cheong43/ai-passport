// tests/test_pp_habit.c — habit check-in record: window roll, toggling,
// statistics, calendar helpers and heatmap layout.
// The window is Sunday-aligned: it ends on the Saturday of the current week,
// so "today" sits somewhere in the last column.
#include "pp_habit.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static const int32_t TODAY = 20450;   // 2025-12-28, a Sunday

// Marks the given offsets from TODAY as done.
static void mark(pp_habit_t *h, const int *offsets, unsigned n) {
    for (unsigned i = 0; i < n; ++i) CHECK(pp_habit_set(h, TODAY + offsets[i], true));
}

int main(void) {
    // Calendar helpers.
    int32_t days = 0;
    CHECK(pp_date_to_days("2025-12-28", &days) && days == 20450);
    CHECK(!pp_date_to_days("2026-02-30", &days));
    CHECK(pp_day_of_week(20450) == 0);    // Sunday
    CHECK(pp_day_of_week(20451) == 1);    // Monday
    CHECK(pp_day_of_week(20456) == 6);    // Saturday
    CHECK(pp_day_of_week(0) == 4);        // 1970-01-01 was a Thursday
    char iso[11];
    pp_days_to_date(20450, iso);
    CHECK(strcmp(iso, "2025-12-28") == 0);

    // A fresh record covers 53 whole weeks; columns start on Sundays, the
    // last column is the current week, nothing is checked, name and goal are
    // bounded.
    pp_habit_t h;
    pp_habit_init(&h, "Morning run", 5, TODAY, 53);
    CHECK(pp_habit_valid(&h) && h.count == 53 * 7);
    CHECK(pp_habit_last_day(&h) == TODAY + 6);
    CHECK(pp_day_of_week(h.start_day) == 0);
    CHECK(h.target_per_week == 5 && strcmp(h.name, "Morning run") == 0);
    pp_habit_init(&h, NULL, 0, TODAY, 0);
    CHECK(pp_habit_valid(&h) && strcmp(h.name, PP_HABIT_DEFAULT_NAME) == 0);
    CHECK(h.target_per_week == PP_HABIT_DEFAULT_TARGET && h.count == 7);
    CHECK(pp_habit_last_day(&h) == TODAY + 6);
    pp_habit_init(&h, "This name is far too long for the record", 99, TODAY, 99);
    CHECK(strlen(h.name) == PP_HABIT_NAME_MAX && h.target_per_week == 7 && h.count == PP_HABIT_MAX_DAYS);
    // Mid-week today still lands in the last column.
    pp_habit_init(&h, "Daily", 7, TODAY + 3, 2);
    CHECK(pp_habit_last_day(&h) == TODAY + 6 && pp_day_of_week(h.start_day) == 0);
    pp_habit_t none;
    memset(&none, 0, sizeof(none));
    CHECK(!pp_habit_valid(&none) && pp_habit_last_day(&none) == INT32_MIN);

    // Toggling today and reading it back; days outside the window are refused.
    pp_habit_init(&h, "Daily", 7, TODAY, 53);
    CHECK(!pp_habit_is_done(&h, TODAY));
    CHECK(pp_habit_toggle(&h, TODAY) && pp_habit_is_done(&h, TODAY));
    CHECK(pp_habit_toggle(&h, TODAY) && !pp_habit_is_done(&h, TODAY));
    CHECK(!pp_habit_set(&h, TODAY + 7, true));        // next week, outside
    CHECK(!pp_habit_set(&h, h.start_day - 1, true));
    CHECK(pp_habit_set(&h, h.start_day, true) && pp_habit_is_done(&h, h.start_day));
    CHECK(pp_habit_day_of(&h, 0) == h.start_day && pp_habit_day_of(&h, h.count) == INT32_MIN);

    // Statistics: streaks, current streak with today open, week and month.
    pp_habit_init(&h, "Daily", 7, TODAY, 53);
    const int pattern[] = { -9, -8, -6, -5, -4, -3, -2, -1 };   // offsets ending yesterday
    mark(&h, pattern, sizeof(pattern) / sizeof(pattern[0]));
    pp_habit_stats_t st;
    pp_habit_stats(&h, TODAY, &st);
    CHECK(st.total == 8 && !st.today_done);
    CHECK(st.longest_streak == 6 && st.current_streak == 6);   // -6..-1, today still open
    CHECK(st.last_done_day == TODAY - 1);
    CHECK(st.week_count == 0);        // today is a Sunday: this week = the last column
    CHECK(st.month_count == 8);       // 2025-12-19..27, all December
    CHECK(pp_habit_toggle(&h, TODAY));
    pp_habit_stats(&h, TODAY, &st);
    CHECK(st.today_done && st.current_streak == 7 && st.longest_streak == 7);
    CHECK(st.total == 9 && st.week_count == 1 && st.month_count == 9 && st.last_done_day == TODAY);
    // Days in the current week before today count towards the week; a
    // mid-week today keeps the earlier days of the week in scope.
    pp_habit_init(&h, "Daily", 7, TODAY + 3, 4);      // Wednesday
    mark(&h, (const int[]){ 1, 2 }, 2);                // Monday, Tuesday of this week
    pp_habit_stats(&h, TODAY + 3, &st);
    CHECK(st.week_count == 2 && st.current_streak == 2 && st.total == 2);
    // Longest run can be older than the current one.
    pp_habit_init(&h, "Daily", 7, TODAY, 53);
    for (int i = -40; i <= -31; ++i) CHECK(pp_habit_set(&h, TODAY + i, true));   // 10 days
    CHECK(pp_habit_set(&h, TODAY - 2, true) && pp_habit_set(&h, TODAY - 1, true));
    pp_habit_stats(&h, TODAY, &st);
    CHECK(st.longest_streak == 10 && st.current_streak == 2 && st.total == 12);

    // Rolling: the window advances a whole week at a time. Days later in the
    // current week already exist as unchecked cells; passing the window's
    // Saturday drops the oldest week and adds a new one.
    pp_habit_init(&h, "Daily", 7, TODAY, 4);
    const int32_t old_start = h.start_day;
    CHECK(pp_habit_set(&h, TODAY, true) && pp_habit_set(&h, TODAY - 1, true));
    CHECK(pp_habit_set(&h, h.start_day, true));                         // oldest day
    CHECK(pp_habit_roll(&h, TODAY) == 0);
    CHECK(pp_habit_roll(&h, TODAY + 3) == 0);
    CHECK(pp_habit_valid(&h) && pp_habit_last_day(&h) == TODAY + 6);
    CHECK(pp_day_of_week(h.start_day) == 0 && h.start_day == old_start);
    CHECK(pp_habit_is_done(&h, TODAY) && pp_habit_is_done(&h, TODAY - 1));
    CHECK(!pp_habit_is_done(&h, TODAY + 3) && !pp_habit_is_done(&h, TODAY + 1));
    CHECK(pp_habit_roll(&h, TODAY + 7) == 7);
    CHECK(pp_habit_last_day(&h) == TODAY + 13 && h.start_day == old_start + 7);
    CHECK(!pp_habit_is_done(&h, h.start_day));                         // the old oldest day is gone
    CHECK(pp_habit_is_done(&h, TODAY) && pp_habit_is_done(&h, TODAY - 1));
    pp_habit_stats(&h, TODAY + 7, &st);
    CHECK(st.total == 2 && st.current_streak == 0);
    // Rolling by more than the window clears everything.
    pp_habit_t small;
    pp_habit_init(&small, "Daily", 7, TODAY, 2);
    CHECK(pp_habit_set(&small, TODAY, true));
    CHECK(pp_habit_roll(&small, TODAY + 14) == 14);
    CHECK(pp_habit_last_day(&small) == TODAY + 20 && !pp_habit_is_done(&small, TODAY));
    // A clock set back does not move the window.
    pp_habit_init(&small, "Daily", 7, TODAY, 2);
    CHECK(pp_habit_set(&small, TODAY, true));
    CHECK(pp_habit_roll(&small, TODAY - 5) == 0);
    CHECK(pp_habit_is_done(&small, TODAY));
    // Rolling one week at a time keeps the same cells as rolling once.
    pp_habit_t a, b;
    pp_habit_init(&a, "Daily", 7, TODAY, 8);
    memcpy(&b, &a, sizeof(a));
    CHECK(pp_habit_set(&a, TODAY - 2, true) && pp_habit_set(&b, TODAY - 2, true));
    CHECK(pp_habit_roll(&a, TODAY + 10) == 7);
    for (int i = 0; i < 10; ++i) CHECK(pp_habit_roll(&b, TODAY + i + 1) >= 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0 && pp_habit_is_done(&a, TODAY - 2));

    // Year layout: 53 weeks split 27/26; today is flagged on its own cell.
    pp_habit_init(&h, "Daily", 7, TODAY, 53);
    CHECK(pp_habit_year_split(&h) == 27);
    pp_habit_cell_t cell;
    CHECK(pp_habit_year_cell(&h, 10, 60, 8, 14, 0, 0, 0, TODAY, &cell));
    CHECK(cell.day == h.start_day && cell.x == 10 && cell.y == 60 && cell.w == 7 && !cell.today);
    CHECK(pp_habit_year_cell(&h, 10, 60, 8, 14, 1, 25, 0, TODAY, &cell));
    CHECK(cell.day == TODAY && cell.today && cell.x == 10 + 25 * 8 && cell.y == 60 + 7 * 8 + 14);
    CHECK(pp_habit_year_cell(&h, 10, 60, 8, 14, 1, 25, 6, TODAY, &cell) && cell.day == TODAY + 6);
    CHECK(!pp_habit_year_cell(&h, 10, 60, 8, 14, 1, 26, 0, TODAY, &cell));
    CHECK(!pp_habit_year_cell(&h, 10, 60, 8, 14, 0, 27, 0, TODAY, &cell));
    CHECK(!pp_habit_year_cell(&h, 10, 60, 8, 14, 0, 0, 7, TODAY, &cell));

    // Detail layout: the newest 12 weeks, right-aligned; future days of the
    // current week are reported (the UI dims them) rather than dropped.
    CHECK(pp_habit_detail_cell(&h, 24, 120, 16, 12, 0, 0, TODAY, &cell));
    CHECK(cell.day == TODAY - 11 * 7 && cell.x == 24 && cell.y == 120 && cell.w == 15);
    CHECK(pp_habit_detail_cell(&h, 24, 120, 16, 12, 11, 6, TODAY, &cell));
    CHECK(cell.day == TODAY + 6 && !cell.today);
    CHECK(pp_habit_detail_cell(&h, 24, 120, 16, 12, 11, 0, TODAY, &cell) && cell.today);
    CHECK(!pp_habit_detail_cell(&h, 24, 120, 16, 12, 12, 0, TODAY, &cell));
    pp_habit_init(&small, "Daily", 7, TODAY, 3);
    CHECK(pp_habit_detail_cell(&small, 24, 120, 16, 12, 2, 3, TODAY, &cell) == 3);
    CHECK(cell.day == TODAY + 3);
    CHECK(!pp_habit_detail_cell(&small, 24, 120, 16, 12, 3, 0, TODAY, &cell));

    if (failures) {
        printf("test_pp_habit: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_habit: PASS\n");
    return 0;
}
