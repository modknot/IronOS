/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SPINLOCK_H
#define _IRONOS_SPINLOCK_H

#include <kernel/types.h>

typedef struct {
	volatile u32 locked;
} spinlock_t;

static inline void spin_lock(spinlock_t *lock)
{
	while (__sync_lock_test_and_set(&lock->locked, 1)) {
		while (lock->locked)
			__asm__ volatile("pause" ::: "memory");
	}
}

static inline void spin_unlock(spinlock_t *lock)
{
	__sync_lock_release(&lock->locked);
}

#define SPINLOCK_INIT { 0 }

#endif /* _IRONOS_SPINLOCK_H */
