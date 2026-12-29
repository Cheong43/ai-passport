// main/pp_netcfg.h
// Network settings captured through the on-device setup page and stored in NVS.
// Pure C (no ESP-IDF) so the form parser and URL rules are host-testable.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_NET_SSID_MAX 32u
#define PP_NET_PASSWORD_MAX 63u
#define PP_NET_GATEWAY_MAX 200u    // ws://host[:port]/passport?token=...
#define PP_NET_HEATMAP_MAX 160u    // http://host[:port]/heatmap.json
#define PP_NET_BODY_MAX 1024u      // form body accepted from the setup page

typedef struct {
    char ssid[PP_NET_SSID_MAX + 1];
    char password[PP_NET_PASSWORD_MAX + 1];   // empty for an open network
    char gateway[PP_NET_GATEWAY_MAX + 1];     // AI recorder gateway WebSocket URL
    char heatmap[PP_NET_HEATMAP_MAX + 1];     // contribution heatmap proxy URL
} pp_netcfg_t;

// Decodes application/x-www-form-urlencoded text into key/value pairs.
// Rejects NUL and control characters; '+' means space.
bool pp_url_decode(const char *input, size_t input_len, char *output, size_t output_size);

// Parses the setup form: ssid, password, gateway and heatmap are required
// exactly once (password may be empty) and must pass pp_netcfg_valid().
bool pp_netcfg_parse_form(const char *body, size_t body_len, pp_netcfg_t *out);

bool pp_netcfg_valid(const pp_netcfg_t *config);
bool pp_gateway_url_valid(const char *url);
bool pp_http_url_valid(const char *url);

#ifdef __cplusplus
}
#endif
