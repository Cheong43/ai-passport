// tests/test_pp_blob.c — NVS record seal/open round trip and corruption paths.
#include "pp_blob.h"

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
    const uint32_t magic = 0x50505231u;   // "PPR1"
    const uint8_t payload[] = "hello passport";
    uint8_t blob[64];
    uint8_t back[sizeof(payload)];

    // Known CRC-32 check value for "123456789" (IEEE 802.3).
    CHECK(pp_crc32(0, "123456789", 9) == 0xcbf43926u);

    memset(blob, 0xa5, sizeof(blob));
    const size_t total = pp_blob_seal(magic, 1, payload, sizeof(payload), blob, sizeof(blob));
    CHECK(total == PP_BLOB_HEADER_BYTES + sizeof(payload) + PP_BLOB_CRC_BYTES);
    CHECK(blob[0] == 0x31 && blob[1] == 0x52 && blob[2] == 0x50 && blob[3] == 0x50);
    CHECK(blob[4] == 1 && blob[5] == 0);
    CHECK(blob[6] == sizeof(payload) && blob[7] == 0);
    CHECK(blob[total - 1] != 0);   // CRC is not all zero for this payload

    memset(back, 0, sizeof(back));
    CHECK(pp_blob_open(blob, total, magic, 1, back, sizeof(back)));
    CHECK(memcmp(back, payload, sizeof(payload)) == 0);

    // Wrong magic, version, payload size, or truncated buffer are rejected.
    CHECK(!pp_blob_open(blob, total, magic + 1, 1, back, sizeof(back)));
    CHECK(!pp_blob_open(blob, total, magic, 2, back, sizeof(back)));
    CHECK(!pp_blob_open(blob, total, magic, 1, back, sizeof(back) - 1));
    CHECK(!pp_blob_open(blob, total - 1, magic, 1, back, sizeof(back)));
    CHECK(!pp_blob_open(blob, total + 1, magic, 1, back, sizeof(back)));
    CHECK(!pp_blob_open(blob, PP_BLOB_HEADER_BYTES + PP_BLOB_CRC_BYTES - 1, magic, 1, back, 1));

    // A single flipped bit anywhere in the record breaks the checksum.
    for (size_t i = 0; i < total; ++i) {
        uint8_t copy[64];
        memcpy(copy, blob, total);
        copy[i] ^= 0x01;
        CHECK(!pp_blob_open(copy, total, magic, 1, back, sizeof(back)));
    }

    // Capacity and argument guards.
    CHECK(pp_blob_seal(magic, 1, payload, sizeof(payload), blob, total - 1) == 0);
    CHECK(pp_blob_seal(magic, 1, NULL, 1, blob, sizeof(blob)) == 0);
    CHECK(pp_blob_seal(magic, 1, payload, 0, blob, sizeof(blob)) == 0);
    CHECK(pp_blob_seal(magic, 1, payload, PP_BLOB_MAX_PAYLOAD + 1, blob, sizeof(blob)) == 0);
    CHECK(!pp_blob_open(NULL, total, magic, 1, back, sizeof(back)));
    CHECK(!pp_blob_open(blob, total, magic, 1, NULL, sizeof(back)));

    // Empty-ish payloads of one byte still round-trip.
    const uint8_t one = 0x7f;
    uint8_t tiny[16];
    uint8_t tiny_back = 0;
    const size_t tiny_size = pp_blob_seal(magic, 7, &one, 1, tiny, sizeof(tiny));
    CHECK(tiny_size == PP_BLOB_HEADER_BYTES + 1 + PP_BLOB_CRC_BYTES);
    CHECK(pp_blob_open(tiny, tiny_size, magic, 7, &tiny_back, 1) && tiny_back == one);

    if (failures) {
        printf("test_pp_blob: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_blob: PASS\n");
    return 0;
}
