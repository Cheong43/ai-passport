// main/pp_heatmap.c
#include "pp_heatmap.h"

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
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    const int64_t days = days_from_civil((int64_t)y, m, d);
    // Round trip to reject impossible days such as 2026-02-30.
    int ry = 0;
    unsigned rm = 0, rd = 0;
    civil_from_days(days, &ry, &rm, &rd);
    if (ry != (int)y || rm != m || rd != d) return false;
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

// ---------------------------------------------------------------------------
// Minimal strict JSON scanner for the proxy record
// ---------------------------------------------------------------------------

typedef struct {
    const char *p;
    const char *end;
    bool failed;
} scan_t;

static void skip_ws(scan_t *s) {
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r')) {
        ++s->p;
    }
}

static bool take(scan_t *s, char c) {
    skip_ws(s);
    if (s->p < s->end && *s->p == c) {
        ++s->p;
        return true;
    }
    s->failed = true;
    return false;
}

static bool peek(scan_t *s, char c) {
    skip_ws(s);
    return s->p < s->end && *s->p == c;
}

static int hex4(const char *p, unsigned *out) {
    unsigned v = 0;
    for (unsigned i = 0; i < 4; ++i) {
        char c = p[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a') + 10u;
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A') + 10u;
        else return 0;
        v = (v << 4) | d;
    }
    *out = v;
    return 1;
}

// Parses a JSON string into buf (cap includes the terminator). Overlong
// strings are truncated on purpose: display names are cosmetic.
static bool parse_string(scan_t *s, char *buf, size_t cap) {
    size_t used = 0;
    if (!take(s, '"')) return false;
    for (;;) {
        if (s->p >= s->end) {
            s->failed = true;
            return false;
        }
        char c = *s->p++;
        if (c == '"') break;
        if (c == '\\') {
            if (s->p >= s->end) {
                s->failed = true;
                return false;
            }
            char e = *s->p++;
            switch (e) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'u': {
                unsigned cp = 0;
                if (s->end - s->p < 4 || !hex4(s->p, &cp)) {
                    s->failed = true;
                    return false;
                }
                s->p += 4;
                if (used + 4 < cap) {
                    // Surrogates and non-ASCII are not expected in these
                    // fields; keep the raw code point as UTF-8.
                    if (cp < 0x80) {
                        buf[used++] = (char)cp;
                    } else if (cp < 0x800) {
                        buf[used++] = (char)(0xc0 | (cp >> 6));
                        buf[used++] = (char)(0x80 | (cp & 0x3f));
                    } else {
                        buf[used++] = (char)(0xe0 | (cp >> 12));
                        buf[used++] = (char)(0x80 | ((cp >> 6) & 0x3f));
                        buf[used++] = (char)(0x80 | (cp & 0x3f));
                    }
                }
                continue;
            }
            default:
                s->failed = true;
                return false;
            }
        } else if ((unsigned char)c < 0x20) {
            s->failed = true;   // raw control characters are invalid JSON
            return false;
        }
        if (used + 1 < cap) buf[used++] = c;
    }
    buf[used] = '\0';
    return true;
}

static bool parse_int(scan_t *s, int64_t *out) {
    skip_ws(s);
    bool negative = false;
    if (s->p < s->end && *s->p == '-') {
        negative = true;
        ++s->p;
    }
    if (s->p >= s->end || *s->p < '0' || *s->p > '9') {
        s->failed = true;
        return false;
    }
    int64_t v = 0;
    while (s->p < s->end && *s->p >= '0' && *s->p <= '9') {
        v = v * 10 + (int64_t)(*s->p++ - '0');
        if (v > 4000000000000000LL) {
            s->failed = true;
            return false;
        }
    }
    // A fraction or exponent means the producer did not follow the contract.
    if (s->p < s->end && (*s->p == '.' || *s->p == 'e' || *s->p == 'E')) {
        s->failed = true;
        return false;
    }
    *out = negative ? -v : v;
    return true;
}

static bool skip_value(scan_t *s);

static bool skip_container(scan_t *s, char open, char close) {
    if (!take(s, open)) return false;
    if (peek(s, close)) {
        ++s->p;
        return true;
    }
    for (;;) {
        if (open == '{') {
            char key[64];
            if (!parse_string(s, key, sizeof(key))) return false;
            if (!take(s, ':')) return false;
        }
        if (!skip_value(s)) return false;
        if (peek(s, ',')) {
            ++s->p;
            continue;
        }
        return take(s, close);
    }
}

static bool skip_value(scan_t *s) {
    skip_ws(s);
    if (s->p >= s->end) {
        s->failed = true;
        return false;
    }
    char c = *s->p;
    if (c == '{') return skip_container(s, '{', '}');
    if (c == '[') return skip_container(s, '[', ']');
    if (c == '"') {
        char scratch[64];
        return parse_string(s, scratch, sizeof(scratch));
    }
    if (c == 't') {
        if (s->end - s->p >= 4 && memcmp(s->p, "true", 4) == 0) { s->p += 4; return true; }
    } else if (c == 'f') {
        if (s->end - s->p >= 5 && memcmp(s->p, "false", 5) == 0) { s->p += 5; return true; }
    } else if (c == 'n') {
        if (s->end - s->p >= 4 && memcmp(s->p, "null", 4) == 0) { s->p += 4; return true; }
    } else if (c == '-' || (c >= '0' && c <= '9')) {
        int64_t v;
        return parse_int(s, &v);
    }
    s->failed = true;
    return false;
}

static bool parse_days(scan_t *s, pp_heatmap_t *out) {
    if (!take(s, '[')) return false;
    out->count = 0;
    if (peek(s, ']')) {
        ++s->p;
        return false;   // an empty calendar is not a usable record
    }
    for (;;) {
        int64_t v = 0;
        if (!parse_int(s, &v) || v < 0 || v > 65535) return false;
        if (out->count >= PP_HEATMAP_MAX_DAYS) return false;
        out->days[out->count++] = (uint16_t)v;
        if (peek(s, ',')) {
            ++s->p;
            continue;
        }
        return take(s, ']');
    }
}

bool pp_heatmap_parse(const char *json, size_t length, pp_heatmap_t *out) {
    if (!json || !out) return false;
    memset(out, 0, sizeof(*out));
    scan_t s = { json, json + length, false };
    bool have_start = false, have_days = false, have_user = false;
    if (!take(&s, '{')) return false;
    if (peek(&s, '}')) return false;
    for (;;) {
        char key[32];
        if (!parse_string(&s, key, sizeof(key))) return false;
        if (!take(&s, ':')) return false;
        if (strcmp(key, "user") == 0) {
            if (!parse_string(&s, out->user, sizeof(out->user))) return false;
            have_user = out->user[0] != '\0';
        } else if (strcmp(key, "name") == 0) {
            if (!parse_string(&s, out->name, sizeof(out->name))) return false;
        } else if (strcmp(key, "start") == 0) {
            char iso[16];
            if (!parse_string(&s, iso, sizeof(iso))) return false;
            if (!pp_date_to_days(iso, &out->start_day)) return false;
            have_start = true;
        } else if (strcmp(key, "days") == 0) {
            if (!parse_days(&s, out)) return false;
            have_days = true;
        } else if (strcmp(key, "fetched_at") == 0) {
            int64_t v = 0;
            if (!parse_int(&s, &v)) return false;
            out->fetched_at = v;
        } else if (strcmp(key, "total") == 0) {
            int64_t v = 0;
            if (!parse_int(&s, &v)) return false;
            out->total = v > 0 ? (uint32_t)v : 0u;
        } else if (!skip_value(&s)) {
            return false;
        }
        if (peek(&s, ',')) {
            ++s.p;
            continue;
        }
        if (!take(&s, '}')) return false;
        break;
    }
    skip_ws(&s);
    if (s.p != s.end || s.failed) return false;
    if (!have_start || !have_days || !have_user) return false;
    if (out->count == 0 || out->count % 7u != 0) return false;

    // The days are authoritative; recompute the total instead of trusting it.
    uint64_t sum = 0;
    for (unsigned i = 0; i < out->count; ++i) sum += out->days[i];
    out->total = sum > 0xffffffffu ? 0xffffffffu : (uint32_t)sum;
    return true;
}

// ---------------------------------------------------------------------------
// Statistics
// ---------------------------------------------------------------------------

bool pp_heatmap_empty(const pp_heatmap_t *heatmap) {
    return !heatmap || heatmap->count == 0;
}

unsigned pp_heatmap_weeks(const pp_heatmap_t *heatmap) {
    if (pp_heatmap_empty(heatmap)) return 0;
    return heatmap->count / 7u;
}

void pp_heatmap_stats(const pp_heatmap_t *heatmap, pp_heatmap_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->longest_end = -1;
    out->busiest_index = -1;
    if (pp_heatmap_empty(heatmap)) return;

    uint32_t run = 0, longest = 0, active = 0, busiest = 0;
    int32_t longest_end = -1, busiest_index = -1;
    uint64_t sum = 0;
    for (unsigned i = 0; i < heatmap->count; ++i) {
        const uint16_t v = heatmap->days[i];
        sum += v;
        if (v > 0) {
            ++active;
            ++run;
            if (run > longest) {
                longest = run;
                longest_end = (int32_t)i;
            }
        } else {
            run = 0;
        }
        if (v > busiest) {
            busiest = v;
            busiest_index = (int32_t)i;
        }
    }
    uint32_t current = 0;
    for (unsigned i = heatmap->count; i > 0; --i) {
        if (heatmap->days[i - 1] == 0) break;
        ++current;
    }
    out->total = sum > 0xffffffffu ? 0xffffffffu : (uint32_t)sum;
    out->longest_streak = longest;
    out->longest_end = longest_end;
    out->current_streak = current;
    out->busiest = busiest;
    out->busiest_index = busiest_index;
    out->active_days = active;
}

uint8_t pp_heatmap_level(uint16_t value, uint16_t busiest) {
    if (value == 0 || busiest == 0) return 0;
    // Quartiles of the busiest day: 1..25% -> 1, 26..50% -> 2, 51..75% -> 3,
    // above -> 4. A single contribution on the busiest day always maps to 1
    // unless it is the only nonzero value, which also lands in 1.
    const uint32_t scaled = ((uint32_t)value * 4u + (uint32_t)busiest - 1u) / (uint32_t)busiest;
    uint8_t level = (uint8_t)(scaled > 4u ? 4u : scaled);
    if (level == 0) level = 1;
    return level;
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

unsigned pp_heatmap_year_split(const pp_heatmap_t *heatmap) {
    const unsigned weeks = pp_heatmap_weeks(heatmap);
    if (weeks == 0) return 0;
    return (weeks + 1u) / 2u;
}

static bool fill_cell(const pp_heatmap_t *heatmap, unsigned week, unsigned weekday,
                      int x, int y, int size, pp_heatmap_cell_t *out,
                      uint16_t busiest) {
    const unsigned index = week * 7u + weekday;
    if (index >= heatmap->count) return false;
    out->x = (int16_t)x;
    out->y = (int16_t)y;
    out->w = (int16_t)size;
    out->h = (int16_t)size;
    out->index = (uint16_t)index;
    out->value = heatmap->days[index];
    out->level = pp_heatmap_level(out->value, busiest);
    return true;
}

bool pp_heatmap_year_cell(const pp_heatmap_t *heatmap, int origin_x, int origin_y,
                          int pitch, int block_gap, unsigned block,
                          unsigned week_in_block, unsigned weekday,
                          pp_heatmap_cell_t *out) {
    if (pp_heatmap_empty(heatmap) || !out || pitch < 2 || weekday >= 7u) return false;
    const unsigned first = pp_heatmap_year_split(heatmap);
    const unsigned weeks = pp_heatmap_weeks(heatmap);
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
    const int x = origin_x + (int)week_in_block * pitch;
    pp_heatmap_stats_t stats;
    pp_heatmap_stats(heatmap, &stats);
    return fill_cell(heatmap, week, weekday, x, y + (int)weekday * pitch, pitch - 1, out,
                     (uint16_t)(stats.busiest > 0xffffu ? 0xffffu : stats.busiest));
}

unsigned pp_heatmap_detail_cell(const pp_heatmap_t *heatmap, int origin_x,
                                int origin_y, int pitch, unsigned weeks,
                                unsigned week, unsigned weekday,
                                pp_heatmap_cell_t *out) {
    if (pp_heatmap_empty(heatmap) || !out || pitch < 2 || weekday >= 7u) return 0;
    const unsigned available = pp_heatmap_weeks(heatmap);
    unsigned shown = weeks < 1u ? 1u : weeks;
    if (shown > available) shown = available;
    if (shown == 0) return 0;
    if (week >= shown) return 0;
    const unsigned first_week = available - shown;
    const int x = origin_x + (int)week * pitch;
    pp_heatmap_stats_t stats;
    pp_heatmap_stats(heatmap, &stats);
    unsigned result = 0;
    if (fill_cell(heatmap, first_week + week, weekday, x,
                  origin_y + (int)weekday * pitch, pitch - 1, out,
                  (uint16_t)(stats.busiest > 0xffffu ? 0xffffu : stats.busiest))) {
        result = shown;
    }
    return result;
}
