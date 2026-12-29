// main/pp_profile.h
// Work badge identity. Stored as a versioned NVS record so the owner can
// change it without reflashing; the defaults describe the repository owner.
// Pure C (no ESP-IDF) so validation is host-testable.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_PROFILE_NAME_MAX 31u
#define PP_PROFILE_HANDLE_MAX 31u
#define PP_PROFILE_TITLE_MAX 31u
#define PP_PROFILE_BADGE_ID_MAX 15u
#define PP_PROFILE_QR_MAX 95u

typedef struct {
    char name[PP_PROFILE_NAME_MAX + 1];
    char handle[PP_PROFILE_HANDLE_MAX + 1];   // GitHub login without '@'
    char title[PP_PROFILE_TITLE_MAX + 1];
    char badge_id[PP_PROFILE_BADGE_ID_MAX + 1];
    char qr_text[PP_PROFILE_QR_MAX + 1];      // encoded by the badge QR code
} pp_profile_t;

void pp_profile_defaults(pp_profile_t *profile);
bool pp_profile_valid(const pp_profile_t *profile);

// Writes the first letters of up to two words of `name` into out as "ZL".
// Returns the number of letters written (0 when name is empty).
unsigned pp_profile_initials(const char *name, char out[3]);

#ifdef __cplusplus
}
#endif
