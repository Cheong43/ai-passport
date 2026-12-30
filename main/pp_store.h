// main/pp_store.h
// NVS persistence for the badge profile, the habit check-in record, the date
// clock and the network settings. Every record is sealed with pp_blob so a
// torn write or a firmware change cannot be mistaken for valid data.
#pragma once

#include "esp_err.h"
#include "pp_clock.h"
#include "pp_habit.h"
#include "pp_netcfg.h"
#include "pp_profile.h"

#ifdef __cplusplus
extern "C" {
#endif

// Loads whatever is present; missing or damaged records leave the default
// value in place so the application still starts. Opens the default NVS
// partition, formatting it only when it is unusable.
esp_err_t pp_store_open(void);

esp_err_t pp_store_profile_load(pp_profile_t *profile);   // defaults when absent
esp_err_t pp_store_profile_save(const pp_profile_t *profile);

// Leaves the record zeroed (pp_habit_valid() == false) when absent or damaged.
esp_err_t pp_store_habit_load(pp_habit_t *habit);
esp_err_t pp_store_habit_save(const pp_habit_t *habit);

// Leaves clock->valid == false when absent or damaged.
esp_err_t pp_store_clock_load(pp_clock_t *clock);
esp_err_t pp_store_clock_save(const pp_clock_t *clock);

esp_err_t pp_store_netcfg_load(pp_netcfg_t *config);      // zeroed when absent
esp_err_t pp_store_netcfg_save(const pp_netcfg_t *config);
esp_err_t pp_store_netcfg_clear(void);

#ifdef __cplusplus
}
#endif
