#ifndef TCPIP_IPC_H
#define TCPIP_IPC_H

#include "sem.h"

typedef semaphore_handle ipc_sem_t;

static inline int sem_init(ipc_sem_t *sem, int pshared, unsigned int value)
{
    (void)pshared;

    if (sem == NULL) {
        return -1;
    }

    *sem = semaphore_create((uint8_t)value);
    return (*sem != NULL) ? 0 : -1;
}

static inline int sem_wait(ipc_sem_t *sem)
{
    if ((sem == NULL) || (*sem == NULL)) {
        return -1;
    }

    return semaphore_take(*sem, 0xFFFFFFFFUL) ? 0 : -1;
}

static inline int sem_post(ipc_sem_t *sem)
{
    if ((sem == NULL) || (*sem == NULL)) {
        return -1;
    }

    return semaphore_release(*sem) ? 0 : -1;
}

static inline void sem_destroy(ipc_sem_t *sem)
{
    if ((sem != NULL) && (*sem != NULL)) {
        semaphore_delete(*sem);
        *sem = NULL;
    }
}

#endif
