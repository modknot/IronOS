/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SYSCALL_H
#define _IRONOS_SYSCALL_H

#include <asm/ptrace.h>

/*
 * User syscall ABI (int 0x80):
 *   rax = number, rdi = arg0, rsi = arg1, rdx = arg2
 *   return value in rax
 *
 * SYS_WRITE takes (buffer, length), SYS_SLEEP takes milliseconds.
 */
#define SYS_EXIT  0
#define SYS_WRITE 1
#define SYS_GETPID 2
#define SYS_SLEEP 3

#define LINUX_SYS_WRITE		1
#define LINUX_SYS_GETPID	39
#define LINUX_SYS_EXIT		60
#define LINUX_SYS_EXIT_GROUP	231

void do_syscall(struct pt_regs *regs) __attribute__((sysv_abi));
long linux_syscall_dispatch(u64 number, u64 arg0, u64 arg1, u64 arg2,
			    u64 arg3, u64 arg4, u64 arg5)
	__attribute__((sysv_abi));

#endif /* _IRONOS_SYSCALL_H */
