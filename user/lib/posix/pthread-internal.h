/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PTHREAD_INTERNAL_H
#define _IRONOS_PTHREAD_INTERNAL_H

#include "posix-internal.h"
#include <pthread.h>

struct posix_thread {
	struct posix_tcb tcb;
	void *(*start)(void *);
	void *arg;
	void *stack;
	size_t stack_size;
	void *tcb_block;
	size_t tcb_block_size;
	long tid;
	int cancelstate;
	int canceltype;
	char name[16];
	void *retval;
	volatile int done;
	int detached;
	int joined;
};

extern struct posix_thread posix_main_thread;
extern struct posix_tcb *posix_current_tcb(void);
extern void posix_thread_finish(struct posix_thread *thread, void *retval)
	__attribute__((noreturn));
extern void posix_run_key_destructors(struct posix_tcb *tcb);

#endif
