// main/pp_net.c
#include "pp_net.h"

#include "esp_check.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "pp_store.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "pp_net";

#define PP_NET_CONNECT_ATTEMPTS 6
#define PP_NET_SETUP_WAIT_MS 12000
#define PP_NET_AP_CHANNEL 1
#define PP_NET_AP_MAX_CLIENTS 2

static pp_net_state_cb_t s_callback;
static void *s_callback_user;
static volatile pp_net_state_t s_state;
static bool s_stack_ready;
static bool s_sta_started;
static bool s_ap_active;
static bool s_sta_configured;
static unsigned s_attempts;
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;
static httpd_handle_t s_http;
static char s_ip[16] = "0.0.0.0";
static char s_ap_ssid[33];
static pp_netcfg_t s_pending;
static volatile bool s_pending_active;
static volatile bool s_pending_ok;
static SemaphoreHandle_t s_pending_done;
static bool s_handlers_registered;

static void set_state(pp_net_state_t state) {
    s_state = state;
    if (s_callback) s_callback(state, s_callback_user);
}

static const char *setup_page(void) {
    return "<!doctype html><html><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\"content=\"width=device-width,initial-scale=1\">"
           "<title>Lin Passport setup</title>"
           "<style>body{font-family:sans-serif;margin:16px;max-width:420px}"
           "input{width:100%;box-sizing:border-box;padding:6px;margin:4px 0 12px}"
           "button{padding:10px 18px;font-size:16px}</style></head><body>"
           "<h2>Lin Passport</h2>"
           "<p>Connect this badge to your Wi-Fi and the AI recorder gateway, and "
           "name the habit you want to track.</p>"
           "<form method=\"post\"action=\"/setup\">"
           "Wi-Fi name (2.4 GHz)<input name=\"ssid\"maxlength=\"32\"required>"
           "Wi-Fi password (empty for open networks)<input name=\"password\"type=\"password\"maxlength=\"63\">"
           "Recorder gateway URL<input name=\"gateway\"placeholder=\"ws://192.168.1.20:8788/passport?token=...\"maxlength=\"200\"required>"
           "Habit name<input name=\"habit\"placeholder=\"Daily check-in\"maxlength=\"23\">"
           "Weekly goal (days, 1-7)<input name=\"target\"type=\"number\"min=\"1\"max=\"7\"placeholder=\"7\">"
           "<button type=\"submit\">Save and connect</button></form></body></html>";
}

static esp_err_t serve_text(httpd_req_t *req, const char *status, const char *body) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_root(httpd_req_t *req) {
    return serve_text(req, "200 OK", setup_page());
}

static esp_err_t handle_setup(httpd_req_t *req) {
    char body[PP_NET_BODY_MAX + 1];
    size_t received = 0;
    if (req->content_len > PP_NET_BODY_MAX) {
        return serve_text(req, "413 Payload Too Large", "<p>Form too large.</p>");
    }
    while (received < req->content_len) {
        const int n = httpd_req_recv(req, body + received, req->content_len - received);
        if (n <= 0) {
            if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
            return ESP_FAIL;
        }
        received += (size_t)n;
    }
    body[received] = '\0';

    pp_netcfg_t candidate;
    if (!pp_netcfg_parse_form(body, received, &candidate)) {
        ESP_LOGW(TAG, "Setup form rejected (%u bytes)", (unsigned)received);
        return serve_text(req, "400 Bad Request",
                          "<p>Check the entries: the Wi-Fi name is required, a password is 8 to 63 "
                          "characters, the gateway URL starts with ws:// and ends with "
                          "/passport?token=..., the habit name is at most 23 characters and the "
                          "weekly goal is 1 to 7.</p><p><a href=\"/\">Back</a></p>");
    }

    // Keep the setup AP up while the station tries the new credentials; only a
    // successful join is stored, so a typo cannot lock the owner out.
    s_pending = candidate;
    s_pending_ok = false;
    ESP_LOGI(TAG, "Testing Wi-Fi \"%s\" before saving", candidate.ssid);
    // Drop the current link first; the resulting disconnect event carries
    // WIFI_REASON_ASSOC_LEAVE and is ignored by the pending test below.
    esp_wifi_disconnect();
    wifi_config_t sta = { 0 };
    memcpy(sta.sta.ssid, candidate.ssid, strlen(candidate.ssid));
    memcpy(sta.sta.password, candidate.password, strlen(candidate.password));
    sta.sta.threshold.authmode = candidate.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    sta.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    if (err == ESP_OK) err = esp_wifi_connect();
    if (err != ESP_OK) {
        return serve_text(req, "500 Internal Server Error", "<p>Wi-Fi error.</p>");
    }
    s_pending_active = true;
    const bool ok = s_pending_done &&
                    xSemaphoreTake(s_pending_done, pdMS_TO_TICKS(PP_NET_SETUP_WAIT_MS)) == pdTRUE &&
                    s_pending_ok;
    s_pending_active = false;
    if (!ok) {
        ESP_LOGW(TAG, "Wi-Fi \"%s\" did not connect; keeping previous settings", candidate.ssid);
        return serve_text(req, "200 OK",
                          "<p>Could not join that Wi-Fi network. Check the name and password, "
                          "then try again.</p><p><a href=\"/\">Back</a></p>");
    }
    pp_net_setup_accepted(&s_pending);
    return serve_text(req, "200 OK",
                      "<p>Saved. The setup network closes in a few seconds; the badge now "
                      "connects on its own.</p>");
}

static esp_err_t start_http(void) {
    if (s_http) return ESP_OK;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.max_uri_handlers = 2;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    esp_err_t err = httpd_start(&s_http, &config);
    if (err != ESP_OK) return err;
    const httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = handle_root, .user_ctx = NULL };
    const httpd_uri_t setup = { .uri = "/setup", .method = HTTP_POST, .handler = handle_setup, .user_ctx = NULL };
    err = httpd_register_uri_handler(s_http, &root);
    if (err == ESP_OK) err = httpd_register_uri_handler(s_http, &setup);
    if (err != ESP_OK) {
        httpd_stop(s_http);
        s_http = NULL;
    }
    return err;
}

static void stop_http(void) {
    if (!s_http) return;
    httpd_stop(s_http);
    s_http = NULL;
}

static void start_setup_ap(void) {
    if (s_ap_active) return;
    if (!s_ap_netif) {
        esp_netif_config_t cfg = ESP_NETIF_DEFAULT_WIFI_AP();
        s_ap_netif = esp_netif_new(&cfg);
        if (s_ap_netif) {
            esp_netif_attach_wifi_ap(s_ap_netif);
            esp_wifi_set_default_wifi_ap_handlers();
        }
    }
    if (!s_ap_netif) {
        ESP_LOGE(TAG, "Cannot create the setup network interface");
        return;
    }
    uint8_t mac[6] = { 0 };
    esp_wifi_get_mac(WIFI_IF_AP, mac);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "LinPassport-%02X%02X", mac[4], mac[5]);

    wifi_config_t ap = { 0 };
    memcpy(ap.ap.ssid, s_ap_ssid, strlen(s_ap_ssid));
    ap.ap.ssid_len = (uint8_t)strlen(s_ap_ssid);
    ap.ap.channel = PP_NET_AP_CHANNEL;
    ap.ap.max_connection = PP_NET_AP_MAX_CLIENTS;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    ap.ap.pmf_cfg.required = false;

    esp_err_t err = esp_wifi_set_mode(s_sta_configured ? WIFI_MODE_APSTA : WIFI_MODE_AP);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Setup access point failed: %s", esp_err_to_name(err));
        set_state(PP_NET_CONNECT_FAILED);
        return;
    }
    if (start_http() != ESP_OK) {
        ESP_LOGE(TAG, "Setup page server failed to start");
    }
    s_ap_active = true;
    ESP_LOGI(TAG, "Setup access point \"%s\"; open http://192.168.4.1", s_ap_ssid);
    set_state(PP_NET_SETUP_AP);
}

static void stop_setup_ap(void) {
    if (!s_ap_active) return;
    stop_http();
    esp_wifi_set_mode(WIFI_MODE_STA);
    if (s_ap_netif) {
        esp_netif_destroy_default_wifi(s_ap_netif);
        s_ap_netif = NULL;
    }
    s_ap_active = false;
    // The access point state masked the station's; report it again.
    if (s_sta_configured) set_state(s_ip[0] != '0' ? PP_NET_CONNECTED : PP_NET_CONNECTING);
}

static void connect_with_stored(void) {
    if (!s_sta_started) return;
    if (!s_sta_configured) {
        set_state(PP_NET_DOWN);
        return;
    }
    s_attempts = 0;
    set_state(PP_NET_CONNECTING);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_connect: %s", esp_err_to_name(err));
        set_state(PP_NET_CONNECT_FAILED);
        start_setup_ap();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            s_sta_started = true;
            connect_with_stored();
            break;
        case WIFI_EVENT_STA_CONNECTED:
            set_state(PP_NET_CONNECTING);
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            const wifi_event_sta_disconnected_t *info = (const wifi_event_sta_disconnected_t *)data;
            ESP_LOGW(TAG, "Station disconnected (reason %d)", info ? info->reason : -1);
            if (s_pending_active) {
                if (info && info->reason == WIFI_REASON_ASSOC_LEAVE) break;
                s_pending_ok = false;
                if (s_pending_done) xSemaphoreGive(s_pending_done);
                break;
            }
            if (s_state == PP_NET_CONNECTED || s_state == PP_NET_CONNECTING) {
                strlcpy(s_ip, "0.0.0.0", sizeof(s_ip));
                if (++s_attempts > PP_NET_CONNECT_ATTEMPTS && s_sta_configured) {
                    set_state(PP_NET_CONNECT_FAILED);
                    start_setup_ap();
                } else {
                    set_state(PP_NET_CONNECTING);
                    esp_wifi_connect();
                }
            }
            break;
        }
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "Station address %s", s_ip);
        set_state(PP_NET_CONNECTED);
        if (s_pending_active) {
            s_pending_ok = true;
            if (s_pending_done) xSemaphoreGive(s_pending_done);
        }
    }
}

esp_err_t pp_net_init(pp_net_state_cb_t callback, void *user) {
    if (s_stack_ready) return ESP_OK;
    s_callback = callback;
    s_callback_user = user;
    s_pending_done = xSemaphoreCreateBinary();
    if (!s_pending_done) return ESP_ERR_NO_MEM;

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    if (err != ESP_OK) return err;
    s_handlers_registered = true;

    esp_netif_config_t sta_cfg = ESP_NETIF_DEFAULT_WIFI_STA();
    s_sta_netif = esp_netif_new(&sta_cfg);
    if (!s_sta_netif) return ESP_ERR_NO_MEM;
    err = esp_netif_attach_wifi_station(s_sta_netif);
    if (err == ESP_OK) err = esp_wifi_set_default_wifi_sta_handlers();
    if (err != ESP_OK) return err;

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;
    // Low-latency audio frames; the badge is normally powered by USB or a
    // charged battery, so modem sleep is disabled for the recorder.
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;
    err = esp_wifi_start();
    if (err != ESP_OK) return err;
    s_stack_ready = true;
    return ESP_OK;
}

esp_err_t pp_net_start(const pp_netcfg_t *config) {
    if (!s_stack_ready) return ESP_ERR_INVALID_STATE;
    if (!config || !pp_netcfg_valid(config)) {
        ESP_LOGI(TAG, "No stored network settings; starting setup access point");
        s_sta_configured = false;
        start_setup_ap();
        return ESP_OK;
    }
    wifi_config_t sta = { 0 };
    memcpy(sta.sta.ssid, config->ssid, strlen(config->ssid));
    memcpy(sta.sta.password, config->password, strlen(config->password));
    sta.sta.threshold.authmode = config->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    sta.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    if (err != ESP_OK) return err;
    s_sta_configured = true;
    if (s_sta_started) connect_with_stored();
    return ESP_OK;
}

void pp_net_stop(void) {
    if (!s_stack_ready) return;
    esp_wifi_disconnect();
    stop_setup_ap();
    strlcpy(s_ip, "0.0.0.0", sizeof(s_ip));
    set_state(PP_NET_DOWN);
}

esp_err_t pp_net_reconnect(const pp_netcfg_t *config) {
    if (!s_stack_ready) return ESP_ERR_INVALID_STATE;
    stop_setup_ap();
    if (!config || !pp_netcfg_valid(config)) {
        s_sta_configured = false;
        start_setup_ap();
        return ESP_OK;
    }
    return pp_net_start(config);
}

pp_net_state_t pp_net_state(void) {
    return s_state;
}

const char *pp_net_ip(void) {
    return s_ip;
}

const char *pp_net_setup_ssid(void) {
    return s_ap_ssid;
}

esp_err_t pp_net_open_setup(void) {
    if (!s_stack_ready) return ESP_ERR_INVALID_STATE;
    if (!s_ap_active) start_setup_ap();
    return s_ap_active ? ESP_OK : ESP_FAIL;
}

void pp_net_close_setup(void) {
    if (!s_stack_ready || !s_ap_active) return;
    stop_setup_ap();
}

bool pp_net_setup_open(void) {
    return s_ap_active;
}

void pp_net_setup_accepted(const pp_netcfg_t *config) {
    esp_err_t err = pp_store_netcfg_save(config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot store network settings: %s", esp_err_to_name(err));
    }
    s_sta_configured = true;
    stop_setup_ap();
}
