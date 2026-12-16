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

void do_syscall(struct pt_regs *regs) __attribute__((sysv_abi));

#endif /* _IRONOS_SYSCALL_H */
