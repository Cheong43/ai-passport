// main/pp_ui.h
// Screens for the personal passport: badge, habit check-ins (local
// heatmap), AI recorder and the first-run setup overlay. The pages share
// a status bar and a page indicator; every function must be called with the
// LVGL lock held (or from the LVGL task).
#pragma once

#include "lvgl.h"
#include "pp_habit.h"
#include "pp_netcfg.h"
#include "pp_net.h"
#include "pp_nav.h"
#include "pp_profile.h"
#include "pp_session.h"

#ifdef __cplusplus
extern "C" {
#endif

void pp_ui_create(void);

void pp_ui_set_page(pp_screen_t screen);
void pp_ui_set_badge_view(pp_view_t view);
void pp_ui_set_badge_profile(const pp_profile_t *profile);

// Habits page: check-in heatmap and statistics for `habit` on `today` (days
// since 1970-01-01, local). An invalid record shows the date view only.
void pp_ui_set_habits_view(pp_view_t view);
void pp_ui_set_habits_data(const pp_habit_t *habit, int32_t today, bool assumed);
void pp_ui_set_habits_status(const char *text);

void pp_ui_set_recorder_net(pp_net_state_t state, const char *ip, const char *gateway);
void pp_ui_set_recorder_state(pp_session_state_t state, const char *detail);
void pp_ui_set_recorder_session_seconds(unsigned seconds);
void pp_ui_set_recorder_level(uint16_t rms);

void pp_ui_set_setup_overlay(bool visible, const char *ap_ssid);
void pp_ui_update_battery(int soc);

#ifdef __cplusplus
}
#endif
