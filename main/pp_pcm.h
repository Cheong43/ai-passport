// main/pp_pcm.h
// Byte-stream ring buffer and level meter for 16 kHz PCM16 mono audio.
// Pure C; the device supplies the storage so the buffer lives in static RAM.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// One 20 ms frame at 16 kHz, 16-bit mono: the gateway's fixed uplink unit.
#define PP_PCM_FRAME_SAMPLES 320u
#define PP_PCM_FRAME_BYTES (PP_PCM_FRAME_SAMPLES * 2u)
#define PP_PCM_SAMPLE_RATE 16000u

typedef struct {
    uint8_t *buffer;
    size_t capacity;      // bytes; power of two not required
    size_t head;          // index of the oldest byte
    size_t size;          // bytes stored
    uint32_t dropped;     // bytes refused because the ring was full
} pp_pcm_ring_t;

void pp_pcm_ring_init(pp_pcm_ring_t *ring, uint8_t *buffer, size_t capacity);
void pp_pcm_ring_flush(pp_pcm_ring_t *ring);
size_t pp_pcm_ring_size(const pp_pcm_ring_t *ring);
bool pp_pcm_ring_empty(const pp_pcm_ring_t *ring);

// Appends as many bytes as fit; the remainder is counted in dropped.
// Returns the number of bytes stored.
size_t pp_pcm_ring_push(pp_pcm_ring_t *ring, const uint8_t *data, size_t size);

// Removes up to `size` bytes into out. Returns the number of bytes copied.
size_t pp_pcm_ring_pop(pp_pcm_ring_t *ring, uint8_t *out, size_t size);

// Root mean square of a PCM16 little-endian buffer, 0..32768.
uint16_t pp_pcm_rms(const uint8_t *pcm, size_t bytes);

#ifdef __cplusplus
}
#endif
