// main/pp_netcfg.h
// Network settings captured through the on-device setup page and stored in NVS.
// Pure C (no ESP-IDF) so the form parser and URL rules are host-testable.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_NET_SSID_MAX 32u
#define PP_NET_PASSWORD_MAX 63u
#define PP_NET_GATEWAY_MAX 200u    // ws://host[:port]/passport?token=...
#define PP_NET_BODY_MAX 1024u      // form body accepted from the setup page
#define PP_NET_HABIT_NAME_MAX 23u  // habit name shown on the habits page
#define PP_NET_TARGET_MIN 1u
#define PP_NET_TARGET_MAX 7u       // weekly check-in goal

typedef struct {
    char ssid[PP_NET_SSID_MAX + 1];
    char password[PP_NET_PASSWORD_MAX + 1];   // empty for an open network
    char gateway[PP_NET_GATEWAY_MAX + 1];     // AI recorder gateway WebSocket URL
    char habit[PP_NET_HABIT_NAME_MAX + 1];    // habit name (empty = default)
    uint8_t target_per_week;                  // weekly goal, 0 = default (7)
} pp_netcfg_t;

// Decodes application/x-www-form-urlencoded text into key/value pairs.
// Rejects NUL and control characters; '+' means space.
bool pp_url_decode(const char *input, size_t input_len, char *output, size_t output_size);

// Parses the setup form: ssid, password and gateway are required exactly once
// (password may be empty); habit and target are optional (target 1..7, anything
// else falls back to the default). The result must pass pp_netcfg_valid().
bool pp_netcfg_parse_form(const char *body, size_t body_len, pp_netcfg_t *out);

// Wi-Fi and gateway are usable; habit fields are always optional.
bool pp_netcfg_valid(const pp_netcfg_t *config);
bool pp_gateway_url_valid(const char *url);

#ifdef __cplusplus
}
#endif
