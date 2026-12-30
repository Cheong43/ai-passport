// main/pp_ui.c
// Visual design for the personal passport (240x320 portrait, corners masked
// to a 30 px radius by the BSP):
//   * deep navy background, cream badge card, teal/amber/violet accents;
//   * one root screen with a shared status bar and page indicator, and three
//     page containers switched by UP/DOWN;
//   * the heatmap is drawn directly in a widget draw event so 371 cells cost
//     no extra LVGL objects.
#include "pp_ui.h"

#include "pp_qr.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Theme
// ---------------------------------------------------------------------------
#define PP_COL_BG 0x0B1220
#define PP_COL_CARD 0xF3EDE2
#define PP_COL_INK 0x1B2A41
#define PP_COL_MUTED 0x8A96A8
#define PP_COL_MUTED_ON_CARD 0x6B7280
#define PP_COL_ACCENT 0x2DD4BF
#define PP_COL_AMBER 0xF59E0B
#define PP_COL_VIOLET 0xA78BFA
#define PP_COL_DANGER 0xEF4444
#define PP_COL_SKY 0x60A5FA
#define PP_COL_SURFACE 0x131C2E

#define PP_STATUS_H 44
#define PP_TABS_Y 282
#define PP_CONTENT_Y PP_STATUS_H
#define PP_CONTENT_H (PP_TABS_Y - PP_STATUS_H)

static const char *const PP_PAGE_TITLES[PP_SCREEN_COUNT] = {
    "LIN PASSPORT", "HABITS", "AI RECORDER",
};
static const char *const PP_PAGE_HINTS[PP_SCREEN_COUNT] = {
    "OK  QR code      hold  details",
    "OK  check in      hold  switch view",
    "OK  talk      hold  end session",
};

// ---------------------------------------------------------------------------
// Shared state
// ---------------------------------------------------------------------------
static lv_obj_t *s_root;
static lv_obj_t *s_content;
static lv_obj_t *s_page[PP_SCREEN_COUNT];
static lv_obj_t *s_title;
static lv_obj_t *s_hint;
static lv_obj_t *s_tab[PP_SCREEN_COUNT];
static lv_obj_t *s_batt_fill;
static lv_obj_t *s_batt_body;
static lv_obj_t *s_batt_text;

static struct {
    lv_obj_t *card, *monogram, *initials, *name, *handle, *title, *id_key, *id_value;
    lv_obj_t *qr, *caption, *big_qr, *big_url, *details;
    pp_qr_image_t qr_image, big_image;
} s_badge;

static struct {
    lv_obj_t *net_text, *gw_text, *orb, *orb_label, *detail, *level_bar, *timer;
    pp_session_state_t state;
    uint16_t level;
} s_rec;

static struct {
    lv_obj_t *panel, *ap_name;
    bool visible;
} s_setup;

static pp_screen_t s_current = PP_SCREEN_BADGE;
static pp_view_t s_habits_view = PP_VIEW_0;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static lv_color_t col(uint32_t rgb) {
    return lv_color_hex(rgb);
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                       uint32_t color, lv_text_align_t align) {
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, col(color), 0);
    lv_obj_set_style_text_align(obj, align, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, int radius) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, col(bg), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static void set_label(lv_obj_t *obj, const char *text) {
    if (obj && text) lv_label_set_text(obj, text);
}

// ---------------------------------------------------------------------------
// Status bar and page indicator
// ---------------------------------------------------------------------------
static void build_chrome(void) {
    s_root = lv_screen_active();
    lv_obj_set_style_bg_color(s_root, col(PP_COL_BG), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);

    // A thin accent rule under the status bar gives every page the same spine.
    lv_obj_t *rule = box(s_root, 16, PP_STATUS_H - 1, 208, 1, 0x22304A, 0);
    (void)rule;

    s_title = label(s_root, "", &lv_font_montserrat_12, PP_COL_ACCENT, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_title, 16, 14);
    lv_obj_set_style_text_letter_space(s_title, 2, 0);

    // Battery: outline body plus fill, text to its left.
    s_batt_body = box(s_root, 204, 17, 16, 10, PP_COL_BG, 2);
    lv_obj_set_style_border_width(s_batt_body, 1, 0);
    lv_obj_set_style_border_color(s_batt_body, col(PP_COL_MUTED), 0);
    lv_obj_t *nub = box(s_root, 221, 20, 3, 4, PP_COL_MUTED, 1);
    (void)nub;
    s_batt_fill = box(s_batt_body, 2, 2, 12, 6, PP_COL_ACCENT, 1);
    s_batt_text = label(s_root, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_batt_text, 150, 14);
    lv_obj_set_width(s_batt_text, 50);

    s_hint = label(s_root, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_hint, 0, PP_TABS_Y - 18);
    lv_obj_set_width(s_hint, 240);

    for (unsigned i = 0; i < PP_SCREEN_COUNT; ++i) {
        s_tab[i] = box(s_root, 84 + (int)i * 28, PP_TABS_Y, 20, 6, 0x22304A, 3);
    }

    s_content = box(s_root, 0, PP_CONTENT_Y, 240, PP_CONTENT_H, PP_COL_BG, 0);
}

static void refresh_title(void) {
    set_label(s_title, PP_PAGE_TITLES[s_current]);
    set_label(s_hint, PP_PAGE_HINTS[s_current]);
    for (unsigned i = 0; i < PP_SCREEN_COUNT; ++i) {
        lv_obj_set_style_bg_color(s_tab[i], col(i == (unsigned)s_current ? PP_COL_ACCENT : 0x22304A), 0);
    }
}

// ---------------------------------------------------------------------------
// Badge page
// ---------------------------------------------------------------------------
static const char *const PP_BADGE_DETAILS[] = {
    "GitHub   @Cheong43",
    "Badge    GH-13105267",
    "Firmware Lin Passport v0.1",
    "Board    AI Passport ESP32-C3",
};

static void build_badge(void) {
    lv_obj_t *page = s_page[PP_SCREEN_BADGE];
    pp_profile_t defaults;
    pp_profile_defaults(&defaults);

    s_badge.card = box(page, 16, 12, 208, 204, PP_COL_CARD, 18);
    lv_obj_set_style_shadow_width(s_badge.card, 18, 0);
    lv_obj_set_style_shadow_opa(s_badge.card, LV_OPA_30, 0);
    lv_obj_set_style_shadow_color(s_badge.card, col(0x000000), 0);
    lv_obj_set_style_shadow_offset_y(s_badge.card, 6, 0);

    s_badge.monogram = box(s_badge.card, 14, 14, 52, 52, PP_COL_ACCENT, 26);
    s_badge.initials = label(s_badge.monogram, "ZL", &lv_font_montserrat_20, PP_COL_INK, LV_TEXT_ALIGN_CENTER);
    lv_obj_center(s_badge.initials);

    s_badge.name = label(s_badge.card, "", &lv_font_montserrat_20, PP_COL_INK, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.name, 76, 14);
    lv_obj_set_width(s_badge.name, 120);
    s_badge.handle = label(s_badge.card, "", &lv_font_montserrat_12, PP_COL_MUTED_ON_CARD, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.handle, 76, 42);
    lv_obj_set_width(s_badge.handle, 120);

    s_badge.title = label(s_badge.card, "", &lv_font_montserrat_12, PP_COL_INK, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.title, 14, 76);
    lv_obj_set_width(s_badge.title, 180);

    box(s_badge.card, 14, 100, 180, 1, 0xD9D0C2, 0);

    s_badge.id_key = label(s_badge.card, "ID", &lv_font_montserrat_12, PP_COL_MUTED_ON_CARD, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.id_key, 14, 110);
    s_badge.id_value = label(s_badge.card, "", &lv_font_montserrat_14, PP_COL_INK, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.id_value, 14, 126);
    lv_obj_set_width(s_badge.id_value, 100);
    s_badge.caption = label(s_badge.card, "scan for profile", &lv_font_montserrat_12, PP_COL_MUTED_ON_CARD, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_badge.caption, 14, 176);

    s_badge.qr = lv_image_create(s_badge.card);
    lv_obj_set_pos(s_badge.qr, 104, 104);

    // View 1: the QR at reading size.
    s_badge.big_qr = lv_image_create(page);
    lv_obj_set_pos(s_badge.big_qr, 33, 30);
    lv_obj_add_flag(s_badge.big_qr, LV_OBJ_FLAG_HIDDEN);
    s_badge.big_url = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_badge.big_url, 0, 214);
    lv_obj_set_width(s_badge.big_url, 240);
    lv_obj_add_flag(s_badge.big_url, LV_OBJ_FLAG_HIDDEN);

    // View 2: plain facts.
    s_badge.details = box(page, 16, 16, 208, 180, PP_COL_SURFACE, 16);
    for (unsigned i = 0; i < 4; ++i) {
        lv_obj_t *row = label(s_badge.details, PP_BADGE_DETAILS[i], &lv_font_montserrat_14,
                              PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_pos(row, 14, 14 + (int)i * 32);
        lv_obj_set_width(row, 180);
    }
    lv_obj_add_flag(s_badge.details, LV_OBJ_FLAG_HIDDEN);

    pp_ui_set_badge_profile(&defaults);
}

static void badge_apply_view(pp_view_t view) {
    const bool card = view == PP_VIEW_0;
    const bool big = view == PP_VIEW_1;
    const bool details = view == PP_VIEW_2;
    if (card) {
        lv_obj_remove_flag(s_badge.card, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_badge.card, LV_OBJ_FLAG_HIDDEN);
    }
    if (big) {
        lv_obj_remove_flag(s_badge.big_qr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_badge.big_url, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_badge.big_qr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_badge.big_url, LV_OBJ_FLAG_HIDDEN);
    }
    if (details) {
        lv_obj_remove_flag(s_badge.details, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_badge.details, LV_OBJ_FLAG_HIDDEN);
    }
}

void pp_ui_set_badge_view(pp_view_t view) {
    badge_apply_view(view);
}

void pp_ui_set_badge_profile(const pp_profile_t *profile) {
    if (!profile) return;
    char initials[3];
    pp_profile_initials(profile->name, initials);
    set_label(s_badge.initials, initials);
    set_label(s_badge.name, profile->name);
    char handle[PP_PROFILE_HANDLE_MAX + 2];
    snprintf(handle, sizeof(handle), "@%s", profile->handle);
    set_label(s_badge.handle, handle);
    set_label(s_badge.title, profile->title);
    set_label(s_badge.id_value, profile->badge_id);
    set_label(s_badge.big_url, profile->qr_text);

    if (pp_qr_build(&s_badge.qr_image, profile->qr_text, 3)) {
        lv_image_set_src(s_badge.qr, &s_badge.qr_image.dsc);
    } else {
        ESP_LOGW("pp_ui", "Badge QR code could not be encoded");
    }
    if (pp_qr_build(&s_badge.big_image, profile->qr_text, 6)) {
        lv_image_set_src(s_badge.big_qr, &s_badge.big_image.dsc);
    }
}

// ---------------------------------------------------------------------------
// Habits page: one habit, a check-in heatmap and a date view
// ---------------------------------------------------------------------------
#define PP_GRID_TOP 78          // header (name, date, streak) ends here
#define PP_GRID_H (PP_CONTENT_H - PP_GRID_TOP)
#define PP_YEAR_ORIGIN_X 12
#define PP_YEAR_ORIGIN_Y 0
#define PP_YEAR_PITCH 8
#define PP_YEAR_GAP 14
#define PP_DETAIL_ORIGIN_X 36
#define PP_DETAIL_ORIGIN_Y 4
#define PP_DETAIL_PITCH 14
#define PP_DETAIL_WEEKS 12
#define PP_YEAR_BLOCK_H (7 * PP_YEAR_PITCH)
#define PP_LEGEND_Y (PP_YEAR_ORIGIN_Y + 2 * PP_YEAR_BLOCK_H + PP_YEAR_GAP + 10)
#define PP_COL_DONE 0x14B8A6
#define PP_COL_OPEN 0x1C2740
#define PP_COL_FUTURE 0x141C2E

static const char *const PP_MONTHS[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
};
static const char *const PP_WEEKDAYS[] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
};

static struct {
    lv_obj_t *name, *week_goal, *date_line, *streak, *total, *status;
    lv_obj_t *year, *detail;
    lv_obj_t *month_labels[16];
    unsigned month_label_count;
    lv_obj_t *stats[4][2];
    lv_obj_t *date_card, *date_value, *date_note, *habit_line;
    pp_habit_t data;
    int32_t today;
    bool assumed;
    bool has_data;
} s_habits;

static void heatmap_draw(lv_event_t *e) {
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!s_habits.has_data) return;
    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    const bool detail = lv_obj_get_user_data(obj) != NULL;

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = detail ? 3 : 2;

    pp_habit_cell_t cell;
    const unsigned weeks = s_habits.data.count / 7u;
    for (unsigned w = 0; w < weeks; ++w) {
        if (detail && w + PP_DETAIL_WEEKS < weeks) continue;
        for (unsigned d = 0; d < 7; ++d) {
            bool ok;
            if (detail) {
                // Newest `PP_DETAIL_WEEKS` weeks, drawn right-aligned.
                const unsigned week_in_view = PP_DETAIL_WEEKS - (weeks - w);
                ok = pp_habit_detail_cell(&s_habits.data, PP_DETAIL_ORIGIN_X, PP_DETAIL_ORIGIN_Y,
                                          PP_DETAIL_PITCH, PP_DETAIL_WEEKS, week_in_view, d,
                                          s_habits.today, &cell) != 0;
            } else {
                const unsigned split = pp_habit_year_split(&s_habits.data);
                const unsigned block = w < split ? 0 : 1;
                const unsigned in_block = block == 0 ? w : w - split;
                ok = pp_habit_year_cell(&s_habits.data, PP_YEAR_ORIGIN_X, PP_YEAR_ORIGIN_Y,
                                        PP_YEAR_PITCH, PP_YEAR_GAP, block, in_block, d,
                                        s_habits.today, &cell);
            }
            if (!ok) continue;
            dsc.border_width = 0;
            dsc.bg_color = col(cell.done ? PP_COL_DONE : PP_COL_OPEN);
            if (cell.day > s_habits.today) dsc.bg_color = col(PP_COL_FUTURE);
            if (cell.today) {
                dsc.border_width = 1;
                dsc.border_color = col(PP_COL_AMBER);
                dsc.border_opa = LV_OPA_COVER;
            }
            lv_area_t area = {
                coords.x1 + cell.x, coords.y1 + cell.y,
                coords.x1 + cell.x + cell.w - 1, coords.y1 + cell.y + cell.h - 1,
            };
            lv_draw_rect(layer, &dsc, &area);
        }
    }
}

static void clear_month_labels(void) {
    for (unsigned i = 0; i < s_habits.month_label_count; ++i) {
        if (s_habits.month_labels[i]) {
            lv_obj_delete(s_habits.month_labels[i]);
            s_habits.month_labels[i] = NULL;
        }
    }
    s_habits.month_label_count = 0;
}

// Labels the first week of each new month above both year blocks.
static void build_month_labels(void) {
    clear_month_labels();
    if (!s_habits.has_data) return;
    const unsigned weeks = s_habits.data.count / 7u;
    const unsigned split = pp_habit_year_split(&s_habits.data);
    int last_month = -1;
    for (unsigned w = 0; w < weeks && s_habits.month_label_count < 16; ++w) {
        char iso[11];
        pp_days_to_date(s_habits.data.start_day + (int32_t)w * 7, iso);
        const int month = (iso[5] - '0') * 10 + (iso[6] - '0') - 1;
        if (month == last_month) continue;
        last_month = month;
        const unsigned block = w < split ? 0 : 1;
        const unsigned in_block = w < split ? w : w - split;
        const int x = PP_YEAR_ORIGIN_X + (int)in_block * PP_YEAR_PITCH;
        const int y = PP_YEAR_ORIGIN_Y + (block == 0 ? 0 : 7 * PP_YEAR_PITCH + PP_YEAR_GAP) - 13;
        if (x > 200) continue;   // no room for the label; skip the last weeks
        lv_obj_t *lab = label(s_habits.year, PP_MONTHS[month < 12 ? month : 0], &lv_font_montserrat_12,
                              PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_pos(lab, x, y);
        s_habits.month_labels[s_habits.month_label_count++] = lab;
    }
}

static void habits_show_view(void) {
    const bool empty = !s_habits.has_data;
    const bool year = s_habits_view == PP_VIEW_0 && !empty;
    const bool detail = s_habits_view == PP_VIEW_1 && !empty;
    const bool date = s_habits_view == PP_VIEW_2 || empty;
    if (year) lv_obj_remove_flag(s_habits.year, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_habits.year, LV_OBJ_FLAG_HIDDEN);
    if (detail) lv_obj_remove_flag(s_habits.detail, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_habits.detail, LV_OBJ_FLAG_HIDDEN);
    if (date) lv_obj_remove_flag(s_habits.date_card, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_habits.date_card, LV_OBJ_FLAG_HIDDEN);
    for (unsigned i = 0; i < 4; ++i) {
        if (detail) {
            lv_obj_remove_flag(s_habits.stats[i][0], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_habits.stats[i][1], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_habits.stats[i][0], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_habits.stats[i][1], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_invalidate(s_habits.year);
    lv_obj_invalidate(s_habits.detail);
}

void pp_ui_set_habits_view(pp_view_t view) {
    s_habits_view = view;
    habits_show_view();
}

static void habits_fill_stats(void) {
    static const char *const keys[4] = {
        "This week", "This month", "Longest run", "Total",
    };
    for (unsigned i = 0; i < 4; ++i) set_label(s_habits.stats[i][0], keys[i]);
    if (!s_habits.has_data) {
        for (unsigned i = 0; i < 4; ++i) set_label(s_habits.stats[i][1], "--");
        return;
    }
    pp_habit_stats_t st;
    pp_habit_stats(&s_habits.data, s_habits.today, &st);
    char text[48];
    snprintf(text, sizeof(text), "%lu / %u", (unsigned long)st.week_count,
             (unsigned)s_habits.data.target_per_week);
    set_label(s_habits.stats[0][1], text);
    snprintf(text, sizeof(text), "%lu", (unsigned long)st.month_count);
    set_label(s_habits.stats[1][1], text);
    snprintf(text, sizeof(text), "%lu days", (unsigned long)st.longest_streak);
    set_label(s_habits.stats[2][1], text);
    snprintf(text, sizeof(text), "%lu", (unsigned long)st.total);
    set_label(s_habits.stats[3][1], text);
}

void pp_ui_set_habits_data(const pp_habit_t *habit, int32_t today, bool assumed) {
    s_habits.today = today;
    s_habits.assumed = assumed;
    s_habits.has_data = pp_habit_valid(habit);
    if (s_habits.has_data) s_habits.data = *habit;

    char iso[11];
    pp_days_to_date(today, iso);
    char text[64];
    snprintf(text, sizeof(text), "%s %s%s", PP_WEEKDAYS[pp_day_of_week(today) % 7u], iso,
             assumed ? "  (assumed)" : "");
    set_label(s_habits.date_line, text);
    set_label(s_habits.date_value, iso);
    set_label(s_habits.date_note, assumed
              ? "Date assumed after power loss.\nUP / DOWN: -1 / +1 day\nOK: confirm"
              : "UP / DOWN: -1 / +1 day\nOK: confirm\nhold OK: open setup");

    if (s_habits.has_data) {
        pp_habit_stats_t st;
        pp_habit_stats(&s_habits.data, today, &st);
        set_label(s_habits.name, s_habits.data.name);
        snprintf(text, sizeof(text), "%lu-day streak", (unsigned long)st.current_streak);
        set_label(s_habits.streak, text);
        snprintf(text, sizeof(text), "%lu total", (unsigned long)st.total);
        set_label(s_habits.total, text);
        snprintf(text, sizeof(text), "goal %u / week", (unsigned)s_habits.data.target_per_week);
        set_label(s_habits.week_goal, text);
        snprintf(text, sizeof(text), "Habit  %s", s_habits.data.name);
        set_label(s_habits.habit_line, text);
    } else {
        set_label(s_habits.name, PP_HABIT_DEFAULT_NAME);
        set_label(s_habits.streak, "");
        set_label(s_habits.total, "");
        set_label(s_habits.week_goal, "");
        set_label(s_habits.habit_line, "Habit  " PP_HABIT_DEFAULT_NAME);
    }
    build_month_labels();
    habits_fill_stats();
    habits_show_view();
}

void pp_ui_set_habits_status(const char *text) {
    set_label(s_habits.status, text);
}

static void build_habits(void) {
    lv_obj_t *page = s_page[PP_SCREEN_HABITS];

    s_habits.name = label(page, PP_HABIT_DEFAULT_NAME, &lv_font_montserrat_14, 0xE5E7EB, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_habits.name, 16, 4);
    lv_obj_set_width(s_habits.name, 150);
    s_habits.week_goal = label(page, "", &lv_font_montserrat_12, PP_COL_AMBER, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_habits.week_goal, 150, 6);
    lv_obj_set_width(s_habits.week_goal, 74);
    s_habits.date_line = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_habits.date_line, 16, 26);
    lv_obj_set_width(s_habits.date_line, 120);
    s_habits.status = label(page, "", &lv_font_montserrat_12, PP_COL_AMBER, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_habits.status, 100, 26);
    lv_obj_set_width(s_habits.status, 124);
    s_habits.streak = label(page, "", &lv_font_montserrat_20, PP_COL_ACCENT, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_habits.streak, 16, 46);
    lv_obj_set_width(s_habits.streak, 140);
    s_habits.total = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(s_habits.total, 150, 54);
    lv_obj_set_width(s_habits.total, 74);

    // Year view: two half-year blocks of 7x7 px cells.
    s_habits.year = box(page, 0, PP_GRID_TOP, 240, PP_GRID_H, PP_COL_BG, 0);
    lv_obj_set_style_bg_opa(s_habits.year, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(s_habits.year, heatmap_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_set_user_data(s_habits.year, NULL);
    box(s_habits.year, 84, PP_LEGEND_Y, 8, 8, PP_COL_DONE, 2);
    lv_obj_t *legend = label(s_habits.year, "done      today", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(legend, 96, PP_LEGEND_Y - 3);
    (void)legend;

    // Detail view: the last 12 weeks at reading size plus statistics.
    s_habits.detail = box(page, 0, PP_GRID_TOP, 240, PP_GRID_H, PP_COL_BG, 0);
    lv_obj_set_style_bg_opa(s_habits.detail, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(s_habits.detail, heatmap_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_set_user_data(s_habits.detail, (void *)1);
    lv_obj_add_flag(s_habits.detail, LV_OBJ_FLAG_HIDDEN);
    static const char *const weekday_hints[3] = { "M", "W", "F" };
    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_t *lab = label(s_habits.detail, weekday_hints[i], &lv_font_montserrat_12,
                              PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
        lv_obj_set_pos(lab, 16, PP_DETAIL_ORIGIN_Y + 2 + (int)(i * 2) * PP_DETAIL_PITCH);
    }
    lv_obj_t *detail_caption = label(s_habits.detail, "last 12 weeks", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(detail_caption, 0, PP_DETAIL_ORIGIN_Y + 7 * PP_DETAIL_PITCH + 8);
    lv_obj_set_width(detail_caption, 240);
    for (unsigned i = 0; i < 4; ++i) {
        const int row_y = PP_DETAIL_ORIGIN_Y + 7 * PP_DETAIL_PITCH + 34 + (int)(i / 2) * 34;
        const int col_x = (i % 2) * 108 + 16;
        s_habits.stats[i][0] = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_pos(s_habits.stats[i][0], col_x, row_y);
        lv_obj_set_width(s_habits.stats[i][0], 100);
        s_habits.stats[i][1] = label(page, "", &lv_font_montserrat_14, 0xE5E7EB, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_pos(s_habits.stats[i][1], col_x, row_y + 14);
        lv_obj_set_width(s_habits.stats[i][1], 100);
    }

    // Date view (also the placeholder before the first record exists).
    s_habits.date_card = box(page, 16, PP_GRID_TOP + 4, 208, 150, PP_COL_SURFACE, 16);
    s_habits.date_value = label(s_habits.date_card, "", &lv_font_montserrat_20, 0xE5E7EB, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_habits.date_value, 0, 14);
    lv_obj_set_width(s_habits.date_value, 208);
    s_habits.date_note = label(s_habits.date_card, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_habits.date_note, 14, 48);
    lv_obj_set_width(s_habits.date_note, 180);
    lv_label_set_long_mode(s_habits.date_note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(s_habits.date_note, 3, 0);
    s_habits.habit_line = label(s_habits.date_card, "", &lv_font_montserrat_12, PP_COL_AMBER, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_habits.habit_line, 8, 120);
    lv_obj_set_width(s_habits.habit_line, 192);

    pp_habit_t none;
    memset(&none, 0, sizeof(none));
    pp_ui_set_habits_data(&none, 0, true);
}

// ---------------------------------------------------------------------------
// Recorder page
// ---------------------------------------------------------------------------
static uint32_t orb_color(pp_session_state_t state) {
    switch (state) {
    case PP_SESSION_OFFLINE: return 0x2A3650;
    case PP_SESSION_CONNECTING:
    case PP_SESSION_HANDSHAKE: return PP_COL_SKY;
    case PP_SESSION_READY: return 0x3B82F6;
    case PP_SESSION_LISTENING: return PP_COL_ACCENT;
    case PP_SESSION_THINKING: return PP_COL_AMBER;
    case PP_SESSION_SPEAKING: return PP_COL_VIOLET;
    case PP_SESSION_ERROR: return PP_COL_DANGER;
    default: return 0x2A3650;
    }
}

void pp_ui_set_recorder_net(pp_net_state_t state, const char *ip, const char *gateway) {
    char text[64];
    switch (state) {
    case PP_NET_CONNECTED:
        snprintf(text, sizeof(text), "Wi-Fi %s", ip && ip[0] ? ip : "connected");
        break;
    case PP_NET_SETUP_AP:
        snprintf(text, sizeof(text), "Setup network %s", pp_net_setup_ssid());
        break;
    case PP_NET_CONNECTING:
        snprintf(text, sizeof(text), "Wi-Fi connecting...");
        break;
    case PP_NET_CONNECT_FAILED:
        snprintf(text, sizeof(text), "Wi-Fi failed - setup network");
        break;
    case PP_NET_DOWN:
    default:
        snprintf(text, sizeof(text), "Wi-Fi off");
        break;
    }
    set_label(s_rec.net_text, text);
    if (gateway && gateway[0]) {
        snprintf(text, sizeof(text), "%.40s", gateway);
    } else {
        snprintf(text, sizeof(text), "gateway not configured");
    }
    set_label(s_rec.gw_text, text);
}

void pp_ui_set_recorder_state(pp_session_state_t state, const char *detail) {
    s_rec.state = state;
    lv_obj_set_style_bg_color(s_rec.orb, col(orb_color(state)), 0);
    set_label(s_rec.orb_label, pp_session_state_name(state));
    lv_obj_set_style_text_color(s_rec.orb_label, col(state == PP_SESSION_OFFLINE ? PP_COL_MUTED : 0x0B1220), 0);
    if (!detail || !detail[0]) {
        switch (state) {
        case PP_SESSION_OFFLINE: detail = "OK  start a conversation"; break;
        case PP_SESSION_CONNECTING: detail = "opening gateway"; break;
        case PP_SESSION_HANDSHAKE: detail = "negotiating audio"; break;
        case PP_SESSION_READY: detail = "OK  talk   hold  end"; break;
        case PP_SESSION_LISTENING: detail = "listening - speak naturally"; break;
        case PP_SESSION_THINKING: detail = "thinking"; break;
        case PP_SESSION_SPEAKING: detail = "speaking - OK mutes"; break;
        case PP_SESSION_ERROR: detail = "OK  retry"; break;
        default: detail = ""; break;
        }
    }
    set_label(s_rec.detail, detail);
    if (state == PP_SESSION_OFFLINE) set_label(s_rec.timer, "");
}

void pp_ui_set_recorder_session_seconds(unsigned seconds) {
    if (s_rec.state == PP_SESSION_OFFLINE) return;
    char text[16];
    snprintf(text, sizeof(text), "%02u:%02u", seconds / 60u, seconds % 60u);
    set_label(s_rec.timer, text);
}

void pp_ui_set_recorder_level(uint16_t rms) {
    s_rec.level = rms;
    // Full scale for the meter is about -20 dBFS so speech reads clearly.
    uint32_t percent = (uint32_t)rms * 100u / 3300u;
    if (percent > 100) percent = 100;
    lv_obj_set_width(s_rec.level_bar, percent * 160u / 100u);
    lv_obj_set_style_bg_color(s_rec.level_bar, col(s_rec.state == PP_SESSION_LISTENING ? PP_COL_ACCENT : PP_COL_MUTED), 0);
}

static void build_recorder(void) {
    lv_obj_t *page = s_page[PP_SCREEN_RECORDER];

    s_rec.net_text = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_rec.net_text, 16, 8);
    lv_obj_set_width(s_rec.net_text, 208);
    s_rec.gw_text = label(page, "", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_rec.gw_text, 16, 26);
    lv_obj_set_width(s_rec.gw_text, 208);

    s_rec.orb = box(page, 62, 46, 116, 116, 0x2A3650, 58);
    lv_obj_set_style_border_width(s_rec.orb, 3, 0);
    lv_obj_set_style_border_color(s_rec.orb, col(0x22304A), 0);
    s_rec.orb_label = label(s_rec.orb, "Offline", &lv_font_montserrat_20, PP_COL_MUTED, LV_TEXT_ALIGN_CENTER);
    lv_obj_center(s_rec.orb_label);

    s_rec.detail = label(page, "", &lv_font_montserrat_14, 0xE5E7EB, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_rec.detail, 0, 192);
    lv_obj_set_width(s_rec.detail, 240);

    s_rec.timer = label(page, "", &lv_font_montserrat_14, PP_COL_ACCENT, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(s_rec.timer, 0, 168);
    lv_obj_set_width(s_rec.timer, 240);

    box(page, 40, 226, 160, 8, 0x22304A, 4);
    s_rec.level_bar = box(page, 40, 226, 1, 8, PP_COL_MUTED, 4);

    pp_ui_set_recorder_state(PP_SESSION_OFFLINE, NULL);
    pp_ui_set_recorder_net(PP_NET_DOWN, "0.0.0.0", NULL);
}

// ---------------------------------------------------------------------------
// Setup overlay
// ---------------------------------------------------------------------------
void pp_ui_set_setup_overlay(bool visible, const char *ap_ssid) {
    s_setup.visible = visible;
    if (visible) {
        lv_obj_remove_flag(s_setup.panel, LV_OBJ_FLAG_HIDDEN);
        set_label(s_setup.ap_name, ap_ssid && ap_ssid[0] ? ap_ssid : "LinPassport");
        lv_obj_move_foreground(s_setup.panel);
    } else {
        lv_obj_add_flag(s_setup.panel, LV_OBJ_FLAG_HIDDEN);
    }
}

static void build_setup_overlay(void) {
    s_setup.panel = box(s_root, 16, 56, 208, 200, PP_COL_SURFACE, 18);
    lv_obj_set_style_border_width(s_setup.panel, 2, 0);
    lv_obj_set_style_border_color(s_setup.panel, col(PP_COL_ACCENT), 0);
    lv_obj_t *title = label(s_setup.panel, "Set up Wi-Fi", &lv_font_montserrat_20, PP_COL_ACCENT, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(title, 14, 14);
    lv_obj_t *l1 = label(s_setup.panel, "Join this network on your phone:", &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(l1, 14, 48);
    lv_obj_set_width(l1, 180);
    s_setup.ap_name = label(s_setup.panel, "LinPassport", &lv_font_montserrat_14, 0xE5E7EB, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(s_setup.ap_name, 14, 66);
    lv_obj_t *l2 = label(s_setup.panel, "Then open http://192.168.4.1 and enter your Wi-Fi, "
                                        "the recorder gateway and your habit name.",
                         &lv_font_montserrat_12, PP_COL_MUTED, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(l2, 14, 92);
    lv_obj_set_width(l2, 180);
    lv_label_set_long_mode(l2, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(l2, 3, 0);
    lv_obj_add_flag(s_setup.panel, LV_OBJ_FLAG_HIDDEN);
}

// ---------------------------------------------------------------------------
// Public lifecycle
// ---------------------------------------------------------------------------
void pp_ui_create(void) {
    build_chrome();
    for (unsigned i = 0; i < PP_SCREEN_COUNT; ++i) {
        s_page[i] = box(s_content, 0, 0, 240, PP_CONTENT_H, PP_COL_BG, 0);
    }
    build_badge();
    build_habits();
    build_recorder();
    build_setup_overlay();
    pp_ui_set_page(PP_SCREEN_BADGE);
}

void pp_ui_set_page(pp_screen_t screen) {
    if ((unsigned)screen >= PP_SCREEN_COUNT) return;
    s_current = screen;
    for (unsigned i = 0; i < PP_SCREEN_COUNT; ++i) {
        if (i == (unsigned)screen) lv_obj_remove_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
    }
    refresh_title();
}

void pp_ui_update_battery(int soc) {
    const bool available = soc >= 0 && soc <= 100;
    if (!available) {
        lv_obj_add_flag(s_batt_body, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_batt_text, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(s_batt_fill, 0);
        return;
    }
    lv_obj_remove_flag(s_batt_body, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_batt_text, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(s_batt_fill, 1 + (uint32_t)soc * 11u / 100u);
    lv_obj_set_style_bg_color(s_batt_fill, col(soc < 20 ? PP_COL_DANGER : soc < 50 ? PP_COL_AMBER : PP_COL_ACCENT), 0);
    char text[8];
    snprintf(text, sizeof(text), "%d%%", soc);
    set_label(s_batt_text, text);
}
