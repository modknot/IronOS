/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USER_SYSCALL_H
#define _IRONOS_USER_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define IRONOS_SYS_EXIT 0
#define IRONOS_SYS_WRITE 1
#define IRONOS_SYS_GETPID 2
#define IRONOS_SYS_SLEEP 3
#define IRONOS_SYS_TIME 4
#define IRONOS_SYS_UPTIME 5
#define IRONOS_SYS_MEM_ALLOC 6
#define IRONOS_SYS_FILE_OPEN 7
#define IRONOS_SYS_FILE_READ 8
#define IRONOS_SYS_FILE_WRITE 9
#define IRONOS_SYS_FILE_CLOSE 10
#define IRONOS_SYS_FILE_SEEK 11
#define IRONOS_SYS_UNLINK 12
#define IRONOS_SYS_MKDIR 13
#define IRONOS_SYS_STAT 14
#define IRONOS_SYS_READDIR 15
#define IRONOS_SYS_SPAWN 16
#define IRONOS_SYS_CHDIR 17
#define IRONOS_SYS_GETCWD 18
#define IRONOS_SYS_RENAME 19
#define IRONOS_SYS_WAIT 20
#define IRONOS_SYS_REDIRECT 21
#define IRONOS_SYS_RMDIR 22
#define IRONOS_SYS_PIPE 23
#define IRONOS_SYS_DUP2 24
#define IRONOS_SYS_MMAP 25
#define IRONOS_SYS_PROCS 26
#define IRONOS_SYS_KILL 27
#define IRONOS_SYS_CONSOLE_READ 28
#define IRONOS_SYS_MMAP_FILE 29
#define IRONOS_SYS_MSYNC_FILE 30
#define IRONOS_SYS_SHM_OPEN 31
#define IRONOS_SYS_SHM_MAP 32
#define IRONOS_SYS_SIGACTION 33
#define IRONOS_SYS_SIGRETURN 34

#define IRONOS_OPEN_READ 1
#define IRONOS_OPEN_WRITE 2
#define IRONOS_OPEN_CREATE 4
#define IRONOS_OPEN_TRUNC 8

#define IRONOS_SEEK_SET 0
#define IRONOS_SEEK_CUR 1
#define IRONOS_SEEK_END 2

#define IRONOS_PROT_READ 1
#define IRONOS_PROT_WRITE 2
#define IRONOS_PROT_EXEC 4
#define IRONOS_MAP_ANONYMOUS 1
#define IRONOS_MAP_PRIVATE 2

struct ironos_proc_info {
	uint32_t pid;
	uint32_t parent_pid;
	uint32_t state;
	uint32_t flags;
	char name[16];
};

struct ironos_stat {
	uint64_t size;
	uint32_t mode;
	uint32_t uid;
	uint32_t gid;
	uint32_t reserved;
	uint64_t ino;
};

struct ironos_time {
	uint32_t year;
	uint8_t month;
	uint8_t day;
	uint8_t hour;
	uint8_t minute;
	uint8_t second;
	uint8_t reserved[2];
};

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

static inline long ironos_syscall3(long number, uintptr_t arg0,
				   uintptr_t arg1, uintptr_t arg2)
{
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2)
			 : "memory", "cc", "rcx", "r8", "r9", "r10", "r11");
	return result;
}

static inline long ironos_syscall4(long number, uintptr_t arg0,
				   uintptr_t arg1, uintptr_t arg2,
				   uintptr_t arg3)
{
	register uintptr_t r10 __asm__("r10") = arg3;
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2),
			   "r"(r10)
			 : "memory", "cc", "rcx", "r8", "r9", "r11");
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

static inline long ironos_time(struct ironos_time *out)
{
	return ironos_syscall2(IRONOS_SYS_TIME, (uintptr_t)out, 0);
}

static inline unsigned long ironos_uptime(void)
{
	return (unsigned long)ironos_syscall0(IRONOS_SYS_UPTIME);
}

static inline void *ironos_mem_alloc(size_t size)
{
	long result = ironos_syscall2(IRONOS_SYS_MEM_ALLOC, size, 0);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

static inline long ironos_file_open(const char *path, unsigned int flags)
{
	return ironos_syscall2(IRONOS_SYS_FILE_OPEN, (uintptr_t)path, flags);
}

static inline long ironos_file_read(long handle, void *buffer, size_t length)
{
	return ironos_syscall3(IRONOS_SYS_FILE_READ, (uintptr_t)handle,
			       (uintptr_t)buffer, length);
}

static inline long ironos_file_write(long handle, const void *buffer,
				     size_t length)
{
	return ironos_syscall3(IRONOS_SYS_FILE_WRITE, (uintptr_t)handle,
			       (uintptr_t)buffer, length);
}

static inline long ironos_file_close(long handle)
{
	return ironos_syscall2(IRONOS_SYS_FILE_CLOSE, (uintptr_t)handle, 0);
}

static inline long ironos_file_seek(long handle, long offset, int whence)
{
	return ironos_syscall3(IRONOS_SYS_FILE_SEEK, (uintptr_t)handle,
			       (uintptr_t)offset, (uintptr_t)whence);
}

static inline long ironos_unlink(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_UNLINK, (uintptr_t)path, 0);
}

static inline long ironos_mkdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_MKDIR, (uintptr_t)path, 0);
}

static inline long ironos_stat(const char *path, struct ironos_stat *out)
{
	return ironos_syscall2(IRONOS_SYS_STAT, (uintptr_t)path,
			       (uintptr_t)out);
}

static inline long ironos_readdir(const char *path, unsigned long index,
				  char *name, size_t size)
{
	return ironos_syscall4(IRONOS_SYS_READDIR, (uintptr_t)path, index,
			       (uintptr_t)name, size);
}

static inline long ironos_spawn(const char *path, char **argv)
{
	return ironos_syscall2(IRONOS_SYS_SPAWN, (uintptr_t)path,
			       (uintptr_t)argv);
}

static inline long ironos_chdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_CHDIR, (uintptr_t)path, 0);
}

static inline long ironos_getcwd(char *buf, size_t size)
{
	return ironos_syscall2(IRONOS_SYS_GETCWD, (uintptr_t)buf, size);
}

static inline long ironos_rename(const char *oldpath, const char *newpath)
{
	return ironos_syscall2(IRONOS_SYS_RENAME, (uintptr_t)oldpath,
			       (uintptr_t)newpath);
}

static inline long ironos_wait(long pid, unsigned int *code)
{
	return ironos_syscall2(IRONOS_SYS_WAIT, (uintptr_t)pid,
			       (uintptr_t)code);
}

static inline long ironos_redirect(const char *path, unsigned int flags)
{
	return ironos_syscall2(IRONOS_SYS_REDIRECT, (uintptr_t)path, flags);
}

static inline long ironos_rmdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_RMDIR, (uintptr_t)path, 0);
}

static inline long ironos_pipe(int fds[2])
{
	return ironos_syscall2(IRONOS_SYS_PIPE, (uintptr_t)fds, 0);
}

static inline long ironos_dup2(long oldfd, long newfd)
{
	return ironos_syscall2(IRONOS_SYS_DUP2, (uintptr_t)oldfd,
			       (uintptr_t)newfd);
}

static inline void *ironos_mmap(void *addr, size_t length, int prot, int flags)
{
	long result = ironos_syscall4(IRONOS_SYS_MMAP, (uintptr_t)addr, length,
				      (uintptr_t)prot, (uintptr_t)flags);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

static inline long ironos_console_read(char *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_CONSOLE_READ, (uintptr_t)buffer,
			       length);
}

static inline void *ironos_mmap_file(long handle, size_t length, int prot)
{
	long result = ironos_syscall4(IRONOS_SYS_MMAP_FILE, (uintptr_t)handle,
				      length, (uintptr_t)prot, 0);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

static inline long ironos_msync_file(long handle, const void *addr,
				     size_t length, size_t offset)
{
	return ironos_syscall4(IRONOS_SYS_MSYNC_FILE, (uintptr_t)handle,
			       (uintptr_t)addr, length, offset);
}

static inline long ironos_shm_open(unsigned int key, size_t pages)
{
	return ironos_syscall2(IRONOS_SYS_SHM_OPEN, (uintptr_t)key, pages);
}

static inline void *ironos_shm_map(long id, int prot)
{
	long result = ironos_syscall2(IRONOS_SYS_SHM_MAP, (uintptr_t)id,
				      (uintptr_t)prot);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

static inline long ironos_procs(struct ironos_proc_info *out, size_t max)
{
	return ironos_syscall2(IRONOS_SYS_PROCS, (uintptr_t)out, max);
}

static inline long ironos_kill(long pid, int signal)
{
	return ironos_syscall2(IRONOS_SYS_KILL, (uintptr_t)pid,
			       (uintptr_t)signal);
}

static inline long ironos_sigaction(int signal, void (*handler)(int),
				    void (*restorer)(void))
{
	return ironos_syscall3(IRONOS_SYS_SIGACTION, (uintptr_t)signal,
			       (uintptr_t)handler, (uintptr_t)restorer);
}

static inline __attribute__((naked, noreturn)) void
ironos_sigreturn_restorer(void)
{
	__asm__ volatile("movl $34, %eax\n\tint $0x80\n\tud2");
}

static inline __attribute__((noreturn)) void ironos_exit_code(int code)
{
	(void)ironos_syscall2(IRONOS_SYS_EXIT, (uintptr_t)code, 0);
	for (;;)
		__asm__ volatile("hlt");
}

static inline __attribute__((noreturn)) void ironos_exit(void)
{
	ironos_exit_code(0);
}

#endif /* _IRONOS_USER_SYSCALL_H */