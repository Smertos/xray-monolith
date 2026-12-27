#ifndef XW_SEMAPHORE_H
#define XW_SEMAPHORE_H
#include <_xw.h>
typedef struct { void* lock; void* cond; unsigned count; } sem_t; /* SRWLOCK + CONDITION_VARIABLE */
XW_BEGIN int sem_init(sem_t*, int, unsigned); int sem_destroy(sem_t*); int sem_post(sem_t*); int sem_wait(sem_t*); int sem_trywait(sem_t*); XW_END
#endif
