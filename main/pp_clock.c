// main/pp_clock.c
#include "pp_clock.h"

#include <string.h>

static int64_t floor_div(int64_t a, int64_t b) {
    const int64_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int32_t pp_clock_day_from_unix(int64_t unix_seconds) {
    return (int32_t)floor_div(unix_seconds + PP_CLOCK_TZ_OFFSET_SECONDS, 86400);
}

void pp_clock_first_boot(pp_clock_t *clock, int32_t default_day, int64_t unix_now) {
    if (!clock) return;
    memset(clock, 0, sizeof(*clock));
    clock->anchor_day = default_day;
    clock->anchor_unix = unix_now;
    clock->last_seen_day = default_day;
    clock->real_time = false;
    clock->assumed = true;
    clock->valid = true;
}

int32_t pp_clock_boot(pp_clock_t *clock, int64_t unix_now) {
    if (!clock) return 0;
    if (!clock->valid) {
        pp_clock_first_boot(clock, 0, unix_now);
        return clock->anchor_day;
    }
    if (unix_now < clock->anchor_unix) {
        // The RTC restarted: power was lost. The real date is unknown; assume
        // a new day began and let the owner (or network time) correct it.
        clock->real_time = false;
        clock->anchor_day = clock->last_seen_day + 1;
        clock->anchor_unix = unix_now;
        clock->assumed = true;
    }
    return pp_clock_today(clock, unix_now);
}

int32_t pp_clock_today(const pp_clock_t *clock, int64_t unix_now) {
    if (!clock || !clock->valid) return 0;
    if (clock->real_time && unix_now >= PP_CLOCK_REAL_TIME_MIN) {
        return pp_clock_day_from_unix(unix_now);
    }
    return clock->anchor_day + (int32_t)floor_div(unix_now - clock->anchor_unix, 86400);
}

void pp_clock_sync(pp_clock_t *clock, int64_t unix_now) {
    if (!clock || unix_now < PP_CLOCK_REAL_TIME_MIN) return;
    clock->real_time = true;
    clock->anchor_unix = unix_now;
    clock->anchor_day = pp_clock_day_from_unix(unix_now);
    if (clock->anchor_day > clock->last_seen_day) clock->last_seen_day = clock->anchor_day;
    clock->assumed = false;
    clock->valid = true;
}

void pp_clock_confirm(pp_clock_t *clock, int32_t today, int64_t unix_now) {
    if (!clock) return;
    if (clock->real_time && unix_now >= PP_CLOCK_REAL_TIME_MIN) {
        // Real time wins over a manual confirmation; only mark it confirmed.
        clock->assumed = false;
        return;
    }
    clock->anchor_day = today;
    clock->anchor_unix = unix_now;
    clock->assumed = false;
    if (today > clock->last_seen_day) clock->last_seen_day = today;
    clock->valid = true;
}

void pp_clock_adjust(pp_clock_t *clock, int delta_days, int64_t unix_now) {
    if (!clock || delta_days == 0) return;
    const int32_t today = pp_clock_today(clock, unix_now) + delta_days;
    pp_clock_confirm(clock, today, unix_now);
    // A nudged date is still a guess until the owner confirms it.
    clock->assumed = true;
}

void pp_clock_touch(pp_clock_t *clock, int32_t day) {
    if (!clock) return;
    if (day > clock->last_seen_day) clock->last_seen_day = day;
}
