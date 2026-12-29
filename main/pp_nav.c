// main/pp_nav.c
// Navigation rules shared by every screen:
//   UP click    previous screen (wraps)
//   DOWN click  next screen (wraps)
//   OK click    the active screen's primary action
//   OK long     the active screen's secondary action; on screens that own
//               several views this cycles to the next view
#include "pp_nav.h"

#include <string.h>

// OK long press cycles the sub-view on screens that have more than one view.
static bool ok_long_cycles_view(pp_screen_t screen) {
    return screen == PP_SCREEN_HABITS || screen == PP_SCREEN_BADGE;
}

void pp_nav_init(pp_nav_t *nav) {
    if (!nav) return;
    memset(nav, 0, sizeof(*nav));
    nav->screen = PP_SCREEN_BADGE;
}

pp_view_t pp_nav_next_view(pp_view_t view) {
    return (pp_view_t)(((unsigned)view + 1u) % (unsigned)PP_VIEW_COUNT);
}

pp_nav_result_t pp_nav_handle(pp_nav_t *nav, pp_nav_input_t input) {
    pp_nav_result_t result = { false, false, false, false };
    if (!nav) return result;

    switch (input) {
    case PP_NAV_INPUT_UP_CLICK:
        nav->screen = (pp_screen_t)((nav->screen + (unsigned)PP_SCREEN_COUNT - 1u)
                                    % (unsigned)PP_SCREEN_COUNT);
        result.screen_changed = true;
        break;
    case PP_NAV_INPUT_DOWN_CLICK:
        nav->screen = (pp_screen_t)((nav->screen + 1u) % (unsigned)PP_SCREEN_COUNT);
        result.screen_changed = true;
        break;
    case PP_NAV_INPUT_OK_CLICK:
        result.primary = true;
        break;
    case PP_NAV_INPUT_OK_LONG:
        if (ok_long_cycles_view(nav->screen)) {
            nav->view[nav->screen] = pp_nav_next_view(nav->view[nav->screen]);
            result.view_changed = true;
        } else {
            result.secondary = true;
        }
        break;
    case PP_NAV_INPUT_NONE:
    case PP_NAV_INPUT_OTHER:
    default:
        break;
    }
    return result;
}
