"""
test_packer.py
Feature: embedded-rofs, Task 4: mkPJRFS 打包功能验证
Validates: Requirements 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.7, 2.8, 2.9
"""

import os
import sys
import tempfile
import shutil

# Allow importing from tools/
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))

from image_format import (
    PJRFS_MAGIC, PJRFS_VERSION_MAJOR, PJRFS_VERSION_MINOR,
    SUPERBLOCK_SIZE, SUPERBLOCK_CRC_LEN, DIRENT_HDR_SIZE, DIRENT_CRC_LEN,
    HASH_ENTRY_SIZE,
    unpack_superblock, unpack_dirent_header, unpack_hash_entry,
    crc32 as pjrfs_crc32, crc16 as pjrfs_crc16, fnv1a32,
    align32,
)
from packer import pack, collect_files


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def make_test_tree(base_dir: str, files: dict) -> None:
    """Create files dict {rel_path: bytes} under base_dir."""
    for rel, content in files.items():
        abs_path = os.path.join(base_dir, rel.replace('/', os.sep))
        os.makedirs(os.path.dirname(abs_path), exist_ok=True)
        with open(abs_path, 'wb') as f:
            f.write(content)


def parse_image(image: bytes) -> tuple[dict, list[dict]]:
    """Return (superblock_dict, list_of_dirent_dicts_with_name_and_content)."""
    sb = unpack_superblock(image[:SUPERBLOCK_SIZE])
    dirents = []
    off = sb['dirent_offset']
    for _ in range(sb['file_count']):
        hdr = unpack_dirent_header(image[off:off + DIRENT_HDR_SIZE])
        name_start = off + DIRENT_HDR_SIZE
        name_bytes = image[name_start:name_start + hdr['name_len']]
        rel = name_bytes.rstrip(b'\x00').decode('utf-8')
        data_off = hdr['data_offset']
        content = image[data_off:data_off + hdr['file_size']]
        dirents.append({**hdr, 'name': rel, 'content': content, 'dirent_off': off})
        entry_size = align32(DIRENT_HDR_SIZE + hdr['name_len'])
        off += entry_size
    return sb, dirents


# ---------------------------------------------------------------------------
# Test: basic pack and verify structure
# ---------------------------------------------------------------------------

def test_basic_pack():
    """Pack a small tree and verify superblock, dirents, data, CRCs."""
    files = {
        'hello.txt': b'Hello, PJRFS!\n',
        'binary.bin': bytes(range(256)),
        'subdir/config.cfg': b'config=1\nvalue=42\n',
        'subdir/deep.dat': b'\xde\xad\xbe\xef' * 100,
    }
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        out = os.path.join(tmpdir, 'out.bin')
        make_test_tree(src, files)
        pack(src, out)

        with open(out, 'rb') as f:
            image = f.read()

        sb, dirents = parse_image(image)

        # Superblock checks
        assert sb['magic'] == PJRFS_MAGIC
        assert sb['version_major'] == PJRFS_VERSION_MAJOR
        assert sb['version_minor'] == PJRFS_VERSION_MINOR
        assert sb['file_count'] == len(files)

        # Superblock CRC32
        crc = pjrfs_crc32(image[:SUPERBLOCK_CRC_LEN])
        assert crc == sb['crc32'], f"Superblock CRC32 mismatch"

        # Alignment
        assert sb['hash_offset'] % 32 == 0
        assert sb['dirent_offset'] % 32 == 0
        assert sb['data_offset'] % 32 == 0

        # Dirent CRC16 and content
        # CRC16 is computed over bytes [0..29] of the header with crc16 field zeroed.
        # crc16 field is at byte offset 20 (2 bytes) within the header.
        for d in dirents:
            off = d['dirent_off']
            hdr_bytes = bytearray(image[off:off + DIRENT_CRC_LEN])
            hdr_bytes[20:22] = b'\x00\x00'  # zero the crc16 field
            crc = pjrfs_crc16(bytes(hdr_bytes))
            assert crc == d['crc16'], f"Dirent CRC16 mismatch for {d['name']}"
            assert d['data_offset'] % 32 == 0, f"data_offset not aligned for {d['name']}"
            assert d['content'] == files[d['name']], f"Content mismatch for {d['name']}"

        # All files present
        names = {d['name'] for d in dirents}
        assert names == set(files.keys())

    print("[PASS] test_basic_pack")


# ---------------------------------------------------------------------------
# Test: empty directory (Requirement 2.5)
# ---------------------------------------------------------------------------

def test_empty_directory():
    """Empty source dir produces a valid image with file_count=0."""
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        out = os.path.join(tmpdir, 'out.bin')
        os.makedirs(src)
        pack(src, out)

        with open(out, 'rb') as f:
            image = f.read()

        sb = unpack_superblock(image[:SUPERBLOCK_SIZE])
        assert sb['magic'] == PJRFS_MAGIC
        assert sb['file_count'] == 0
        crc = pjrfs_crc32(image[:SUPERBLOCK_CRC_LEN])
        assert crc == sb['crc32']

    print("[PASS] test_empty_directory")


# ---------------------------------------------------------------------------
# Test: path length boundary (Requirement 2.3)
# ---------------------------------------------------------------------------

def test_path_length_boundary():
    """Path of exactly 127 bytes (+ null = 128) should succeed; 128 bytes should fail."""
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        os.makedirs(src)

        # 127-byte path (+ null terminator = 128, exactly at limit)
        name_127 = 'a' * 127
        with open(os.path.join(src, name_127), 'wb') as f:
            f.write(b'ok')

        out = os.path.join(tmpdir, 'out.bin')
        pack(src, out)  # should succeed
        with open(out, 'rb') as f:
            image = f.read()
        sb = unpack_superblock(image[:SUPERBLOCK_SIZE])
        assert sb['file_count'] == 1

    print("[PASS] test_path_length_boundary (127 bytes OK)")

    # 128-byte path (+ null = 129, exceeds limit) should call sys.exit(1)
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        os.makedirs(src)
        name_128 = 'b' * 128
        with open(os.path.join(src, name_128), 'wb') as f:
            f.write(b'fail')

        out = os.path.join(tmpdir, 'out.bin')
        try:
            pack(src, out)
            assert False, "Should have raised SystemExit"
        except SystemExit as e:
            assert e.code != 0

    print("[PASS] test_path_length_boundary (128 bytes fails)")


# ---------------------------------------------------------------------------
# Test: symlink skipping (Requirement 2.4)
# ---------------------------------------------------------------------------

def test_symlink_skipped():
    """Symlinks are skipped; only regular files are packed."""
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        os.makedirs(src)
        with open(os.path.join(src, 'real.txt'), 'wb') as f:
            f.write(b'real content')
        # Create a symlink
        try:
            os.symlink(os.path.join(src, 'real.txt'), os.path.join(src, 'link.txt'))
        except OSError:
            print("[SKIP] test_symlink_skipped (symlinks not supported)")
            return

        out = os.path.join(tmpdir, 'out.bin')
        pack(src, out)

        with open(out, 'rb') as f:
            image = f.read()
        sb = unpack_superblock(image[:SUPERBLOCK_SIZE])
        assert sb['file_count'] == 1  # only real.txt

    print("[PASS] test_symlink_skipped")


# ---------------------------------------------------------------------------
# Test: source directory not found (Requirement 2.8)
# ---------------------------------------------------------------------------

def test_missing_source_dir():
    """Non-existent source dir causes sys.exit with non-zero code."""
    with tempfile.TemporaryDirectory() as tmpdir:
        out = os.path.join(tmpdir, 'out.bin')
        try:
            pack('/nonexistent_dir_xyz_12345', out)
            assert False, "Should have raised SystemExit"
        except SystemExit as e:
            assert e.code != 0

    print("[PASS] test_missing_source_dir")


# ---------------------------------------------------------------------------
# Test: hash index lookup correctness
# ---------------------------------------------------------------------------

def test_hash_index_lookup():
    """Every file can be found via the hash index chain."""
    files = {
        'a.txt': b'aaa',
        'b.txt': b'bbb',
        'c/d.txt': b'ccc',
        'e/f/g.txt': b'ddd',
    }
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        out = os.path.join(tmpdir, 'out.bin')
        make_test_tree(src, files)
        pack(src, out)

        with open(out, 'rb') as f:
            image = f.read()

        sb = unpack_superblock(image[:SUPERBLOCK_SIZE])

        for rel in files:
            name_bytes = rel.encode('utf-8')
            h = fnv1a32(name_bytes)
            bucket = h % sb['hash_bucket_cnt']
            entry_off = sb['hash_offset'] + bucket * HASH_ENTRY_SIZE
            entry = unpack_hash_entry(image[entry_off:entry_off + HASH_ENTRY_SIZE])

            found = False
            cur = entry['dirent_offset']
            while cur != 0:
                hdr = unpack_dirent_header(image[cur:cur + DIRENT_HDR_SIZE])
                name_start = cur + DIRENT_HDR_SIZE
                stored = image[name_start:name_start + hdr['name_len']].rstrip(b'\x00').decode()
                if stored == rel:
                    found = True
                    break
                cur = hdr['next_collision']
            assert found, f"File not found via hash: {rel}"

    print("[PASS] test_hash_index_lookup")


# ---------------------------------------------------------------------------
# Test: overwrite existing output (Requirement 2.6)
# ---------------------------------------------------------------------------

def test_overwrite_output():
    """Packing to an existing path overwrites it."""
    files = {'x.txt': b'content'}
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        out = os.path.join(tmpdir, 'out.bin')
        make_test_tree(src, files)

        # Write dummy content first
        with open(out, 'wb') as f:
            f.write(b'\x00' * 1000)

        pack(src, out)  # should overwrite without error

        with open(out, 'rb') as f:
            image = f.read()
        sb = unpack_superblock(image[:SUPERBLOCK_SIZE])
        assert sb['magic'] == PJRFS_MAGIC
        assert sb['file_count'] == 1

    print("[PASS] test_overwrite_output")


# ---------------------------------------------------------------------------
# Test: data alignment (Requirement 1.1)
# ---------------------------------------------------------------------------

def test_data_alignment():
    """Every file's data_offset is 32-byte aligned."""
    files = {f'file{i}.bin': bytes([i] * (i * 7 + 1)) for i in range(10)}
    with tempfile.TemporaryDirectory() as tmpdir:
        src = os.path.join(tmpdir, 'src')
        out = os.path.join(tmpdir, 'out.bin')
        make_test_tree(src, files)
        pack(src, out)

        with open(out, 'rb') as f:
            image = f.read()
        _, dirents = parse_image(image)
        for d in dirents:
            assert d['data_offset'] % 32 == 0, \
                f"{d['name']}: data_offset {d['data_offset']} not 32-byte aligned"

    print("[PASS] test_data_alignment")


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

if __name__ == '__main__':
    print("=== PJRFS Packer Tests ===\n")
    test_basic_pack()
    test_empty_directory()
    test_path_length_boundary()
    test_symlink_skipped()
    test_missing_source_dir()
    test_hash_index_lookup()
    test_overwrite_output()
    test_data_alignment()
    print("\n=== All packer tests passed ===")
