// main/pp_store.c
#include "pp_store.h"

#include "pp_blob.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "pp_store";

#define PP_STORE_NAMESPACE "pp_app"
#define PP_STORE_PROFILE_MAGIC 0x50505231u   // "PPR1"
#define PP_STORE_HEATMAP_MAGIC 0x50504831u   // "PPH1"
#define PP_STORE_NETCFG_MAGIC 0x50504e31u    // "PPN1"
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

static esp_err_t load(const char *key, uint32_t magic, void *payload, size_t size) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(PP_STORE_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) return err;
    uint8_t blob[PP_BLOB_HEADER_BYTES + PP_BLOB_MAX_PAYLOAD + PP_BLOB_CRC_BYTES];
    size_t length = sizeof(blob);
    err = nvs_get_blob(handle, key, blob, &length);
    nvs_close(handle);
    if (err != ESP_OK) return err;
    if (!pp_blob_open(blob, length, magic, PP_STORE_VERSION, payload, size)) {
        return ESP_ERR_INVALID_CRC;
    }
    return ESP_OK;
}

static esp_err_t save(const char *key, uint32_t magic, const void *payload, size_t size) {
    uint8_t blob[PP_BLOB_HEADER_BYTES + PP_BLOB_MAX_PAYLOAD + PP_BLOB_CRC_BYTES];
    const size_t length = pp_blob_seal(magic, PP_STORE_VERSION, payload, size, blob, sizeof(blob));
    if (length == 0) return ESP_ERR_INVALID_ARG;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(PP_STORE_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(handle, key, blob, length);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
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

esp_err_t pp_store_heatmap_load(pp_heatmap_t *heatmap) {
    memset(heatmap, 0, sizeof(*heatmap));
    load("heatmap", PP_STORE_HEATMAP_MAGIC, heatmap, sizeof(*heatmap));
    // Guard against a record written by a different layout.
    if (heatmap->count > PP_HEATMAP_MAX_DAYS || heatmap->count % 7u != 0) {
        memset(heatmap, 0, sizeof(*heatmap));
    }
    return ESP_OK;
}

esp_err_t pp_store_heatmap_save(const pp_heatmap_t *heatmap) {
    if (!heatmap || pp_heatmap_empty(heatmap)) return ESP_ERR_INVALID_ARG;
    return save("heatmap", PP_STORE_HEATMAP_MAGIC, heatmap, sizeof(*heatmap));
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
