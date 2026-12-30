// main/pp_net.h
// Wi-Fi station plus the first-run setup access point. The device connects
// with the settings stored in NVS; when they are missing or fail it raises a
// SoftAP ("LinPassport-xxxx") and serves a small setup form at
// http://192.168.4.1 where the owner enters Wi-Fi and gateway details.
#pragma once

#include "esp_err.h"
#include "pp_netcfg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PP_NET_DOWN = 0,          // radio idle or initializing
    PP_NET_CONNECTING,        // station trying to join
    PP_NET_CONNECTED,         // station has an IPv4 address
    PP_NET_CONNECT_FAILED,    // station gave up; setup AP starts
    PP_NET_SETUP_AP,          // setup access point active (with or without STA)
} pp_net_state_t;

typedef void (*pp_net_state_cb_t)(pp_net_state_t state, void *user);

// Prepares NVS-backed Wi-Fi storage, the event loop and the Wi-Fi driver once.
// The callback runs in the Wi-Fi event task and must only enqueue work.
esp_err_t pp_net_init(pp_net_state_cb_t callback, void *user);

// Connects with `config` (stored settings are loaded by the caller). When the
// settings are missing the device goes straight to the setup access point.
esp_err_t pp_net_start(const pp_netcfg_t *config);
void pp_net_stop(void);

// Tears the connection down and reconnects using the stored settings, or
// returns to the setup access point when none are stored.
esp_err_t pp_net_reconnect(const pp_netcfg_t *config);

pp_net_state_t pp_net_state(void);
const char *pp_net_ip(void);         // "0.0.0.0" when no address
const char *pp_net_setup_ssid(void); // access point name while PP_NET_SETUP_AP

// Called by the setup page once the station joined with the submitted
// credentials: stores them and drops the access point.
void pp_net_setup_accepted(const pp_netcfg_t *config);

// Raises the setup access point alongside the running station so the owner
// can change Wi-Fi, gateway or habit settings; closes it again with close.
esp_err_t pp_net_open_setup(void);
void pp_net_close_setup(void);
bool pp_net_setup_open(void);

#ifdef __cplusplus
}
#endif
