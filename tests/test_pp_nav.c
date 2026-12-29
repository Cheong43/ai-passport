// tests/test_pp_nav.c — host test for the personal passport navigation rules.
#include "pp_nav.h"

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
    pp_nav_t nav;
    pp_nav_result_t r;

    // UP/DOWN walk the three screens in both directions and wrap.
    pp_nav_init(&nav);
    CHECK(nav.screen == PP_SCREEN_BADGE);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_DOWN_CLICK);
    CHECK(r.screen_changed && nav.screen == PP_SCREEN_HABITS);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_DOWN_CLICK);
    CHECK(r.screen_changed && nav.screen == PP_SCREEN_RECORDER);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_DOWN_CLICK);
    CHECK(r.screen_changed && nav.screen == PP_SCREEN_BADGE);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_UP_CLICK);
    CHECK(r.screen_changed && nav.screen == PP_SCREEN_RECORDER);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_UP_CLICK);
    CHECK(r.screen_changed && nav.screen == PP_SCREEN_HABITS);

    // OK click and long press never change the screen; long press cycles the
    // sub-view on screens that own several views and is a secondary action
    // elsewhere.
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_CLICK);
    CHECK(!r.screen_changed && !r.view_changed && r.primary && !r.secondary);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);
    CHECK(!r.screen_changed && r.view_changed && !r.primary);
    CHECK(nav.view[PP_SCREEN_HABITS] == PP_VIEW_1);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);
    CHECK(nav.view[PP_SCREEN_HABITS] == PP_VIEW_2);
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);
    CHECK(nav.view[PP_SCREEN_HABITS] == PP_VIEW_0);

    nav.screen = PP_SCREEN_RECORDER;
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);
    CHECK(!r.view_changed && r.secondary);
    nav.screen = PP_SCREEN_BADGE;
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);
    CHECK(r.view_changed && nav.view[PP_SCREEN_BADGE] == PP_VIEW_1);

    // Raw press/release/double events carry no navigation intent.
    r = pp_nav_handle(&nav, PP_NAV_INPUT_OTHER);
    CHECK(!r.screen_changed && !r.view_changed && !r.primary && !r.secondary);

    // Views are remembered per screen while screens are switched.
    nav.screen = PP_SCREEN_HABITS;
    (void)pp_nav_handle(&nav, PP_NAV_INPUT_OK_LONG);   // habits -> view 1
    (void)pp_nav_handle(&nav, PP_NAV_INPUT_DOWN_CLICK);
    (void)pp_nav_handle(&nav, PP_NAV_INPUT_UP_CLICK);
    CHECK(nav.screen == PP_SCREEN_HABITS && nav.view[PP_SCREEN_HABITS] == PP_VIEW_1);

    if (failures) {
        printf("test_pp_nav: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_nav: PASS\n");
    return 0;
}
