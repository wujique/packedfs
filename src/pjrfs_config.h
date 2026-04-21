/**
 * pjrfs_config.h
 * Compile‑time configuration for PJRFS runtime.
 *
 * This file must be provided by the user. The definitions below are defaults
 * that can be overridden by defining the macros before including this header.
 */

#ifndef PJRFS_CONFIG_H
#define PJRFS_CONFIG_H

/* --------------------------------------------------------------------------
 * System limits
 * -------------------------------------------------------------------------- */

#ifndef PJRFS_MAX_INSTANCES
#define PJRFS_MAX_INSTANCES     4   /**< Maximum number of concurrently mounted PJRFS instances */
#endif

#ifndef PJRFS_MAX_FD
#define PJRFS_MAX_FD            16  /**< Maximum number of open file descriptors across all instances */
#endif

#ifndef PJRFS_MAX_PATH_LEN
#define PJRFS_MAX_PATH_LEN      128 /**< Maximum length of a file path (including null terminator) */
#endif

#ifndef PJRFS_MAX_MOUNT_POINT_LEN
#define PJRFS_MAX_MOUNT_POINT_LEN 32 /**< Maximum length of a mount point string (including null) */
#endif

/* --------------------------------------------------------------------------
 * Feature toggles
 * -------------------------------------------------------------------------- */

/**
 * Define PJRFS_ENABLE_HASH_CACHE to keep the hash index in RAM after mount.
 * This speeds up file lookups but requires extra memory of size
 * (hash_bucket_cnt * 8) bytes.
 */
/* #define PJRFS_ENABLE_HASH_CACHE */

/**
 * Define PJRFS_NO_THREAD_SAFE to disable mutex locking.
 * Use this in single‑task environments to reduce code size.
 */
/* #define PJRFS_NO_THREAD_SAFE */

/* --------------------------------------------------------------------------
 * Error code mapping (adjust to match your system's error numbers)
 * -------------------------------------------------------------------------- */

#ifndef PJRFS_ERR_BADMAGIC
#define PJRFS_ERR_BADMAGIC      (-1000) /**< Image magic/version mismatch */
#endif

#ifndef PJRFS_ERR_NOMOUNT
#define PJRFS_ERR_NOMOUNT       (-1001) /**< No free slot in mount table */
#endif

#ifndef PJRFS_ERR_BUSY
#define PJRFS_ERR_BUSY          (-1002) /**< Mount point already occupied */
#endif

#endif /* PJRFS_CONFIG_H */
