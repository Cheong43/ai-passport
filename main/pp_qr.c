// main/pp_qr.c
#include "pp_qr.h"

#include "qrcodegen.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include <string.h>

// Version 10 / ECC-L carries 271 bytes, far more than any badge payload.
#define PP_QR_MAX_VERSION 10
#define PP_QR_QUIET_MODULES 2

static uint8_t s_modules[qrcodegen_BUFFER_LEN_FOR_VERSION(PP_QR_MAX_VERSION)];
static uint8_t s_temp[qrcodegen_BUFFER_LEN_FOR_VERSION(PP_QR_MAX_VERSION)];

void pp_qr_release(pp_qr_image_t *image) {
    if (!image) return;
    free(image->pixels);
    memset(image, 0, sizeof(*image));
}

bool pp_qr_build(pp_qr_image_t *image, const char *text, unsigned scale) {
    if (!image || !text || !*text || scale < 1 || scale > 8) return false;
    pp_qr_release(image);

    if (!qrcodegen_encodeText(text, s_temp, s_modules, qrcodegen_Ecc_LOW,
                              qrcodegen_VERSION_MIN, PP_QR_MAX_VERSION,
                              qrcodegen_Mask_AUTO, true)) {
        return false;
    }
    const int modules = qrcodegen_getSize(s_modules);
    if (modules <= 0) return false;

    const int side_modules = modules + 2 * PP_QR_QUIET_MODULES;
    const uint32_t side_px = (uint32_t)side_modules * scale;
    const uint32_t stride = lv_draw_buf_width_to_stride(side_px, LV_COLOR_FORMAT_I1);
    const uint32_t bitmap_size = stride * side_px;
    // One block: palette (2 x lv_color32_t) then the 1-bit bitmap, which is
    // the on-wire layout LVGL expects for indexed images.
    const uint32_t total = (uint32_t)sizeof(image->palette) + bitmap_size;
    uint8_t *block = (uint8_t *)heap_caps_malloc(total, MALLOC_CAP_8BIT);
    if (!block) return false;
    uint8_t *bitmap = block + sizeof(image->palette);

    lv_color32_t palette[2] = {
        { .blue = 0xff, .green = 0xff, .red = 0xff, .alpha = 0xff },   // light
        { .blue = 0x00, .green = 0x00, .red = 0x00, .alpha = 0xff },   // dark
    };
    memcpy(block, palette, sizeof(palette));
    memset(bitmap, 0, bitmap_size);
    for (int y = 0; y < modules; ++y) {
        for (int x = 0; x < modules; ++x) {
            if (!qrcodegen_getModule(s_modules, x, y)) continue;
            const uint32_t px = (uint32_t)(x + PP_QR_QUIET_MODULES) * scale;
            const uint32_t py = (uint32_t)(y + PP_QR_QUIET_MODULES) * scale;
            for (uint32_t dy = 0; dy < scale; ++dy) {
                uint8_t *row = bitmap + (py + dy) * stride;
                for (uint32_t dx = 0; dx < scale; ++dx) {
                    const uint32_t p = px + dx;
                    row[p >> 3] |= (uint8_t)(0x80u >> (p & 7u));
                }
            }
        }
    }

    image->pixels = block;
    image->pixels_size = total;
    image->modules = modules;
    image->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    image->dsc.header.flags = 0;
    image->dsc.header.cf = LV_COLOR_FORMAT_I1;
    image->dsc.header.w = (int32_t)side_px;
    image->dsc.header.h = (int32_t)side_px;
    image->dsc.header.stride = (int32_t)stride;
    image->dsc.data = block;
    return true;
}
