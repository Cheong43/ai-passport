// tests/test_pp_qr.c — smoke test for the vendored QR encoder and the module
// layout the badge screen assumes (version 2 for a profile URL).
#include "qrcodegen.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define EXPECT(cond) do { \
    if (!(cond)) { \
        ++failures; \
        printf("%s:%d: EXPECT failed: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

int main(void) {
    static uint8_t modules[qrcodegen_BUFFER_LEN_MAX];
    static uint8_t temp[qrcodegen_BUFFER_LEN_MAX];

    const char *url = "https://github.com/Cheong43";
    EXPECT(qrcodegen_encodeText(url, temp, modules, qrcodegen_Ecc_LOW,
                                qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                qrcodegen_Mask_AUTO, true));
    const int size = qrcodegen_getSize(modules);
    EXPECT(size == 25);   // 28 characters at ECC-L fit in version 2
    // Finder patterns: a 7x7 dark border at three corners with a light ring
    // around it, so the modules at (0,0) and (6,6) are dark and (7,7) is light.
    EXPECT(qrcodegen_getModule(modules, 0, 0));
    EXPECT(qrcodegen_getModule(modules, 6, 0));
    EXPECT(qrcodegen_getModule(modules, 0, 6));
    EXPECT(qrcodegen_getModule(modules, 6, 6));
    EXPECT(qrcodegen_getModule(modules, 3, 3));
    EXPECT(!qrcodegen_getModule(modules, 7, 7));
    EXPECT(qrcodegen_getModule(modules, size - 1, 0));
    EXPECT(qrcodegen_getModule(modules, size - 7, 6));
    EXPECT(qrcodegen_getModule(modules, 0, size - 1));
    EXPECT(qrcodegen_getModule(modules, 6, size - 7));
    // Timing pattern alternates along row 6.
    for (int i = 8; i < size - 8; ++i) {
        EXPECT(qrcodegen_getModule(modules, i, 6) == (i % 2 == 0));
    }

    // A long badge payload is refused instead of overflowing.
    char long_text[qrcodegen_BUFFER_LEN_MAX + 8];
    memset(long_text, 'a', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = '\0';
    EXPECT(!qrcodegen_encodeText(long_text, temp, modules, qrcodegen_Ecc_LOW,
                                 qrcodegen_VERSION_MIN, 10, qrcodegen_Mask_AUTO, true));
    // Version limits are explicit so the badge can size its buffer.
    EXPECT(qrcodegen_BUFFER_LEN_FOR_VERSION(10) >
           qrcodegen_BUFFER_LEN_FOR_VERSION(2));

    if (failures) {
        printf("test_pp_qr: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_qr: PASS\n");
    return 0;
}
