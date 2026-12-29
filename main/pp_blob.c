// main/pp_blob.c
#include "pp_blob.h"

#include <string.h>

uint32_t pp_crc32(uint32_t seed, const void *data, size_t size) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = ~seed;
    for (size_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

static void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint16_t get_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

size_t pp_blob_bytes_for(size_t payload_size) {
    if (payload_size > PP_BLOB_MAX_PAYLOAD) return 0;
    return PP_BLOB_HEADER_BYTES + payload_size + PP_BLOB_CRC_BYTES;
}

size_t pp_blob_seal(uint32_t magic, uint16_t version, const void *payload,
                    size_t payload_size, void *blob, size_t blob_capacity) {
    if (!payload || !blob || payload_size == 0) return 0;
    const size_t total = pp_blob_bytes_for(payload_size);
    if (total == 0 || blob_capacity < total) return 0;

    uint8_t *out = (uint8_t *)blob;
    put_le32(out + 0, magic);
    put_le16(out + 4, version);
    put_le16(out + 6, (uint16_t)payload_size);
    memcpy(out + PP_BLOB_HEADER_BYTES, payload, payload_size);
    const uint32_t crc = pp_crc32(0, out, PP_BLOB_HEADER_BYTES + payload_size);
    put_le32(out + PP_BLOB_HEADER_BYTES + payload_size, crc);
    return total;
}

bool pp_blob_open(const void *blob, size_t blob_size, uint32_t magic,
                  uint16_t version, void *payload, size_t payload_size) {
    if (!blob || !payload || payload_size == 0) return false;
    if (blob_size < PP_BLOB_HEADER_BYTES + PP_BLOB_CRC_BYTES) return false;
    const uint8_t *in = (const uint8_t *)blob;
    const size_t body = PP_BLOB_HEADER_BYTES + payload_size;
    if (blob_size != body + PP_BLOB_CRC_BYTES) return false;
    if (get_le32(in + 0) != magic) return false;
    if (get_le16(in + 4) != version) return false;
    if (get_le16(in + 6) != payload_size) return false;
    const uint32_t stored = get_le32(in + body);
    if (stored != pp_crc32(0, in, body)) return false;
    memcpy(payload, in + PP_BLOB_HEADER_BYTES, payload_size);
    return true;
}
