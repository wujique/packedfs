/**
 * pjrfs_hash.h
 * FNV-1a 32-bit hash and hash bucket count utilities for PJRFS.
 *
 * FNV-1a 32-bit parameters:
 *   offset_basis = 0x811c9dc5
 *   prime        = 0x01000193
 *   algorithm: crc = offset_basis; for each byte: crc ^= byte; crc *= prime
 */

#ifndef PJRFS_HASH_H
#define PJRFS_HASH_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compute FNV-1a 32-bit hash over a byte buffer.
 *
 * @param data   Pointer to input data buffer.
 * @param len    Number of bytes to process.
 * @return       32-bit FNV-1a hash value.
 */
uint32_t pjrfs_fnv1a32(const void *data, size_t len);

/**
 * Compute the hash bucket count: smallest power of 2 >= file_count * 2.
 * Returns 1 when file_count is 0.
 *
 * @param file_count  Number of files in the image.
 * @return            Hash bucket count (power of 2).
 */
uint32_t pjrfs_hash_bucket_count(uint32_t file_count);

#ifdef __cplusplus
}
#endif

#endif /* PJRFS_HASH_H */
