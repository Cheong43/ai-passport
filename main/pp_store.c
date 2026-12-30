// main/pp_store.c
#include "pp_store.h"

#include "pp_blob.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "pp_store";

// The setup page saves from the HTTP task while the application task may load;
// one shared staging buffer guarded by a mutex keeps both out of each other's
// way without 2 KiB of stack in either.
static SemaphoreHandle_t s_lock;
static uint8_t s_blob[PP_BLOB_HEADER_BYTES + PP_BLOB_MAX_PAYLOAD + PP_BLOB_CRC_BYTES];

#define PP_STORE_NAMESPACE "pp_app"
#define PP_STORE_PROFILE_MAGIC 0x50505231u   // "PPR1"
#define PP_STORE_HABIT_MAGIC 0x50504832u     // "PPH2" (habit record, replaces the heatmap)
#define PP_STORE_CLOCK_MAGIC 0x50504331u    // "PPC1"
#define PP_STORE_NETCFG_MAGIC 0x50504e32u    // "PPN2" (habit fields replace the proxy URL)
#define PP_STORE_VERSION 1u

esp_err_t pp_store_open(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // The partition is unusable as-is (full or written by another NVS
        // format). This application keeps only its own records there, so a
        // format is the documented recovery; it is logged rather than silent.
        ESP_LOGW(TAG, "NVS unusable (%s); formatting the partition", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err == ESP_OK) err = nvs_flash_init();
    }
    return err;
}

static bool take_lock(void) {
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    return s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(2000)) == pdTRUE;
}

static esp_err_t load(const char *key, uint32_t magic, void *payload, size_t size) {
    if (!take_lock()) return ESP_ERR_TIMEOUT;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(PP_STORE_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        size_t length = sizeof(s_blob);
        err = nvs_get_blob(handle, key, s_blob, &length);
        nvs_close(handle);
        if (err == ESP_OK &&
            !pp_blob_open(s_blob, length, magic, PP_STORE_VERSION, payload, size)) {
            err = ESP_ERR_INVALID_CRC;
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

static esp_err_t save(const char *key, uint32_t magic, const void *payload, size_t size) {
    if (!take_lock()) return ESP_ERR_TIMEOUT;
    const size_t length = pp_blob_seal(magic, PP_STORE_VERSION, payload, size, s_blob, sizeof(s_blob));
    esp_err_t err = length == 0 ? ESP_ERR_INVALID_ARG : ESP_OK;
    if (err == ESP_OK) {
        nvs_handle_t handle;
        err = nvs_open(PP_STORE_NAMESPACE, NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_blob(handle, key, s_blob, length);
            if (err == ESP_OK) err = nvs_commit(handle);
            nvs_close(handle);
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pp_store_profile_load(pp_profile_t *profile) {
    pp_profile_defaults(profile);
    load("profile", PP_STORE_PROFILE_MAGIC, profile, sizeof(*profile));
    if (!pp_profile_valid(profile)) pp_profile_defaults(profile);
    return ESP_OK;
}

esp_err_t pp_store_profile_save(const pp_profile_t *profile) {
    if (!pp_profile_valid(profile)) return ESP_ERR_INVALID_ARG;
    return save("profile", PP_STORE_PROFILE_MAGIC, profile, sizeof(*profile));
}

esp_err_t pp_store_habit_load(pp_habit_t *habit) {
    memset(habit, 0, sizeof(*habit));
    load("habit", PP_STORE_HABIT_MAGIC, habit, sizeof(*habit));
    // A record from another layout or a torn write is discarded.
    if (!pp_habit_valid(habit)) memset(habit, 0, sizeof(*habit));
    return ESP_OK;
}

esp_err_t pp_store_habit_save(const pp_habit_t *habit) {
    if (!pp_habit_valid(habit)) return ESP_ERR_INVALID_ARG;
    return save("habit", PP_STORE_HABIT_MAGIC, habit, sizeof(*habit));
}

esp_err_t pp_store_clock_load(pp_clock_t *clock) {
    memset(clock, 0, sizeof(*clock));
    load("clock", PP_STORE_CLOCK_MAGIC, clock, sizeof(*clock));
    if (!clock->valid || clock->anchor_day < 0 || clock->anchor_day > 3650000 ||
        clock->last_seen_day < 0 || clock->last_seen_day > 3650000) {
        memset(clock, 0, sizeof(*clock));
    }
    return ESP_OK;
}

esp_err_t pp_store_clock_save(const pp_clock_t *clock) {
    if (!clock || !clock->valid) return ESP_ERR_INVALID_ARG;
    return save("clock", PP_STORE_CLOCK_MAGIC, clock, sizeof(*clock));
}

esp_err_t pp_store_netcfg_load(pp_netcfg_t *config) {
    memset(config, 0, sizeof(*config));
    load("netcfg", PP_STORE_NETCFG_MAGIC, config, sizeof(*config));
    if (!pp_netcfg_valid(config)) memset(config, 0, sizeof(*config));
    return ESP_OK;
}

esp_err_t pp_store_netcfg_save(const pp_netcfg_t *config) {
    if (!pp_netcfg_valid(config)) return ESP_ERR_INVALID_ARG;
    return save("netcfg", PP_STORE_NETCFG_MAGIC, config, sizeof(*config));
}

esp_err_t pp_store_netcfg_clear(void) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(PP_STORE_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(handle, "netcfg");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}
