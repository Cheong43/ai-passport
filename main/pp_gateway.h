// main/pp_gateway.h
// WebSocket client for the local AI gateway (/passport). Text events are
// parsed into (action, success) and handed to the owner; binary downlink is a
// continuous PCM16 stream forwarded to the playback path. Uplink frames are
// exactly 640 bytes (20 ms at 16 kHz) as the gateway requires.
#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PP_GATEWAY_CONNECTED = 0,
    PP_GATEWAY_DISCONNECTED,
    PP_GATEWAY_EVENT,      // a JSON event: action + success
} pp_gateway_event_t;

// Both callbacks run in the WebSocket client task: copy what is needed and
// return. Never block, touch LVGL or play audio inside them.
typedef void (*pp_gateway_event_cb_t)(pp_gateway_event_t type, const char *action,
                                      bool success, void *user);
typedef void (*pp_gateway_pcm_cb_t)(const uint8_t *pcm, size_t bytes, void *user);

esp_err_t pp_gateway_init(pp_gateway_event_cb_t on_event, pp_gateway_pcm_cb_t on_pcm,
                          void *user);
esp_err_t pp_gateway_open(const char *url);
esp_err_t pp_gateway_close(void);
bool pp_gateway_connected(void);

// Sends one 640-byte frame; returns 0 when queued, -1 when the socket is
// down or the frame has the wrong size. Never blocks on the network.
int pp_gateway_send_pcm(const uint8_t *frame, size_t bytes);

esp_err_t pp_gateway_send_mic_state(bool enabled);
esp_err_t pp_gateway_send_session_close(void);

#ifdef __cplusplus
}
#endif
