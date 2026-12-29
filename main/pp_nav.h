// main/pp_nav.h
// Screen and view navigation for the personal passport application.
// Pure C (no ESP-IDF or LVGL) so the host tests can drive it directly.
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PP_SCREEN_BADGE = 0,   // Work badge: identity card and QR code
    PP_SCREEN_HABITS,      // Habit recorder: GitHub contribution heatmap
    PP_SCREEN_RECORDER,    // AI recorder: microphone to local gateway
    PP_SCREEN_COUNT,
} pp_screen_t;

// Each screen keeps its own sub-view index so returning to a screen restores
// the view the owner left. Screens interpret the index themselves.
typedef enum {
    PP_VIEW_0 = 0,
    PP_VIEW_1,
    PP_VIEW_2,
    PP_VIEW_COUNT,
} pp_view_t;

typedef enum {
    PP_NAV_INPUT_NONE = 0,
    PP_NAV_INPUT_UP_CLICK,
    PP_NAV_INPUT_DOWN_CLICK,
    PP_NAV_INPUT_OK_CLICK,
    PP_NAV_INPUT_OK_LONG,
    PP_NAV_INPUT_OTHER,   // press/release/double events that carry no intent
} pp_nav_input_t;

typedef struct {
    pp_screen_t screen;
    pp_view_t view[PP_SCREEN_COUNT];
} pp_nav_t;

typedef struct {
    bool screen_changed;  // the active screen changed; rebuild or switch pages
    bool view_changed;    // the active screen's view index changed; redraw it
    bool primary;         // OK click: run the screen's primary action
    bool secondary;       // OK long press: run the screen's secondary action
} pp_nav_result_t;

void pp_nav_init(pp_nav_t *nav);
pp_nav_result_t pp_nav_handle(pp_nav_t *nav, pp_nav_input_t input);
pp_view_t pp_nav_next_view(pp_view_t view);

#ifdef __cplusplus
}
#endif
