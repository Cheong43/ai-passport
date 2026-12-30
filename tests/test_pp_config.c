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

    // Habit fields: empty name falls back to the default, goal 1..7 or 0.
    pp_netcfg_t cfg;
    const char *gw = "ws%3A%2F%2F192.168.1.20%3A8788%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345";
    const char *heatmap = "http%3A%2F%2F192.168.1.20%3A8790%2Fheatmap.json";

    // The setup form: ssid, password and gateway exactly once (password may be
    // empty); habit and target are optional.
    char form[600];
    snprintf(form, sizeof(form), "ssid=Home+5G&password=hunter2hunter2&gateway=%s&habit=Morning+run&target=5", gw);
    CHECK(pp_netcfg_parse_form(form, strlen(form), &cfg));
    CHECK(strcmp(cfg.ssid, "Home 5G") == 0 && strcmp(cfg.password, "hunter2hunter2") == 0);
    CHECK(strcmp(cfg.gateway, "ws://192.168.1.20:8788/passport?token=abcdefghijklmnopqrstuvwxyz012345") == 0);
    CHECK(strcmp(cfg.habit, "Morning run") == 0 && cfg.target_per_week == 5);
    CHECK(pp_netcfg_valid(&cfg));

    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s", gw);
    CHECK(pp_netcfg_parse_form(form, strlen(form), &cfg) && cfg.password[0] == '\0');
    CHECK(cfg.habit[0] == '\0' && cfg.target_per_week == 0 && pp_netcfg_valid(&cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&target=7&habit=", gw);
    CHECK(pp_netcfg_parse_form(form, strlen(form), &cfg) && cfg.target_per_week == 7);

    // The old heatmap field is now unknown and rejected.
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&heatmap=%s", gw, heatmap);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&target=8", gw);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&target=0", gw);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&target=5&target=6", gw);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&target=abc", gw);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));
    snprintf(form, sizeof(form), "ssid=Lab&password=&gateway=%s&habit=%%0A", gw);
    CHECK(!pp_netcfg_parse_form(form, strlen(form), &cfg));

    const char *bad_forms[] = {
        "ssid=Lab&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345",  // missing password key
        "ssid=Lab&password=short&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345",  // 5-char password
        "ssid=&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabcdefghijklmnopqrstuvwxyz012345",  // empty ssid
        "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabc&ssid=Other",  // duplicate
        "ssid=Lab&password=&gateway=ws%3A%2F%2F192.168.1.20%2Fpassport%3Ftoken%3Dabc&extra=1",  // unknown key
        "ssid",                                           // no '='
        "",                                               // empty body
    };
    for (size_t i = 0; i < sizeof(bad_forms) / sizeof(bad_forms[0]); ++i) {
        CHECK(!pp_netcfg_parse_form(bad_forms[i], strlen(bad_forms[i]), &cfg));
    }
    CHECK(!pp_netcfg_parse_form(form, strlen(form), NULL));
    CHECK(!pp_netcfg_valid(NULL));

    // A record with a control character or an out-of-range goal is invalid.
    pp_netcfg_t bad_cfg = cfg;
    bad_cfg.target_per_week = 8;
    CHECK(!pp_netcfg_valid(&bad_cfg));
    bad_cfg = cfg;
    bad_cfg.habit[0] = '\t';
    CHECK(!pp_netcfg_valid(&bad_cfg));

    if (failures) {
        printf("test_pp_config: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_config: PASS\n");
    return 0;
}
