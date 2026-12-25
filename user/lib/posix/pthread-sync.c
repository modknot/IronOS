/* SPDX-License-Identifier: GPL-2.0 */
#include "pthread-internal.h"

static long futex_wait(void *addr, unsigned int value)
{
	return ironos_futex(addr, IRONOS_FUTEX_WAIT |
			    IRONOS_FUTEX_PRIVATE, value, 0);
}

static long futex_wake(void *addr, unsigned int count)
{
	return ironos_futex(addr, IRONOS_FUTEX_WAKE |
			    IRONOS_FUTEX_PRIVATE, count, 0);
}

int pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
	if (!attr)
		return EINVAL;
	attr->type = PTHREAD_MUTEX_NORMAL;
	attr->pshared = PTHREAD_PROCESS_PRIVATE;
	attr->robust = PTHREAD_MUTEX_STALLED;
	return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attr)
{
	(void)attr;
	return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type)
{
	if (!attr || (type != PTHREAD_MUTEX_NORMAL &&
		      type != PTHREAD_MUTEX_RECURSIVE &&
		      type != PTHREAD_MUTEX_ERRORCHECK))
		return EINVAL;
	attr->type = type;
	return 0;
}

int pthread_mutexattr_gettype(const pthread_mutexattr_t *attr, int *type)
{
	if (!attr || !type)
		return EINVAL;
	*type = attr->type;
	return 0;
}

int pthread_mutexattr_setpshared(pthread_mutexattr_t *attr, int pshared)
{
	if (!attr || (pshared != PTHREAD_PROCESS_PRIVATE &&
		      pshared != PTHREAD_PROCESS_SHARED))
		return EINVAL;
	attr->pshared = pshared;
	return 0;
}

int pthread_mutexattr_getpshared(const pthread_mutexattr_t *attr, int *pshared)
{
	if (!attr || !pshared)
		return EINVAL;
	*pshared = attr->pshared;
	return 0;
}

int pthread_mutexattr_setrobust(pthread_mutexattr_t *attr, int robust)
{
	if (!attr || (robust != PTHREAD_MUTEX_STALLED &&
		      robust != PTHREAD_MUTEX_ROBUST))
		return EINVAL;
	attr->robust = robust;
	return 0;
}

int pthread_mutexattr_getrobust(const pthread_mutexattr_t *attr, int *robust)
{
	if (!attr || !robust)
		return EINVAL;
	*robust = attr->robust;
	return 0;
}

int pthread_mutex_consistent(pthread_mutex_t *mutex)
{
	if (!mutex)
		return EINVAL;
	if (!mutex->robust || mutex->owner != ironos_gettid())
		return EPERM;
	return 0;
}

int pthread_mutex_init(pthread_mutex_t *mutex,
		       const pthread_mutexattr_t *attr)
{
	if (!mutex)
		return EINVAL;
	mutex->lock = 0;
	mutex->owner = 0;
	mutex->count = 0;
	mutex->type = attr ? attr->type : PTHREAD_MUTEX_NORMAL;
	mutex->robust = attr ? (attr->robust == PTHREAD_MUTEX_ROBUST) : 0;
	return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex)
{
	if (!mutex)
		return EINVAL;
	if (__atomic_load_n(&mutex->lock, __ATOMIC_ACQUIRE))
		return EBUSY;
	return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *mutex)
{
	int expected = 0;
	int self;

	if (!mutex)
		return EINVAL;
	self = ironos_gettid();
	if (mutex->type == PTHREAD_MUTEX_RECURSIVE && mutex->owner == self) {
		mutex->count++;
		return 0;
	}
	if (mutex->type == PTHREAD_MUTEX_ERRORCHECK && mutex->owner == self)
		return EBUSY;
	if (__atomic_compare_exchange_n(&mutex->lock, &expected, 1, 0,
					__ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
		mutex->owner = self;
		mutex->count = 1;
		return 0;
	}
	return EBUSY;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)
{
	int self;

	if (!mutex)
		return EINVAL;
	self = ironos_gettid();
	if (mutex->type == PTHREAD_MUTEX_RECURSIVE && mutex->owner == self) {
		mutex->count++;
		return 0;
	}
	if (mutex->type == PTHREAD_MUTEX_ERRORCHECK && mutex->owner == self)
		return EDEADLK;
	if (pthread_mutex_trylock(mutex) == 0)
		return 0;
	for (;;) {
		int v = __atomic_load_n(&mutex->lock, __ATOMIC_ACQUIRE);

		if (v == 0) {
			if (pthread_mutex_trylock(mutex) == 0)
				return 0;
			continue;
		}
		if (v == 1 &&
		    __atomic_compare_exchange_n(&mutex->lock, &v, 2, 0,
						__ATOMIC_RELAXED,
						__ATOMIC_RELAXED))
			v = 2;
		(void)futex_wait(&mutex->lock, (unsigned int)v);
	}
}

int pthread_mutex_unlock(pthread_mutex_t *mutex)
{
	int self;

	if (!mutex)
		return EINVAL;
	self = ironos_gettid();
	if (mutex->type == PTHREAD_MUTEX_ERRORCHECK && mutex->owner != self)
		return EPERM;
	if (mutex->type == PTHREAD_MUTEX_RECURSIVE && mutex->owner == self &&
	    mutex->count > 1) {
		mutex->count--;
		return 0;
	}
	mutex->owner = 0;
	mutex->count = 0;
	if (__atomic_exchange_n(&mutex->lock, 0, __ATOMIC_RELEASE) == 2)
		(void)futex_wake(&mutex->lock, 1);
	return 0;
}

int pthread_cond_init(pthread_cond_t *cond,
		      const pthread_condattr_t *attr)
{
	if (!cond)
		return EINVAL;
	cond->seq = 0;
	cond->clock_id = attr ? attr->clock_id : CLOCK_REALTIME;
	cond->pshared = attr ? attr->pshared : PTHREAD_PROCESS_PRIVATE;
	return 0;
}

int pthread_cond_destroy(pthread_cond_t *cond)
{
	(void)cond;
	return 0;
}

int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex)
{
	int seq;

	if (!cond || !mutex)
		return EINVAL;
	seq = __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE);
	(void)pthread_mutex_unlock(mutex);
	while (__atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) == seq)
		(void)futex_wait(&cond->seq, (unsigned int)seq);
	return pthread_mutex_lock(mutex);
}

int pthread_cond_signal(pthread_cond_t *cond)
{
	if (!cond)
		return EINVAL;
	__atomic_add_fetch(&cond->seq, 1, __ATOMIC_RELEASE);
	(void)futex_wake(&cond->seq, 1);
	return 0;
}

int pthread_cond_broadcast(pthread_cond_t *cond)
{
	if (!cond)
		return EINVAL;
	__atomic_add_fetch(&cond->seq, 1, __ATOMIC_RELEASE);
	(void)futex_wake(&cond->seq, 0x7fffffff);
	return 0;
}

int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
			   const struct timespec *abstime)
{
	struct timespec now;
	int seq;
	int ret;

	if (!cond || !mutex || !abstime)
		return EINVAL;
	seq = __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE);
	(void)pthread_mutex_unlock(mutex);
	for (;;) {
		long long sec, nsec, ms;

		if (__atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) != seq)
			return pthread_mutex_lock(mutex);
		if (clock_gettime(cond->clock_id == CLOCK_MONOTONIC ?
				  CLOCK_MONOTONIC : CLOCK_REALTIME, &now) < 0)
			break;
		sec = (long long)abstime->tv_sec - now.tv_sec;
		nsec = (long long)abstime->tv_nsec - now.tv_nsec;
		if (nsec < 0) {
			sec--;
			nsec += 1000000000LL;
		}
		if (sec < 0 || (sec == 0 && nsec <= 0)) {
			(void)pthread_mutex_lock(mutex);
			return ETIMEDOUT;
		}
		ms = sec * 1000 + (nsec + 999999) / 1000000;
		if (ms > 0x7fffffffLL)
			ms = 0x7fffffffLL;
		(void)ironos_futex(&cond->seq, IRONOS_FUTEX_WAIT |
				   IRONOS_FUTEX_PRIVATE, (unsigned int)seq,
				   (unsigned int)ms);
	}
	ret = pthread_mutex_lock(mutex);
	return ret ? ret : ETIMEDOUT;
}

int pthread_once(pthread_once_t *once, void (*init)(void))
{
	int expected = 0;

	if (!once || !init)
		return EINVAL;
	if (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) == 2)
		return 0;
	if (__atomic_compare_exchange_n(&once->state, &expected, 1, 0,
					__ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
		init();
		__atomic_store_n(&once->state, 2, __ATOMIC_RELEASE);
		(void)futex_wake(&once->state, 0x7fffffff);
		return 0;
	}
	while (__atomic_load_n(&once->state, __ATOMIC_ACQUIRE) != 2)
		(void)futex_wait(&once->state, 1);
	return 0;
}
