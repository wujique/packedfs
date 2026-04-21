"""
PJRFS image format constants and struct pack/unpack helpers.
All multi-byte fields are little-endian.
"""

import struct

# Magic bytes: "PJRF"
PJRFS_MAGIC = b'PJRF'

PJRFS_VERSION_MAJOR = 1
PJRFS_VERSION_MINOR = 0

PJRFS_TYPE_FILE = 1
PJRFS_TYPE_DIR  = 2

PJRFS_MAX_NAME_LEN = 128  # including null terminator


# ---------------------------------------------------------------------------
# Alignment helper
# ---------------------------------------------------------------------------

def align32(x: int) -> int:
    """Round x up to the next 32-byte boundary."""
    return (x + 31) & ~31


# ---------------------------------------------------------------------------
# Superblock  (32 bytes, little-endian)
# magic(4) ver_major(1) ver_minor(1) flags(2)
# file_count(4) hash_offset(4) hash_bucket_cnt(4)
# dirent_offset(4) data_offset(4) crc32(4)
# = 4+1+1+2+4+4+4+4+4+4 = 32 bytes
# CRC32 covers bytes [0..27]
# ---------------------------------------------------------------------------

SUPERBLOCK_FMT     = '<4sBBHIIIIII'
SUPERBLOCK_SIZE    = struct.calcsize(SUPERBLOCK_FMT)
SUPERBLOCK_CRC_LEN = 28

assert SUPERBLOCK_SIZE == 32, f"Superblock size mismatch: {SUPERBLOCK_SIZE}"


def pack_superblock(file_count: int, hash_offset: int, hash_bucket_cnt: int,
                    dirent_offset: int, data_offset: int,
                    crc32: int) -> bytes:
    return struct.pack(
        SUPERBLOCK_FMT,
        PJRFS_MAGIC,
        PJRFS_VERSION_MAJOR,
        PJRFS_VERSION_MINOR,
        0,               # flags
        file_count,
        hash_offset,
        hash_bucket_cnt,
        dirent_offset,
        data_offset,
        crc32,
    )


def unpack_superblock(data: bytes) -> dict:
    (magic, ver_major, ver_minor, flags,
     file_count, hash_offset, hash_bucket_cnt,
     dirent_offset, data_offset, crc32) = struct.unpack(
        SUPERBLOCK_FMT, data[:SUPERBLOCK_SIZE]
    )
    return {
        'magic': magic,
        'version_major': ver_major,
        'version_minor': ver_minor,
        'flags': flags,
        'file_count': file_count,
        'hash_offset': hash_offset,
        'hash_bucket_cnt': hash_bucket_cnt,
        'dirent_offset': dirent_offset,
        'data_offset': data_offset,
        'crc32': crc32,
    }


# ---------------------------------------------------------------------------
# Hash index entry  (8 bytes, little-endian)
# dirent_offset(4) next_offset(4)
# ---------------------------------------------------------------------------

HASH_ENTRY_FMT  = '<II'
HASH_ENTRY_SIZE = struct.calcsize(HASH_ENTRY_FMT)

assert HASH_ENTRY_SIZE == 8


def pack_hash_entry(dirent_offset: int, next_offset: int) -> bytes:
    return struct.pack(HASH_ENTRY_FMT, dirent_offset, next_offset)


def unpack_hash_entry(data: bytes) -> dict:
    dirent_offset, next_offset = struct.unpack(HASH_ENTRY_FMT, data[:HASH_ENTRY_SIZE])
    return {'dirent_offset': dirent_offset, 'next_offset': next_offset}


# ---------------------------------------------------------------------------
# Directory entry fixed header  (32 bytes, little-endian)
# data_offset(4) file_size(4) name_hash(4) name_len(2) type(1) reserved(1)
# next_collision(4) crc16(2) reserved2(2) pad(8)
# = 4+4+4+2+1+1+4+2+2+8 = 32 bytes
# CRC16 covers bytes [0..29]
# Followed by name_len bytes of filename (incl '\0'), padded to 32-byte align
# ---------------------------------------------------------------------------

DIRENT_HDR_FMT  = '<IIIHBBIHH8s'
DIRENT_HDR_SIZE = struct.calcsize(DIRENT_HDR_FMT)
DIRENT_CRC_LEN  = 30

assert DIRENT_HDR_SIZE == 32, f"Dirent header size mismatch: {DIRENT_HDR_SIZE}"


def pack_dirent_header(data_offset: int, file_size: int, name_hash: int,
                       name_len: int, entry_type: int, next_collision: int,
                       crc16: int) -> bytes:
    return struct.pack(
        DIRENT_HDR_FMT,
        data_offset,
        file_size,
        name_hash,
        name_len,
        entry_type,
        0,              # reserved
        next_collision,
        crc16,
        0,              # reserved2
        b'\x00' * 8,    # pad to 32 bytes
    )


def unpack_dirent_header(data: bytes) -> dict:
    (data_offset, file_size, name_hash, name_len, entry_type,
     _reserved, next_collision, crc16, _reserved2, _pad) = struct.unpack(
        DIRENT_HDR_FMT, data[:DIRENT_HDR_SIZE]
    )
    return {
        'data_offset': data_offset,
        'file_size': file_size,
        'name_hash': name_hash,
        'name_len': name_len,
        'type': entry_type,
        'next_collision': next_collision,
        'crc16': crc16,
    }


# ---------------------------------------------------------------------------
# CRC utilities
# ---------------------------------------------------------------------------

def crc32(data: bytes) -> int:
    """
    Compute CRC32 (IEEE 802.3, polynomial 0xEDB88320, reflected).
    Initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF.
    Matches pjrfs_crc32() in pjrfs_crc.c.
    """
    crc = 0xFFFFFFFF
    for byte in data:
        for _ in range(8):
            b = (crc ^ byte) & 1
            crc >>= 1
            if b:
                crc ^= 0xEDB88320
            byte >>= 1
    return crc ^ 0xFFFFFFFF


def crc16(data: bytes) -> int:
    """
    Compute CRC16-CCITT (polynomial 0x8408, reflected).
    Initial value 0xFFFF, no final XOR.
    Matches pjrfs_crc16() in pjrfs_crc.c.
    """
    crc = 0xFFFF
    for byte in data:
        for _ in range(8):
            b = (crc ^ byte) & 1
            crc >>= 1
            if b:
                crc ^= 0x8408
            byte >>= 1
    return crc


# ---------------------------------------------------------------------------
# FNV-1a 32-bit hash
# ---------------------------------------------------------------------------

FNV1A32_OFFSET_BASIS = 0x811c9dc5
FNV1A32_PRIME        = 0x01000193


def fnv1a32(data: bytes) -> int:
    """
    Compute FNV-1a 32-bit hash.
    Matches pjrfs_fnv1a32() in pjrfs_hash.c.
    """
    crc = FNV1A32_OFFSET_BASIS
    for byte in data:
        crc ^= byte
        crc = (crc * FNV1A32_PRIME) & 0xFFFFFFFF
    return crc


def hash_bucket_count(file_count: int) -> int:
    """
    Return the smallest power of 2 >= file_count * 2.
    Returns 1 when file_count is 0.
    Matches pjrfs_hash_bucket_count() in pjrfs_hash.c.
    """
    if file_count == 0:
        return 1
    n = 1
    while n < file_count * 2:
        n <<= 1
    return n
