/**
 * pjrfs_crc.h
 * CRC utility functions for PJRFS.
 *
 * CRC32: IEEE polynomial 0xEDB88320 (reflected), initial value 0xFFFFFFFF
 * CRC16: CCITT polynomial 0x8408 (reflected), initial value 0xFFFF
 */

#ifndef PJRFS_CRC_H
#define PJRFS_CRC_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Compute CRC32 (IEEE 802.3, polynomial 0xEDB88320, reflected).
 *
 * @param data   Pointer to input data buffer.
 * @param len    Number of bytes to process.
 * @return       32-bit CRC value.
 */
uint32_t pjrfs_crc32(const void *data, size_t len);

/**
 * Compute CRC16-CCITT (polynomial 0x8408, reflected, initial value 0xFFFF).
 *
 * @param data   Pointer to input data buffer.
 * @param len    Number of bytes to process.
 * @return       16-bit CRC value.
 */
uint16_t pjrfs_crc16(const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* PJRFS_CRC_H */
