// main/pp_gateway.c
#include "pp_gateway.h"

#include "cJSON.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pp_pcm.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "pp_gateway";

#define PP_GATEWAY_TEXT_MAX 1536u
#define PP_GATEWAY_TX_QUEUE_DEPTH 2
#define PP_GATEWAY_WRITE_TIMEOUT_MS 500

static pp_gateway_event_cb_t s_event_cb;
static pp_gateway_pcm_cb_t s_pcm_cb;
static void *s_user;
static esp_websocket_client_handle_t s_client;
static SemaphoreHandle_t s_client_lock;
static QueueHandle_t s_tx_queue;
static TaskHandle_t s_tx_task;
static uint8_t s_tx_storage[PP_GATEWAY_TX_QUEUE_DEPTH * PP_PCM_FRAME_BYTES];
static StaticQueue_t s_tx_queue_object;

// Text message assembly across WebSocket fragments.
static char s_text[PP_GATEWAY_TEXT_MAX + 1];
static size_t s_text_len;
static bool s_text_active;
static uint8_t s_message_opcode;

static void emit(pp_gateway_event_t type, const char *action, bool success) {
    if (s_event_cb) s_event_cb(type, action, success, s_user);
}

static void reset_text(void) {
    s_text_active = false;
    s_text_len = 0;
    s_message_opcode = 0;
}

static bool event_success(const cJSON *root) {
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    const cJSON *error = data ? cJSON_GetObjectItemCaseSensitive(data, "error") : NULL;
    if (!error || cJSON_IsNull(error)) return true;
    if (cJSON_IsString(error)) return error->valuestring && error->valuestring[0] == '\0';
    if (cJSON_IsBool(error)) return cJSON_IsFalse(error);
    return false;   // an error object: {code, message}
}

static void consume_text(void) {
    s_text[s_text_len] = '\0';
    cJSON *root = cJSON_ParseWithLength(s_text, s_text_len + 1);
    if (!root) {
        ESP_LOGW(TAG, "Ignoring malformed event (%u bytes)", (unsigned)s_text_len);
        return;
    }
    const cJSON *action = cJSON_GetObjectItemCaseSensitive(root, "action");
    if (cJSON_IsString(action) && action->valuestring && action->valuestring[0]) {
        emit(PP_GATEWAY_EVENT, action->valuestring, event_success(root));
    }
    cJSON_Delete(root);
}

static void on_data(const esp_websocket_event_data_t *event) {
    if (!event->data_ptr || event->data_len <= 0 || event->payload_len <= 0 ||
        event->payload_offset < 0 ||
        event->payload_offset > event->payload_len ||
        event->data_len > event->payload_len - event->payload_offset) {
        reset_text();
        return;
    }
    if (event->payload_offset == 0) {
        s_message_opcode = event->op_code;
        s_text_active = false;
        s_text_len = 0;
    }
    if (s_message_opcode == 0x1) {
        if (!s_text_active) {
            s_text_active = true;
            s_text_len = 0;
        }
        const size_t room = PP_GATEWAY_TEXT_MAX - s_text_len;
        const size_t take = (size_t)event->data_len < room ? (size_t)event->data_len : room;
        memcpy(s_text + s_text_len, event->data_ptr, take);
        s_text_len += take;
        const bool complete = (size_t)event->payload_offset + (size_t)event->data_len >=
                              (size_t)event->payload_len;
        if (complete) {
            if (s_text_len == PP_GATEWAY_TEXT_MAX) {
                ESP_LOGW(TAG, "Event too long; dropped");
            } else {
                consume_text();
            }
            s_text_active = false;
        }
    } else if (s_message_opcode == 0x2) {
        if (s_pcm_cb) s_pcm_cb((const uint8_t *)event->data_ptr, (size_t)event->data_len, s_user);
    }
}

static void on_websocket(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    (void)base;
    const esp_websocket_event_data_t *event = (const esp_websocket_event_data_t *)data;
    switch ((esp_websocket_event_id_t)id) {
    case WEBSOCKET_EVENT_CONNECTED:
        reset_text();
        emit(PP_GATEWAY_CONNECTED, NULL, true);
        break;
    case WEBSOCKET_EVENT_DATA:
        on_data(event);
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
        reset_text();
        emit(PP_GATEWAY_DISCONNECTED, NULL, false);
        break;
    case WEBSOCKET_EVENT_ERROR:
        if (event) {
            ESP_LOGW(TAG, "Gateway error type=%d http=%d errno=%d",
                     (int)event->error_handle.error_type,
                     (int)event->error_handle.esp_ws_handshake_status_code,
                     (int)event->error_handle.esp_transport_sock_errno);
        }
        emit(PP_GATEWAY_DISCONNECTED, NULL, false);
        break;
    default:
        break;
    }
}

// Only the socket write may wait, and only in this dedicated TX task, so the
// microphone reader never blocks on the network.
static void tx_task(void *arg) {
    (void)arg;
    uint8_t frame[PP_PCM_FRAME_BYTES];
    for (;;) {
        if (xQueueReceive(s_tx_queue, frame, portMAX_DELAY) != pdTRUE) continue;
        if (xSemaphoreTake(s_client_lock, 0) != pdTRUE) continue;
        if (s_client && esp_websocket_client_is_connected(s_client)) {
            esp_websocket_client_send_bin(s_client, (const char *)frame, sizeof(frame),
                                          pdMS_TO_TICKS(PP_GATEWAY_WRITE_TIMEOUT_MS));
        }
        xSemaphoreGive(s_client_lock);
    }
}

esp_err_t pp_gateway_init(pp_gateway_event_cb_t on_event, pp_gateway_pcm_cb_t on_pcm,
                          void *user) {
    if (!on_event) return ESP_ERR_INVALID_ARG;
    s_event_cb = on_event;
    s_pcm_cb = on_pcm;
    s_user = user;
    reset_text();
    if (!s_client_lock) s_client_lock = xSemaphoreCreateMutex();
    if (!s_client_lock) return ESP_ERR_NO_MEM;
    if (!s_tx_queue) {
        s_tx_queue = xQueueCreateStatic(PP_GATEWAY_TX_QUEUE_DEPTH, PP_PCM_FRAME_BYTES,
                                        s_tx_storage, &s_tx_queue_object);
    }
    if (!s_tx_queue) return ESP_ERR_NO_MEM;
    if (!s_tx_task) {
        if (xTaskCreate(tx_task, "pp_ws_tx", 3072, NULL, 6, &s_tx_task) != pdPASS) {
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

esp_err_t pp_gateway_open(const char *url) {
    if (!url || !*url || !s_client_lock) return ESP_ERR_INVALID_ARG;
    pp_gateway_close();
    if (xSemaphoreTake(s_client_lock, pdMS_TO_TICKS(500)) != pdTRUE) return ESP_ERR_TIMEOUT;
    if (s_client) {
        xSemaphoreGive(s_client_lock);
        return ESP_OK;   // already open or opening
    }
    const esp_websocket_client_config_t config = {
        .uri = url,
        .buffer_size = 1024,
        .reconnect_timeout_ms = 2000,
        .network_timeout_ms = 4000,
        .disable_auto_reconnect = true,
        .enable_close_reconnect = false,
        .task_stack = 4096,
        .task_prio = 5,
        .ping_interval_sec = 10,
        .pingpong_timeout_sec = 15,
    };
    s_client = esp_websocket_client_init(&config);
    esp_err_t err = s_client ? ESP_OK : ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        err = esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, on_websocket, NULL);
    }
    if (err == ESP_OK) err = esp_websocket_client_start(s_client);
    xSemaphoreGive(s_client_lock);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Gateway start failed: %s", esp_err_to_name(err));
        pp_gateway_close();
    }
    return err;
}

esp_err_t pp_gateway_close(void) {
    if (s_tx_queue) xQueueReset(s_tx_queue);
    if (!s_client_lock) return ESP_OK;
    if (xSemaphoreTake(s_client_lock, pdMS_TO_TICKS(1000)) != pdTRUE) return ESP_ERR_TIMEOUT;
    esp_websocket_client_handle_t client = s_client;
    s_client = NULL;
    xSemaphoreGive(s_client_lock);
    if (client) {
        // Closing from the owner task, never from the WebSocket event task.
        esp_websocket_client_close(client, pdMS_TO_TICKS(250));
        esp_websocket_unregister_events(client, WEBSOCKET_EVENT_ANY, on_websocket);
        esp_websocket_client_destroy(client);
    }
    reset_text();
    return ESP_OK;
}

bool pp_gateway_connected(void) {
    return s_client && esp_websocket_client_is_connected(s_client);
}

int pp_gateway_send_pcm(const uint8_t *frame, size_t bytes) {
    if (!frame || bytes != PP_PCM_FRAME_BYTES || !s_tx_queue || !s_client) return -1;
    if (xQueueSend(s_tx_queue, frame, 0) == pdTRUE) return 0;
    // Never let audio latency grow under backpressure: replace the stale
    // frame with the newest capture.
    uint8_t stale[PP_PCM_FRAME_BYTES];
    if (xQueueReceive(s_tx_queue, stale, 0) != pdTRUE) return -1;
    return xQueueSend(s_tx_queue, frame, 0) == pdTRUE ? 0 : -1;
}

static esp_err_t send_json(const char *json) {
    if (!s_client_lock) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_client_lock, pdMS_TO_TICKS(200)) != pdTRUE) return ESP_ERR_TIMEOUT;
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (s_client && esp_websocket_client_is_connected(s_client)) {
        const int sent = esp_websocket_client_send_text(s_client, json, (int)strlen(json),
                                                        pdMS_TO_TICKS(PP_GATEWAY_WRITE_TIMEOUT_MS));
        err = sent >= 0 ? ESP_OK : ESP_FAIL;
    }
    xSemaphoreGive(s_client_lock);
    return err;
}

esp_err_t pp_gateway_send_mic_state(bool enabled) {
    return send_json(enabled ? "{\"action\":\"mic_state\",\"enabled\":true}"
                             : "{\"action\":\"mic_state\",\"enabled\":false}");
}

esp_err_t pp_gateway_send_session_close(void) {
    return send_json("{\"action\":\"session.close\"}");
}
