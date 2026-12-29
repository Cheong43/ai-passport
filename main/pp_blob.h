// main/pp_blob.h
// Versioned, checksummed record layout for NVS blobs.
// Pure C (no ESP-IDF) so the seal/open round trip and corruption paths are
// covered on the host. Layout, little-endian, packed:
//   [0..3]  magic     application-chosen tag, e.g. 'P','P','R','1'
//   [4..5]  version   record version; bump when the payload changes
//   [6..7]  payload size in bytes
//   [8..]   payload
//   [last 4] CRC-32 (IEEE 802.3, reflected) over magic..payload
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_BLOB_HEADER_BYTES 8u
#define PP_BLOB_CRC_BYTES 4u
#define PP_BLOB_MAX_PAYLOAD 2048u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_size;
} pp_blob_header_t;

uint32_t pp_crc32(uint32_t seed, const void *data, size_t size);

// Serializes payload into blob (which must hold PP_BLOB_BYTES_FOR(payload_size)
// bytes) and returns the total size, or 0 on invalid arguments.
size_t pp_blob_bytes_for(size_t payload_size);
size_t pp_blob_seal(uint32_t magic, uint16_t version, const void *payload,
                    size_t payload_size, void *blob, size_t blob_capacity);

// Validates magic, version, size and CRC, then copies the payload out.
// Returns false without touching payload when anything does not match.
bool pp_blob_open(const void *blob, size_t blob_size, uint32_t magic,
                  uint16_t version, void *payload, size_t payload_size);

#ifdef __cplusplus
}
#endif
