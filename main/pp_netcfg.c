// main/pp_netcfg.c
#include "pp_netcfg.h"

#include <string.h>

static int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool pp_url_decode(const char *input, size_t input_len, char *output, size_t output_size) {
    if (!input || !output || output_size == 0) return false;
    size_t used = 0;
    for (size_t i = 0; i < input_len; ++i) {
        unsigned char c = (unsigned char)input[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            if (i + 2 >= input_len) return false;
            const int high = hex_value((unsigned char)input[i + 1]);
            const int low = hex_value((unsigned char)input[i + 2]);
            if (high < 0 || low < 0) return false;
            c = (unsigned char)((high << 4) | low);
            i += 2;
        }
        if (c == 0 || c < 0x20 || c == 0x7f || used + 1 >= output_size) return false;
        output[used++] = (char)c;
    }
    output[used] = '\0';
    return true;
}

static size_t bounded_length(const char *text, size_t cap) {
    size_t n = 0;
    while (n < cap && text[n]) ++n;
    return n;
}

static bool ascii_host_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '.' || c == '-';
}

static bool valid_port(const char *start, size_t size) {
    if (size == 0 || size > 5) return false;
    unsigned value = 0;
    for (size_t i = 0; i < size; ++i) {
        if (start[i] < '0' || start[i] > '9') return false;
        value = value * 10u + (unsigned)(start[i] - '0');
    }
    return value > 0 && value <= 65535;
}

static bool valid_token(const char *token) {
    if (!token || !*token) return false;
    for (size_t i = 0; token[i]; ++i) {
        unsigned char c = (unsigned char)token[i];
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
                           c == '~';
        if (plain) continue;
        if (c != '%' || !token[i + 1] || !token[i + 2] ||
            hex_value((unsigned char)token[i + 1]) < 0 ||
            hex_value((unsigned char)token[i + 2]) < 0) {
            return false;
        }
        i += 2;
    }
    return true;
}

// Shared shape check: <scheme>://<host>[:<port>]/<path>[?<query>] with no
// userinfo, fragment, whitespace, or non-ASCII characters.
static bool url_shaped(const char *url, const char *scheme, size_t scheme_len,
                       const char *path, size_t path_len, const char *query_prefix,
                       size_t query_prefix_len, size_t max_len) {
    if (!url || strncmp(url, scheme, scheme_len) != 0) return false;
    const size_t length = bounded_length(url, max_len + 1);
    if (length == scheme_len || length > max_len) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20 || c >= 0x7f || c == '#') return false;
    }
    const char *authority = url + scheme_len;
    const char *slash = strchr(authority, '/');
    if (!slash || slash == authority) return false;
    for (const char *p = authority; p < slash; ++p) {
        if (*p == '@') return false;
    }
    if ((size_t)(slash - authority) > 80) return false;   // host[:port] sanity
    if (strncmp(slash, path, path_len) != 0) return false;
    const char *query = slash + path_len;
    if (*query == '\0') return query_prefix_len == 0;
    if (strncmp(query, "?", 1) != 0) return false;
    if (strncmp(query + 1, query_prefix, query_prefix_len) != 0) return false;
    const char *token = query + 1 + query_prefix_len;

    // Host and port.
    size_t host_size = (size_t)(slash - authority);
    const char *colon = NULL;
    for (const char *p = authority; p < slash; ++p) {
        if (*p == ':') {
            if (colon) return false;
            colon = p;
        } else if (!ascii_host_char((unsigned char)*p)) {
            return false;
        }
    }
    if (colon) {
        if (colon == authority) return false;
        if (!valid_port(colon + 1, (size_t)(slash - (colon + 1)))) return false;
        host_size = (size_t)(colon - authority);
    }
    if (host_size == 0) return false;

    if (query_prefix_len > 0) return valid_token(token);
    return true;
}

bool pp_gateway_url_valid(const char *url) {
    return url_shaped(url, "ws://", 5, "/passport", 9, "token=", 6, PP_NET_GATEWAY_MAX);
}

bool pp_netcfg_valid(const pp_netcfg_t *config) {
    if (!config) return false;
    const size_t ssid = bounded_length(config->ssid, sizeof(config->ssid));
    const size_t password = bounded_length(config->password, sizeof(config->password));
    if (ssid == 0 || ssid > PP_NET_SSID_MAX) return false;
    if (password > PP_NET_PASSWORD_MAX) return false;
    if (password != 0 && password < 8) return false;
    for (size_t i = 0; i < password; ++i) {
        unsigned char c = (unsigned char)config->password[i];
        if (c < 0x20 || c > 0x7e) return false;
    }
    if (!pp_gateway_url_valid(config->gateway)) return false;
    if (strlen(config->habit) > PP_NET_HABIT_NAME_MAX) return false;
    if (config->target_per_week > PP_NET_TARGET_MAX) return false;
    for (size_t i = 0; config->habit[i]; ++i) {
        unsigned char c = (unsigned char)config->habit[i];
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

bool pp_netcfg_parse_form(const char *body, size_t body_len, pp_netcfg_t *out) {
    if (!body || !out || body_len == 0 || body_len > PP_NET_BODY_MAX) return false;
    pp_netcfg_t decoded;
    memset(&decoded, 0, sizeof(decoded));
    unsigned seen = 0;
    size_t cursor = 0;
    while (cursor < body_len) {
        size_t end = cursor;
        while (end < body_len && body[end] != '&') ++end;
        if (end == cursor) return false;
        size_t equals = cursor;
        while (equals < end && body[equals] != '=') ++equals;
        if (equals == end) return false;

        char key[16];
        if (!pp_url_decode(body + cursor, equals - cursor, key, sizeof(key))) return false;
        char *value = NULL;
        size_t value_size = 0;
        unsigned bit = 0;
        if (strcmp(key, "ssid") == 0) {
            value = decoded.ssid;
            value_size = sizeof(decoded.ssid);
            bit = 1u << 0;
        } else if (strcmp(key, "password") == 0) {
            value = decoded.password;
            value_size = sizeof(decoded.password);
            bit = 1u << 1;
        } else if (strcmp(key, "gateway") == 0) {
            value = decoded.gateway;
            value_size = sizeof(decoded.gateway);
            bit = 1u << 2;
        } else if (strcmp(key, "habit") == 0) {
            value = decoded.habit;
            value_size = sizeof(decoded.habit);
            bit = 1u << 3;
        } else if (strcmp(key, "target") == 0) {
            if (seen & (1u << 4)) return false;
            char number[4];
            if (!pp_url_decode(body + equals + 1, end - equals - 1, number, sizeof(number))) {
                return false;
            }
            if (number[0] != '\0') {
                if (strlen(number) != 1 || number[0] < '1' || number[0] > '7') return false;
                decoded.target_per_week = (uint8_t)(number[0] - '0');
            }
            seen |= 1u << 4;
            cursor = end + 1;
            continue;
        } else {
            return false;
        }
        if (seen & bit) return false;
        if (!pp_url_decode(body + equals + 1, end - equals - 1, value, value_size)) {
            return false;
        }
        seen |= bit;
        cursor = end + 1;
    }
    if ((seen & 0x07u) != 0x07u) return false;
    if (!pp_netcfg_valid(&decoded)) return false;
    *out = decoded;
    return true;
}
