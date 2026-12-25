/* SPDX-License-Identifier: GPL-2.0 */
#include "pthread-internal.h"
#include "posix-tls.h"
#include <errno.h>
#include <ironos/native.h>
#include <sched.h>
#include <string.h>
#include <time.h>

int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *state)
{
	if (!attr || !state)
		return EINVAL;
	*state = attr->detachstate;
	return 0;
}

int pthread_attr_getstack(const pthread_attr_t *attr, void **addr,
			  size_t *size)
{
	uintptr_t sp;

	if (!attr || !addr || !size)
		return EINVAL;
	if (attr->stackaddr) {
		*addr = attr->stackaddr;
		*size = attr->stacksize;
		return 0;
	}
	sp = (uintptr_t)__builtin_frame_address(0);
	sp &= ~0xfffUL;
	*addr = (void *)(sp - 0x80000UL);
	*size = 1024UL * 1024UL;
	return 0;
}

int pthread_attr_setstack(pthread_attr_t *attr, void *addr, size_t size)
{
	if (!attr || !addr || size < 16384)
		return EINVAL;
	attr->stackaddr = addr;
	attr->stacksize = size;
	return 0;
}

int pthread_attr_setinheritsched(pthread_attr_t *attr, int inherit)
{
	if (!attr)
		return EINVAL;
	attr->inheritsched = inherit;
	return 0;
}

int pthread_attr_getinheritsched(const pthread_attr_t *attr, int *inherit)
{
	if (!attr || !inherit)
		return EINVAL;
	*inherit = attr->inheritsched;
	return 0;
}

int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy)
{
	if (!attr)
		return EINVAL;
	attr->schedpolicy = policy;
	return 0;
}

int pthread_attr_getschedpolicy(const pthread_attr_t *attr, int *policy)
{
	if (!attr || !policy)
		return EINVAL;
	*policy = attr->schedpolicy;
	return 0;
}

int pthread_attr_setschedparam(pthread_attr_t *attr,
			       const struct sched_param *param)
{
	if (!attr || !param)
		return EINVAL;
	attr->param = *param;
	return 0;
}

int pthread_attr_getschedparam(const pthread_attr_t *attr,
			       struct sched_param *param)
{
	if (!attr || !param)
		return EINVAL;
	*param = attr->param;
	return 0;
}

int pthread_attr_setscope(pthread_attr_t *attr, int scope)
{
	if (!attr)
		return EINVAL;
	attr->scope = scope;
	return 0;
}

int pthread_getattr_np(pthread_t thread, pthread_attr_t *attr)
{
	if (!attr)
		return EINVAL;
	(void)pthread_attr_init(attr);
	if (!thread) {
		attr->stacksize = 1024UL * 1024UL;
		return 0;
	}
	if (thread == &posix_main_thread) {
		attr->stacksize = 1024UL * 1024UL;
		attr->detachstate = PTHREAD_CREATE_JOINABLE;
		return 0;
	}
	if (thread->stack_size) {
		attr->stacksize = thread->stack_size;
		attr->stackaddr = thread->stack;
	}
	attr->detachstate = thread->detached ? PTHREAD_CREATE_DETACHED :
					       PTHREAD_CREATE_JOINABLE;
	return 0;
}

int pthread_sigmask(int how, const sigset_t *set, sigset_t *oldset)
{
	if (sigprocmask(how, set, oldset) < 0)
		return errno;
	return 0;
}

int pthread_kill(pthread_t thread, int sig)
{
	struct posix_thread *t = thread;
	long ret;

	if (!t)
		return ESRCH;
	if (sig < 0 || sig > 64)
		return EINVAL;
	if (sig == 0)
		return 0;
	if (t == &posix_main_thread)
		return (int)ironos_kill(ironos_getpid(), sig) < 0 ? EINVAL : 0;
	ret = ironos_tkill((int)t->tid, sig);
	return ret < 0 ? (int)(-ret) : 0;
}

int pthread_setname_np(pthread_t thread, const char *name)
{
	struct posix_thread *t = thread ? thread : pthread_self();

	if (!name)
		return EINVAL;
	if (strlen(name) > 15)
		return ERANGE;
	strncpy(t->name, name, sizeof(t->name) - 1);
	t->name[sizeof(t->name) - 1] = '\0';
	return 0;
}

int pthread_getname_np(pthread_t thread, char *name, size_t len)
{
	struct posix_thread *t = thread ? thread : pthread_self();

	if (!name || !len)
		return EINVAL;
	if (!t->name[0]) {
		const char *def = t == &posix_main_thread ? "main" : "thread";

		strncpy(t->name, def, sizeof(t->name) - 1);
	}
	if (strlen(t->name) + 1 > len)
		return ERANGE;
	strcpy(name, t->name);
	return 0;
}

int pthread_condattr_init(pthread_condattr_t *attr)
{
	if (!attr)
		return EINVAL;
	attr->unused = 0;
	attr->clock_id = CLOCK_REALTIME;
	attr->pshared = PTHREAD_PROCESS_PRIVATE;
	return 0;
}

int pthread_condattr_destroy(pthread_condattr_t *attr)
{
	(void)attr;
	return 0;
}

int pthread_condattr_setclock(pthread_condattr_t *attr, int clock_id)
{
	if (!attr)
		return EINVAL;
	if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC)
		return EINVAL;
	attr->clock_id = clock_id;
	return 0;
}

int pthread_condattr_getclock(const pthread_condattr_t *attr, int *clock_id)
{
	if (!attr || !clock_id)
		return EINVAL;
	*clock_id = attr->clock_id;
	return 0;
}

int pthread_condattr_setpshared(pthread_condattr_t *attr, int pshared)
{
	if (!attr || (pshared != PTHREAD_PROCESS_PRIVATE &&
		      pshared != PTHREAD_PROCESS_SHARED))
		return EINVAL;
	attr->pshared = pshared;
	return 0;
}

int pthread_condattr_getpshared(const pthread_condattr_t *attr, int *pshared)
{
	if (!attr || !pshared)
		return EINVAL;
	*pshared = attr->pshared;
	return 0;
}

int pthread_attr_setguardsize(pthread_attr_t *attr, size_t guardsize)
{
	if (!attr)
		return EINVAL;
	attr->guardsize = guardsize;
	return 0;
}

int pthread_attr_getguardsize(const pthread_attr_t *attr, size_t *guardsize)
{
	if (!attr || !guardsize)
		return EINVAL;
	*guardsize = attr->guardsize;
	return 0;
}

int pthread_attr_getscope(const pthread_attr_t *attr, int *scope)
{
	if (!attr || !scope)
		return EINVAL;
	*scope = attr->scope;
	return 0;
}

int pthread_rwlockattr_init(pthread_rwlockattr_t *attr)
{
	if (!attr)
		return EINVAL;
	attr->unused = 0;
	return 0;
}

int pthread_rwlockattr_destroy(pthread_rwlockattr_t *attr)
{
	(void)attr;
	return 0;
}

int pthread_rwlockattr_setkind_np(pthread_rwlockattr_t *attr, int kind)
{
	(void)attr;
	(void)kind;
	return 0;
}

int pthread_rwlockattr_getkind_np(const pthread_rwlockattr_t *attr, int *kind)
{
	(void)attr;
	if (!kind)
		return EINVAL;
	*kind = 0;
	return 0;
}

int pthread_setcancelstate(int state, int *oldstate)
{
	struct posix_thread *t = pthread_self();

	if (state != 0 && state != 1)
		return EINVAL;
	if (oldstate)
		*oldstate = t->cancelstate;
	t->cancelstate = state;
	return 0;
}

int pthread_setcanceltype(int type, int *oldtype)
{
	struct posix_thread *t = pthread_self();

	if (type != 0 && type != 1)
		return EINVAL;
	if (oldtype)
		*oldtype = t->canceltype;
	t->canceltype = type;
	return 0;
}

int pthread_testcancel(void)
{
	return 0;
}

int pthread_atfork(void (*prepare)(void), void (*parent)(void),
		   void (*child)(void))
{
	(void)prepare;
	(void)parent;
	(void)child;
	return 0;
}

int pthread_yield(void)
{
	return sched_yield();
}

int pthread_mutex_timedlock(pthread_mutex_t *mutex,
			    const struct timespec *abstime)
{
	if (!mutex || !abstime)
		return EINVAL;
	for (;;) {
		int ret = pthread_mutex_trylock(mutex);

		if (ret == 0)
			return 0;
		if (ret != EBUSY)
			return ret;
		{
			struct timespec now;
			long long rem;

			if (clock_gettime(CLOCK_REALTIME, &now) < 0)
				return EINVAL;
			rem = (long long)(abstime->tv_sec - now.tv_sec) * 1000LL +
			      (abstime->tv_nsec - now.tv_nsec) / 1000000LL;
			if (rem <= 0)
				return ETIMEDOUT;
			if (rem > 10)
				rem = 10;
			ironos_sleep((unsigned long)rem);
		}
	}
}
