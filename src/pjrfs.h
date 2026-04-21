/**
 * pjrfs.h
 * Public API for PJRFS (Packed Just‑Read Filesystem) runtime.
 */

#ifndef PJRFS_H
#define PJRFS_H

#include "pjrfs_config.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --------------------------------------------------------------------------
 * Forward declarations
 * -------------------------------------------------------------------------- */

typedef struct pjrfs_instance pjrfs_handle_t;
typedef struct pjrfs_dir pjrfs_dir_t;

/* --------------------------------------------------------------------------
 * Data structures
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t size;   /**< File size in bytes; 0 for directories */
    uint8_t  type;   /**< PJRFS_TYPE_FILE or PJRFS_TYPE_DIR */
} pjrfs_stat_t;

typedef struct {
    char name[PJRFS_MAX_PATH_LEN];   /**< Null‑terminated entry name */
    uint8_t type;                    /**< PJRFS_TYPE_FILE or PJRFS_TYPE_DIR */
} pjrfs_dirent_t;

/* --------------------------------------------------------------------------
 * Flash read callback
 * -------------------------------------------------------------------------- */

/**
 * Flash read callback prototype.
 * The user must provide a function with this signature that reads
 * `size` bytes from Flash offset `offset` into `buf`.
 *
 * @param offset   Absolute byte offset within the Flash device.
 * @param buf      Destination buffer.
 * @param size     Number of bytes to read.
 * @return         0 on success, negative error code on failure.
 */
typedef int (*pjrfs_flash_read_t)(uint32_t offset, void *buf, uint32_t size);

/* --------------------------------------------------------------------------
 * Mount configuration
 * -------------------------------------------------------------------------- */

typedef struct {
    const char          *mount_point;      /**< Mount point path, e.g., "/rom" */
    pjrfs_flash_read_t   flash_read;       /**< Flash read callback */
    uint32_t             image_base_offset; /**< Offset of PJRFS image within Flash */
} pjrfs_mount_cfg_t;

/* --------------------------------------------------------------------------
 * Mount / unmount
 * -------------------------------------------------------------------------- */

/**
 * Mount a PJRFS image.
 *
 * @param cfg     Mount configuration.
 * @param handle  Output handle for the mounted instance (valid on success).
 * @return        0 on success, negative error code on failure.
 */
int pjrfs_mount(const pjrfs_mount_cfg_t *cfg, pjrfs_handle_t **handle);

/**
 * Unmount a PJRFS instance.
 *
 * @param handle  Handle returned by pjrfs_mount.
 * @return        0 on success, negative error code on failure.
 */
int pjrfs_umount(pjrfs_handle_t *handle);

/* --------------------------------------------------------------------------
 * File operations
 * -------------------------------------------------------------------------- */

/**
 * Open a file for reading.
 *
 * @param path   Absolute path within the mounted PJRFS (e.g., "/rom/data.txt").
 * @param flags  Open flags. Only O_RDONLY (0) is supported; O_WRONLY or O_RDWR
 *               returns PJRFS_ERRNO_EROFS.
 * @return       File descriptor (≥0) on success, negative error code on failure.
 */
int pjrfs_open(const char *path, int flags);

/**
 * Read from an open file.
 *
 * @param fd     File descriptor returned by pjrfs_open.
 * @param buf    Destination buffer.
 * @param size   Maximum number of bytes to read.
 * @return       Number of bytes read (0 at EOF), negative error code on failure.
 */
int pjrfs_read(int fd, void *buf, uint32_t size);

/**
 * Reposition the file offset.
 *
 * @param fd       File descriptor.
 * @param offset   Offset relative to `whence`.
 * @param whence   SEEK_SET, SEEK_CUR, or SEEK_END.
 * @return         New absolute offset on success, negative error code on failure.
 */
int32_t pjrfs_lseek(int fd, int32_t offset, int whence);

/**
 * Close a file descriptor.
 *
 * @param fd     File descriptor.
 * @return       0 on success, negative error code on failure.
 */
int pjrfs_close(int fd);

/**
 * Obtain file status.
 *
 * @param path   File path.
 * @param st     Output status structure.
 * @return       0 on success, negative error code on failure.
 */
int pjrfs_stat(const char *path, pjrfs_stat_t *st);

/* --------------------------------------------------------------------------
 * Directory operations
 * -------------------------------------------------------------------------- */

/**
 * Open a directory for reading.
 *
 * @param path   Directory path.
 * @return       Directory handle on success, NULL on error.
 */
pjrfs_dir_t *pjrfs_opendir(const char *path);

/**
 * Read the next directory entry.
 *
 * @param dir    Directory handle.
 * @return       Pointer to a directory entry, or NULL at end‑of‑directory.
 */
pjrfs_dirent_t *pjrfs_readdir(pjrfs_dir_t *dir);

/**
 * Close a directory handle.
 *
 * @param dir    Directory handle.
 * @return       0 on success, negative error code on failure.
 */
int pjrfs_closedir(pjrfs_dir_t *dir);

/* --------------------------------------------------------------------------
 * Error codes (POSIX‑like, negative values)
 * -------------------------------------------------------------------------- */

#define PJRFS_ERRNO_EPERM       (-1)   /* Operation not permitted */
#define PJRFS_ERRNO_ENOENT      (-2)   /* No such file or directory */
#define PJRFS_ERRNO_EIO         (-5)   /* I/O error */
#define PJRFS_ERRNO_EBADF       (-9)   /* Bad file descriptor */
#define PJRFS_ERRNO_ENOMEM      (-12)  /* Out of memory */
#define PJRFS_ERRNO_EACCES      (-13)  /* Permission denied */
#define PJRFS_ERRNO_EFAULT      (-14)  /* Bad address */
#define PJRFS_ERRNO_EBUSY       (-16)  /* Device or resource busy */
#define PJRFS_ERRNO_EEXIST      (-17)  /* File exists */
#define PJRFS_ERRNO_ENOTDIR     (-20)  /* Not a directory */
#define PJRFS_ERRNO_EISDIR      (-21)  /* Is a directory */
#define PJRFS_ERRNO_EINVAL      (-22)  /* Invalid argument */
#define PJRFS_ERRNO_ENFILE      (-23)  /* Too many open files in system */
#define PJRFS_ERRNO_EMFILE      (-24)  /* Too many open files */
#define PJRFS_ERRNO_EFBIG       (-27)  /* File too large */
#define PJRFS_ERRNO_ENOSPC      (-28)  /* No space left on device */
#define PJRFS_ERRNO_EROFS       (-30)  /* Read‑only file system */
#define PJRFS_ERRNO_EMLINK      (-31)  /* Too many links */
#define PJRFS_ERRNO_EDOM        (-33)  /* Math argument out of domain */
#define PJRFS_ERRNO_ERANGE      (-34)  /* Math result not representable */

#ifdef __cplusplus
}
#endif

#endif /* PJRFS_H */
