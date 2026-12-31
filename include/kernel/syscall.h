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
#define SYS_TTY_SET_FG 35
#define SYS_TTY_FEED 36
#define SYS_TTY_ENABLE 37
#define SYS_INPUT_POLL 38
#define SYS_DISPLAY_INFO 39
#define SYS_DISPLAY_MAP 40
#define SYS_AUTH_STATUS 41
#define SYS_AUTH_ROOT_SETUP 42
#define SYS_AUTH_LOGIN 43
#define SYS_AUTH_WHOAMI 44
#define SYS_AUTH_VERIFY_CURRENT 45
#define SYS_AUTH_ADD_USER 46
#define SYS_AUTH_DEL_USER 47
#define SYS_AUTH_PASSWD 48
#define SYS_AUTH_ESCALATE 49
#define SYS_GETCRED 50
#define SYS_SETCRED 51
#define SYS_UMASK 52
#define SYS_CHMOD 53
#define SYS_CHOWN 54
#define SYS_SETLABEL 55
#define SYS_POWER 56
#define SYS_SYSINFO 57
#define SYS_NET_CMD 58
#define SYS_HDA_CMD 59
#define SYS_SYSCTL 60
#define SYS_NET_CONNECT 61
#define SYS_NET_SEND 62
#define SYS_NET_RECV 63
#define SYS_NET_CLOSE 64
#define SYS_NET_DNS 65
#define SYS_DESKTOP_CMD 66
#define SYS_CONSOLE_POLL 67
#define SYS_TRYWAIT 68
#define SYS_TTY_SET_LOGIN 69
#define SYS_INPUT_WAIT 70
#define SYS_SETNICE 71
#define SYS_CONSOLE_GEN 72
#define SYS_FSYNC 73
#define SYS_STATFS 74
#define SYS_SYNC 75
#define SYS_CLIP_SET 76
#define SYS_CLIP_GET 77
#define SYS_NET_DNS6 78
#define SYS_FLOCK 79
#define SYS_AUDIT 80
#define SYS_SPAWN_IO 81
#define SYS_SETTIME 82
#define SYS_MPROTECT 83
#define SYS_MUNMAP 84
#define SYS_FUTEX 85
#define SYS_SET_FS_BASE 86
#define SYS_GET_FS_BASE 87
#define SYS_THREAD_CREATE 88
#define SYS_EXIT_GROUP 89
#define SYS_GETTID 90
#define SYS_TKILL 91
#define SYS_RT_SIGACTION 92
#define SYS_DUP 93
#define SYS_FSTAT 94
#define SYS_SIGPROCMASK 95
#define SYS_SIGALTSTACK 96
#define SYS_CLOCK_GETTIME 97
#define SYS_GETRANDOM 98
#define SYS_NET_LISTEN 99
#define SYS_NET_ACCEPT 100
#define SYS_FTRUNCATE 101
#define SYS_NET_POLL 102
#define SYS_FILE_POLL 103
#define SYS_NET_SHUTDOWN 104
#define SYS_NET_UDP_SOCKET 105
#define SYS_NET_UDP_BIND 106
#define SYS_NET_UDP_SENDTO 107
#define SYS_NET_UDP_RECVFROM 108
#define SYS_NET_UDP_POLL 109
#define SYS_NET_UDP_CLOSE 110
#define SYS_NET_UDP_LOCAL_PORT 111
#define SYS_FILE_LOCK_QUERY 112
#define SYS_MADVISE 113
#define SYS_READLINK 114
#define SYS_MMAP_FILE_AT 115
#define SYS_GETCPU 116
#define SYS_UNIX_LISTEN 117
#define SYS_UNIX_CONNECT 118
#define SYS_UNIX_ACCEPT 119
#define SYS_UNIX_LISTENER_POLL 120
#define SYS_UNIX_LISTENER_CLOSE 121
#define SYS_EXIT_FUTEX 122
#define SYS_GET_AFFINITY 123
#define SYS_SET_AFFINITY 124
#define SYS_SYMLINK 125
#define SYS_LSTAT 126
#define SYS_INPUT_INJECT 127

void do_syscall(struct pt_regs *regs) __attribute__((sysv_abi));

#endif /* _IRONOS_SYSCALL_H */
