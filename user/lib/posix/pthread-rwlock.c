/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <pthread.h>

int pthread_rwlock_init(pthread_rwlock_t *rwlock,
			const pthread_rwlockattr_t *attr)
{
	int ret;

	(void)attr;
	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_init(&rwlock->mutex, 0);
	if (ret)
		return ret;
	(void)pthread_cond_init(&rwlock->cond, 0);
	rwlock->readers = 0;
	rwlock->writer = 0;
	rwlock->waiting_writers = 0;
	return 0;
}

int pthread_rwlock_destroy(pthread_rwlock_t *rwlock)
{
	if (!rwlock)
		return EINVAL;
	if (rwlock->readers || rwlock->writer || rwlock->waiting_writers)
		return EBUSY;
	(void)pthread_cond_destroy(&rwlock->cond);
	return pthread_mutex_destroy(&rwlock->mutex);
}

int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock)
{
	int ret;

	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	while (rwlock->writer || rwlock->waiting_writers)
		(void)pthread_cond_wait(&rwlock->cond, &rwlock->mutex);
	rwlock->readers++;
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t *rwlock)
{
	int ret;

	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	if (rwlock->writer || rwlock->waiting_writers) {
		(void)pthread_mutex_unlock(&rwlock->mutex);
		return EBUSY;
	}
	rwlock->readers++;
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock)
{
	int ret;

	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	rwlock->waiting_writers++;
	while (rwlock->writer || rwlock->readers)
		(void)pthread_cond_wait(&rwlock->cond, &rwlock->mutex);
	rwlock->waiting_writers--;
	rwlock->writer = 1;
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_trywrlock(pthread_rwlock_t *rwlock)
{
	int ret;

	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	if (rwlock->writer || rwlock->readers) {
		(void)pthread_mutex_unlock(&rwlock->mutex);
		return EBUSY;
	}
	rwlock->writer = 1;
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_unlock(pthread_rwlock_t *rwlock)
{
	int ret;

	if (!rwlock)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	if (rwlock->writer) {
		rwlock->writer = 0;
		(void)pthread_cond_broadcast(&rwlock->cond);
	} else if (rwlock->readers) {
		rwlock->readers--;
		if (!rwlock->readers)
			(void)pthread_cond_broadcast(&rwlock->cond);
	} else {
		(void)pthread_mutex_unlock(&rwlock->mutex);
		return EPERM;
	}
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_timedrdlock(pthread_rwlock_t *rwlock,
			       const struct timespec *abstime)
{
	int ret;

	if (!rwlock || !abstime)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	while (rwlock->writer || rwlock->waiting_writers) {
		ret = pthread_cond_timedwait(&rwlock->cond, &rwlock->mutex,
					     abstime);
		if (ret == ETIMEDOUT) {
			(void)pthread_mutex_unlock(&rwlock->mutex);
			return ETIMEDOUT;
		}
		if (ret) {
			(void)pthread_mutex_unlock(&rwlock->mutex);
			return ret;
		}
	}
	rwlock->readers++;
	return pthread_mutex_unlock(&rwlock->mutex);
}

int pthread_rwlock_timedwrlock(pthread_rwlock_t *rwlock,
			       const struct timespec *abstime)
{
	int ret;

	if (!rwlock || !abstime)
		return EINVAL;
	ret = pthread_mutex_lock(&rwlock->mutex);
	if (ret)
		return ret;
	rwlock->waiting_writers++;
	while (rwlock->writer || rwlock->readers) {
		ret = pthread_cond_timedwait(&rwlock->cond, &rwlock->mutex,
					     abstime);
		if (ret == ETIMEDOUT) {
			rwlock->waiting_writers--;
			(void)pthread_cond_broadcast(&rwlock->cond);
			(void)pthread_mutex_unlock(&rwlock->mutex);
			return ETIMEDOUT;
		}
		if (ret) {
			rwlock->waiting_writers--;
			(void)pthread_cond_broadcast(&rwlock->cond);
			(void)pthread_mutex_unlock(&rwlock->mutex);
			return ret;
		}
	}
	rwlock->waiting_writers--;
	rwlock->writer = 1;
	return pthread_mutex_unlock(&rwlock->mutex);
}
