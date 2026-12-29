// tests/test_pp_config.c — badge profile defaults and setup-form validation.
#include "pp_netcfg.h"
#include "pp_profile.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

int main(void) {
    pp_profile_t profile;
    pp_profile_defaults(&profile);
    CHECK(pp_profile_valid(&profile));
    CHECK(strcmp(profile.name, "Zhichang Lin") == 0);
    CHECK(strcmp(profile.handle, "Cheong43") == 0);
    CHECK(strcmp(profile.qr_text, "https://github.com/Cheong43") == 0);
    char initials[3];
    CHECK(pp_profile_initials("Zhichang Lin", initials) == 2 && strcmp(initials, "ZL") == 0);
    CHECK(pp_profile_initials("cheong43", initials) == 1 && strcmp(initials, "C") == 0);
    CHECK(pp_profile_initials("  ada   lovelace", initials) == 2 && strcmp(initials, "AL") == 0);
    CHECK(pp_profile_initials("", initials) == 0 && initials[0] == '\0');
    CHECK(pp_profile_initials(NULL, initials) == 0);

    // Invalid records: empty fields, control characters, unterminated strings.
    pp_profile_t bad = profile;
    bad.name[0] = '\0';
    CHECK(!pp_profile_valid(&bad));
    bad = profile;
    bad.handle[5] = '\n';
    CHECK(!pp_profile_valid(&bad));
    bad = profile;
    for (size_t i = 0; i < sizeof(bad.title); ++i) bad.title[i] = 'x';
    CHECK(!pp_profile_valid(&bad));
    CHECK(!pp_profile_valid(NULL));

    // URL decoding.
    char out[32];
    CHECK(pp_url_decode("a+b%20c%2Fd", 11, out, sizeof(out)) && strcmp(out, "a b c/d") == 0);
    CHECK(pp_url_decode("", 0, out, sizeof(out)) && out[0] == '\0');
    CHECK(!pp_url_decode("%", 1, out, sizeof(out)));
    CHECK(!pp_url_decode("%4", 2, out, sizeof(out)));
    CHECK(!pp_url_decode("%zz", 3, out, sizeof(out)));
    CHECK(!pp_url_decode("%00", 3, out, sizeof(out)));
    CHECK(!pp_url_decode("%1b", 3, out, sizeof(out)));
    CHECK(!pp_url_decode("abcdef", 6, out, 4));
    CHECK(!pp_url_decode(NULL, 1, out, sizeof(out)));

    // Gateway URL rules.
    CHECK(pp_gateway_url_valid("ws://192.168.1.20:8788/passport?token=abcdefghijklmnopqrstuvwxyz012345"));
    CHECK(pp_gateway_url_valid("ws://passport.local/passport?token=abc-DEF_123~.%2F"));
    CHECK(!pp_gateway_url_valid("wss://192.168.1.20:8788/passport?token=abc"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20:8788/passport"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20:8788/passport?tok=abc"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20:8788/other?token=abc"));
    CHECK(!pp_gateway_url_valid("ws://user:pw@192.168.1.20/passport?token=abc"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20:99999/passport?token=abc"));
    CHECK(!pp_gateway_url_valid("ws://:8788/passport?token=abc"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20/passport?token=abc#frag"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20/passport?token="));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20/passport?token=ab c"));
    CHECK(!pp_gateway_url_valid("ws://192.168.1.20/passport?token=abc&x=1"));
    CHECK(!pp_gateway_url_valid("ws:///passport?token=abc"));
    CHECK(!pp_gateway_url_valid(NULL));
    CHECK(!pp_gateway_url_valid(""));

    // Heatmap URL rules (plain HTTP on the LAN, fixed path, query allowed).
    CHECK(pp_http_url_valid("http://192.168.1.20:8790/heatmap.json"));
    CHECK(pp_http_url_valid("http://192.168.1.20/heatmap.json?user=Cheong43"));
    CHECK(!pp_http_url_valid("https://192.168.1.20:8790/heatmap.json"));
    CHECK(!pp_http_url_valid("http://192.168.1.20:8790/other.json"));
    CHECK(!pp_http_url_valid("http://192.168.1.20:8790/"));
    CHECK(!pp_http_url_valid("http://192.168.1.20:8790"));
    CHECK(!pp_http_url_valid("http://a b/heatmap.json"));

    // The setup form: all four fields once, password optional (open network).
    pp_netcfg_t cfg;
    const char *form = "ssid=Home+5G&password=hunter2hunter2&gateway=ws%3A%2F%2F192.168.1.20%3A8788%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%3A8790%2Fheatmap.json";
    CHECK(pp_netcfg_parse_form(form, strlen(form), &cfg));
    CHECK(strcmp(cfg.ssid, "Home 5G") == 0);
    CHECK(strcmp(cfg.password, "hunter2hunter2") == 0);
    CHECK(strcmp(cfg.gateway, "ws://192.168.1.20:8788/passport?token=abcdefghijklmnopqrstuvwxyz012345") == 0);
    CHECK(strcmp(cfg.heatmap, "http://192.168.1.20:8790/heatmap.json") == 0);
    CHECK(pp_netcfg_valid(&cfg));

    const char *open = "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json";
    CHECK(pp_netcfg_parse_form(open, strlen(open), &cfg) && cfg.password[0] == '\0');

    const char *bad_forms[] = {
        "ssid=Lab&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json",  // missing password key
        "ssid=Lab&password=short&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json",  // 5-char password
        "ssid=&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json",  // empty ssid
        "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabc&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json&ssid=Other",  // duplicate
        "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabc",  // missing heatmap
        "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabc&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json&extra=1",  // unknown key
        "ssid",                                           // no '='
        "=x&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345&heatmap=http%3A%2F%2F192.168.1.20%2Fheatmap.json",  // empty key
        "",                                               // empty body
    };
    for (size_t i = 0; i < sizeof(bad_forms) / sizeof(bad_forms[0]); ++i) {
        CHECK(!pp_netcfg_parse_form(bad_forms[i], strlen(bad_forms[i]), &cfg));
    }
    CHECK(!pp_netcfg_parse_form(form, strlen(form), NULL));
    CHECK(!pp_netcfg_valid(NULL));

    if (failures) {
        printf("test_pp_config: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_config: PASS\n");
    return 0;
}
