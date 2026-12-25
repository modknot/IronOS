/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_SEMAPHORE_H
#define _POSIX_SEMAPHORE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <pthread.h>
#include <time.h>

typedef struct {
	pthread_mutex_t mutex;
	pthread_cond_t cond;
	unsigned int value;
} sem_t;

#define SEM_VALUE_MAX 65535
#define SEM_FAILED ((sem_t *)0)

int sem_init(sem_t *sem, int pshared, unsigned int value);
int sem_destroy(sem_t *sem);
int sem_wait(sem_t *sem);
int sem_trywait(sem_t *sem);
int sem_timedwait(sem_t *sem, const struct timespec *abstime);
int sem_post(sem_t *sem);
int sem_getvalue(sem_t *sem, int *sval);

#ifdef __cplusplus
}
#endif

#endif
