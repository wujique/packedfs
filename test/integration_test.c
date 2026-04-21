/**
 * integration_test.c
 * Mounts a PJRFS image and verifies all files can be read correctly.
 * Usage: integration_test <image.bin> <mount_point>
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

static int g_image_fd = -1;

static int flash_read_file(uint32_t offset, void *buf, uint32_t size)
{
    if (lseek(g_image_fd, offset, SEEK_SET) < 0) return -1;
    ssize_t n = read(g_image_fd, buf, size);
    return (n == (ssize_t)size) ? 0 : -1;
}

/* Recursively verify directory */
static int verify_dir(const char *mount_path)
{
    pjrfs_dir_t *dir = pjrfs_opendir(mount_path);
    if (!dir) {
        fprintf(stderr, "ERROR: opendir %s failed\n", mount_path);
        return -1;
    }
    
    pjrfs_dirent_t *dent;
    int errors = 0;
    while ((dent = pjrfs_readdir(dir)) != NULL) {
        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", mount_path, dent->name);
        
        if (dent->type == PJRFS_TYPE_DIR) {
            /* Recurse into subdirectory */
            errors += verify_dir(full_path);
        } else {
            /* Verify file */
            int fd = pjrfs_open(full_path, 0);
            if (fd < 0) {
                fprintf(stderr, "ERROR: open %s failed (%d)\n", full_path, fd);
                errors++;
                continue;
            }
            
            /* Read file content in chunks */
            char buf[4096];
            int total = 0;
            int n;
            while ((n = pjrfs_read(fd, buf, sizeof(buf))) > 0) {
                total += n;
                /* In a real test we would compare with original content */
                /* For now we just ensure we can read */
            }
            if (n < 0) {
                fprintf(stderr, "ERROR: read %s failed (%d)\n", full_path, n);
                errors++;
            }
            pjrfs_close(fd);
            
            /* Check stat size matches bytes read */
            pjrfs_stat_t st;
            if (pjrfs_stat(full_path, &st) == 0) {
                if (st.size != total) {
                    fprintf(stderr, "ERROR: %s size mismatch: stat %u read %d\n",
                            full_path, st.size, total);
                    errors++;
                }
            } else {
                fprintf(stderr, "ERROR: stat %s failed\n", full_path);
                errors++;
            }
        }
    }
    pjrfs_closedir(dir);
    return errors;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <image.bin> <mount_point>\n", argv[0]);
        return 1;
    }
    const char *image_path = argv[1];
    const char *mount_point = argv[2];
    
    g_image_fd = open(image_path, O_RDONLY);
    if (g_image_fd < 0) {
        perror("open image");
        return 1;
    }
    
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
    
    printf("Mounted %s at %s\n", image_path, mount_point);
    
    int errors = verify_dir(mount_point);
    
    if (errors == 0) {
        printf("All files verified successfully.\n");
    } else {
        fprintf(stderr, "Found %d errors.\n", errors);
    }
    
    pjrfs_umount(handle);
    close(g_image_fd);
    return errors == 0 ? 0 : 1;
}