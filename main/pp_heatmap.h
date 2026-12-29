// main/pp_heatmap.h
// GitHub contribution heatmap model, statistics, calendar math and layout.
// Pure C (no ESP-IDF or LVGL) so the host tests can exercise the parser and
// the streak math. The owner's proxy serves a compact record:
//   {"user":"Cheong43","name":"Zhichang Lin","start":"2025-12-28",
//    "days":[0,1,0,...],"total":390,"fetched_at":1764489600}
// where `days` holds whole weeks, oldest first, starting on `start` (a Sunday).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_HEATMAP_MAX_WEEKS 53u
#define PP_HEATMAP_MAX_DAYS (PP_HEATMAP_MAX_WEEKS * 7u)
#define PP_HEATMAP_USER_MAX 31u
#define PP_HEATMAP_NAME_MAX 47u
#define PP_HEATMAP_LEVELS 5u   // 0 = none, 1..4 = quartiles of the busiest day

typedef struct {
    uint16_t days[PP_HEATMAP_MAX_DAYS];   // contributionCount per day, oldest first
    uint16_t count;                       // valid entries in days[], a multiple of 7
    int32_t start_day;                    // days[0] as days since 1970-01-01
    char user[PP_HEATMAP_USER_MAX + 1];
    char name[PP_HEATMAP_NAME_MAX + 1];
    uint32_t total;                       // sum of days[] as reported by the proxy
    int64_t fetched_at;                   // Unix seconds when the proxy answered
} pp_heatmap_t;

typedef struct {
    uint32_t total;           // sum over all days
    uint32_t longest_streak;  // longest run of nonzero days
    int32_t longest_end;      // index of the last day of that run, -1 if none
    uint32_t current_streak;  // nonzero run ending at the newest day
    uint32_t busiest;         // max contributionCount, 0 when empty
    int32_t busiest_index;    // index of the busiest day, -1 when empty
    uint32_t active_days;     // days with at least one contribution
} pp_heatmap_stats_t;

// One cell on screen. Coordinates are absolute screen pixels.
typedef struct {
    int16_t x, y, w, h;
    uint16_t value;      // contributionCount
    uint8_t level;       // 0..PP_HEATMAP_LEVELS-1
    uint16_t index;      // index into days[]
} pp_heatmap_cell_t;

// Days since 1970-01-01 for a "YYYY-MM-DD" date (proleptic Gregorian).
// Returns false for malformed input or years outside 1970..9999.
bool pp_date_to_days(const char *iso, int32_t *out_days);
// Inverse of the above; writes "YYYY-MM-DD\0" into out (11 bytes).
void pp_days_to_date(int32_t days, char out[11]);

// Strict parser for the proxy record. Accepts unknown keys and whitespace but
// rejects truncated input, non-integer day counts, more than 53 weeks, partial
// weeks, and inconsistent totals (the days are re-summed; `total` is ignored).
bool pp_heatmap_parse(const char *json, size_t length, pp_heatmap_t *out);

bool pp_heatmap_empty(const pp_heatmap_t *heatmap);
unsigned pp_heatmap_weeks(const pp_heatmap_t *heatmap);
void pp_heatmap_stats(const pp_heatmap_t *heatmap, pp_heatmap_stats_t *out);

// Contribution color bucket relative to the busiest day (1..4), 0 for none.
uint8_t pp_heatmap_level(uint16_t value, uint16_t busiest);

// Year view: the weeks are split into two stacked blocks so each cell stays
// legible on a 240 px wide panel. Returns the number of weeks in the first
// block (at least 1 when the heatmap is not empty), 0 when empty.
unsigned pp_heatmap_year_split(const pp_heatmap_t *heatmap);

// Cell at (block, week_in_block, weekday) for the year view. The caller gives
// the screen origin of block 0 and the vertical gap between blocks. Returns
// false when the coordinates fall outside the data.
bool pp_heatmap_year_cell(const pp_heatmap_t *heatmap, int origin_x, int origin_y,
                          int pitch, int block_gap, unsigned block,
                          unsigned week_in_block, unsigned weekday,
                          pp_heatmap_cell_t *out);

// Detail view: the newest `weeks` weeks (clamped to what the data holds),
// drawn large. Returns the number of weeks actually shown.
unsigned pp_heatmap_detail_cell(const pp_heatmap_t *heatmap, int origin_x,
                                int origin_y, int pitch, unsigned weeks,
                                unsigned week, unsigned weekday,
                                pp_heatmap_cell_t *out);

#ifdef __cplusplus
}
#endif
