/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USER_SYSCALL_H
#define _IRONOS_USER_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define IRONOS_SYS_EXIT 0
#define IRONOS_SYS_WRITE 1
#define IRONOS_SYS_GETPID 2
#define IRONOS_SYS_SLEEP 3

static inline long ironos_syscall0(long number)
{
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number)
			 : "memory", "cc", "rcx", "rdx", "rsi", "rdi",
			   "r8", "r9", "r10", "r11");
	return result;
}

static inline long ironos_syscall2(long number, uintptr_t arg0,
				   uintptr_t arg1)
{
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number), "D"(arg0), "S"(arg1)
			 : "memory", "cc", "rcx", "rdx", "r8", "r9",
			   "r10", "r11");
	return result;
}

static inline long ironos_write(const void *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_WRITE, (uintptr_t)buffer, length);
}

static inline long ironos_getpid(void)
{
	return ironos_syscall0(IRONOS_SYS_GETPID);
}

static inline long ironos_sleep(unsigned long milliseconds)
{
	return ironos_syscall2(IRONOS_SYS_SLEEP, milliseconds, 0);
}

static inline __attribute__((noreturn)) void ironos_exit(void)
{
	(void)ironos_syscall0(IRONOS_SYS_EXIT);
	for (;;)
		__asm__ volatile("hlt");
}

#endif /* _IRONOS_USER_SYSCALL_H */
