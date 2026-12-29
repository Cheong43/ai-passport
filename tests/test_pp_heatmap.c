// tests/test_pp_heatmap.c — parser, calendar, streak statistics and layout.
#include "pp_heatmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

// Builds a proxy record for `weeks` whole weeks whose day values come from
// `pattern` (repeated every 7 entries) with an optional override list.
static char *build_json(unsigned weeks, const unsigned *pattern, size_t *out_len) {
    char *json = (char *)malloc(4096);
    int n = snprintf(json, 4096,
                     "{\"user\":\"Cheong43\",\"name\":\"Zhichang Lin\","
                     "\"start\":\"2025-12-28\",\"days\":[");
    for (unsigned w = 0; w < weeks; ++w) {
        for (unsigned d = 0; d < 7; ++d) {
            n += snprintf(json + n, 4096 - (size_t)n, "%s%u", (w || d) ? "," : "",
                          pattern[(w * 7u + d) % 7u]);
        }
    }
    n += snprintf(json + n, 4096 - (size_t)n, "],\"total\":1,\"fetched_at\":1764489600}");
    *out_len = (size_t)n;
    return json;
}

int main(void) {
    // Calendar round trips and impossible dates.
    int32_t days = 0;
    CHECK(pp_date_to_days("1970-01-01", &days) && days == 0);
    CHECK(pp_date_to_days("2025-12-28", &days) && days == 20450);   // a Sunday
    CHECK(pp_date_to_days("2024-02-29", &days));
    CHECK(!pp_date_to_days("2026-02-29", &days));
    CHECK(!pp_date_to_days("2026-13-01", &days));
    CHECK(!pp_date_to_days("2026-1-01", &days));
    CHECK(!pp_date_to_days("1969-12-31", &days));
    CHECK(!pp_date_to_days("2026-12-32", &days));
    char iso[11];
    pp_days_to_date(20450, iso);
    CHECK(strcmp(iso, "2025-12-28") == 0);
    pp_days_to_date(0, iso);
    CHECK(strcmp(iso, "1970-01-01") == 0);

    // A well-formed record parses, recomputes the total, and copies fields.
    const unsigned pattern[7] = { 0, 2, 0, 5, 1, 0, 3 };
    size_t len = 0;
    char *json = build_json(4, pattern, &len);
    pp_heatmap_t hm;
    CHECK(pp_heatmap_parse(json, len, &hm));
    CHECK(hm.count == 28 && pp_heatmap_weeks(&hm) == 4);
    CHECK(hm.start_day == 20450 && hm.fetched_at == 1764489600);
    CHECK(strcmp(hm.user, "Cheong43") == 0 && strcmp(hm.name, "Zhichang Lin") == 0);
    CHECK(hm.total == 4u * 11u);   // 2+5+1+3 per week, not the bogus "total":1
    CHECK(!pp_heatmap_empty(&hm));
    free(json);

    // Whitespace and unknown keys are tolerated.
    const char *loose =
        "{ \"name\" : \"X\" ,\n \"extra\" : {\"a\":[1,2,{\"b\":null}],\"c\":true}, "
        "\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[1,0,0,0,0,0,0],"
        "\"fetched_at\":-5 }  ";
    CHECK(pp_heatmap_parse(loose, strlen(loose), &hm));
    CHECK(hm.count == 7 && hm.total == 1 && hm.fetched_at == -5);
    CHECK(strcmp(hm.name, "X") == 0);

    // Malformed input is rejected without partial trust.
    const char *bad[] = {
        "",                                             // empty
        "{}",                                           // no keys
        "{\"user\":\"u\",\"start\":\"2026-01-04\"}",    // no days
        "{\"user\":\"u\",\"start\":\"bad\",\"days\":[0,0,0,0,0,0,0]}",
        "{\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[]}",
        "{\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[0,0,0]}",   // partial week
        "{\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[0,0,0,0,0,0,0],\"total\":1.5}",
        "{\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[0,0,0,0,0,0,0",  // truncated
        "{\"user\":\"\",\"start\":\"2026-01-04\",\"days\":[0,0,0,0,0,0,0]}",
        "{\"user\":\"u\",\"start\":\"2026-01-04\",\"days\":[0,0,0,0,0,0,0]} trailing",
        "{\"start\":\"2026-01-04\",\"days\":[0,0,0,0,0,0,0]}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CHECK(!pp_heatmap_parse(bad[i], strlen(bad[i]), &hm));
    }

    // 53 weeks parse; 54 do not.
    json = build_json(53, pattern, &len);
    CHECK(pp_heatmap_parse(json, len, &hm) && hm.count == PP_HEATMAP_MAX_DAYS);
    free(json);
    json = build_json(54, pattern, &len);
    CHECK(!pp_heatmap_parse(json, len, &hm));
    free(json);

    // Statistics: longest/current streak, busiest day, active days.
    uint16_t custom[7 * 5];
    memset(custom, 0, sizeof(custom));
    custom[0] = 1; custom[1] = 1; custom[2] = 0; custom[3] = 4;   // streak 2, busiest 4
    custom[7] = 0; custom[8] = 2; custom[9] = 2; custom[10] = 2;  // streak 3
    custom[11] = 0; custom[12] = 0; custom[13] = 0;
    custom[14] = 0; custom[15] = 0; custom[16] = 0; custom[17] = 0;
    custom[18] = 0; custom[19] = 0; custom[20] = 0;
    custom[21] = 1; custom[22] = 1; custom[23] = 0; custom[24] = 9;
    custom[25] = 1; custom[26] = 1; custom[27] = 1; custom[28] = 1;
    custom[29] = 1; custom[30] = 1; custom[31] = 1; custom[32] = 1;
    custom[33] = 1; custom[34] = 1;                              // current streak 11
    pp_heatmap_t stats_hm;
    memset(&stats_hm, 0, sizeof(stats_hm));
    memcpy(stats_hm.days, custom, sizeof(custom));
    stats_hm.count = 35;
    pp_heatmap_stats_t st;
    pp_heatmap_stats(&stats_hm, &st);
    CHECK(st.total == 1 + 1 + 4 + 2 + 2 + 2 + 1 + 1 + 9 + 10);
    CHECK(st.longest_streak == 11 && st.longest_end == 34);
    CHECK(st.current_streak == 11);
    CHECK(st.busiest == 9 && st.busiest_index == 24);
    CHECK(st.active_days == 3 + 3 + 2 + 11);

    // Current streak is zero when the newest day has no activity.
    stats_hm.days[34] = 0;
    pp_heatmap_stats(&stats_hm, &st);
    CHECK(st.current_streak == 0 && st.longest_streak == 10 && st.longest_end == 33);

    // An empty heatmap yields a zeroed report.
    pp_heatmap_t empty;
    memset(&empty, 0, sizeof(empty));
    pp_heatmap_stats(&empty, &st);
    CHECK(st.total == 0 && st.longest_streak == 0 && st.longest_end == -1 &&
          st.busiest_index == -1);
    CHECK(pp_heatmap_empty(&empty) && pp_heatmap_weeks(&empty) == 0);

    // Colour levels: quartiles of the busiest day.
    CHECK(pp_heatmap_level(0, 10) == 0);
    CHECK(pp_heatmap_level(1, 10) == 1);
    CHECK(pp_heatmap_level(2, 10) == 1);
    CHECK(pp_heatmap_level(3, 10) == 2);
    CHECK(pp_heatmap_level(5, 10) == 2);
    CHECK(pp_heatmap_level(6, 10) == 3);
    CHECK(pp_heatmap_level(8, 10) == 4);
    CHECK(pp_heatmap_level(10, 10) == 4);
    CHECK(pp_heatmap_level(1, 1) == 4);   // the only contribution is the busiest
    CHECK(pp_heatmap_level(5, 0) == 0);

    // Year layout: 53 weeks split 27/26; cells walk left to right, top to
    // bottom, and the second block starts below the first.
    const unsigned flat[7] = { 1, 1, 1, 1, 1, 1, 1 };
    json = build_json(53, flat, &len);
    CHECK(pp_heatmap_parse(json, len, &hm));
    free(json);
    CHECK(pp_heatmap_year_split(&hm) == 27);
    pp_heatmap_cell_t cell;
    CHECK(pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 0, 0, 0, &cell));
    CHECK(cell.x == 10 && cell.y == 60 && cell.w == 7 && cell.h == 7 && cell.index == 0);
    CHECK(pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 0, 26, 6, &cell));
    CHECK(cell.x == 10 + 26 * 8 && cell.y == 60 + 6 * 8 && cell.index == 26 * 7 + 6);
    CHECK(!pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 0, 27, 0, &cell));
    CHECK(pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 1, 0, 0, &cell));
    CHECK(cell.x == 10 && cell.y == 60 + 7 * 8 + 12 && cell.index == 27 * 7);
    CHECK(pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 1, 25, 6, &cell));
    CHECK(cell.index == 52 * 7 + 6);
    CHECK(!pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 1, 26, 0, &cell));
    CHECK(!pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 2, 0, 0, &cell));
    CHECK(!pp_heatmap_year_cell(&hm, 10, 60, 8, 12, 0, 0, 7, &cell));

    // Detail layout: the newest weeks, clamped to the data, right-aligned.
    CHECK(pp_heatmap_detail_cell(&hm, 24, 120, 16, 12, 0, 0, &cell));
    CHECK(cell.index == (53u - 12u) * 7u && cell.x == 24 && cell.y == 120 &&
          cell.w == 15 && cell.h == 15);
    CHECK(pp_heatmap_detail_cell(&hm, 24, 120, 16, 12, 11, 6, &cell));
    CHECK(cell.index == 52 * 7 + 6 && cell.x == 24 + 11 * 16 && cell.y == 120 + 6 * 16);
    CHECK(!pp_heatmap_detail_cell(&hm, 24, 120, 16, 12, 12, 0, &cell));
    // Asking for more weeks than exist shows all of them.
    pp_heatmap_t small;
    const unsigned zero7[7] = { 0, 0, 0, 0, 0, 0, 0 };
    json = build_json(3, zero7, &len);
    CHECK(pp_heatmap_parse(json, len, &small));
    free(json);
    CHECK(pp_heatmap_detail_cell(&small, 24, 120, 16, 12, 2, 3, &cell) == 3);
    CHECK(cell.index == 2 * 7 + 3);
    CHECK(!pp_heatmap_detail_cell(&small, 24, 120, 16, 12, 3, 0, &cell));

    if (failures) {
        printf("test_pp_heatmap: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_heatmap: PASS\n");
    return 0;
}
