// main/pp_habit.c
#include "pp_habit.h"

#include <limits.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Calendar (Howard Hinnant's civil date algorithms, proleptic Gregorian)
// ---------------------------------------------------------------------------

static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

static void civil_from_days(int64_t z, int *year, unsigned *month, unsigned *day) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const int64_t y = (int64_t)yoe + era * 400;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    const unsigned m = mp + (mp < 10u ? 3u : (unsigned)-9);
    *year = (int)(y + (m <= 2));
    *month = m;
    *day = d;
}

static bool digits(const char *p, unsigned n) {
    for (unsigned i = 0; i < n; ++i) {
        if (p[i] < '0' || p[i] > '9') return false;
    }
    return true;
}

static unsigned to_unsigned(const char *p, unsigned n) {
    unsigned v = 0;
    for (unsigned i = 0; i < n; ++i) v = v * 10u + (unsigned)(p[i] - '0');
    return v;
}

bool pp_date_to_days(const char *iso, int32_t *out_days) {
    if (!iso || !out_days) return false;
    if (strlen(iso) != 10 || iso[4] != '-' || iso[7] != '-') return false;
    if (!digits(iso, 4) || !digits(iso + 5, 2) || !digits(iso + 8, 2)) return false;
    const unsigned y = to_unsigned(iso, 4);
    const unsigned m = to_unsigned(iso + 5, 2);
    const unsigned d = to_unsigned(iso + 8, 2);
    if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    const int64_t days = days_from_civil((int64_t)y, m, d);
    int ry = 0;
    unsigned rm = 0, rd = 0;
    civil_from_days(days, &ry, &rm, &rd);
    if (ry != (int)y || rm != m || rd != d) return false;   // 2026-02-30
    *out_days = (int32_t)days;
    return true;
}

void pp_days_to_date(int32_t days, char out[11]) {
    int y = 0;
    unsigned m = 0, d = 0;
    civil_from_days(days, &y, &m, &d);
    out[0] = (char)('0' + (y / 1000) % 10);
    out[1] = (char)('0' + (y / 100) % 10);
    out[2] = (char)('0' + (y / 10) % 10);
    out[3] = (char)('0' + y % 10);
    out[4] = '-';
    out[5] = (char)('0' + m / 10);
    out[6] = (char)('0' + m % 10);
    out[7] = '-';
    out[8] = (char)('0' + d / 10);
    out[9] = (char)('0' + d % 10);
    out[10] = '\0';
}

unsigned pp_day_of_week(int32_t days) {
    // 1970-01-01 was a Thursday (4).
    return (unsigned)(((days % 7) + 7 + 4) % 7);
}

static int32_t sunday_on_or_before(int32_t day) {
    return day - (int32_t)pp_day_of_week(day);
}

// ---------------------------------------------------------------------------
// Record
// ---------------------------------------------------------------------------

bool pp_habit_valid(const pp_habit_t *habit) {
    return habit && habit->count > 0 && habit->count <= PP_HABIT_MAX_DAYS &&
           habit->count % 7u == 0 && habit->name[0] != '\0' &&
           habit->target_per_week >= 1 && habit->target_per_week <= PP_HABIT_TARGET_MAX;
}

int32_t pp_habit_last_day(const pp_habit_t *habit) {
    if (!pp_habit_valid(habit)) return INT32_MIN;
    return habit->start_day + (int32_t)habit->count - 1;
}

int32_t pp_habit_day_of(const pp_habit_t *habit, unsigned index) {
    if (!pp_habit_valid(habit) || index >= habit->count) return INT32_MIN;
    return habit->start_day + (int32_t)index;
}

void pp_habit_init(pp_habit_t *habit, const char *name, uint8_t target_per_week,
                   int32_t today, unsigned weeks) {
    if (!habit) return;
    memset(habit, 0, sizeof(*habit));
    if (weeks < 1) weeks = 1;
    if (weeks > PP_HABIT_MAX_WEEKS) weeks = PP_HABIT_MAX_WEEKS;
    const char *source = (name && name[0]) ? name : PP_HABIT_DEFAULT_NAME;
    size_t n = strlen(source);
    if (n > PP_HABIT_NAME_MAX) n = PP_HABIT_NAME_MAX;
    memcpy(habit->name, source, n);
    habit->name[n] = '\0';
    habit->target_per_week = target_per_week < 1 ? PP_HABIT_DEFAULT_TARGET : target_per_week;
    if (habit->target_per_week > PP_HABIT_TARGET_MAX) habit->target_per_week = PP_HABIT_TARGET_MAX;
    habit->count = (uint16_t)(weeks * 7u);
    habit->start_day = sunday_on_or_before(today) - (int32_t)(weeks - 1u) * 7;
}

unsigned pp_habit_roll(pp_habit_t *habit, int32_t today) {
    if (!pp_habit_valid(habit)) return 0;
    const unsigned weeks = habit->count / 7u;
    const int32_t new_start = sunday_on_or_before(today) - (int32_t)(weeks - 1u) * 7;
    const int64_t shift64 = (int64_t)new_start - (int64_t)habit->start_day;
    if (shift64 <= 0) return 0;   // same window or clock moved back
    if (shift64 >= (int64_t)habit->count) {
        memset(habit->done, 0, sizeof(habit->done));
    } else {
        const unsigned shift = (unsigned)shift64;
        for (unsigned i = 0; i < habit->count; ++i) {
            habit->done[i] = (i + shift < habit->count) ? habit->done[i + shift] : 0;
        }
    }
    habit->start_day = new_start;
    return (unsigned)(shift64 > habit->count ? habit->count : shift64);
}

static bool index_of(const pp_habit_t *habit, int32_t day, unsigned *index) {
    if (!pp_habit_valid(habit)) return false;
    const int64_t offset = (int64_t)day - (int64_t)habit->start_day;
    if (offset < 0 || offset >= (int64_t)habit->count) return false;
    *index = (unsigned)offset;
    return true;
}

bool pp_habit_set(pp_habit_t *habit, int32_t day, bool done) {
    unsigned index;
    if (!index_of(habit, day, &index)) return false;
    habit->done[index] = done ? 1 : 0;
    return true;
}

bool pp_habit_toggle(pp_habit_t *habit, int32_t day) {
    unsigned index;
    if (!index_of(habit, day, &index)) return false;
    habit->done[index] = habit->done[index] ? 0 : 1;
    return true;
}

bool pp_habit_is_done(const pp_habit_t *habit, int32_t day) {
    unsigned index;
    if (!index_of(habit, day, &index)) return false;
    return habit->done[index] != 0;
}

static unsigned month_of(int32_t day) {
    int y = 0;
    unsigned m = 0, d = 0;
    civil_from_days(day, &y, &m, &d);
    return m;
}

void pp_habit_stats(const pp_habit_t *habit, int32_t today, pp_habit_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->last_done_day = INT32_MIN;
    if (!pp_habit_valid(habit)) return;

    unsigned run = 0;
    int32_t run_end = INT32_MIN;
    const unsigned today_month = month_of(today);
    const int32_t week_start = sunday_on_or_before(today);
    const int32_t week_end = week_start + 6;
    for (unsigned i = 0; i < habit->count; ++i) {
        const int32_t day = habit->start_day + (int32_t)i;
        const bool done = habit->done[i] != 0;
        if (day >= week_start && day <= week_end && done) ++out->week_count;
        if (month_of(day) == today_month && done) ++out->month_count;
        if (!done) {
            run = 0;
            continue;
        }
        ++out->total;
        out->last_done_day = day;
        ++run;
        if (run > out->longest_streak) out->longest_streak = run;
        if (day >= run_end) run_end = day;
    }
    (void)run_end;

    // Current streak: the run ending today when today is checked; otherwise
    // the run ending yesterday (today can still extend it).
    int32_t anchor = today;
    if (!pp_habit_is_done(habit, today)) anchor = today - 1;
    while (anchor >= habit->start_day && pp_habit_is_done(habit, anchor)) {
        ++out->current_streak;
        --anchor;
    }
    out->today_done = pp_habit_is_done(habit, today);
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

static bool fill_cell(const pp_habit_t *habit, int32_t day, int x, int y, int size,
                      int32_t today, pp_habit_cell_t *out) {
    if (day < habit->start_day) return false;
    const int64_t offset = (int64_t)day - (int64_t)habit->start_day;
    if (offset >= (int64_t)habit->count) return false;
    out->x = (int16_t)x;
    out->y = (int16_t)y;
    out->w = (int16_t)size;
    out->h = (int16_t)size;
    out->day = day;
    out->done = habit->done[offset] != 0;
    out->today = day == today;
    return true;
}

unsigned pp_habit_year_split(const pp_habit_t *habit) {
    if (!pp_habit_valid(habit)) return 0;
    const unsigned weeks = habit->count / 7u;
    return (weeks + 1u) / 2u;
}

bool pp_habit_year_cell(const pp_habit_t *habit, int origin_x, int origin_y, int pitch,
                        int block_gap, unsigned block, unsigned week_in_block,
                        unsigned weekday, int32_t today, pp_habit_cell_t *out) {
    if (!pp_habit_valid(habit) || !out || pitch < 2 || weekday >= 7u) return false;
    const unsigned weeks = habit->count / 7u;
    const unsigned first = pp_habit_year_split(habit);
    unsigned week;
    int y;
    if (block == 0) {
        if (week_in_block >= first) return false;
        week = week_in_block;
        y = origin_y;
    } else if (block == 1) {
        if (week_in_block >= weeks - first) return false;
        week = first + week_in_block;
        y = origin_y + 7 * pitch + block_gap;
    } else {
        return false;
    }
    const int32_t day = habit->start_day + (int32_t)(week * 7u + weekday);
    const int x = origin_x + (int)week_in_block * pitch;
    return fill_cell(habit, day, x, y + (int)weekday * pitch, pitch - 1, today, out);
}

unsigned pp_habit_detail_cell(const pp_habit_t *habit, int origin_x, int origin_y,
                              int pitch, unsigned weeks, unsigned week, unsigned weekday,
                              int32_t today, pp_habit_cell_t *out) {
    if (!pp_habit_valid(habit) || !out || pitch < 2 || weekday >= 7u) return 0;
    const unsigned available = habit->count / 7u;
    unsigned shown = weeks < 1u ? 1u : weeks;
    if (shown > available) shown = available;
    if (week >= shown) return 0;
    const unsigned first_week = available - shown;
    const int32_t day = habit->start_day + (int32_t)((first_week + week) * 7u + weekday);
    const int x = origin_x + (int)week * pitch;
    return fill_cell(habit, day, x, origin_y + (int)weekday * pitch, pitch - 1, today, out) ? shown : 0;
}
