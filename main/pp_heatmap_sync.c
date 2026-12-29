// main/pp_heatmap_sync.c
#include "pp_heatmap_sync.h"

#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pp_netcfg.h"
#include "pp_store.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "pp_heatmap_sync";

// 53 weeks of small integers plus the envelope stay under 2 KiB; the cap
// rejects anything unexpectedly large before it is parsed.
#define PP_SYNC_BODY_MAX 3072u
#define PP_SYNC_TIMEOUT_MS 8000

typedef struct {
    char url[PP_NET_HEATMAP_MAX + 1];
    pp_heatmap_sync_cb_t callback;
    void *user;
} pp_sync_request_t;

static volatile bool s_busy;

typedef struct {
    uint8_t *body;
    size_t size;
    size_t capacity;
    bool overflow;
} pp_sync_buffer_t;

static esp_err_t on_http_event(esp_http_client_event_t *event) {
    pp_sync_buffer_t *buffer = (pp_sync_buffer_t *)event->user_data;
    if (event->event_id != HTTP_EVENT_ON_DATA || !buffer || !event->data || event->data_len <= 0) {
        return ESP_OK;
    }
    const size_t room = buffer->capacity - buffer->size;
    if ((size_t)event->data_len > room) {
        buffer->overflow = true;
        return ESP_OK;
    }
    memcpy(buffer->body + buffer->size, event->data, (size_t)event->data_len);
    buffer->size += (size_t)event->data_len;
    return ESP_OK;
}

static void sync_task(void *arg) {
    pp_sync_request_t *request = (pp_sync_request_t *)arg;
    esp_err_t result = ESP_FAIL;
    static pp_heatmap_t heatmap;

    uint8_t *body = (uint8_t *)malloc(PP_SYNC_BODY_MAX);
    if (!body) {
        result = ESP_ERR_NO_MEM;
        goto done;
    }
    pp_sync_buffer_t buffer = { body, 0, PP_SYNC_BODY_MAX, false };
    esp_http_client_config_t config = {
        .url = request->url,
        .event_handler = on_http_event,
        .user_data = &buffer,
        .timeout_ms = PP_SYNC_TIMEOUT_MS,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        result = ESP_ERR_NO_MEM;
        goto done;
    }
    result = esp_http_client_perform(client);
    int status = result == ESP_OK ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "Fetch failed: %s", esp_err_to_name(result));
        goto done;
    }
    if (status != 200) {
        ESP_LOGW(TAG, "Proxy answered HTTP %d", status);
        result = ESP_ERR_INVALID_RESPONSE;
        goto done;
    }
    if (buffer.overflow) {
        ESP_LOGW(TAG, "Record exceeds %u bytes", (unsigned)PP_SYNC_BODY_MAX);
        result = ESP_ERR_INVALID_SIZE;
        goto done;
    }
    if (!pp_heatmap_parse((const char *)body, buffer.size, &heatmap)) {
        ESP_LOGW(TAG, "Record rejected (%u bytes)", (unsigned)buffer.size);
        result = ESP_ERR_INVALID_RESPONSE;
        goto done;
    }
    result = pp_store_heatmap_save(&heatmap);
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "Cache not stored: %s", esp_err_to_name(result));
        // The fresh data is still shown; only persistence failed.
        result = ESP_OK;
    }
    ESP_LOGI(TAG, "Cached %u weeks, %lu contributions for @%s",
             (unsigned)pp_heatmap_weeks(&heatmap), (unsigned long)heatmap.total, heatmap.user);

done:
    free(body);
    if (request->callback) request->callback(result, &heatmap, request->user);
    free(request);
    s_busy = false;
    vTaskDelete(NULL);
}

esp_err_t pp_heatmap_sync_start(const char *url, pp_heatmap_sync_cb_t callback, void *user) {
    if (!url || !callback || !pp_http_url_valid(url)) return ESP_ERR_INVALID_ARG;
    if (s_busy) return ESP_ERR_INVALID_STATE;
    pp_sync_request_t *request = (pp_sync_request_t *)calloc(1, sizeof(*request));
    if (!request) return ESP_ERR_NO_MEM;
    strlcpy(request->url, url, sizeof(request->url));
    request->callback = callback;
    request->user = user;
    s_busy = true;
    if (xTaskCreate(sync_task, "pp_sync", 4096, request, 4, NULL) != pdPASS) {
        free(request);
        s_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool pp_heatmap_sync_busy(void) {
    return s_busy;
}
