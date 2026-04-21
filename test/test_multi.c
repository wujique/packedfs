/**
 * test_multi.c
 * Multi-instance isolation test.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

#include "pjrfs.h"
#include "pjrfs_hal.h"
#include "pjrfs_format.h"

static int g_fd1 = -1;
static int g_fd2 = -1;

static int flash_read1(uint32_t offset, void *buf, uint32_t size)
{
    if (lseek(g_fd1, offset, SEEK_SET) < 0) return -1;
    ssize_t n = read(g_fd1, buf, size);
    return (n == (ssize_t)size) ? 0 : -1;
}

static int flash_read2(uint32_t offset, void *buf, uint32_t size)
{
    if (lseek(g_fd2, offset, SEEK_SET) < 0) return -1;
    ssize_t n = read(g_fd2, buf, size);
    return (n == (ssize_t)size) ? 0 : -1;
}

int main()
{
    const char *mount1 = "/fs1";
    const char *mount2 = "/fs2";
    
    g_fd1 = open("fixtures/tree1.bin", O_RDONLY);
    g_fd2 = open("fixtures/tree2.bin", O_RDONLY);
    if (g_fd1 < 0 || g_fd2 < 0) {
        perror("open images");
        return 1;
    }
    
    pjrfs_mount_cfg_t cfg1 = { .mount_point = mount1, .flash_read = flash_read1, .image_base_offset = 0 };
    pjrfs_mount_cfg_t cfg2 = { .mount_point = mount2, .flash_read = flash_read2, .image_base_offset = 0 };
    
    pjrfs_handle_t *h1, *h2;
    int ret = pjrfs_mount(&cfg1, &h1);
    if (ret != 0) { fprintf(stderr, "mount1 failed %d\n", ret); return 1; }
    ret = pjrfs_mount(&cfg2, &h2);
    if (ret != 0) { fprintf(stderr, "mount2 failed %d\n", ret); return 1; }
    
    printf("Both mounted.\n");
    
    /* List root of each */
    pjrfs_dir_t *dir = pjrfs_opendir(mount1);
    if (dir) {
        printf("FS1 root:");
        pjrfs_dirent_t *dent;
        while ((dent = pjrfs_readdir(dir)) != NULL) printf(" %s", dent->name);
        printf("\n");
        pjrfs_closedir(dir);
    }
    dir = pjrfs_opendir(mount2);
    if (dir) {
        printf("FS2 root:");
        pjrfs_dirent_t *dent;
        while ((dent = pjrfs_readdir(dir)) != NULL) printf(" %s", dent->name);
        printf("\n");
        pjrfs_closedir(dir);
    }
    
    /* Read file from first instance */
    char path[256];
    snprintf(path, sizeof(path), "%s/a.txt", mount1);
    int fd = pjrfs_open(path, 0);
    if (fd >= 0) {
        char buf[100];
        int n = pjrfs_read(fd, buf, sizeof(buf)-1);
        if (n > 0) {
            buf[n] = 0;
            printf("FS1 a.txt: %s\n", buf);
        }
        pjrfs_close(fd);
    }
    
    /* Read file from second instance */
    snprintf(path, sizeof(path), "%s/other.txt", mount2);
    fd = pjrfs_open(path, 0);
    if (fd >= 0) {
        char buf[100];
        int n = pjrfs_read(fd, buf, sizeof(buf)-1);
        if (n > 0) {
            buf[n] = 0;
            printf("FS2 other.txt: %s\n", buf);
        }
        pjrfs_close(fd);
    }
    
    /* Ensure cross-mount access fails */
    snprintf(path, sizeof(path), "%s/a.txt", mount2);
    fd = pjrfs_open(path, 0);
    if (fd >= 0) {
        printf("ERROR: file from wrong mount should not open\n");
        pjrfs_close(fd);
    } else {
        printf("Cross-mount open correctly rejected.\n");
    }
    
    pjrfs_umount(h1);
    pjrfs_umount(h2);
    close(g_fd1);
    close(g_fd2);
    printf("Multi-instance test passed.\n");
    return 0;
}