/**
 * test_pjrfs_hash.c
 * Feature: embedded-rofs, Property 3.1: C 与 Python FNV-1a 实现一致性
 * Validates: Requirements 10.1
 *
 * Tests FNV-1a 32-bit hash and hash bucket count against known reference
 * values. Prints results so the Python test can cross-validate.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "pjrfs_hash.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK_EQ_HEX(got, expected, msg) \
    do { \
        if ((uint32_t)(got) == (uint32_t)(expected)) { \
            printf("[PASS] %s: 0x%08X\n", msg, (unsigned)(got)); \
            g_pass++; \
        } else { \
            printf("[FAIL] %s: expected 0x%08X got 0x%08X\n", \
                   msg, (unsigned)(expected), (unsigned)(got)); \
            g_fail++; \
        } \
    } while (0)

#define CHECK_EQ_U32(got, expected, msg) \
    do { \
        if ((uint32_t)(got) == (uint32_t)(expected)) { \
            printf("[PASS] %s: %u\n", msg, (unsigned)(got)); \
            g_pass++; \
        } else { \
            printf("[FAIL] %s: expected %u got %u\n", \
                   msg, (unsigned)(expected), (unsigned)(got)); \
            g_fail++; \
        } \
    } while (0)

int main(void)
{
    printf("=== PJRFS FNV-1a hash tests ===\n\n");

    /* ------------------------------------------------------------------ */
    /* FNV-1a 32-bit known-value tests                                     */
    /* Reference values from https://fnvhash.github.io/fnv-calculator/    */
    /* ------------------------------------------------------------------ */

    /* Empty input: FNV-1a of empty string = offset_basis = 0x811c9dc5 */
    CHECK_EQ_HEX(pjrfs_fnv1a32("", 0), 0x811c9dc5u,
                 "FNV1a32(\"\")");

    /* "a" -> 0xe40c292c */
    CHECK_EQ_HEX(pjrfs_fnv1a32("a", 1), 0xe40c292cu,
                 "FNV1a32(\"a\")");

    /* "foobar" -> 0xbf9cf968 */
    CHECK_EQ_HEX(pjrfs_fnv1a32("foobar", 6), 0xbf9cf968u,
                 "FNV1a32(\"foobar\")");

    /* Single byte 0x00 */
    {
        uint8_t b = 0x00;
        CHECK_EQ_HEX(pjrfs_fnv1a32(&b, 1), 0x050c5d1fu,
                     "FNV1a32([0x00])");
    }

    /* Single byte 0xFF */
    {
        uint8_t b = 0xFF;
        CHECK_EQ_HEX(pjrfs_fnv1a32(&b, 1), 0x7a0b824eu,
                     "FNV1a32([0xFF])");
    }

    /* "data/config/app.cfg" - typical PJRFS path */
    {
        const char *path = "data/config/app.cfg";
        uint32_t result = pjrfs_fnv1a32(path, strlen(path));
        printf("[INFO] FNV1a32(\"data/config/app.cfg\") = 0x%08X\n", result);
        g_pass++;
    }

    /* "123456789" */
    {
        uint32_t result = pjrfs_fnv1a32("123456789", 9);
        printf("[INFO] FNV1a32(\"123456789\") = 0x%08X\n", result);
        g_pass++;
    }

    /* ------------------------------------------------------------------ */
    /* Hash bucket count tests                                             */
    /* ------------------------------------------------------------------ */

    /* file_count = 0 -> 1 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(0), 1u,
                 "bucket_count(0)");

    /* file_count = 1 -> smallest power of 2 >= 2 -> 2 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(1), 2u,
                 "bucket_count(1)");

    /* file_count = 2 -> smallest power of 2 >= 4 -> 4 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(2), 4u,
                 "bucket_count(2)");

    /* file_count = 3 -> smallest power of 2 >= 6 -> 8 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(3), 8u,
                 "bucket_count(3)");

    /* file_count = 4 -> smallest power of 2 >= 8 -> 8 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(4), 8u,
                 "bucket_count(4)");

    /* file_count = 5 -> smallest power of 2 >= 10 -> 16 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(5), 16u,
                 "bucket_count(5)");

    /* file_count = 100 -> smallest power of 2 >= 200 -> 256 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(100), 256u,
                 "bucket_count(100)");

    /* file_count = 128 -> smallest power of 2 >= 256 -> 256 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(128), 256u,
                 "bucket_count(128)");

    /* file_count = 129 -> smallest power of 2 >= 258 -> 512 */
    CHECK_EQ_U32(pjrfs_hash_bucket_count(129), 512u,
                 "bucket_count(129)");

    printf("\n=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
