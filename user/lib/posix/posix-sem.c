/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <semaphore.h>

int sem_init(sem_t *sem, int pshared, unsigned int value)
{
	int ret;

	if (!sem || value > SEM_VALUE_MAX)
		return EINVAL;
	if (pshared != 0)
		return ENOSYS;
	ret = pthread_mutex_init(&sem->mutex, 0);
	if (ret)
		return ret;
	(void)pthread_cond_init(&sem->cond, 0);
	sem->value = value;
	return 0;
}

int sem_destroy(sem_t *sem)
{
	if (!sem)
		return EINVAL;
	(void)pthread_cond_destroy(&sem->cond);
	return pthread_mutex_destroy(&sem->mutex);
}

int sem_wait(sem_t *sem)
{
	int ret;

	if (!sem)
		return EINVAL;
	ret = pthread_mutex_lock(&sem->mutex);
	if (ret)
		return ret;
	while (sem->value == 0)
		(void)pthread_cond_wait(&sem->cond, &sem->mutex);
	sem->value--;
	return pthread_mutex_unlock(&sem->mutex);
}

int sem_trywait(sem_t *sem)
{
	int ret;

	if (!sem)
		return EINVAL;
	ret = pthread_mutex_lock(&sem->mutex);
	if (ret)
		return ret;
	if (sem->value == 0) {
		(void)pthread_mutex_unlock(&sem->mutex);
		return EAGAIN;
	}
	sem->value--;
	return pthread_mutex_unlock(&sem->mutex);
}

int sem_timedwait(sem_t *sem, const struct timespec *abstime)
{
	int ret;

	if (!sem || !abstime)
		return EINVAL;
	ret = pthread_mutex_lock(&sem->mutex);
	if (ret)
		return ret;
	while (sem->value == 0) {
		ret = pthread_cond_timedwait(&sem->cond, &sem->mutex, abstime);
		if (ret == ETIMEDOUT) {
			(void)pthread_mutex_unlock(&sem->mutex);
			return ETIMEDOUT;
		}
	}
	sem->value--;
	return pthread_mutex_unlock(&sem->mutex);
}

int sem_post(sem_t *sem)
{
	int ret;

	if (!sem)
		return EINVAL;
	ret = pthread_mutex_lock(&sem->mutex);
	if (ret)
		return ret;
	if (sem->value == SEM_VALUE_MAX) {
		(void)pthread_mutex_unlock(&sem->mutex);
		return EOVERFLOW;
	}
	sem->value++;
	(void)pthread_cond_signal(&sem->cond);
	return pthread_mutex_unlock(&sem->mutex);
}

int sem_getvalue(sem_t *sem, int *sval)
{
	int ret;

	if (!sem || !sval)
		return EINVAL;
	ret = pthread_mutex_lock(&sem->mutex);
	if (ret)
		return ret;
	*sval = (int)sem->value;
	return pthread_mutex_unlock(&sem->mutex);
}
