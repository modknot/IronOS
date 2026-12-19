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
 * SYS_TIME takes (struct ironos_time *), SYS_UPTIME returns milliseconds.
 * SYS_MEM_ALLOC takes a byte count and returns a pointer or negative errno.
 * SYS_FILE_* take (path,flags), (handle,buffer,length) and (handle).
 * Newer calls return a negative errno number on failure.
 */
#define SYS_EXIT  0
#define SYS_WRITE 1
#define SYS_GETPID 2
#define SYS_SLEEP 3
#define SYS_TIME 4
#define SYS_UPTIME 5
#define SYS_MEM_ALLOC 6
#define SYS_FILE_OPEN 7
#define SYS_FILE_READ 8
#define SYS_FILE_WRITE 9
#define SYS_FILE_CLOSE 10
#define SYS_FILE_SEEK 11
#define SYS_UNLINK 12
#define SYS_MKDIR 13
#define SYS_STAT 14
#define SYS_READDIR 15
#define SYS_SPAWN 16
#define SYS_CHDIR 17
#define SYS_GETCWD 18
#define SYS_RENAME 19
#define SYS_WAIT 20
#define SYS_REDIRECT 21
#define SYS_RMDIR 22
#define SYS_PIPE 23
#define SYS_DUP2 24
#define SYS_MMAP 25
#define SYS_PROCS 26
#define SYS_KILL 27
#define SYS_CONSOLE_READ 28
#define SYS_MMAP_FILE 29
#define SYS_MSYNC_FILE 30
#define SYS_SHM_OPEN 31
#define SYS_SHM_MAP 32
#define SYS_SIGACTION 33
#define SYS_SIGRETURN 34

void do_syscall(struct pt_regs *regs) __attribute__((sysv_abi));

#endif /* _IRONOS_SYSCALL_H */
