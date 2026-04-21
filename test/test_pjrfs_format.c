/* test_pjrfs_format.c
 * Feature: embedded-rofs, Property 1.1: superblock sizeof == 32
 * Validates: Requirements 1.4
 */
#include <stdio.h>
#include <stdint.h>
#include "pjrfs_format.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK_EQ(a, b, msg) \
    do { \
        if ((unsigned long)(a) == (unsigned long)(b)) { \
            printf("[PASS] %s\n", msg); g_pass++; \
        } else { \
            printf("[FAIL] %s: expected %lu got %lu\n", msg, \
                   (unsigned long)(b), (unsigned long)(a)); g_fail++; \
        } \
    } while (0)

int main(void)
{
    printf("=== PJRFS format struct tests ===\n\n");

    /* struct sizes */
    CHECK_EQ(sizeof(pjrfs_superblock_t),   32, "sizeof(pjrfs_superblock_t) == 32");
    CHECK_EQ(sizeof(pjrfs_hash_entry_t),   8,  "sizeof(pjrfs_hash_entry_t) == 8");
    CHECK_EQ(sizeof(pjrfs_raw_dirent_t),  32, "sizeof(pjrfs_raw_dirent_t) == 32");

    /* magic */
    {
        uint8_t m[] = {PJRFS_MAGIC_0, PJRFS_MAGIC_1, PJRFS_MAGIC_2, PJRFS_MAGIC_3};
        CHECK_EQ(m[0], 0x50u, "MAGIC[0]=='P'");
        CHECK_EQ(m[1], 0x4Au, "MAGIC[1]=='J'");
        CHECK_EQ(m[2], 0x52u, "MAGIC[2]=='R'");
        CHECK_EQ(m[3], 0x46u, "MAGIC[3]=='F'");
    }
    CHECK_EQ(PJRFS_VERSION_MAJOR, 1u, "VERSION_MAJOR==1");
    CHECK_EQ(PJRFS_VERSION_MINOR, 0u, "VERSION_MINOR==0");
    CHECK_EQ(PJRFS_TYPE_FILE, 1u, "TYPE_FILE==1");
    CHECK_EQ(PJRFS_TYPE_DIR,  2u, "TYPE_DIR==2");

    /* ALIGN32 macro */
    CHECK_EQ(PJRFS_ALIGN32(0),   0u, "ALIGN32(0)==0");
    CHECK_EQ(PJRFS_ALIGN32(1),  32u, "ALIGN32(1)==32");
    CHECK_EQ(PJRFS_ALIGN32(31), 32u, "ALIGN32(31)==32");
    CHECK_EQ(PJRFS_ALIGN32(32), 32u, "ALIGN32(32)==32");
    CHECK_EQ(PJRFS_ALIGN32(33), 64u, "ALIGN32(33)==64");
    CHECK_EQ(PJRFS_ALIGN32(64), 64u, "ALIGN32(64)==64");
    CHECK_EQ(PJRFS_ALIGN32(65), 96u, "ALIGN32(65)==96");

    /* superblock field offsets */
    {
        pjrfs_superblock_t sb;
        const uint8_t *b = (const uint8_t *)&sb;
        CHECK_EQ((uint8_t *)sb.magic - b,           0, "sb.magic@0");
        CHECK_EQ((uint8_t *)&sb.version_major - b,  4, "sb.version_major@4");
        CHECK_EQ((uint8_t *)&sb.version_minor - b,  5, "sb.version_minor@5");
        CHECK_EQ((uint8_t *)&sb.flags - b,          6, "sb.flags@6");
        CHECK_EQ((uint8_t *)&sb.file_count - b,     8, "sb.file_count@8");
        CHECK_EQ((uint8_t *)&sb.hash_offset - b,   12, "sb.hash_offset@12");
        CHECK_EQ((uint8_t *)&sb.hash_bucket_cnt - b, 16, "sb.hash_bucket_cnt@16");
        CHECK_EQ((uint8_t *)&sb.dirent_offset - b, 20, "sb.dirent_offset@20");
        CHECK_EQ((uint8_t *)&sb.data_offset - b,   24, "sb.data_offset@24");
        CHECK_EQ((uint8_t *)&sb.crc32 - b,         28, "sb.crc32@28");
    }

    /* dirent field offsets */
    {
        pjrfs_raw_dirent_t de;
        const uint8_t *b = (const uint8_t *)&de;
        CHECK_EQ((uint8_t *)&de.data_offset - b,     0, "de.data_offset@0");
        CHECK_EQ((uint8_t *)&de.file_size - b,       4, "de.file_size@4");
        CHECK_EQ((uint8_t *)&de.name_hash - b,       8, "de.name_hash@8");
        CHECK_EQ((uint8_t *)&de.name_len - b,       12, "de.name_len@12");
        CHECK_EQ((uint8_t *)&de.type - b,           14, "de.type@14");
        CHECK_EQ((uint8_t *)&de.reserved - b,       15, "de.reserved@15");
        CHECK_EQ((uint8_t *)&de.next_collision - b, 16, "de.next_collision@16");
        CHECK_EQ((uint8_t *)&de.crc16 - b,          20, "de.crc16@20");
        CHECK_EQ((uint8_t *)&de.reserved2 - b,      22, "de.reserved2@22");
        CHECK_EQ((uint8_t *)de.pad - b,             24, "de.pad@24");
    }

    printf("\n=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
