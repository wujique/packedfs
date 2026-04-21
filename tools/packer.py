"""
PJRFS packer: recursively scan a source directory and produce a PJRFS image.
"""

import os
import sys
from image_format import (
    PJRFS_TYPE_FILE,
    PJRFS_MAX_NAME_LEN,
    SUPERBLOCK_SIZE,
    SUPERBLOCK_CRC_LEN,
    HASH_ENTRY_SIZE,
    DIRENT_HDR_SIZE,
    DIRENT_CRC_LEN,
    align32,
    crc32 as pjrfs_crc32,
    crc16 as pjrfs_crc16,
    fnv1a32,
    hash_bucket_count,
    pack_superblock,
    pack_hash_entry,
    pack_dirent_header,
)


def collect_files(src_dir: str) -> list[tuple[str, str]]:
    """
    Recursively walk src_dir and return a sorted list of (rel_path, abs_path)
    for every regular file found.  Symlinks are skipped with a warning.
    Raises SystemExit if any relative path (including null terminator) exceeds
    PJRFS_MAX_NAME_LEN bytes.
    """
    entries = []
    for dirpath, dirnames, filenames in os.walk(src_dir, followlinks=False):
        # Sort for deterministic output
        dirnames.sort()
        for fname in sorted(filenames):
            abs_path = os.path.join(dirpath, fname)

            # Skip symlinks
            if os.path.islink(abs_path):
                print(f"WARNING: skipping symlink: {abs_path}", file=sys.stderr)
                continue

            # Compute relative path with forward slashes
            rel = os.path.relpath(abs_path, src_dir)
            rel = rel.replace(os.sep, '/')

            # Check path length (including null terminator)
            encoded = rel.encode('utf-8')
            if len(encoded) + 1 > PJRFS_MAX_NAME_LEN:
                print(
                    f"ERROR: path too long ({len(encoded) + 1} bytes including "
                    f"null terminator, max {PJRFS_MAX_NAME_LEN}): {rel}",
                    file=sys.stderr,
                )
                sys.exit(1)

            entries.append((rel, abs_path))

    return entries


def pack(src_dir: str, output_path: str) -> None:
    """
    Pack all files under src_dir into a PJRFS image at output_path.
    """
    # --- Validate source directory ---
    if not os.path.exists(src_dir):
        print(f"ERROR: source directory does not exist: {src_dir}", file=sys.stderr)
        sys.exit(1)
    if not os.path.isdir(src_dir):
        print(f"ERROR: source path is not a directory: {src_dir}", file=sys.stderr)
        sys.exit(1)

    # Warn if output already exists
    if os.path.exists(output_path):
        print(f"INFO: output file already exists, overwriting: {output_path}")

    # --- Collect files ---
    files = collect_files(src_dir)
    file_count = len(files)

    # --- Read file contents (validate readability early) ---
    file_data: list[bytes] = []
    for rel, abs_path in files:
        try:
            with open(abs_path, 'rb') as f:
                data = f.read()
        except OSError as e:
            print(f"ERROR: cannot read file {rel}: {e}", file=sys.stderr)
            sys.exit(1)
        file_data.append(data)

    # --- Calculate layout offsets ---
    # 1. Superblock: offset 0, size 32
    hash_offset = SUPERBLOCK_SIZE  # always 32, already aligned

    # 2. Hash index area
    bucket_cnt = hash_bucket_count(file_count)
    hash_area_raw = bucket_cnt * HASH_ENTRY_SIZE
    hash_area_padded = align32(hash_area_raw)

    # 3. Directory entries area
    dirent_offset = hash_offset + hash_area_padded

    # Compute per-dirent sizes and their absolute offsets in the image
    dirent_offsets: list[int] = []
    cur_off = dirent_offset
    for rel, _ in files:
        dirent_offsets.append(cur_off)
        name_bytes = rel.encode('utf-8') + b'\x00'
        name_len = len(name_bytes)
        entry_size = align32(DIRENT_HDR_SIZE + name_len)
        cur_off += entry_size

    # 4. File data area
    data_offset = align32(cur_off)

    # Compute per-file data offsets
    file_data_offsets: list[int] = []
    cur_data = data_offset
    for data in file_data:
        file_data_offsets.append(cur_data)
        cur_data = align32(cur_data + len(data))

    image_size = cur_data

    # --- Build hash index ---
    # buckets[i] = list of dirent indices that hash to bucket i
    buckets: list[list[int]] = [[] for _ in range(bucket_cnt)]
    for idx, (rel, _) in enumerate(files):
        name_bytes = rel.encode('utf-8')
        h = fnv1a32(name_bytes)
        bucket = h % bucket_cnt
        buckets[bucket].append(idx)

    # For each bucket, build the chain: hash_entry points to first dirent,
    # each dirent's next_collision points to the next in the chain.
    # We store next_collision per file index.
    next_collision: list[int] = [0] * file_count  # 0 = end of chain

    # hash_entries[bucket] = (dirent_offset_of_first, 0)
    # We'll fill next_offset in hash entries as 0 (chain is in dirent)
    hash_entries: list[tuple[int, int]] = [(0, 0)] * bucket_cnt

    for bucket_idx, chain in enumerate(buckets):
        if not chain:
            hash_entries[bucket_idx] = (0, 0)
            continue
        # First entry in hash table points to first dirent in chain
        hash_entries[bucket_idx] = (dirent_offsets[chain[0]], 0)
        # Link the chain via next_collision in dirents
        for i in range(len(chain) - 1):
            next_collision[chain[i]] = dirent_offsets[chain[i + 1]]
        # Last in chain: next_collision = 0 (already default)

    # --- Serialize image ---
    buf = bytearray(image_size)

    # 1. Hash index area (written before superblock so we can finalize)
    for i, (d_off, n_off) in enumerate(hash_entries):
        entry_bytes = pack_hash_entry(d_off, n_off)
        start = hash_offset + i * HASH_ENTRY_SIZE
        buf[start:start + HASH_ENTRY_SIZE] = entry_bytes

    # 2. Directory entries
    for idx, (rel, _) in enumerate(files):
        name_bytes = rel.encode('utf-8') + b'\x00'
        name_len = len(name_bytes)
        name_hash = fnv1a32(rel.encode('utf-8'))

        # Build header with crc16=0 first, then compute CRC over first 30 bytes
        hdr_no_crc = pack_dirent_header(
            data_offset=file_data_offsets[idx],
            file_size=len(file_data[idx]),
            name_hash=name_hash,
            name_len=name_len,
            entry_type=PJRFS_TYPE_FILE,
            next_collision=next_collision[idx],
            crc16=0,
        )
        crc = pjrfs_crc16(hdr_no_crc[:DIRENT_CRC_LEN])
        hdr = pack_dirent_header(
            data_offset=file_data_offsets[idx],
            file_size=len(file_data[idx]),
            name_hash=name_hash,
            name_len=name_len,
            entry_type=PJRFS_TYPE_FILE,
            next_collision=next_collision[idx],
            crc16=crc,
        )

        entry_start = dirent_offsets[idx]
        buf[entry_start:entry_start + DIRENT_HDR_SIZE] = hdr
        name_start = entry_start + DIRENT_HDR_SIZE
        buf[name_start:name_start + name_len] = name_bytes
        # Padding bytes are already 0x00 (bytearray default)

    # 3. File data area
    for idx, data in enumerate(file_data):
        start = file_data_offsets[idx]
        buf[start:start + len(data)] = data
        # Padding bytes are already 0x00

    # 4. Superblock (last, so we know image_size)
    sb_no_crc = pack_superblock(
        file_count=file_count,
        hash_offset=hash_offset,
        hash_bucket_cnt=bucket_cnt,
        dirent_offset=dirent_offset,
        data_offset=data_offset,
        crc32=0,
    )
    sb_crc = pjrfs_crc32(sb_no_crc[:SUPERBLOCK_CRC_LEN])
    sb = pack_superblock(
        file_count=file_count,
        hash_offset=hash_offset,
        hash_bucket_cnt=bucket_cnt,
        dirent_offset=dirent_offset,
        data_offset=data_offset,
        crc32=sb_crc,
    )
    buf[0:SUPERBLOCK_SIZE] = sb

    # --- Write output ---
    with open(output_path, 'wb') as f:
        f.write(buf)

    # --- Statistics ---
    total_content = sum(len(d) for d in file_data)
    print(
        f"Packed {file_count} file(s), "
        f"image size: {image_size} bytes, "
        f"content: {total_content} bytes"
    )
