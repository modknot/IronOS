/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>

/* ---- scheduler / processes ---- */
struct io_process *io_process_self(void)
{
	static struct io_process self;

	self.pid = (u32)ironos_getpid();
	strcpy(self.name, "user");
	return &self;
}

void io_process_yield(void)
{
	(void)ironos_sleep(0);
}

long io_sleep(unsigned long ms)
{
	return ironos_sleep(ms);
}

long io_kill(long pid, int sig)
{
	return ironos_kill(pid, sig);
}

long io_try_wait(long pid, unsigned int *code)
{
	unsigned int c = 0;
	long r = ironos_trywait(pid, &c);

	if (r > 0 && code)
		*code = c;
	return r;
}

int io_exec(const char *path, int argc, char **argv)
{
	char *args[64];
	int i;

	if (!path)
		return -EINVAL;
	if (argc < 0)
		argc = 0;
	if (argc > 62)
		argc = 62;
	for (i = 0; i < argc; i++)
		args[i] = argv && argv[i] ? argv[i] : (char *)"";
	args[argc] = NULL;
	return (int)ironos_spawn(path, args);
}

int io_exec_wait(const char *path, int argc, char **argv, u32 parent_pid)
{
	(void)parent_pid;
	return io_exec(path, argc, argv);
}

int io_spawn_default(void)
{
	return (int)ironos_spawn("/bin/procs.apc", NULL);
}

long io_getpid(void)
{
	return ironos_getpid();
}

long io_spawn(const char *path, char **argv)
{
	return ironos_spawn(path, argv);
}

long io_spawn_io(const char *path, char **argv, int in_fd, int out_fd,
		 const char *in_path, const char *out_path, int append)
{
	struct ironos_spawn_io io;

	memset(&io, 0, sizeof(io));
	io.in_fd = in_fd;
	io.out_fd = out_fd;
	io.flags = append ? IRONOS_SPAWN_OUT_APPEND : 0;
	if (in_path)
		strncpy(io.in_path, in_path, sizeof(io.in_path) - 1);
	if (out_path)
		strncpy(io.out_path, out_path, sizeof(io.out_path) - 1);
	return ironos_spawn_io(path, argv, &io);
}

long io_wait(long pid, unsigned int *code)
{
	return ironos_wait(pid, code);
}

long io_process_list(struct io_proc_info *out, size_t max)
{
	if (out && max)
		memset(out, 0, max * sizeof(*out));
	return ironos_procs((struct ironos_proc_info *)out, max);
}

long io_set_nice(long pid, int nice)
{
	return ironos_setnice((uint32_t)pid, (int32_t)nice);
}

__attribute__((noreturn)) void io_exit(int code)
{
	ironos_exit_code(code);
	for (;;)
		;
}


long io_sigaction(int signal, void (*handler)(int))
{
	return ironos_sigaction(signal, handler, ironos_sigreturn_restorer);
}

long io_pipe(int fds[2])
{
	return ironos_pipe(fds);
}

long io_dup2(long oldfd, long newfd)
{
	return ironos_dup2(oldfd, newfd);
}

long io_redirect(const char *path, unsigned int flags)
{
	return ironos_redirect(path, flags);
}
