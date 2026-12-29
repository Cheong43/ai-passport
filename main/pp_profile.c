// main/pp_profile.c
#include "pp_profile.h"

#include <ctype.h>
#include <string.h>

static void copy_field(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void pp_profile_defaults(pp_profile_t *profile) {
    if (!profile) return;
    memset(profile, 0, sizeof(*profile));
    copy_field(profile->name, sizeof(profile->name), "Zhichang Lin");
    copy_field(profile->handle, sizeof(profile->handle), "Cheong43");
    copy_field(profile->title, sizeof(profile->title), "AI Passport Owner");
    copy_field(profile->badge_id, sizeof(profile->badge_id), "GH-13105267");
    copy_field(profile->qr_text, sizeof(profile->qr_text), "https://github.com/Cheong43");
}

static bool bounded_text(const char *text, size_t max) {
    size_t n = 0;
    while (n < max + 1 && text[n]) ++n;
    if (n == 0 || n > max) return false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

bool pp_profile_valid(const pp_profile_t *profile) {
    if (!profile) return false;
    if (!bounded_text(profile->name, PP_PROFILE_NAME_MAX)) return false;
    if (!bounded_text(profile->handle, PP_PROFILE_HANDLE_MAX)) return false;
    if (!bounded_text(profile->title, PP_PROFILE_TITLE_MAX)) return false;
    if (!bounded_text(profile->badge_id, PP_PROFILE_BADGE_ID_MAX)) return false;
    return bounded_text(profile->qr_text, PP_PROFILE_QR_MAX);
}

unsigned pp_profile_initials(const char *name, char out[3]) {
    if (!out) return 0;
    out[0] = out[1] = out[2] = '\0';
    if (!name) return 0;
    unsigned count = 0;
    bool at_word_start = true;
    for (const unsigned char *p = (const unsigned char *)name; *p && count < 2; ++p) {
        if (isspace(*p)) {
            at_word_start = true;
            continue;
        }
        if (at_word_start) {
            out[count++] = (char)toupper(*p);
            at_word_start = false;
        }
    }
    return count;
}
