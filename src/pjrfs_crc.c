/**
 * pjrfs_crc.c
 * CRC utility functions for PJRFS.
 *
 * CRC32: IEEE polynomial 0xEDB88320 (reflected), initial value 0xFFFFFFFF,
 *        final XOR 0xFFFFFFFF.
 * CRC16: CCITT polynomial 0x8408 (reflected), initial value 0xFFFF,
 *        no final XOR.
 */

#include "pjrfs_crc.h"

/* -------------------------------------------------------------------------
 * CRC32 (IEEE 802.3, polynomial 0xEDB88320, reflected)
 * ------------------------------------------------------------------------- */

uint32_t pjrfs_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;

    for (i = 0; i < len; i++) {
        uint8_t byte = p[i];
        uint32_t b;
        int bit;
        for (bit = 0; bit < 8; bit++) {
            b = (crc ^ byte) & 1u;
            crc >>= 1;
            if (b) {
                crc ^= 0xEDB88320u;
            }
            byte >>= 1;
        }
    }

    return crc ^ 0xFFFFFFFFu;
}

/* -------------------------------------------------------------------------
 * CRC16-CCITT (polynomial 0x8408, reflected, initial value 0xFFFF)
 * No final XOR.
 * ------------------------------------------------------------------------- */

uint16_t pjrfs_crc16(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint16_t crc = 0xFFFFu;
    size_t i;

    for (i = 0; i < len; i++) {
        uint8_t byte = p[i];
        int bit;
        for (bit = 0; bit < 8; bit++) {
            uint16_t b = (crc ^ byte) & 1u;
            crc >>= 1;
            if (b) {
                crc ^= 0x8408u;
            }
            byte >>= 1;
        }
    }

    return crc;
}
