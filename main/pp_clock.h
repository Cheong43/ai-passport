// main/pp_clock.h
// Date keeping without an RTC battery or a guaranteed network.
//
// The board has no battery-backed RTC: the ESP32-C3 RTC counter runs while the
// device is powered (including through software resets and future deep sleep)
// but restarts from zero after a power loss. The clock record below is kept in
// NVS and gives the application one local day number (days since 1970-01-01,
// owner's time zone) with these rules:
//
//   * Real-time mode: after the network time (SNTP) was received once, the day
//     is computed directly from the Unix time; it stays correct across
//     midnight and software resets until power is lost.
//   * Assumed mode (first boot, or after a power loss): the day is
//     anchor_day + whole days elapsed on the RTC since the anchor was set.
//     After a power loss the device assumes a new day began (last_seen_day + 1)
//     and flags the date as assumed; the owner can confirm or nudge it on the
//     habits page, and network time overrides it as soon as Wi-Fi is up.
//
// Pure C so the boot, roll-over and power-loss paths are host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Owner's fixed offset from UTC in seconds (China Standard Time).
#define PP_CLOCK_TZ_OFFSET_SECONDS (8 * 3600)
#define PP_CLOCK_REAL_TIME_MIN 1700000000LL   // Unix time after 2023-11-14 = real

typedef struct {
    int32_t anchor_day;    // day number that corresponds to anchor_unix
    int64_t anchor_unix;   // time() reading when anchor_day was established
    int32_t last_seen_day; // newest day the device has shown (persisted)
    bool real_time;        // true once the clock held real Unix time
    bool assumed;          // the date is a guess (first boot or power loss)
    bool valid;            // a record was loaded
} pp_clock_t;

// Local day number for a real Unix time (applies PP_CLOCK_TZ_OFFSET_SECONDS).
int32_t pp_clock_day_from_unix(int64_t unix_seconds);

// Builds the initial record on first boot: today is `default_day` (the build
// date) and the date is marked assumed.
void pp_clock_first_boot(pp_clock_t *clock, int32_t default_day, int64_t unix_now);

// Boot-time reconciliation described in the header comment. Returns today.
int32_t pp_clock_boot(pp_clock_t *clock, int64_t unix_now);

// Current day for a running clock.
int32_t pp_clock_today(const pp_clock_t *clock, int64_t unix_now);

// Network time arrived: switch to real-time mode and re-anchor.
void pp_clock_sync(pp_clock_t *clock, int64_t unix_now);

// The owner confirmed `today` (date view): re-anchor now, clear "assumed".
void pp_clock_confirm(pp_clock_t *clock, int32_t today, int64_t unix_now);

// Nudges the assumed date by `delta_days` (negative allowed).
void pp_clock_adjust(pp_clock_t *clock, int delta_days, int64_t unix_now);

// Records that the device showed `day`; call when the day changes so the
// power-loss guess starts from the right place.
void pp_clock_touch(pp_clock_t *clock, int32_t day);

#ifdef __cplusplus
}
#endif
