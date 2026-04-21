/**
 * pjrfs_hal.h
 * Hardware Abstraction Layer (HAL) interface for PJRFS.
 *
 * The user must provide implementations of these functions for the target
 * RTOS/platform. A POSIX‑based reference implementation is provided in
 * pjrfs_hal_posix.c for testing on host machines.
 */

#ifndef PJRFS_HAL_H
#define PJRFS_HAL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --------------------------------------------------------------------------
 * Mutex abstraction
 * -------------------------------------------------------------------------- */

/**
 * Opaque mutex handle.
 * The actual type is platform‑dependent (e.g., pthread_mutex_t*).
 */
typedef void* pjrfs_mutex_t;

/**
 * Create a mutex.
 * @param m   Pointer to a mutex handle that will be initialized.
 */
void pjrfs_mutex_create(pjrfs_mutex_t *m);

/**
 * Lock a mutex.
 * @param m   Mutex handle.
 */
void pjrfs_mutex_lock(pjrfs_mutex_t *m);

/**
 * Unlock a mutex.
 * @param m   Mutex handle.
 */
void pjrfs_mutex_unlock(pjrfs_mutex_t *m);

/**
 * Destroy a mutex.
 * @param m   Mutex handle.
 */
void pjrfs_mutex_destroy(pjrfs_mutex_t *m);

/* --------------------------------------------------------------------------
 * Memory allocation abstraction
 * -------------------------------------------------------------------------- */

/**
 * Allocate memory.
 * @param size   Number of bytes to allocate.
 * @return       Pointer to allocated memory, or NULL on failure.
 */
void *pjrfs_malloc(uint32_t size);

/**
 * Free memory.
 * @param ptr   Pointer previously returned by pjrfs_malloc.
 */
void pjrfs_free(void *ptr);

#ifdef __cplusplus
}
#endif

#endif /* PJRFS_HAL_H */
