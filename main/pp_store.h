// main/pp_store.h
// NVS persistence for the badge profile, the cached contribution heatmap and
// the network settings. Every record is sealed with pp_blob so a torn write or
// a firmware change cannot be mistaken for valid data.
#pragma once

#include "esp_err.h"
#include "pp_heatmap.h"
#include "pp_netcfg.h"
#include "pp_profile.h"

#ifdef __cplusplus
extern "C" {
#endif

// Loads whatever is present; missing or damaged records leave the default
// value in place so the application still starts. Opens the default NVS
// partition, creating it when blank.
esp_err_t pp_store_open(void);

esp_err_t pp_store_profile_load(pp_profile_t *profile);   // defaults when absent
esp_err_t pp_store_profile_save(const pp_profile_t *profile);
esp_err_t pp_store_heatmap_load(pp_heatmap_t *heatmap);   // zeroed when absent
esp_err_t pp_store_heatmap_save(const pp_heatmap_t *heatmap);
esp_err_t pp_store_netcfg_load(pp_netcfg_t *config);      // zeroed when absent
esp_err_t pp_store_netcfg_save(const pp_netcfg_t *config);
esp_err_t pp_store_netcfg_clear(void);

#ifdef __cplusplus
}
#endif
