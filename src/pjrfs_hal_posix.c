/**
 * pjrfs_hal_posix.c
 * POSIX‑based HAL implementation for PJRFS (host testing).
 */

#include "pjrfs_hal.h"
#include <pthread.h>
#include <stdlib.h>

/* --------------------------------------------------------------------------
 * Mutex implementation using pthread
 * -------------------------------------------------------------------------- */

void pjrfs_mutex_create(pjrfs_mutex_t *m)
{
    pthread_mutex_t *pm = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    if (pm != NULL) {
        pthread_mutex_init(pm, NULL);
    }
    *m = (pjrfs_mutex_t)pm;
}

void pjrfs_mutex_lock(pjrfs_mutex_t *m)
{
    if (m != NULL && *m != NULL) {
        pthread_mutex_lock((pthread_mutex_t *)(*m));
    }
}

void pjrfs_mutex_unlock(pjrfs_mutex_t *m)
{
    if (m != NULL && *m != NULL) {
        pthread_mutex_unlock((pthread_mutex_t *)(*m));
    }
}

void pjrfs_mutex_destroy(pjrfs_mutex_t *m)
{
    if (m != NULL && *m != NULL) {
        pthread_mutex_destroy((pthread_mutex_t *)(*m));
        free(*m);
        *m = NULL;
    }
}

/* --------------------------------------------------------------------------
 * Memory allocation using standard C library
 * -------------------------------------------------------------------------- */

void *pjrfs_malloc(uint32_t size)
{
    return malloc(size);
}

void pjrfs_free(void *ptr)
{
    free(ptr);
}
