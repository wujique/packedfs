"""
PJRFS unpacker: parse a PJRFS image and extract all files to a target directory.
"""

import os
import sys
from image_format import (
    PJRFS_MAGIC,
    PJRFS_VERSION_MAJOR,
    PJRFS_VERSION_MINOR,
    PJRFS_TYPE_FILE,
    SUPERBLOCK_SIZE,
    SUPERBLOCK_CRC_LEN,
    HASH_ENTRY_SIZE,
    DIRENT_HDR_SIZE,
    DIRENT_CRC_LEN,
    align32,
    crc32 as pjrfs_crc32,
    crc16 as pjrfs_crc16,
    unpack_superblock,
    unpack_hash_entry,
    unpack_dirent_header,
)


class PJRFSUnpackError(Exception):
    pass


def read_file(path: str) -> bytes:
    """Read entire file as bytes."""
    with open(path, 'rb') as f:
        return f.read()


def verify_superblock(data: bytes) -> dict:
    """Parse and validate superblock."""
    if len(data) < SUPERBLOCK_SIZE:
        raise PJRFSUnpackError(f"Image too small ({len(data)} bytes), need at least {SUPERBLOCK_SIZE} bytes")

    sb = unpack_superblock(data[:SUPERBLOCK_SIZE])
    if sb['magic'] != PJRFS_MAGIC:
        raise PJRFSUnpackError(f"Invalid magic: expected {PJRFS_MAGIC!r}, got {sb['magic']!r}")
    if sb['version_major'] != PJRFS_VERSION_MAJOR or sb['version_minor'] != PJRFS_VERSION_MINOR:
        raise PJRFSUnpackError(f"Unsupported version: {sb['version_major']}.{sb['version_minor']} (expected {PJRFS_VERSION_MAJOR}.{PJRFS_VERSION_MINOR})")

    # Verify superblock CRC32
    crc_data = data[:SUPERBLOCK_CRC_LEN]
    computed = pjrfs_crc32(crc_data)
    if computed != sb['crc32']:
        raise PJRFSUnpackError(f"Superblock CRC32 mismatch: computed {hex(computed)}, stored {hex(sb['crc32'])}")

    # Validate offsets
    if sb['hash_offset'] != SUPERBLOCK_SIZE:
        raise PJRFSUnpackError(f"Hash offset must be {SUPERBLOCK_SIZE}, got {sb['hash_offset']}")
    if sb['hash_offset'] % 32 != 0:
        raise PJRFSUnpackError(f"Hash offset not 32‑byte aligned: {sb['hash_offset']}")
    if sb['dirent_offset'] % 32 != 0:
        raise PJRFSUnpackError(f"Dirent offset not 32‑byte aligned: {sb['dirent_offset']}")
    if sb['data_offset'] % 32 != 0:
        raise PJRFSUnpackError(f"Data offset not 32‑byte aligned: {sb['data_offset']}")


    return sb


def verify_dirent_header(data: bytes, offset: int) -> dict:
    """Parse and validate a directory entry header."""
    if offset + DIRENT_HDR_SIZE > len(data):
        raise PJRFSUnpackError(f"Dirent header at offset {offset} exceeds image size")

    hdr_data = data[offset:offset + DIRENT_HDR_SIZE]
    dirent = unpack_dirent_header(hdr_data)

    # Verify CRC16: compute over first 30 bytes with CRC field set to zero
    crc_data = bytearray(hdr_data[:DIRENT_CRC_LEN])
    # CRC16 field is at offset 20-21 within the header (bytes 20-21 of crc_data)
    crc_data[20:22] = b'\x00\x00'
    computed = pjrfs_crc16(bytes(crc_data))
    if computed != dirent['crc16']:
        raise PJRFSUnpackError(f"Dirent CRC16 mismatch at offset {offset}: computed {hex(computed)}, stored {hex(dirent['crc16'])}")

    # Validate name length
    if dirent['name_len'] == 0 or dirent['name_len'] > 128:
        raise PJRFSUnpackError(f"Invalid name length {dirent['name_len']} at offset {offset}")
    if dirent['type'] != PJRFS_TYPE_FILE:
        raise PJRFSUnpackError(f"Unknown entry type {dirent['type']} at offset {offset}")

    return dirent


def extract_filename(data: bytes, offset: int, name_len: int) -> str:
    """Read filename (UTF‑8) from after the fixed header."""
    name_start = offset + DIRENT_HDR_SIZE
    name_end = name_start + name_len
    if name_end > len(data):
        raise PJRFSUnpackError(f"Filename extends beyond image (offset {offset}, len {name_len})")
    name_bytes = data[name_start:name_end]
    if name_bytes[-1:] != b'\x00':
        raise PJRFSUnpackError(f"Filename missing null terminator at offset {offset}")
    try:
        return name_bytes[:-1].decode('utf-8')
    except UnicodeDecodeError:
        raise PJRFSUnpackError(f"Invalid UTF‑8 in filename at offset {offset}")


def unpack(input_path: str, output_dir: str) -> None:
    """
    Unpack a PJRFS image from input_path into output_dir.
    """
    # --- Read image ---
    try:
        image_data = read_file(input_path)
    except OSError as e:
        raise PJRFSUnpackError(f"Cannot read input file: {e}")

    # --- Parse superblock ---
    sb = verify_superblock(image_data)
    file_count = sb['file_count']
    hash_bucket_cnt = sb['hash_bucket_cnt']
    dirent_offset = sb['dirent_offset']
    data_offset = sb['data_offset']
    image_size = len(image_data)

    # --- Ensure output directory exists ---
    os.makedirs(output_dir, exist_ok=True)

    # --- Iterate over directory entries (linear scan) ---
    # We don't need the hash index for unpacking; just scan sequentially.
    cur = dirent_offset
    extracted = 0

    for idx in range(file_count):
        if cur >= data_offset:
            raise PJRFSUnpackError(f"Dirent scan reached data area before reading {file_count} entries")

        # Parse header
        dirent = verify_dirent_header(image_data, cur)
        name_len = dirent['name_len']
        file_size = dirent['file_size']
        data_off = dirent['data_offset']
        next_collision = dirent['next_collision']

        # Read filename
        name = extract_filename(image_data, cur, name_len)

        # Validate data offset
        if data_off < data_offset or data_off + file_size > image_size:
            raise PJRFSUnpackError(f"File data out of bounds: {name} (offset {data_off}, size {file_size})")

        # Compute total size of this dirent (header + name + padding)
        dirent_total = align32(DIRENT_HDR_SIZE + name_len)
        cur += dirent_total

        # --- Write file ---
        output_path = os.path.join(output_dir, name)
        output_parent = os.path.dirname(output_path)
        if output_parent:
            os.makedirs(output_parent, exist_ok=True)

        try:
            with open(output_path, 'wb') as f:
                f.write(image_data[data_off:data_off + file_size])
        except OSError as e:
            raise PJRFSUnpackError(f"Cannot write file {name}: {e}")

        extracted += 1

    # Verify we have consumed exactly the directory area (up to data_offset)
    if cur != data_offset:
        raise PJRFSUnpackError(f"Directory area size mismatch: expected end at {data_offset}, got {cur}")

    # --- Statistics ---
    print(f"Unpacked {extracted} file(s) to {output_dir}")


def main():
    """CLI entry point for testing."""
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <input.bin> <output_dir>", file=sys.stderr)
        sys.exit(1)
    try:
        unpack(sys.argv[1], sys.argv[2])
    except PJRFSUnpackError as e:
        print(f"ERROR: {e}", file=sys.stderr)
        sys.exit(1)


if __name__ == '__main__':
    main()
