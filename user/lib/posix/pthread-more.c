/* SPDX-License-Identifier: GPL-2.0 */
#include "pthread-internal.h"
#include <errno.h>
#include <string.h>
#include <time.h>

int pthread_spin_init(pthread_spinlock_t *lock, int pshared)
{
	if (!lock)
		return EINVAL;
	if (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED)
		return EINVAL;
	*lock = 0;
	return 0;
}

int pthread_spin_destroy(pthread_spinlock_t *lock)
{
	if (!lock)
		return EINVAL;
	if (__atomic_load_n(lock, __ATOMIC_ACQUIRE))
		return EBUSY;
	return 0;
}

int pthread_spin_lock(pthread_spinlock_t *lock)
{
	if (!lock)
		return EINVAL;
	while (__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE)) {
		while (__atomic_load_n(lock, __ATOMIC_RELAXED))
			__asm__ volatile("pause");
	}
	return 0;
}

int pthread_spin_trylock(pthread_spinlock_t *lock)
{
	int expected = 0;

	if (!lock)
		return EINVAL;
	if (__atomic_compare_exchange_n(lock, &expected, 1, 0,
					__ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
		return 0;
	return EBUSY;
}

int pthread_spin_unlock(pthread_spinlock_t *lock)
{
	if (!lock)
		return EINVAL;
	__atomic_store_n(lock, 0, __ATOMIC_RELEASE);
	return 0;
}

int pthread_barrierattr_init(pthread_barrierattr_t *attr)
{
	if (!attr)
		return EINVAL;
	attr->unused = PTHREAD_PROCESS_PRIVATE;
	return 0;
}

int pthread_barrierattr_destroy(pthread_barrierattr_t *attr)
{
	if (!attr)
		return EINVAL;
	return 0;
}

int pthread_barrierattr_setpshared(pthread_barrierattr_t *attr, int pshared)
{
	if (!attr || (pshared != PTHREAD_PROCESS_PRIVATE &&
		      pshared != PTHREAD_PROCESS_SHARED))
		return EINVAL;
	attr->unused = pshared;
	return 0;
}

int pthread_barrierattr_getpshared(const pthread_barrierattr_t *attr,
				   int *pshared)
{
	if (!attr || !pshared)
		return EINVAL;
	*pshared = attr->unused;
	return 0;
}

int pthread_barrier_init(pthread_barrier_t *barrier,
			 const pthread_barrierattr_t *attr, unsigned int count)
{
	if (!barrier || count == 0)
		return EINVAL;
	(void)attr;
	memset(barrier, 0, sizeof(*barrier));
	(void)pthread_mutex_init(&barrier->mutex, 0);
	(void)pthread_cond_init(&barrier->cond, 0);
	barrier->count = count;
	return 0;
}

int pthread_barrier_destroy(pthread_barrier_t *barrier)
{
	if (!barrier)
		return EINVAL;
	if (barrier->waiting)
		return EBUSY;
	(void)pthread_mutex_destroy(&barrier->mutex);
	(void)pthread_cond_destroy(&barrier->cond);
	return 0;
}

int pthread_barrier_wait(pthread_barrier_t *barrier)
{
	unsigned int gen;
	int serial = 0;

	if (!barrier)
		return EINVAL;
	(void)pthread_mutex_lock(&barrier->mutex);
	gen = barrier->generation;
	barrier->waiting++;
	if (barrier->waiting == barrier->count) {
		barrier->waiting = 0;
		barrier->generation++;
		(void)pthread_cond_broadcast(&barrier->cond);
		serial = 1;
	} else {
		while (barrier->generation == gen)
			(void)pthread_cond_wait(&barrier->cond, &barrier->mutex);
	}
	(void)pthread_mutex_unlock(&barrier->mutex);
	return serial ? PTHREAD_BARRIER_SERIAL_THREAD : 0;
}

int pthread_tryjoin_np(pthread_t thread, void **retval)
{
	struct posix_thread *t = thread;

	if (!t || t == &posix_main_thread || t == pthread_self())
		return EDEADLK;
	if (t->detached || t->joined)
		return EINVAL;
	if (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE))
		return EBUSY;
	return pthread_join(thread, retval);
}

int pthread_timedjoin_np(pthread_t thread, void **retval,
			 const struct timespec *abstime)
{
	struct posix_thread *t = thread;
	struct timespec now;
	long long sec, nsec, ms;

	if (!t || t == &posix_main_thread || t == pthread_self())
		return EDEADLK;
	if (t->detached || t->joined)
		return EINVAL;
	if (!abstime)
		return pthread_join(thread, retval);
	if (__atomic_load_n(&t->done, __ATOMIC_ACQUIRE))
		return pthread_join(thread, retval);
	if (clock_gettime(CLOCK_REALTIME, &now) < 0)
		return EINVAL;
	sec = (long long)abstime->tv_sec - now.tv_sec;
	nsec = (long long)abstime->tv_nsec - now.tv_nsec;
	if (nsec < 0) {
		sec--;
		nsec += 1000000000LL;
	}
	if (sec < 0 || (sec == 0 && nsec <= 0))
		return ETIMEDOUT;
	ms = sec * 1000 + (nsec + 999999) / 1000000;
	if (ms > 0x7fffffffLL)
		ms = 0x7fffffffLL;
	(void)ironos_futex((void *)&t->done,
			   IRONOS_FUTEX_WAIT | IRONOS_FUTEX_PRIVATE, 0,
			   (unsigned int)ms);
	if (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE))
		return ETIMEDOUT;
	return pthread_join(thread, retval);
}