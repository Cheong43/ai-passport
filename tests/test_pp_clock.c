// tests/test_pp_clock.c — date keeping across midnight, software resets,
// power loss, network time and manual confirmation.
#include "pp_clock.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

int main(void) {
    const int64_t DAY = 86400;
    const int32_t D0 = 20450;   // 2025-12-28 (Sunday), local time

    // Local day from Unix time: UTC+8, so 2025-12-27 16:00 UTC is already the
    // 28th locally, and 2025-12-28 15:59 UTC is still the 28th.
    CHECK(pp_clock_day_from_unix(1766851200) == D0);         // 2025-12-27T16:00:00Z
    CHECK(pp_clock_day_from_unix(1766937599) == D0);         // 2025-12-28T15:59:59Z
    CHECK(pp_clock_day_from_unix(1766937600) == D0 + 1);     // 2025-12-28T16:00:00Z
    CHECK(pp_clock_day_from_unix(0) == 0);
    CHECK(pp_clock_day_from_unix(-1) == 0);        // 1970-01-01 07:59 local

    // First boot: the default date is assumed and anchored at the RTC reading.
    pp_clock_t c;
    memset(&c, 0xa5, sizeof(c));
    pp_clock_first_boot(&c, D0, 3);
    CHECK(c.valid && c.assumed && !c.real_time && c.anchor_day == D0 && c.last_seen_day == D0);
    CHECK(pp_clock_today(&c, 3) == D0);
    CHECK(pp_clock_today(&c, 3 + DAY - 1) == D0);            // just before 24 h
    CHECK(pp_clock_today(&c, 3 + DAY) == D0 + 1);            // a day later on the RTC
    CHECK(pp_clock_today(&c, 3 + 10 * DAY) == D0 + 10);

    // Software reset (RTC keeps running): boot reconciles to the same date.
    pp_clock_t running = c;
    pp_clock_touch(&running, D0 + 2);
    CHECK(pp_clock_boot(&running, 3 + 2 * DAY + 3600) == D0 + 2);
    CHECK(running.assumed);           // still a guess until confirmed

    // Power loss: the RTC restarts below the anchor; the device assumes a new
    // day after the last day it showed and re-anchors at the new reading.
    pp_clock_t lost = running;
    CHECK(pp_clock_boot(&lost, 2) == D0 + 3);
    CHECK(lost.assumed && !lost.real_time && lost.anchor_day == D0 + 3 && lost.anchor_unix == 2);
    CHECK(pp_clock_today(&lost, 2) == D0 + 3);
    CHECK(pp_clock_today(&lost, 2 + DAY) == D0 + 4);
    // Another power loss the same day moves the guess forward again; that is
    // the documented behaviour and the owner can nudge it back.
    pp_clock_touch(&lost, D0 + 3);
    CHECK(pp_clock_boot(&lost, 1) == D0 + 4);

    // Manual confirmation re-anchors and clears the guess flag.
    pp_clock_confirm(&lost, D0 + 3, 100);
    CHECK(!lost.assumed && lost.anchor_day == D0 + 3 && lost.last_seen_day == D0 + 3);
    CHECK(pp_clock_today(&lost, 100 + DAY) == D0 + 4);
    // A nudge moves the date but keeps it marked as a guess.
    pp_clock_adjust(&lost, -2, 100);
    CHECK(pp_clock_today(&lost, 100) == D0 + 1 && lost.assumed);
    pp_clock_adjust(&lost, 1, 100);
    CHECK(pp_clock_today(&lost, 100) == D0 + 2);
    pp_clock_confirm(&lost, pp_clock_today(&lost, 100), 100);
    CHECK(!lost.assumed && lost.anchor_day == D0 + 2);

    // Network time: real time wins; the day comes from Unix time afterwards,
    // including across a software reset, until power is lost again.
    pp_clock_t synced = lost;
    const int64_t real = 1766941200;                          // 2025-12-28T17:00:00Z = Dec 29 local
    pp_clock_sync(&synced, real);
    CHECK(synced.real_time && !synced.assumed && synced.anchor_day == D0 + 1);
    CHECK(pp_clock_today(&synced, real) == D0 + 1);
    CHECK(pp_clock_today(&synced, real + DAY) == D0 + 2);     // midnight passes
    CHECK(pp_clock_boot(&synced, real + 2 * DAY) == D0 + 3);  // software reset, RTC intact
    CHECK(synced.real_time && !synced.assumed);
    // Confirming while synced does not override real time.
    pp_clock_confirm(&synced, D0 - 100, real + 2 * DAY);
    CHECK(pp_clock_today(&synced, real + 2 * DAY) == D0 + 3 && !synced.assumed);
    // Power loss after a sync: the RTC restarts, the date falls back to the
    // assumed day after the last real day.
    pp_clock_t lost_synced = synced;
    pp_clock_touch(&lost_synced, D0 + 3);
    CHECK(pp_clock_boot(&lost_synced, 5) == D0 + 4);
    CHECK(lost_synced.assumed && !lost_synced.real_time);
    // A sync with a bogus (pre-2023) clock reading is ignored.
    pp_clock_t bogus = lost_synced;
    pp_clock_sync(&bogus, 1000);
    CHECK(!bogus.real_time && bogus.assumed);

    // An unloaded record (valid == false) boots to the default day.
    pp_clock_t fresh;
    memset(&fresh, 0, sizeof(fresh));
    CHECK(pp_clock_boot(&fresh, 7) == 0 && fresh.valid && fresh.assumed && fresh.anchor_unix == 7);

    if (failures) {
        printf("test_pp_clock: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_clock: PASS\n");
    return 0;
}
