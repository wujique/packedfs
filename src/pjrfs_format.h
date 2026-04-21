#ifndef PJRFS_FORMAT_H
#define PJRFS_FORMAT_H

#include <stdint.h>

/* Magic: "PJRF" */
#define PJRFS_MAGIC_0  0x50
#define PJRFS_MAGIC_1  0x4A
#define PJRFS_MAGIC_2  0x52
#define PJRFS_MAGIC_3  0x46

#define PJRFS_VERSION_MAJOR  1
#define PJRFS_VERSION_MINOR  0

#define PJRFS_TYPE_FILE  1
#define PJRFS_TYPE_DIR   2

/* Align x up to 32-byte boundary */
#define PJRFS_ALIGN32(x)  (((uint32_t)(x) + 31u) & ~31u)

/* Maximum file name length including null terminator */
#define PJRFS_MAX_NAME_LEN  128

/* -----------------------------------------------------------------------
 * Superblock (32 bytes, little-endian)
 * Layout: magic(4) ver_major(1) ver_minor(1) flags(2)
 *         file_count(4) hash_offset(4) hash_bucket_cnt(4)
 *         dirent_offset(4) data_offset(4) crc32(4)
 * = 4+1+1+2+4+4+4+4+4+4 = 32 bytes
 * CRC32 covers bytes [0..27] (first 28 bytes)
 * ----------------------------------------------------------------------- */
typedef struct __attribute__((packed)) {
    uint8_t  magic[4];          /* "PJRF" */
    uint8_t  version_major;     /* 1 */
    uint8_t  version_minor;     /* 0 */
    uint16_t flags;             /* reserved, 0 */
    uint32_t file_count;        /* total number of files */
    uint32_t hash_offset;       /* offset of hash index area (32-byte aligned) */
    uint32_t hash_bucket_cnt;   /* number of hash buckets */
    uint32_t dirent_offset;     /* offset of directory entry array (32-byte aligned) */
    uint32_t data_offset;       /* offset of file data area (32-byte aligned) */
    uint32_t crc32;             /* CRC32 of bytes [0..27] */
} pjrfs_superblock_t;           /* 32 bytes */

/* -----------------------------------------------------------------------
 * Hash index entry (8 bytes, little-endian)
 * ----------------------------------------------------------------------- */
typedef struct __attribute__((packed)) {
    uint32_t dirent_offset;     /* offset of dirent in image; 0 = empty bucket */
    uint32_t next_offset;       /* next dirent offset in collision chain; 0 = end */
} pjrfs_hash_entry_t;           /* 8 bytes */

/* -----------------------------------------------------------------------
 * Directory entry fixed header (32 bytes, little-endian)
 * Followed by name_len bytes of filename (including '\0'),
 * then padding to 32-byte alignment.
 * CRC16 covers bytes [0..29] of the fixed header.
 * ----------------------------------------------------------------------- */
typedef struct __attribute__((packed)) {
    uint32_t data_offset;       /* absolute offset of file data in image (32-byte aligned) */
    uint32_t file_size;         /* file size in bytes */
    uint32_t name_hash;         /* FNV-1a 32-bit hash of filename */
    uint16_t name_len;          /* filename length including '\0', <= 128 */
    uint8_t  type;              /* PJRFS_TYPE_FILE = 1 */
    uint8_t  reserved;          /* 0 */
    uint32_t next_collision;    /* next dirent offset in collision chain; 0 = end */
    uint16_t crc16;             /* CRC16 of bytes [0..29] of this header */
    uint16_t reserved2;         /* 0 */
    uint8_t  pad[8];            /* padding to make header exactly 32 bytes */
    /* followed by: name_len bytes of filename, then padding to 32-byte alignment */
} pjrfs_raw_dirent_t;           /* 32 bytes */

#endif /* PJRFS_FORMAT_H */
