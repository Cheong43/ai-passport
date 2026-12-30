// main/pp_habit.h
// Local habit check-in record shown as a heatmap: one habit, one bit per day,
// up to 53 Sunday-aligned whole weeks whose last column is the current week
// (so "today" sits in the last column and the rest of that week is future).
// Pure C (no ESP-IDF or LVGL) so rolling,
// toggling, statistics and layout are host-tested. Persistence is a separate
// NVS record (pp_store); the day numbers are days since 1970-01-01 in the
// owner's local time zone (see pp_clock.h).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_HABIT_MAX_WEEKS 53u
#define PP_HABIT_MAX_DAYS (PP_HABIT_MAX_WEEKS * 7u)
#define PP_HABIT_NAME_MAX 23u
#define PP_HABIT_TARGET_MAX 7u
#define PP_HABIT_DEFAULT_NAME "Daily check-in"
#define PP_HABIT_DEFAULT_TARGET 7u

typedef struct {
    char name[PP_HABIT_NAME_MAX + 1];
    uint8_t done[PP_HABIT_MAX_DAYS];   // 0 or 1 per day, oldest first
    uint16_t count;                    // valid entries, a multiple of 7, <= MAX_DAYS
    int32_t start_day;                 // done[0] as days since 1970-01-01 (a Sunday)
    uint8_t target_per_week;           // goal for the Sunday..Saturday column, 1..7
} pp_habit_t;

typedef struct {
    uint32_t total;           // check-ins in the window
    uint32_t longest_streak;  // longest run of checked days
    uint32_t current_streak;  // run ending today (or yesterday when today is open)
    bool today_done;
    uint32_t week_count;      // check-ins in today's Sunday..Saturday column
    uint32_t month_count;     // check-ins in today's calendar month
    int32_t last_done_day;    // newest checked day, or INT32_MIN when none
} pp_habit_stats_t;

// One cell on screen; coordinates are absolute screen pixels.
typedef struct {
    int16_t x, y, w, h;
    int32_t day;          // days since 1970-01-01
    bool done;
    bool today;
} pp_habit_cell_t;

// Week count for a record; 0 when it has never been initialized.
bool pp_habit_valid(const pp_habit_t *habit);
int32_t pp_habit_last_day(const pp_habit_t *habit);
int32_t pp_habit_day_of(const pp_habit_t *habit, unsigned index);

// Creates a record covering `weeks` whole weeks ending on the Saturday of
// today's week. The first column is the Sunday on or before today - (weeks - 1) * 7.
void pp_habit_init(pp_habit_t *habit, const char *name, uint8_t target_per_week,
                   int32_t today, unsigned weeks);

// Moves the window forward so its last day is `today` (days that fell out at
// the front are dropped, new days start unchecked). When `today` is earlier
// than the window's last day the record is left untouched (the clock was set
// back; the days still exist inside the window). Returns the number of days
// shifted.
unsigned pp_habit_roll(pp_habit_t *habit, int32_t today);

// Marks or clears `day`. Returns false when the day lies outside the window
// or the record is invalid. Use pp_habit_is_done() to read the current state.
bool pp_habit_set(pp_habit_t *habit, int32_t day, bool done);
bool pp_habit_toggle(pp_habit_t *habit, int32_t day);
bool pp_habit_is_done(const pp_habit_t *habit, int32_t day);

void pp_habit_stats(const pp_habit_t *habit, int32_t today, pp_habit_stats_t *out);

// Calendar helpers shared with the clock module.
bool pp_date_to_days(const char *iso, int32_t *out_days);
void pp_days_to_date(int32_t days, char out[11]);
// Day of week for a day number: 0 = Sunday .. 6 = Saturday.
unsigned pp_day_of_week(int32_t days);

// ---------------------------------------------------------------------------
// Layout (the heatmap)
// ---------------------------------------------------------------------------
// Year view: the weeks are split into two stacked blocks; returns the number
// of weeks in the first block (0 for an invalid record).
unsigned pp_habit_year_split(const pp_habit_t *habit);
bool pp_habit_year_cell(const pp_habit_t *habit, int origin_x, int origin_y, int pitch,
                        int block_gap, unsigned block, unsigned week_in_block,
                        unsigned weekday, int32_t today, pp_habit_cell_t *out);

// Detail view: the newest `weeks` weeks (clamped to the data) drawn large.
// Returns the number of weeks shown.
unsigned pp_habit_detail_cell(const pp_habit_t *habit, int origin_x, int origin_y,
                              int pitch, unsigned weeks, unsigned week,
                              unsigned weekday, int32_t today, pp_habit_cell_t *out);

#ifdef __cplusplus
}
#endif
