// main/pp_pcm.c
#include "pp_pcm.h"

#include <string.h>

void pp_pcm_ring_init(pp_pcm_ring_t *ring, uint8_t *buffer, size_t capacity) {
    if (!ring) return;
    ring->buffer = buffer;
    ring->capacity = buffer ? capacity : 0;
    ring->head = 0;
    ring->size = 0;
    ring->dropped = 0;
}

void pp_pcm_ring_flush(pp_pcm_ring_t *ring) {
    if (!ring) return;
    ring->head = 0;
    ring->size = 0;
}

size_t pp_pcm_ring_size(const pp_pcm_ring_t *ring) {
    return ring ? ring->size : 0;
}

bool pp_pcm_ring_empty(const pp_pcm_ring_t *ring) {
    return pp_pcm_ring_size(ring) == 0;
}

size_t pp_pcm_ring_push(pp_pcm_ring_t *ring, const uint8_t *data, size_t size) {
    if (!ring || !ring->buffer || !data) return 0;
    const size_t free_bytes = ring->capacity - ring->size;
    const size_t store = size < free_bytes ? size : free_bytes;
    ring->dropped += (uint32_t)(size - store);

    size_t tail = (ring->head + ring->size) % ring->capacity;
    size_t first = ring->capacity - tail;
    if (first > store) first = store;
    memcpy(ring->buffer + tail, data, first);
    if (store > first) memcpy(ring->buffer, data + first, store - first);
    ring->size += store;
    return store;
}

size_t pp_pcm_ring_pop(pp_pcm_ring_t *ring, uint8_t *out, size_t size) {
    if (!ring || !out || ring->size == 0) return 0;
    const size_t take = size < ring->size ? size : ring->size;
    size_t first = ring->capacity - ring->head;
    if (first > take) first = take;
    memcpy(out, ring->buffer + ring->head, first);
    if (take > first) memcpy(out + first, ring->buffer, take - first);
    ring->head = (ring->head + take) % ring->capacity;
    ring->size -= take;
    return take;
}

uint16_t pp_pcm_rms(const uint8_t *pcm, size_t bytes) {
    if (!pcm) return 0;
    const size_t samples = bytes / 2u;
    if (samples == 0) return 0;
    uint64_t sum = 0;
    for (size_t i = 0; i < samples; ++i) {
        const uint16_t raw = (uint16_t)pcm[i * 2u] | ((uint16_t)pcm[i * 2u + 1u] << 8);
        const int32_t sample = (int16_t)raw;
        sum += (uint64_t)((int64_t)sample * sample);
    }
    const uint64_t mean = sum / samples;
    if (mean == 0) return 0;
    // Integer square root by binary search; avoids pulling in libm.
    uint64_t lo = 0, hi = 32768ull;
    while (lo < hi) {
        const uint64_t mid = (lo + hi + 1) / 2;
        if (mid * mid <= mean) lo = mid;
        else hi = mid - 1;
    }
    return (uint16_t)lo;
}
