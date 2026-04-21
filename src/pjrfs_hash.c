/**
 * pjrfs_hash.c
 * FNV-1a 32-bit hash and hash bucket count utilities for PJRFS.
 */

#include "pjrfs_hash.h"

#define FNV1A32_OFFSET_BASIS  0x811c9dc5u
#define FNV1A32_PRIME         0x01000193u

uint32_t pjrfs_fnv1a32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = FNV1A32_OFFSET_BASIS;
    size_t i;

    for (i = 0; i < len; i++) {
        crc ^= (uint32_t)p[i];
        crc *= FNV1A32_PRIME;
    }

    return crc;
}

uint32_t pjrfs_hash_bucket_count(uint32_t file_count)
{
    uint32_t n;

    if (file_count == 0u) {
        return 1u;
    }

    /* target = file_count * 2, find smallest power of 2 >= target */
    n = 1u;
    while (n < file_count * 2u) {
        n <<= 1;
    }

    return n;
}
