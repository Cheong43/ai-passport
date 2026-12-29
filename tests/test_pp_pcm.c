// tests/test_pp_pcm.c — playback ring buffer and level meter.
#include "pp_pcm.h"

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
    uint8_t storage[10];
    pp_pcm_ring_t ring;
    uint8_t out[PP_PCM_FRAME_BYTES];

    pp_pcm_ring_init(&ring, storage, sizeof(storage));
    CHECK(pp_pcm_ring_empty(&ring) && pp_pcm_ring_size(&ring) == 0);
    CHECK(pp_pcm_ring_pop(&ring, out, sizeof(out)) == 0);

    // Push/pop across the wrap-around boundary.
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"abcdef", 6) == 6);
    CHECK(pp_pcm_ring_size(&ring) == 6);
    CHECK(pp_pcm_ring_pop(&ring, out, 4) == 4 && memcmp(out, "abcd", 4) == 0);
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"GHIJKL", 6) == 6);
    CHECK(pp_pcm_ring_size(&ring) == 8);
    CHECK(pp_pcm_ring_pop(&ring, out, sizeof(out)) == 8);
    CHECK(memcmp(out, "efGHIJKL", 8) == 0);
    CHECK(pp_pcm_ring_empty(&ring));

    // Overflow keeps what fits and counts the rest as dropped.
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"0123456789", 10) == 10);
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"xyz", 3) == 0);
    CHECK(ring.dropped == 3 && pp_pcm_ring_size(&ring) == 10);
    CHECK(pp_pcm_ring_pop(&ring, out, 3) == 3 && memcmp(out, "012", 3) == 0);
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"ABCDEF", 6) == 3);
    CHECK(ring.dropped == 6);
    CHECK(pp_pcm_ring_pop(&ring, out, sizeof(out)) == 10);
    CHECK(memcmp(out, "3456789ABC", 10) == 0);

    // Flush resets contents but keeps the storage and the drop counter.
    pp_pcm_ring_push(&ring, (const uint8_t *)"zz", 2);
    pp_pcm_ring_flush(&ring);
    CHECK(pp_pcm_ring_empty(&ring) && ring.dropped == 6);
    CHECK(pp_pcm_ring_push(&ring, (const uint8_t *)"q", 1) == 1);
    CHECK(pp_pcm_ring_pop(&ring, out, 1) == 1 && out[0] == 'q');

    // Frame-sized traffic: push three 640-byte frames, pop them in order.
    uint8_t big[PP_PCM_FRAME_BYTES * 3];
    uint8_t frame[PP_PCM_FRAME_BYTES];
    pp_pcm_ring_init(&ring, big, sizeof(big));
    for (size_t i = 0; i < PP_PCM_FRAME_BYTES; ++i) frame[i] = (uint8_t)(i & 0xffu);
    for (unsigned n = 0; n < 3; ++n) {
        frame[0] = (uint8_t)n;
        CHECK(pp_pcm_ring_push(&ring, frame, sizeof(frame)) == sizeof(frame));
    }
    for (unsigned n = 0; n < 3; ++n) {
        CHECK(pp_pcm_ring_pop(&ring, out, PP_PCM_FRAME_BYTES) == PP_PCM_FRAME_BYTES);
        CHECK(out[0] == (uint8_t)n && out[1] == 1 && out[639] == 0x7f);
    }
    CHECK(pp_pcm_ring_empty(&ring) && ring.dropped == 0);
    CHECK(PP_PCM_FRAME_BYTES == 640 && PP_PCM_FRAME_SAMPLES == 320);

    // Level meter: silence, full scale, and a known -6 dBFS square wave.
    uint8_t pcm[PP_PCM_FRAME_BYTES];
    memset(pcm, 0, sizeof(pcm));
    CHECK(pp_pcm_rms(pcm, sizeof(pcm)) == 0);
    for (size_t i = 0; i < PP_PCM_FRAME_SAMPLES; ++i) {
        const int16_t v = (int16_t)(i % 2u ? -1 : 1);
        pcm[i * 2u] = (uint8_t)((uint16_t)v & 0xffu);
        pcm[i * 2u + 1u] = (uint8_t)((uint16_t)v >> 8);
    }
    CHECK(pp_pcm_rms(pcm, sizeof(pcm)) == 1);
    for (size_t i = 0; i < PP_PCM_FRAME_SAMPLES; ++i) {
        const int16_t v = (int16_t)(i % 2u ? -23170 : 23170);
        pcm[i * 2u] = (uint8_t)((uint16_t)v & 0xffu);
        pcm[i * 2u + 1u] = (uint8_t)((uint16_t)v >> 8);
    }
    CHECK(pp_pcm_rms(pcm, sizeof(pcm)) == 23170);
    for (size_t i = 0; i < PP_PCM_FRAME_SAMPLES; ++i) {
        const int16_t v = (int16_t)(i % 2u ? 16384 : -16384);
        pcm[i * 2u] = (uint8_t)((uint16_t)v & 0xffu);
        pcm[i * 2u + 1u] = (uint8_t)((uint16_t)v >> 8);
    }
    CHECK(pp_pcm_rms(pcm, sizeof(pcm)) == 16384);
    CHECK(pp_pcm_rms(NULL, 10) == 0 && pp_pcm_rms(pcm, 1) == 0);

    if (failures) {
        printf("test_pp_pcm: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pp_pcm: PASS\n");
    return 0;
}
