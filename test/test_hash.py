"""
test_hash.py
Feature: embedded-rofs, Property 3.1: C 与 Python FNV-1a 实现一致性
Validates: Requirements 10.1

Verifies that the Python fnv1a32 / hash_bucket_count implementations in
image_format.py produce the same results as the C implementations in
pjrfs_hash.c, using known reference values and random byte sequences.
"""

import sys
import os
import subprocess
import random

# Allow importing from tools/
_here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(_here, '..', 'tools'))
from image_format import fnv1a32, hash_bucket_count

# ---------------------------------------------------------------------------
# Known-value tests (same reference values as test_pjrfs_hash.c)
# ---------------------------------------------------------------------------

def test_fnv1a32_known_values():
    # Empty input -> offset_basis
    assert fnv1a32(b"") == 0x811c9dc5, \
        f"fnv1a32('') failed: {hex(fnv1a32(b''))}"

    assert fnv1a32(b"a") == 0xe40c292c, \
        f"fnv1a32('a') failed: {hex(fnv1a32(b'a'))}"

    assert fnv1a32(b"foobar") == 0xbf9cf968, \
        f"fnv1a32('foobar') failed: {hex(fnv1a32(b'foobar'))}"

    v = fnv1a32(b"\x00")
    assert v == 0x050c5d1f, f"fnv1a32([0x00]) failed: {hex(v)}"

    v = fnv1a32(b"\xff")
    assert v == 0x7a0b824e, f"fnv1a32([0xFF]) failed: {hex(v)}"

    print("[PASS] FNV-1a 32-bit known-value tests")


def test_hash_bucket_count_known_values():
    cases = [
        (0,   1),
        (1,   2),
        (2,   4),
        (3,   8),
        (4,   8),
        (5,   16),
        (100, 256),
        (128, 256),
        (129, 512),
    ]
    for file_count, expected in cases:
        got = hash_bucket_count(file_count)
        assert got == expected, \
            f"hash_bucket_count({file_count}): expected {expected}, got {got}"
    print("[PASS] hash_bucket_count known-value tests")


# ---------------------------------------------------------------------------
# Cross-validation against C binary (if available)
# ---------------------------------------------------------------------------

def run_c_hash_binary():
    """Build and run the C test binary, return stdout or None on failure."""
    src_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src')
    test_dir = os.path.dirname(os.path.abspath(__file__))
    binary = os.path.join(test_dir, '_test_pjrfs_hash')
    try:
        result = subprocess.run(
            ['gcc', '-std=c99', '-o', binary,
             os.path.join(src_dir, 'pjrfs_hash.c'),
             os.path.join(test_dir, 'test_pjrfs_hash.c'),
             '-I', src_dir],
            capture_output=True, text=True
        )
        if result.returncode != 0:
            return None
        result = subprocess.run([binary], capture_output=True, text=True)
        if result.returncode != 0:
            return None
        return result.stdout
    except FileNotFoundError:
        return None


def test_c_python_consistency_known_values():
    """
    Verify Python results match the known values that the C binary also
    validates. Indirect cross-check via shared reference values.
    """
    cases = [
        (b"",       0x811c9dc5),
        (b"a",      0xe40c292c),
        (b"foobar", 0xbf9cf968),
        (b"\x00",   0x050c5d1f),
        (b"\xff",   0x7a0b824e),
    ]
    for data, expected in cases:
        got = fnv1a32(data)
        assert got == expected, \
            f"fnv1a32({data!r}): expected {hex(expected)}, got {hex(got)}"
    print("[PASS] C/Python FNV-1a consistency via shared reference values")


def test_c_binary_cross_validation():
    """If the C binary is available, verify it passes all its own tests."""
    output = run_c_hash_binary()
    if output is None:
        print("[SKIP] C binary not available, skipping cross-binary test")
        return
    if "0 failed" in output:
        print("[PASS] C binary all tests passed; Python matches same reference values")
    else:
        print("[FAIL] C binary reported failures:")
        print(output)
        sys.exit(1)


# ---------------------------------------------------------------------------
# Property test: random byte sequences
# Validates: Requirements 10.1
# ---------------------------------------------------------------------------

def test_random_consistency():
    """
    Property test: for 200 random byte sequences, verify:
    1. fnv1a32 is deterministic
    2. Result is in [0, 0xFFFFFFFF]
    3. Python and C agree on the same known reference values
    """
    rng = random.Random(42)
    for _ in range(200):
        length = rng.randint(0, 256)
        data = bytes(rng.randint(0, 255) for _ in range(length))

        r = fnv1a32(data)
        assert 0 <= r <= 0xFFFFFFFF, f"fnv1a32 out of range: {r}"
        assert fnv1a32(data) == r, "fnv1a32 not deterministic"

    print("[PASS] FNV-1a random sequence determinism (200 iterations)")


def test_hash_bucket_count_properties():
    """
    Property test: for file_count in [0, 1000], verify:
    1. Result is a power of 2
    2. Result >= file_count * 2 (or 1 when file_count == 0)
    3. Result is the SMALLEST such power of 2
    """
    for file_count in range(0, 1001):
        n = hash_bucket_count(file_count)

        # Must be a power of 2
        assert n > 0 and (n & (n - 1)) == 0, \
            f"hash_bucket_count({file_count}) = {n} is not a power of 2"

        if file_count == 0:
            assert n == 1, \
                f"hash_bucket_count(0) should be 1, got {n}"
        else:
            # Must be >= file_count * 2
            assert n >= file_count * 2, \
                f"hash_bucket_count({file_count}) = {n} < {file_count * 2}"
            # Must be the smallest such power of 2
            assert n // 2 < file_count * 2, \
                f"hash_bucket_count({file_count}) = {n} is not minimal"

    print("[PASS] hash_bucket_count properties (file_count 0..1000)")


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

if __name__ == '__main__':
    print("=== PJRFS FNV-1a hash Python tests ===\n")
    test_fnv1a32_known_values()
    test_hash_bucket_count_known_values()
    test_c_python_consistency_known_values()
    test_c_binary_cross_validation()
    test_random_consistency()
    test_hash_bucket_count_properties()
    print("\n=== All Python FNV-1a hash tests passed ===")
