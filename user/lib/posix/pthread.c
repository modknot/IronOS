/* SPDX-License-Identifier: GPL-2.0 */
#include "pthread-internal.h"
#include "posix-tls.h"
#include <stdlib.h>
#include <string.h>

#define DEFAULT_STACK (256UL * 1024)

struct posix_thread posix_main_thread;
static struct posix_tcb *main_tcb;
static void (*key_destructors[POSIX_KEYS])(void *);
static unsigned char key_used[POSIX_KEYS];

static void *main_tcb_block;

static void ensure_main_tcb(void)
{
	void *block;
	void *tp;

	if (main_tcb)
		return;
	tp = ironos_get_fs_base();
	if (!tp) {
		block = ironos_mmap(0, POSIX_TLS_RESERVE + 4096,
				    IRONOS_PROT_READ | IRONOS_PROT_WRITE,
				    IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
		if (!block)
			return;
		main_tcb_block = block;
		tp = (void *)((uintptr_t)block + POSIX_TLS_RESERVE);
		main_tcb = tp;
		main_tcb->self = main_tcb;
		main_tcb->thread = &posix_main_thread;
		posix_main_thread.tcb = *main_tcb;
		posix_tls_init_thread(tp);
		(void)ironos_set_fs_base(main_tcb);
		return;
	}
	main_tcb = tp;
	if (!main_tcb->thread)
		main_tcb->thread = &posix_main_thread;
}

struct posix_tcb *posix_current_tcb(void)
{
	struct posix_tcb *tcb = ironos_get_fs_base();

	if (tcb && tcb->self == tcb)
		return tcb;
	ensure_main_tcb();
	tcb = ironos_get_fs_base();
	if (tcb && tcb->self == tcb)
		return tcb;
	return main_tcb;
}

pthread_t pthread_self(void)
{
	struct posix_tcb *tcb = posix_current_tcb();

	return tcb->thread ? tcb->thread : &posix_main_thread;
}

int pthread_equal(pthread_t a, pthread_t b)
{
	return a == b;
}

void posix_run_key_destructors(struct posix_tcb *tcb)
{
	int pass;

	for (pass = 0; pass < 4; pass++) {
		int ran = 0;
		unsigned int i;

		for (i = 0; i < POSIX_KEYS; i++) {
			void (*dtor)(void *) = key_destructors[i];
			void *value = tcb->keys[i];

			if (!key_used[i] || !dtor || !value)
				continue;
			tcb->keys[i] = 0;
			dtor(value);
			ran = 1;
		}
		if (!ran)
			break;
	}
}

void posix_thread_finish(struct posix_thread *thread, void *retval)
{
	thread->retval = retval;
	posix_run_key_destructors(posix_current_tcb());
	__atomic_store_n(&thread->done, 1, __ATOMIC_RELEASE);
	(void)ironos_futex((void *)&thread->done,
			   IRONOS_FUTEX_WAKE | IRONOS_FUTEX_PRIVATE,
			   0x7fffffff, 0);
	ironos_exit();
}

static void thread_trampoline(void *arg)
{
	struct posix_thread *thread = arg;
	void *retval = thread->start(thread->arg);

	posix_thread_finish(thread, retval);
}

int pthread_create(pthread_t *out, const pthread_attr_t *attr,
		   void *(*start)(void *), void *arg)
{
	struct posix_thread *thread;
	size_t stack_size = DEFAULT_STACK;
	void *stack;
	void *stack_top;
	long tid;

	if (!out || !start)
		return EINVAL;
	ensure_main_tcb();
	if (attr && attr->stacksize)
		stack_size = attr->stacksize;
	if (stack_size < 65536)
		stack_size = 65536;
	stack_size = (stack_size + 4095) & ~4095UL;
	{
		size_t tcb_size = POSIX_TLS_RESERVE + sizeof(*thread);
		void *block = ironos_mmap(0, tcb_size,
					  IRONOS_PROT_READ | IRONOS_PROT_WRITE,
					  IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);

		if (!block)
			return ENOMEM;
		thread = (struct posix_thread *)((uint8_t *)block +
						 POSIX_TLS_RESERVE);
		thread->tcb_block = block;
		thread->tcb_block_size = tcb_size;
		thread->tcb.self = &thread->tcb;
		thread->tcb.thread = thread;
		posix_tls_init_thread(&thread->tcb);
	}
	stack = ironos_mmap(0, stack_size,
			    IRONOS_PROT_READ | IRONOS_PROT_WRITE,
			    IRONOS_MAP_ANONYMOUS | IRONOS_MAP_PRIVATE);
	if (!stack) {
		(void)ironos_munmap(thread->tcb_block, thread->tcb_block_size);
		return ENOMEM;
	}
	thread->start = start;
	thread->arg = arg;
	thread->stack = stack;
	thread->stack_size = stack_size;
	thread->detached = attr && attr->detachstate == PTHREAD_CREATE_DETACHED;
	stack_top = (void *)((((uintptr_t)stack + stack_size) & ~15UL) - 8);
	tid = ironos_thread_create(thread_trampoline, stack_top, thread,
				   &thread->tcb);
	if (tid <= 0) {
		(void)ironos_munmap(stack, stack_size);
		(void)ironos_munmap(thread->tcb_block, thread->tcb_block_size);
		return tid < 0 ? (int)(-tid) : EAGAIN;
	}
	thread->tid = tid;
	*out = thread;
	return 0;
}

int pthread_join(pthread_t thread, void **retval)
{
	struct posix_thread *t = thread;
	void *stack;
	size_t stack_size;

	if (!t || t == &posix_main_thread || t == pthread_self())
		return EDEADLK;
	if (t->detached || t->joined)
		return EINVAL;
	t->joined = 1;
	while (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE)) {
		long r = ironos_futex((void *)&t->done,
				      IRONOS_FUTEX_WAIT |
				      IRONOS_FUTEX_PRIVATE, 0, 0);
		if (r < 0 && r != -EAGAIN && r != -EINTR)
			break;
	}
	if (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE)) {
		t->joined = 0;
		return EINVAL;
	}
	if (retval)
		*retval = t->retval;
	stack = t->stack;
	stack_size = t->stack_size;
	{
		void *tcb_block = t->tcb_block;
		size_t tcb_size = t->tcb_block_size;
		long ret;

		(void)ironos_munmap(tcb_block, tcb_size);
		ret = ironos_munmap(stack, stack_size);
		return ret < 0 ? (int)(-ret) : 0;
	}
}

int pthread_detach(pthread_t thread)
{
	struct posix_thread *t = thread;

	if (!t || t == &posix_main_thread || t->detached || t->joined)
		return EINVAL;
	t->detached = 1;
	if (__atomic_load_n(&t->done, __ATOMIC_ACQUIRE)) {
		void *stack = t->stack;
		size_t size = t->stack_size;
		void *tcb_block = t->tcb_block;
		size_t tcb_size = t->tcb_block_size;

		(void)ironos_munmap(tcb_block, tcb_size);
		(void)ironos_munmap(stack, size);
	}
	return 0;
}

void pthread_exit(void *retval)
{
	posix_thread_finish(pthread_self(), retval);
}

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
{
	unsigned int i;

	if (!key)
		return EINVAL;
	for (i = 0; i < POSIX_KEYS; i++) {
		if (key_used[i])
			continue;
		key_used[i] = 1;
		key_destructors[i] = destructor;
		*key = i;
		return 0;
	}
	return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
	if (key >= POSIX_KEYS || !key_used[key])
		return EINVAL;
	key_used[key] = 0;
	key_destructors[key] = 0;
	return 0;
}

void *pthread_getspecific(pthread_key_t key)
{
	struct posix_tcb *tcb;

	if (key >= POSIX_KEYS)
		return 0;
	tcb = posix_current_tcb();
	return tcb->keys[key];
}

int pthread_setspecific(pthread_key_t key, const void *value)
{
	struct posix_tcb *tcb;

	if (key >= POSIX_KEYS || !key_used[key])
		return EINVAL;
	tcb = posix_current_tcb();
	tcb->keys[key] = (void *)value;
	return 0;
}

int pthread_attr_init(pthread_attr_t *attr)
{
	if (!attr)
		return EINVAL;
	attr->stacksize = DEFAULT_STACK;
	attr->detachstate = PTHREAD_CREATE_JOINABLE;
	attr->schedpolicy = SCHED_OTHER;
	attr->inheritsched = 0;
	attr->scope = 0;
	attr->param.sched_priority = 0;
	attr->stackaddr = 0;
	attr->guardsize = 0;
	return 0;
}

int pthread_attr_destroy(pthread_attr_t *attr)
{
	(void)attr;
	return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t size)
{
	if (!attr || size < 16384)
		return EINVAL;
	attr->stacksize = size;
	return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *size)
{
	if (!attr || !size)
		return EINVAL;
	*size = attr->stacksize;
	return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *attr, int state)
{
	if (!attr || (state != PTHREAD_CREATE_JOINABLE &&
		      state != PTHREAD_CREATE_DETACHED))
		return EINVAL;
	attr->detachstate = state;
	return 0;
}
