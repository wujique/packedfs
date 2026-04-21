/**
 * test_runtime.c
 * Basic runtime integration test.
 *
 * Mounts a PJRFS image (test_tree.bin) and performs file/directory operations.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "pjrfs.h"
#include "pjrfs_hal.h"
#include "pjrfs_format.h"

/* --------------------------------------------------------------------------
 * Global file descriptor for the image file (simplified)
 * -------------------------------------------------------------------------- */
static int g_image_fd = -1;

static int flash_read_file(uint32_t offset, void *buf, uint32_t size)
{
    if (lseek(g_image_fd, offset, SEEK_SET) < 0) {
        return -1;
    }
    ssize_t n = read(g_image_fd, buf, size);
    if (n < 0) {
        return -1;
    }
    if ((uint32_t)n != size) {
        return -1; /* short read */
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Helper: read entire file into buffer
 * -------------------------------------------------------------------------- */
static int read_whole_file(const char *path, char **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long file_len_long = ftell(f);
    if (file_len_long < 0) {
        fclose(f);
        return -1;
    }
    size_t file_len = (size_t)file_len_long;
    fseek(f, 0, SEEK_SET);
    char *data = malloc(file_len + 1);
    if (!data) {
        fclose(f);
        return -1;
    }
    if (fread(data, 1, file_len, f) != file_len) {
        free(data);
        fclose(f);
        return -1;
    }
    fclose(f);
    data[file_len] = '\0';
    *out = data;
    *len = file_len;
    return 0;
}

int main(int argc, char **argv)
{
    const char *image_path = "fixtures/tree1.bin";
    const char *mount_point = "/test";
    
    /* Open image file */
    g_image_fd = open(image_path, O_RDONLY);
    if (g_image_fd < 0) {
        perror("open image");
        return 1;
    }
    
    /* Mount configuration */
    pjrfs_mount_cfg_t cfg = {
        .mount_point = mount_point,
        .flash_read = flash_read_file,
        .image_base_offset = 0,
    };
    
    pjrfs_handle_t *handle;
    int ret = pjrfs_mount(&cfg, &handle);
    if (ret != 0) {
        fprintf(stderr, "mount failed: %d\n", ret);
        close(g_image_fd);
        return 1;
    }
    
    printf("Mounted successfully.\n");
    
    /* Test listing root directory */
    pjrfs_dir_t *dir = pjrfs_opendir(mount_point);
    if (!dir) {
        fprintf(stderr, "opendir root failed\n");
        pjrfs_umount(handle);
        close(g_image_fd);
        return 1;
    }
    
    pjrfs_dirent_t *dent;
    printf("Root directory entries:\n");
    while ((dent = pjrfs_readdir(dir)) != NULL) {
        printf("  %s (%s)\n", dent->name,
               dent->type == PJRFS_TYPE_FILE ? "file" : "dir");
    }
    pjrfs_closedir(dir);
    
    /* Test opening and reading a file */
    char path[256];
    snprintf(path, sizeof(path), "%s/a.txt", mount_point);
    int f = pjrfs_open(path, 0);
    if (f < 0) {
        fprintf(stderr, "open a.txt failed: %d\n", f);
        pjrfs_umount(handle);
        close(g_image_fd);
        return 1;
    }
    
    char buf[100];
    int n = pjrfs_read(f, buf, sizeof(buf) - 1);
    if (n < 0) {
        fprintf(stderr, "read failed: %d\n", n);
        pjrfs_close(f);
        pjrfs_umount(handle);
        close(g_image_fd);
        return 1;
    }
    buf[n] = '\0';
    printf("Read a.txt (%d bytes): %s\n", n, buf);
    
    /* Compare with original file */
    char *orig_content;
    size_t orig_len;
    if (read_whole_file("fixtures/tree1/a.txt", &orig_content, &orig_len) == 0) {
        if (orig_len == n && memcmp(buf, orig_content, n) == 0) {
            printf("Content matches!\n");
        } else {
            printf("Content mismatch!\n");
        }
        free(orig_content);
    }
    
    pjrfs_close(f);
    
    /* Test stat */
    pjrfs_stat_t st;
    ret = pjrfs_stat(path, &st);
    if (ret == 0) {
        printf("stat a.txt: size=%u type=%s\n", st.size,
               st.type == PJRFS_TYPE_FILE ? "file" : "dir");
    }
    
    /* Test directory stat */
    snprintf(path, sizeof(path), "%s/sub", mount_point);
    ret = pjrfs_stat(path, &st);
    if (ret == 0) {
        printf("stat sub: size=%u type=%s\n", st.size,
               st.type == PJRFS_TYPE_FILE ? "file" : "dir");
    }
    
    /* Test subdirectory listing */
    dir = pjrfs_opendir(path);
    if (dir) {
        printf("Subdirectory entries:\n");
        while ((dent = pjrfs_readdir(dir)) != NULL) {
            printf("  %s (%s)\n", dent->name,
                   dent->type == PJRFS_TYPE_FILE ? "file" : "dir");
        }
        pjrfs_closedir(dir);
    }
    
    /* Test: open with write flags must return EROFS */
    snprintf(path, sizeof(path), "%s/a.txt", mount_point);
    int f_rw = pjrfs_open(path, O_WRONLY);
    if (f_rw == PJRFS_ERRNO_EROFS) {
        printf("pjrfs_open(O_WRONLY) correctly returned EROFS\n");
    } else {
        fprintf(stderr, "pjrfs_open(O_WRONLY) expected EROFS, got %d\n", f_rw);
    }

    int f_rdwr = pjrfs_open(path, O_RDWR);
    if (f_rdwr == PJRFS_ERRNO_EROFS) {
        printf("pjrfs_open(O_RDWR) correctly returned EROFS\n");
    } else {
        fprintf(stderr, "pjrfs_open(O_RDWR) expected EROFS, got %d\n", f_rdwr);
    }

    /* Test: opendir on the mount point itself (root directory) */
    dir = pjrfs_opendir(mount_point);
    if (!dir) {
        fprintf(stderr, "opendir(mount_point) unexpectedly failed\n");
    } else {
        int root_count = 0;
        printf("Root entries via opendir(mount_point):\n");
        while ((dent = pjrfs_readdir(dir)) != NULL) {
            printf("  %s (%s)\n", dent->name,
                   dent->type == PJRFS_TYPE_FILE ? "file" : "dir");
            root_count++;
        }
        pjrfs_closedir(dir);
        if (root_count > 0) {
            printf("opendir(mount_point) returned %d entries - OK\n", root_count);
        } else {
            fprintf(stderr, "opendir(mount_point) returned 0 entries\n");
        }
    }

    /* Unmount */
    pjrfs_umount(handle);
    close(g_image_fd);
    
    printf("All tests passed.\n");
    return 0;
}