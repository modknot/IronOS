/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_PROCESS_H
#define _IRONOS_IO_PROCESS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_PROCESS_NAME_MAX 16
#define IO_PARENT_NONE 0

struct io_process {
	u32 pid;
	char name[IO_PROCESS_NAME_MAX];
};

struct io_proc_info {
	u32 pid;
	u32 parent_pid;
	u32 state;
	u32 flags;
	char name[16];
	u64 cpu_ticks;
	u64 start_ms;
	u32 rss_pages;
	u32 reserved;
};

struct io_process *io_process_self(void);
void io_process_yield(void);
long io_spawn(const char *path, char **argv);
long io_spawn_io(const char *path, char **argv, int in_fd, int out_fd,
		 const char *in_path, const char *out_path, int append);
int io_exec(const char *path, int argc, char **argv);
int io_exec_wait(const char *path, int argc, char **argv, u32 parent_pid);
int io_spawn_default(void);
void io_exit(int code) __attribute__((noreturn));
long io_getpid(void);
long io_sleep(unsigned long ms);
long io_try_wait(long pid, unsigned int *code);
long io_wait(long pid, unsigned int *code);
long io_kill(long pid, int sig);
long io_process_list(struct io_proc_info *out, size_t max);
long io_set_nice(long pid, int nice);
long io_sigaction(int signal, void (*handler)(int));
long io_pipe(int fds[2]);
long io_dup2(long oldfd, long newfd);
long io_redirect(const char *path, unsigned int flags);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_PROCESS_H */
