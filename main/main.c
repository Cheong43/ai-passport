// main/main.c — Lin Passport: the owner's personal AI Passport application.
//
// Three pages share the screen: a work badge, a habit check-in heatmap and an
// AI recorder that streams microphone audio to the local gateway. This file is
// the lifecycle owner: it starts the BSP, runs the application task that owns
// navigation, the date clock, the habit record, the recorder session state
// machine and all LVGL updates, and routes events from the button, Wi-Fi,
// WebSocket and SNTP into that task through one queue.
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "pp_audio.h"
#include "pp_clock.h"
#include "pp_gateway.h"
#include "pp_habit.h"
#include "pp_nav.h"
#include "pp_net.h"
#include "pp_pcm.h"
#include "pp_profile.h"
#include "pp_session.h"
#include "pp_store.h"
#include "pp_ui.h"
#include <string.h>
#include <time.h>

static const char *TAG = "lin_passport";

#ifndef PP_SELFTEST
#define PP_SELFTEST 0
#endif

#define APP_QUEUE_DEPTH 16
#define APP_TASK_STACK 6144
#define APP_TASK_PRIORITY 4
#define SESSION_END_TIMEOUT_US (3 * 1000 * 1000)
#define SESSION_TICK_MS 100
#define BATTERY_PERIOD_S 10
#define HABIT_WEEKS 53

typedef enum {
    MSG_KEY = 1,
    MSG_NET_STATE,
    MSG_GATEWAY,
    MSG_TICK,
} msg_type_t;

typedef struct {
    msg_type_t type;
    int a;
    int b;
    bool flag;
    char action[32];
} app_msg_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_app_task;
static esp_timer_handle_t s_tick_timer;
static volatile bool s_ready;

static pp_nav_t s_nav;
static pp_session_t s_session;
static pp_profile_t s_profile;
static pp_habit_t s_habit;
static pp_clock_t s_clock;
static pp_netcfg_t s_netcfg;
static pp_net_state_t s_net_state = PP_NET_DOWN;
static int32_t s_today;
static int64_t s_session_started_us;
static int64_t s_end_requested_us;
static bool s_setup_overlay_visible;
static bool s_sntp_started;

// ---------------------------------------------------------------------------
// Producers: these run in foreign tasks and only enqueue.
// ---------------------------------------------------------------------------
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user) {
    (void)user;
    if (!s_ready || !s_queue) return;
    app_msg_t msg = { .type = MSG_KEY, .a = (int)btn, .b = (int)ev };
    (void)xQueueSend(s_queue, &msg, 0);
}

static void on_net_state(pp_net_state_t state, void *user) {
    (void)user;
    if (!s_ready || !s_queue) return;
    app_msg_t msg = { .type = MSG_NET_STATE, .a = (int)state };
    (void)xQueueSend(s_queue, &msg, 0);
}

static void on_gateway_event(pp_gateway_event_t type, const char *action, bool success,
                             void *user) {
    (void)user;
    if (!s_ready || !s_queue) return;
    app_msg_t msg = { .type = MSG_GATEWAY, .a = (int)type, .flag = success };
    if (action && type == PP_GATEWAY_EVENT) {
        snprintf(msg.action, sizeof(msg.action), "%.31s", action);
    }
    (void)xQueueSend(s_queue, &msg, 0);
}

static void on_gateway_pcm(const uint8_t *pcm, size_t bytes, void *user) {
    (void)user;
    pp_audio_receive(pcm, bytes);
}

static void on_tick(void *arg) {
    (void)arg;
    if (!s_ready || !s_queue) return;
    app_msg_t msg = { .type = MSG_TICK };
    (void)xQueueSend(s_queue, &msg, 0);
}

// ---------------------------------------------------------------------------
// Date clock and habit record
// ---------------------------------------------------------------------------
static int64_t now_unix(void) {
    return (int64_t)time(NULL);
}

// Build date ("Dec 29 2026" from __DATE__) is the first-boot default date.
static int32_t build_date_day(void) {
    static const char *months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    const char *d = __DATE__;   // "Mmm dd yyyy"
    int month = 0;
    for (int i = 0; i < 12; ++i) {
        if (strncmp(d, months[i], 3) == 0) month = i + 1;
    }
    int day = (d[4] == ' ' ? 0 : d[4] - '0') * 10 + (d[5] - '0');
    int year = (d[7] - '0') * 1000 + (d[8] - '0') * 100 + (d[9] - '0') * 10 + (d[10] - '0');
    char iso[11];
    snprintf(iso, sizeof(iso), "%04d-%02d-%02d", year, month, day);
    int32_t days = 0;
    return pp_date_to_days(iso, &days) ? days : 0;
}

static void habit_apply_settings(void) {
    bool changed = false;
    const char *wanted = s_netcfg.habit[0] ? s_netcfg.habit : PP_HABIT_DEFAULT_NAME;
    if (strcmp(s_habit.name, wanted) != 0) {
        snprintf(s_habit.name, sizeof(s_habit.name), "%s", wanted);
        changed = true;
    }
    const uint8_t target = s_netcfg.target_per_week ? s_netcfg.target_per_week : PP_HABIT_DEFAULT_TARGET;
    if (s_habit.target_per_week != target) {
        s_habit.target_per_week = target;
        changed = true;
    }
    if (changed) {
        esp_err_t err = pp_store_habit_save(&s_habit);
        if (err != ESP_OK) ESP_LOGW(TAG, "Habit settings not stored: %s", esp_err_to_name(err));
    }
}

// Loads (or creates) the record, moves its window to today and applies the
// configured name/goal. Returns true when the record changed on storage.
static bool habit_prepare(void) {
    pp_store_habit_load(&s_habit);
    if (!pp_habit_valid(&s_habit)) {
        pp_habit_init(&s_habit, s_netcfg.habit, s_netcfg.target_per_week, s_today, HABIT_WEEKS);
        ESP_LOGI(TAG, "Habit record created: \"%s\" goal %u/week",
                 s_habit.name, (unsigned)s_habit.target_per_week);
        return pp_store_habit_save(&s_habit) == ESP_OK;
    }
    const unsigned shifted = pp_habit_roll(&s_habit, s_today);
    habit_apply_settings();
    if (shifted == 0) return false;
    ESP_LOGI(TAG, "Habit window moved %u day(s) forward", shifted);
    return pp_store_habit_save(&s_habit) == ESP_OK;
}

static void habit_log_state(const char *why) {
    if (!pp_habit_valid(&s_habit)) return;
    pp_habit_stats_t st;
    pp_habit_stats(&s_habit, s_today, &st);
    char iso[11];
    pp_days_to_date(s_today, iso);
    ESP_LOGI(TAG, "Habit \"%s\" %s: today %s done=%d streak=%lu longest=%lu total=%lu",
             s_habit.name, why, iso, st.today_done ? 1 : 0,
             (unsigned long)st.current_streak, (unsigned long)st.longest_streak,
             (unsigned long)st.total);
}

static void clock_save(void) {
    esp_err_t err = pp_store_clock_save(&s_clock);
    if (err != ESP_OK) ESP_LOGW(TAG, "Clock not stored: %s", esp_err_to_name(err));
}

// Re-anchors the clock when network time arrives, so the date follows real
// time from then on (across midnight and software resets until power is lost).
static void sntp_start(void) {
    if (s_sntp_started) return;
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "ntp.aliyun.com");
    esp_sntp_init();
    s_sntp_started = true;
    ESP_LOGI(TAG, "Network time requested");
}

static void ui_refresh_habits(void) {
    pp_ui_set_habits_data(&s_habit, s_today, s_clock.assumed);
}

// Handles day changes (midnight, network time arriving). Returns true when
// the displayed date changed.
static bool clock_tick(void) {
    const int64_t now = now_unix();
    int32_t today = pp_clock_today(&s_clock, now);
    if (!s_clock.real_time && now >= PP_CLOCK_REAL_TIME_MIN) {
        pp_clock_sync(&s_clock, now);
        today = pp_clock_today(&s_clock, now);
        s_today = today;
        ESP_LOGI(TAG, "Network time accepted");
        habit_prepare();
        clock_save();
        return true;
    }
    if (today == s_today) return false;
    s_today = today;
    pp_clock_touch(&s_clock, today);
    clock_save();
    habit_prepare();
    return true;
}

static void clock_boot(void) {
    const int64_t now = now_unix();
    pp_store_clock_load(&s_clock);
    if (!s_clock.valid) pp_clock_first_boot(&s_clock, build_date_day(), now);
    s_today = pp_clock_boot(&s_clock, now);
    pp_clock_touch(&s_clock, s_today);
    clock_save();
    char iso[11];
    pp_days_to_date(s_today, iso);
    ESP_LOGI(TAG, "Clock: today %s%s", iso, s_clock.assumed ? " (assumed)" : "");
}

#if PP_SELFTEST
// Builds with PP_SELFTEST=1 check today in on the first boot and verify on the
// next that the record came back from NVS, then undo the check-in so the
// owner's history stays clean.
static void habit_selftest(void) {
    if (!pp_habit_valid(&s_habit)) {
        ESP_LOGE("selftest", "no habit record");
        return;
    }
    pp_habit_stats_t st;
    pp_habit_stats(&s_habit, s_today, &st);
    if (!st.today_done) {
        (void)pp_habit_toggle(&s_habit, s_today);
        const esp_err_t err = pp_store_habit_save(&s_habit);
        ESP_LOGI("selftest", "STEP 1: checked in %ld, stored (%s); reset the device to verify",
                 (long)s_today, esp_err_to_name(err));
    } else {
        ESP_LOGI("selftest", "STEP 2: check-in for %ld persisted across reset: total=%lu streak=%lu",
                 (long)s_today, (unsigned long)st.total, (unsigned long)st.current_streak);
        (void)pp_habit_toggle(&s_habit, s_today);
        const esp_err_t err = pp_store_habit_save(&s_habit);
        ESP_LOGI("selftest", "STEP 2: undone again and stored (%s)", esp_err_to_name(err));
    }
}
#endif

// ---------------------------------------------------------------------------
// Session effects
// ---------------------------------------------------------------------------
static void apply_effects(unsigned effects) {
    if (effects & PP_EFFECT_MIC_ON) {
        pp_audio_set_mic(true);
        (void)pp_gateway_send_mic_state(true);
    }
    if (effects & PP_EFFECT_MIC_OFF) {
        pp_audio_set_mic(false);
        (void)pp_gateway_send_mic_state(false);
    }
    if (effects & PP_EFFECT_FLUSH_PLAYBACK) {
        pp_audio_set_accept(false, true);
    }
    if (effects & PP_EFFECT_SEND_CLOSE) {
        (void)pp_gateway_send_session_close();
        s_end_requested_us = esp_timer_get_time();
    }
    if (effects & PP_EFFECT_DISCONNECT) {
        pp_gateway_close();
        pp_audio_set_accept(false, true);
    }
    if (effects & PP_EFFECT_RETRY_CONNECT) {
        s_session_started_us = esp_timer_get_time();
        pp_audio_set_mic(false);
        if (pp_gateway_open(s_netcfg.gateway) != ESP_OK) {
            pp_session_handle(&s_session, PP_SESSION_TRANSPORT_DISCONNECTED, NULL, false);
        }
    }
    pp_audio_set_accept(s_session.accept_audio, false);
}

static void session_handle(pp_session_event_t event, const char *action, bool success) {
    pp_session_handle(&s_session, event, action, success);
    apply_effects(s_session.effects);
}

static void session_refresh_ui(const char *detail) {
    pp_ui_set_recorder_state(s_session.state, detail);
}

// ---------------------------------------------------------------------------
// Page actions
// ---------------------------------------------------------------------------
static void badge_action(bool primary) {
    pp_view_t view = s_nav.view[PP_SCREEN_BADGE];
    if (primary) {
        view = view == PP_VIEW_1 ? PP_VIEW_0 : PP_VIEW_1;
    } else {
        view = pp_nav_next_view(view);
    }
    s_nav.view[PP_SCREEN_BADGE] = view;
    pp_ui_set_badge_view(view);
}

static bool habits_adjust_date(int delta_days) {
    const int64_t now = now_unix();
    pp_clock_adjust(&s_clock, delta_days, now);
    s_today = pp_clock_today(&s_clock, now);
    pp_clock_touch(&s_clock, s_today);
    clock_save();
    (void)habit_prepare();
    ui_refresh_habits();
    char iso[11];
    pp_days_to_date(s_today, iso);
    ESP_LOGI(TAG, "Date adjusted by %+d: now %s", delta_days, iso);
    return true;
}

static void habits_primary(void) {
    if (s_nav.view[PP_SCREEN_HABITS] == PP_VIEW_2) {
        pp_clock_confirm(&s_clock, s_today, now_unix());
        clock_save();
        ui_refresh_habits();
        pp_ui_set_habits_status("Date confirmed");
        ESP_LOGI(TAG, "Date confirmed by the owner");
        return;
    }
    if (!pp_habit_toggle(&s_habit, s_today)) {
        pp_ui_set_habits_status("Out of range");
        return;
    }
    const esp_err_t err = pp_store_habit_save(&s_habit);
    ui_refresh_habits();
    pp_ui_set_habits_status(pp_habit_is_done(&s_habit, s_today) ? "Checked in" : "Removed");
    habit_log_state(err == ESP_OK ? "updated" : "NOT stored");
}

static void habits_secondary(void) {
    if (s_nav.view[PP_SCREEN_HABITS] == PP_VIEW_2) {
        // Date view: holding OK opens or closes the setup network so the
        // habit name, goal, Wi-Fi and gateway can be changed.
        if (pp_net_setup_open()) {
            pp_net_close_setup();
        } else {
            (void)pp_net_open_setup();
        }
        return;
    }
    s_nav.view[PP_SCREEN_HABITS] = pp_nav_next_view(s_nav.view[PP_SCREEN_HABITS]);
    pp_ui_set_habits_view(s_nav.view[PP_SCREEN_HABITS]);
}

static void recorder_action(bool primary) {
    if (!pp_netcfg_valid(&s_netcfg) || !s_netcfg.gateway[0]) {
        session_refresh_ui("gateway not configured - open the setup page");
        return;
    }
    if (s_net_state != PP_NET_CONNECTED) {
        session_refresh_ui("Wi-Fi not connected");
        return;
    }
    if (primary) {
        session_handle(PP_SESSION_USER_TOGGLE_MIC, NULL, false);
    } else {
        session_handle(PP_SESSION_USER_END, NULL, false);
    }
    session_refresh_ui(NULL);
}

// ---------------------------------------------------------------------------
// Consumers (application task)
// ---------------------------------------------------------------------------
static void handle_key(const app_msg_t *msg) {
    const bsp_btn_t btn = (bsp_btn_t)msg->a;
    const bsp_btn_ev_t ev = (bsp_btn_ev_t)msg->b;
    pp_nav_input_t input = PP_NAV_INPUT_OTHER;
    if (ev == BSP_BTN_CLICK) {
        if (btn == BSP_BTN_UP) input = PP_NAV_INPUT_UP_CLICK;
        else if (btn == BSP_BTN_DOWN) input = PP_NAV_INPUT_DOWN_CLICK;
        else if (btn == BSP_BTN_OK) input = PP_NAV_INPUT_OK_CLICK;
    } else if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        input = PP_NAV_INPUT_OK_LONG;
    }
    // On the date view, UP/DOWN nudge the date instead of switching pages.
    const bool date_view = s_nav.screen == PP_SCREEN_HABITS &&
                           s_nav.view[PP_SCREEN_HABITS] == PP_VIEW_2;
    if (date_view && ev == BSP_BTN_CLICK && (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN)) {
        habits_adjust_date(btn == BSP_BTN_UP ? -1 : 1);
        return;
    }
    const pp_nav_result_t result = pp_nav_handle(&s_nav, input);

    if (bsp_lvgl_lock(250)) {
        if (result.screen_changed) {
            pp_ui_set_page(s_nav.screen);
            if (s_nav.screen == PP_SCREEN_HABITS) pp_ui_set_habits_view(s_nav.view[PP_SCREEN_HABITS]);
            if (s_nav.screen == PP_SCREEN_BADGE) pp_ui_set_badge_view(s_nav.view[PP_SCREEN_BADGE]);
        }
        if (result.view_changed && s_nav.screen == PP_SCREEN_HABITS) {
            pp_ui_set_habits_view(s_nav.view[PP_SCREEN_HABITS]);
        }
        bsp_lvgl_unlock();
    }

    if (result.primary) {
        switch (s_nav.screen) {
        case PP_SCREEN_BADGE: badge_action(true); break;
        case PP_SCREEN_HABITS: habits_primary(); break;
        case PP_SCREEN_RECORDER: recorder_action(true); break;
        default: break;
        }
    } else if (result.secondary) {
        switch (s_nav.screen) {
        case PP_SCREEN_BADGE: badge_action(false); break;
        case PP_SCREEN_HABITS: habits_secondary(); break;
        case PP_SCREEN_RECORDER: recorder_action(false); break;
        default: break;
        }
    }
}

static void handle_net_state(const app_msg_t *msg) {
    const pp_net_state_t previous = s_net_state;
    s_net_state = (pp_net_state_t)msg->a;
    if (s_net_state == PP_NET_CONNECTED && previous != PP_NET_CONNECTED) {
        sntp_start();
        // The setup page may have changed the habit name or goal.
        if (pp_store_netcfg_load(&s_netcfg) == ESP_OK) {
            (void)habit_prepare();
        }
    }
    if (bsp_lvgl_lock(250)) {
        pp_ui_set_recorder_net(s_net_state, pp_net_ip(), s_netcfg.gateway);
        const bool show = s_net_state == PP_NET_SETUP_AP;
        if (show != s_setup_overlay_visible) {
            s_setup_overlay_visible = show;
            pp_ui_set_setup_overlay(show, pp_net_setup_ssid());
        }
        if (s_net_state != PP_NET_SETUP_AP) ui_refresh_habits();
        bsp_lvgl_unlock();
    }
}

static void handle_gateway(const app_msg_t *msg) {
    switch ((pp_gateway_event_t)msg->a) {
    case PP_GATEWAY_CONNECTED:
        session_handle(PP_SESSION_TRANSPORT_CONNECTED, NULL, true);
        break;
    case PP_GATEWAY_DISCONNECTED:
        session_handle(PP_SESSION_TRANSPORT_DISCONNECTED, NULL, false);
        break;
    case PP_GATEWAY_EVENT:
        session_handle(PP_SESSION_GATEWAY_EVENT, msg->action, msg->flag);
        break;
    }
    session_refresh_ui(NULL);
}

static void handle_tick(void) {
    const int64_t now = esp_timer_get_time();
    if (s_session.state == PP_SESSION_SPEAKING && pp_audio_drained()) {
        session_handle(PP_SESSION_PLAYBACK_DRAINED, NULL, true);
    }
    if (s_session.end_requested && now - s_end_requested_us > SESSION_END_TIMEOUT_US) {
        ESP_LOGW(TAG, "Gateway did not confirm session.close; closing the socket");
        session_handle(PP_SESSION_TRANSPORT_DISCONNECTED, NULL, false);
        pp_gateway_close();
        pp_audio_set_accept(false, true);
    }
    if (clock_tick() && bsp_lvgl_lock(100)) {
        ui_refresh_habits();
        bsp_lvgl_unlock();
    }
    static unsigned battery_countdown = BATTERY_PERIOD_S;
    if (s_nav.screen == PP_SCREEN_RECORDER) {
        unsigned seconds = 0;
        if (s_session.state != PP_SESSION_OFFLINE && s_session_started_us > 0) {
            seconds = (unsigned)((now - s_session_started_us) / 1000000);
        }
        if (bsp_lvgl_lock(100)) {
            pp_ui_set_recorder_session_seconds(seconds);
            pp_ui_set_recorder_level(pp_audio_level());
            bsp_lvgl_unlock();
        }
    }
    if (--battery_countdown == 0) {
        battery_countdown = BATTERY_PERIOD_S * (1000 / SESSION_TICK_MS);
        if (bsp_lvgl_lock(100)) {
            pp_ui_update_battery(bsp_battery_soc());
            bsp_lvgl_unlock();
        }
    }
}

static void app_task(void *arg) {
    (void)arg;
    app_msg_t msg;
    for (;;) {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) continue;
        switch (msg.type) {
        case MSG_KEY: handle_key(&msg); break;
        case MSG_NET_STATE: handle_net_state(&msg); break;
        case MSG_GATEWAY: handle_gateway(&msg); break;
        case MSG_TICK: handle_tick(); break;
        default: break;
        }
    }
}

// ---------------------------------------------------------------------------
// Start-up
// ---------------------------------------------------------------------------
void app_main(void) {
    ESP_LOGI(TAG, "Lin Passport starting");
    bsp_i2c_init();

    esp_err_t err = bsp_display_init();
    if (err != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "Display/LVGL initialization failed: %s", esp_err_to_name(err));
        return;
    }
    bsp_display_backlight(100);

    err = pp_store_open();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS unavailable (%s); settings will not persist", esp_err_to_name(err));
    }
    pp_store_profile_load(&s_profile);
    pp_store_netcfg_load(&s_netcfg);
    clock_boot();
    (void)habit_prepare();
    habit_log_state("loaded");

    s_queue = xQueueCreate(APP_QUEUE_DEPTH, sizeof(app_msg_t));
    if (!s_queue || xTaskCreate(app_task, "pp_app", APP_TASK_STACK, NULL, APP_TASK_PRIORITY,
                                &s_app_task) != pdPASS) {
        ESP_LOGE(TAG, "Application task could not start");
        return;
    }

    err = bsp_button_init(on_key, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Buttons unavailable: %s", esp_err_to_name(err));
    }

    pp_session_init(&s_session);
    pp_nav_init(&s_nav);

    if (bsp_lvgl_lock(1500)) {
        pp_ui_create();
        pp_ui_set_badge_profile(&s_profile);
        ui_refresh_habits();
        pp_ui_update_battery(bsp_battery_soc());
        pp_ui_set_recorder_net(PP_NET_DOWN, "0.0.0.0", s_netcfg.gateway);
        bsp_lvgl_unlock();
    } else {
        ESP_LOGE(TAG, "LVGL lock timeout; UI not created");
        return;
    }

    // Slow peripherals (codec, battery profile check) come after the first
    // frame so the screen is not blank while they settle.
    err = bsp_audio_init();
    if (err == ESP_OK) err = bsp_audio_set_format(PP_PCM_SAMPLE_RATE, 16, 1);
    if (err == ESP_OK) {
        bsp_audio_set_volume(80);
        err = pp_audio_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Audio unavailable: %s", esp_err_to_name(err));
    }
    if (bsp_battery_init() != ESP_OK) {
        ESP_LOGW(TAG, "Battery gauge unavailable; the indicator stays hidden");
    }

#if PP_SELFTEST
    habit_selftest();
#endif

    // Events are accepted before the radio starts so the first network state
    // change (usually the setup access point) reaches the UI.
    s_ready = true;
    err = pp_gateway_init(on_gateway_event, on_gateway_pcm, NULL);
    if (err != ESP_OK) ESP_LOGE(TAG, "Gateway client init failed: %s", esp_err_to_name(err));
    err = pp_net_init(on_net_state, NULL);
    if (err == ESP_OK) err = pp_net_start(pp_netcfg_valid(&s_netcfg) ? &s_netcfg : NULL);
    if (err != ESP_OK) ESP_LOGE(TAG, "Network start failed: %s", esp_err_to_name(err));

    const esp_timer_create_args_t tick_args = { .callback = on_tick, .name = "pp_tick" };
    if (esp_timer_create(&tick_args, &s_tick_timer) == ESP_OK) {
        esp_timer_start_periodic(s_tick_timer, SESSION_TICK_MS * 1000);
    }

    ESP_LOGI(TAG, "Ready: profile=%s habit=%s network=%s", s_profile.handle,
             pp_habit_valid(&s_habit) ? s_habit.name : "none",
             pp_netcfg_valid(&s_netcfg) ? "configured" : "setup required");
    ESP_LOGI(TAG, "heap free=%u largest=%u", (unsigned)esp_get_free_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}
