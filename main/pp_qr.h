// main/pp_qr.h
// QR code rendering for the badge: encodes text with the vendored Nayuki
// encoder and packs the modules into a 1-bit indexed LVGL image (2 colours, 1
// bit per pixel) so even the enlarged QR costs a few kilobytes of RAM.
#pragma once

#include "lvgl.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_image_dsc_t dsc;
    lv_color32_t palette[2];
    uint8_t *pixels;        // heap allocation owned by this record
    uint32_t pixels_size;
    int modules;            // QR side length in modules, 0 when not built
} pp_qr_image_t;

// Builds `text` at `scale` screen pixels per module plus a 2-module quiet
// zone. Returns false when the text does not fit or memory is short; `image`
// stays valid until pp_qr_release().
bool pp_qr_build(pp_qr_image_t *image, const char *text, unsigned scale);
void pp_qr_release(pp_qr_image_t *image);

#ifdef __cplusplus
}
#endif
