// main/pp_heatmap_sync.h
// Fetches the contribution heatmap record from the owner's LAN proxy over
// plain HTTP, validates it, caches it in NVS and reports back to the app.
// Runs in its own short-lived task; the callback runs in that task and must
// only hand the result to the application queue.
#pragma once

#include "esp_err.h"
#include "pp_heatmap.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*pp_heatmap_sync_cb_t)(esp_err_t result, const pp_heatmap_t *data, void *user);

// Copies `url` before returning. Returns ESP_ERR_INVALID_STATE while a sync
// is already running.
esp_err_t pp_heatmap_sync_start(const char *url, pp_heatmap_sync_cb_t callback, void *user);
bool pp_heatmap_sync_busy(void);

#ifdef __cplusplus
}
#endif
