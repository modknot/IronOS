/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/start.h>
#include <ironos/signal.h>

uint64_t ironos_program_base;

long ironos_syscall0(long number)
{
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number)
			 : "memory", "cc", "rcx", "rdx", "rsi", "rdi",
			   "r8", "r9", "r10", "r11");
	return result;
}

long ironos_syscall2(long number, uintptr_t arg0,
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

long ironos_syscall3(long number, uintptr_t arg0,
				   uintptr_t arg1, uintptr_t arg2)
{
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2)
			 : "memory", "cc", "rcx", "r8", "r9", "r10", "r11");
	return result;
}

long ironos_syscall4(long number, uintptr_t arg0,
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

long ironos_syscall6(long number, uintptr_t arg0, uintptr_t arg1,
		      uintptr_t arg2, uintptr_t arg3, uintptr_t arg4,
		      uintptr_t arg5)
{
	register uintptr_t r10 __asm__("r10") = arg3;
	register uintptr_t r8 __asm__("r8") = arg4;
	register uintptr_t r9 __asm__("r9") = arg5;
	long result;

	__asm__ volatile("int $0x80"
			 : "=a"(result)
			 : "a"(number), "D"(arg0), "S"(arg1), "d"(arg2),
			   "r"(r10), "r"(r8), "r"(r9)
			 : "memory", "cc", "rcx", "r11");
	return result;
}

long ironos_write(const void *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_WRITE, (uintptr_t)buffer, length);
}

long ironos_getpid(void)
{
	return ironos_syscall0(IRONOS_SYS_GETPID);
}

long ironos_sleep(unsigned long milliseconds)
{
	return ironos_syscall2(IRONOS_SYS_SLEEP, milliseconds, 0);
}

long ironos_time(struct ironos_time *out)
{
	return ironos_syscall2(IRONOS_SYS_TIME, (uintptr_t)out, 0);
}

unsigned long ironos_uptime(void)
{
	return (unsigned long)ironos_syscall0(IRONOS_SYS_UPTIME);
}

void *ironos_mem_alloc(size_t size)
{
	long result = ironos_syscall2(IRONOS_SYS_MEM_ALLOC, size, 0);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

long ironos_file_open(const char *path, unsigned int flags)
{
	return ironos_syscall2(IRONOS_SYS_FILE_OPEN, (uintptr_t)path, flags);
}

long ironos_file_poll(long handle)
{
	return ironos_syscall2(IRONOS_SYS_FILE_POLL, (uintptr_t)handle, 0);
}

long ironos_file_read(long handle, void *buffer, size_t length)
{
	return ironos_syscall3(IRONOS_SYS_FILE_READ, (uintptr_t)handle,
			       (uintptr_t)buffer, length);
}

long ironos_file_write(long handle, const void *buffer,
				     size_t length)
{
	return ironos_syscall3(IRONOS_SYS_FILE_WRITE, (uintptr_t)handle,
			       (uintptr_t)buffer, length);
}

long ironos_file_close(long handle)
{
	return ironos_syscall2(IRONOS_SYS_FILE_CLOSE, (uintptr_t)handle, 0);
}

long ironos_file_seek(long handle, long offset, int whence)
{
	return ironos_syscall3(IRONOS_SYS_FILE_SEEK, (uintptr_t)handle,
			       (uintptr_t)offset, (uintptr_t)whence);
}

long ironos_ftruncate(long handle, unsigned long length)
{
	return ironos_syscall2(IRONOS_SYS_FTRUNCATE, (uintptr_t)handle,
			       (uintptr_t)length);
}

long ironos_unlink(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_UNLINK, (uintptr_t)path, 0);
}

long ironos_mkdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_MKDIR, (uintptr_t)path, 0);
}

long ironos_stat(const char *path, struct ironos_stat *out)
{
	return ironos_syscall2(IRONOS_SYS_STAT, (uintptr_t)path,
			       (uintptr_t)out);
}

long ironos_readlink(const char *path, char *buf, size_t size)
{
	return ironos_syscall3(IRONOS_SYS_READLINK, (uintptr_t)path,
			       (uintptr_t)buf, size);
}

long ironos_getcpu(void)
{
	return ironos_syscall0(IRONOS_SYS_GETCPU);
}

long ironos_readdir(const char *path, unsigned long index,
				  char *name, size_t size)
{
	return ironos_syscall4(IRONOS_SYS_READDIR, (uintptr_t)path, index,
			       (uintptr_t)name, size);
}

long ironos_spawn(const char *path, char **argv)
{
	return ironos_syscall2(IRONOS_SYS_SPAWN, (uintptr_t)path,
			       (uintptr_t)argv);
}

long ironos_spawn_io(const char *path, char **argv,
		     const struct ironos_spawn_io *io)
{
	return ironos_syscall4(IRONOS_SYS_SPAWN_IO, (uintptr_t)path,
			       (uintptr_t)argv, (uintptr_t)io, 0);
}

long ironos_chdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_CHDIR, (uintptr_t)path, 0);
}

long ironos_getcwd(char *buf, size_t size)
{
	return ironos_syscall2(IRONOS_SYS_GETCWD, (uintptr_t)buf, size);
}

long ironos_rename(const char *oldpath, const char *newpath)
{
	return ironos_syscall2(IRONOS_SYS_RENAME, (uintptr_t)oldpath,
			       (uintptr_t)newpath);
}

long ironos_fsync(long handle)
{
	return ironos_syscall2(IRONOS_SYS_FSYNC, (uintptr_t)handle, 0);
}

long ironos_sync(void)
{
	return ironos_syscall0(IRONOS_SYS_SYNC);
}

long ironos_clip_set(const char *data, size_t len)
{
	return ironos_syscall2(IRONOS_SYS_CLIP_SET, (uintptr_t)data, len);
}

long ironos_clip_get(char *out, size_t cap)
{
	return ironos_syscall2(IRONOS_SYS_CLIP_GET, (uintptr_t)out, cap);
}

long ironos_statfs(const char *path, struct ironos_statfs *out)
{
	return ironos_syscall2(IRONOS_SYS_STATFS, (uintptr_t)path,
			       (uintptr_t)out);
}

long ironos_wait(long pid, unsigned int *code)
{
	return ironos_syscall2(IRONOS_SYS_WAIT, (uintptr_t)pid,
			       (uintptr_t)code);
}

long ironos_redirect(const char *path, unsigned int flags)
{
	return ironos_syscall2(IRONOS_SYS_REDIRECT, (uintptr_t)path, flags);
}

long ironos_rmdir(const char *path)
{
	return ironos_syscall2(IRONOS_SYS_RMDIR, (uintptr_t)path, 0);
}

long ironos_pipe(int fds[2])
{
	return ironos_syscall2(IRONOS_SYS_PIPE, (uintptr_t)fds, 0);
}

long ironos_dup2(long oldfd, long newfd)
{
	return ironos_syscall2(IRONOS_SYS_DUP2, (uintptr_t)oldfd,
			       (uintptr_t)newfd);
}

long ironos_dup(long oldfd)
{
	return ironos_syscall2(IRONOS_SYS_DUP, (uintptr_t)oldfd, 0);
}

long ironos_fstat(long handle, struct ironos_stat *out)
{
	return ironos_syscall2(IRONOS_SYS_FSTAT, (uintptr_t)handle,
			       (uintptr_t)out);
}

long ironos_sigprocmask(int how, const uint32_t *set, uint32_t *oldset)
{
	return ironos_syscall3(IRONOS_SYS_SIGPROCMASK, (uintptr_t)how,
			       (uintptr_t)set, (uintptr_t)oldset);
}

long ironos_sigaltstack(const struct ironos_stack *ss,
			struct ironos_stack *old)
{
	return ironos_syscall2(IRONOS_SYS_SIGALTSTACK, (uintptr_t)ss,
			       (uintptr_t)old);
}

long ironos_clock_gettime(int clock, struct ironos_timespec *ts)
{
	return ironos_syscall2(IRONOS_SYS_CLOCK_GETTIME, (uintptr_t)clock,
			       (uintptr_t)ts);
}

long ironos_getrandom(void *buf, size_t len, unsigned int flags)
{
	return ironos_syscall3(IRONOS_SYS_GETRANDOM, (uintptr_t)buf, len,
			       flags);
}

long ironos_rt_sigaction(int signal, void (*handler)(int, void *, void *),
			 void (*restorer)(void), uint32_t flags)
{
	return ironos_syscall4(IRONOS_SYS_RT_SIGACTION, (uintptr_t)signal,
			       (uintptr_t)handler, (uintptr_t)restorer, flags);
}

void *ironos_mmap(void *addr, size_t length, int prot, int flags)
{
	long result = ironos_syscall4(IRONOS_SYS_MMAP, (uintptr_t)addr, length,
				      (uintptr_t)prot, (uintptr_t)flags);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

long ironos_mprotect(void *addr, size_t length, int prot)
{
	return ironos_syscall3(IRONOS_SYS_MPROTECT, (uintptr_t)addr, length,
			       (uintptr_t)prot);
}

long ironos_munmap(void *addr, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_MUNMAP, (uintptr_t)addr, length);
}

long ironos_futex(void *addr, int op, unsigned int value,
		  unsigned long timeout_ms)
{
	return ironos_syscall4(IRONOS_SYS_FUTEX, (uintptr_t)addr,
			       (uintptr_t)op, value, timeout_ms);
}

long ironos_set_fs_base(void *base)
{
	return ironos_syscall2(IRONOS_SYS_SET_FS_BASE, (uintptr_t)base, 0);
}

void *ironos_get_fs_base(void)
{
	long result = ironos_syscall0(IRONOS_SYS_GET_FS_BASE);

	return (void *)(uintptr_t)result;
}

long ironos_thread_create(void (*entry)(void *), void *stack_top,
			  void *arg, void *fs_base)
{
	return ironos_syscall4(IRONOS_SYS_THREAD_CREATE, (uintptr_t)entry,
			       (uintptr_t)stack_top, (uintptr_t)arg,
			       (uintptr_t)fs_base);
}

long ironos_console_read(char *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_CONSOLE_READ, (uintptr_t)buffer,
			       length);
}

void *ironos_mmap_file(long handle, size_t length, int prot)
{
	long result = ironos_syscall4(IRONOS_SYS_MMAP_FILE, (uintptr_t)handle,
				      length, (uintptr_t)prot, 0);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

void *ironos_mmap_file_at(long handle, size_t length, int prot, size_t offset)
{
	long result = ironos_syscall6(IRONOS_SYS_MMAP_FILE_AT,
				      (uintptr_t)handle, length,
				      (uintptr_t)prot, offset, 0, 0);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

long ironos_msync_file(long handle, const void *addr,
				     size_t length, size_t offset)
{
	return ironos_syscall4(IRONOS_SYS_MSYNC_FILE, (uintptr_t)handle,
			       (uintptr_t)addr, length, offset);
}

long ironos_shm_open(unsigned int key, size_t pages)
{
	return ironos_syscall2(IRONOS_SYS_SHM_OPEN, (uintptr_t)key, pages);
}

void *ironos_shm_map(long id, int prot)
{
	long result = ironos_syscall2(IRONOS_SYS_SHM_MAP, (uintptr_t)id,
				      (uintptr_t)prot);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

long ironos_procs(struct ironos_proc_info *out, size_t max)
{
	return ironos_syscall2(IRONOS_SYS_PROCS, (uintptr_t)out, max);
}

long ironos_kill(long pid, int signal)
{
	return ironos_syscall2(IRONOS_SYS_KILL, (uintptr_t)pid,
			       (uintptr_t)signal);
}

long ironos_sigaction(int signal, void (*handler)(int),
				    void (*restorer)(void))
{
	return ironos_syscall3(IRONOS_SYS_SIGACTION, (uintptr_t)signal,
			       (uintptr_t)handler, (uintptr_t)restorer);
}

long ironos_sigaction_info(int signal,
				   void (*handler)(int, void *, void *),
				   void (*restorer)(void))
{
	return ironos_rt_sigaction(signal, handler, restorer,
				   IRONOS_SA_SIGINFO);
}

__attribute__((naked, noreturn)) void
ironos_sigreturn_restorer(void)
{
	__asm__ volatile("movl $34, %eax\n\tint $0x80\n\tud2");
}

__attribute__((noreturn)) void ironos_exit_code(int code)
{
	(void)ironos_syscall2(IRONOS_SYS_EXIT, (uintptr_t)code, 0);
	for (;;)
		__asm__ volatile("hlt");
}

__attribute__((noreturn)) void ironos_exit(void)
{
	ironos_exit_code(0);
}

__attribute__((noreturn)) void ironos_thread_exit_futex(void *done, int code)
{
	(void)ironos_syscall2(IRONOS_SYS_EXIT_FUTEX, (uintptr_t)done,
			      (uintptr_t)code);
	for (;;)
		__asm__ __volatile__("hlt");
}

__attribute__((noreturn)) void ironos_exit_group(int code)
{
	(void)ironos_syscall2(IRONOS_SYS_EXIT_GROUP, (uintptr_t)code, 0);
	for (;;)
		__asm__ volatile("hlt");
}

int ironos_gettid(void)
{
	return (int)ironos_syscall2(IRONOS_SYS_GETTID, 0, 0);
}

long ironos_tkill(int tid, int sig)
{
	return ironos_syscall2(IRONOS_SYS_TKILL, (uintptr_t)tid,
				       (uintptr_t)sig);
}

long ironos_tty_set_fg(uint32_t pid)
{
	return ironos_syscall2(IRONOS_SYS_TTY_SET_FG, pid, 0);
}

long ironos_tty_feed(int ch)
{
	return ironos_syscall2(IRONOS_SYS_TTY_FEED, (uintptr_t)ch, 0);
}

long ironos_tty_enable(int enabled)
{
	return ironos_syscall2(IRONOS_SYS_TTY_ENABLE, (uintptr_t)enabled, 0);
}

long ironos_input_poll(struct ironos_input_event *events,
				     size_t max)
{
	return ironos_syscall2(IRONOS_SYS_INPUT_POLL, (uintptr_t)events, max);
}

long ironos_input_wait(struct ironos_input_event *events,
				     size_t max, uint32_t timeout_ms)
{
	return ironos_syscall3(IRONOS_SYS_INPUT_WAIT, (uintptr_t)events,
			       max, timeout_ms);
}

long ironos_input_inject(const struct ironos_input_event *ev)
{
	return ironos_syscall2(IRONOS_SYS_INPUT_INJECT, (uintptr_t)ev, 0);
}

long ironos_setnice(uint32_t pid, int32_t nice)
{
	return ironos_syscall2(IRONOS_SYS_SETNICE, pid, (uint32_t)nice);
}

uint32_t ironos_console_generation(void)
{
	return (uint32_t)ironos_syscall0(IRONOS_SYS_CONSOLE_GEN);
}

long ironos_display_info(struct ironos_display *out)
{
	return ironos_syscall2(IRONOS_SYS_DISPLAY_INFO, (uintptr_t)out, 0);
}

void *ironos_display_map(void)
{
	long result = ironos_syscall0(IRONOS_SYS_DISPLAY_MAP);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

long ironos_console_poll(char *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_CONSOLE_POLL, (uintptr_t)buffer,
			       length);
}

long ironos_trywait(long pid, unsigned int *code)
{
	return ironos_syscall2(IRONOS_SYS_TRYWAIT, (uintptr_t)pid,
			       (uintptr_t)code);
}

long ironos_auth_status(void)
{
	return ironos_syscall0(IRONOS_SYS_AUTH_STATUS);
}

long ironos_auth_root_setup(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_ROOT_SETUP,
			       (uintptr_t)password, 0);
}

long ironos_auth_login(const char *name, const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_LOGIN, (uintptr_t)name,
			       (uintptr_t)password);
}

long ironos_auth_whoami(char *buf, size_t size)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_WHOAMI, (uintptr_t)buf, size);
}

long ironos_auth_verify_current(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_VERIFY_CURRENT,
			       (uintptr_t)password, 0);
}

long ironos_auth_add_user(const char *name, const char *password,
					uint32_t uid)
{
	return ironos_syscall3(IRONOS_SYS_AUTH_ADD_USER, (uintptr_t)name,
			       (uintptr_t)password, uid);
}

long ironos_auth_del_user(const char *name)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_DEL_USER, (uintptr_t)name, 0);
}

long ironos_auth_passwd(const char *name, const char *old_password,
				      const char *new_password)
{
	return ironos_syscall4(IRONOS_SYS_AUTH_PASSWD, (uintptr_t)name,
			       (uintptr_t)old_password,
			       (uintptr_t)new_password, 0);
}

long ironos_auth_escalate(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_ESCALATE, (uintptr_t)password, 0);
}

long ironos_getcred(struct ironos_cred *out)
{
	return ironos_syscall2(IRONOS_SYS_GETCRED, (uintptr_t)out, 0);
}

long ironos_setcred(const struct ironos_cred *cred)
{
	return ironos_syscall2(IRONOS_SYS_SETCRED, (uintptr_t)cred, 0);
}

long ironos_umask(unsigned int mask)
{
	return ironos_syscall2(IRONOS_SYS_UMASK, mask, 0);
}

long ironos_chmod(const char *path, unsigned int mode)
{
	return ironos_syscall2(IRONOS_SYS_CHMOD, (uintptr_t)path, mode);
}

long ironos_chown(const char *path, unsigned int uid,
				unsigned int gid)
{
	return ironos_syscall4(IRONOS_SYS_CHOWN, (uintptr_t)path, uid, gid, 0);
}

long ironos_setlabel(const char *path, const char *label)
{
	return ironos_syscall2(IRONOS_SYS_SETLABEL, (uintptr_t)path,
			       (uintptr_t)label);
}

long ironos_power(unsigned int how)
{
	return ironos_syscall2(IRONOS_SYS_POWER, how, 0);
}

long ironos_sysinfo(struct ironos_sysinfo *out)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_SUMMARY, 0,
			       (uintptr_t)out, 0);
}

long ironos_sysinfo_text(unsigned int op, char *out, size_t size)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_TEXT, op,
			       (uintptr_t)out, size);
}

long ironos_sysinfo_console_count(void)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_CONSOLE_COUNT,
			       0, 0, 0);
}

long ironos_sysinfo_console_line(unsigned int index, char *out,
					       size_t size)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_CONSOLE_LINE,
			       index, (uintptr_t)out, size);
}

long ironos_audit(int op, char *buf, size_t cap)
{
	return ironos_syscall3(IRONOS_SYS_AUDIT, (uintptr_t)op,
			       (uintptr_t)buf, (uintptr_t)cap);
}

long ironos_flock(long handle, int op)
{
	return ironos_syscall2(IRONOS_SYS_FLOCK, (uintptr_t)handle,
			       (uintptr_t)op);
}

long ironos_net_dns6(const char *host, unsigned char out_ip6[16])
{
	return ironos_syscall2(IRONOS_SYS_NET_DNS6, (uintptr_t)host,
			       (uintptr_t)out_ip6);
}

long ironos_net_cmd(unsigned int op, const char *in, char *out,
				  size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_NET_CMD, op, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

long ironos_hda_cmd(unsigned int op, unsigned int arg)
{
	return ironos_syscall2(IRONOS_SYS_HDA_CMD, op, arg);
}

long ironos_sysctl(unsigned int op, const char *in, char *out,
				 size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_SYSCTL, op, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

long ironos_net_connect(unsigned int ip, unsigned int port,
				      unsigned int timeout_ms)
{
	return ironos_syscall4(IRONOS_SYS_NET_CONNECT, ip, port, timeout_ms, 0);
}

long ironos_net_send(long fd, const void *buf, size_t len)
{
	return ironos_syscall3(IRONOS_SYS_NET_SEND, (uintptr_t)fd,
			       (uintptr_t)buf, len);
}

long ironos_net_recv(long fd, void *buf, size_t len,
				   unsigned int timeout_ms)
{
	return ironos_syscall4(IRONOS_SYS_NET_RECV, (uintptr_t)fd,
			       (uintptr_t)buf, len, timeout_ms);
}

long ironos_net_poll(long fd)
{
	return ironos_syscall2(IRONOS_SYS_NET_POLL, (uintptr_t)fd, 0);
}

long ironos_net_close(long fd)
{
	return ironos_syscall2(IRONOS_SYS_NET_CLOSE, (uintptr_t)fd, 0);
}

long ironos_net_shutdown(long fd, int how)
{
	return ironos_syscall2(IRONOS_SYS_NET_SHUTDOWN, (uintptr_t)fd,
			       (uintptr_t)how);
}

long ironos_net_udp_socket(void)
{
	return ironos_syscall0(IRONOS_SYS_NET_UDP_SOCKET);
}

long ironos_net_udp_bind(int id, unsigned int port)
{
	return ironos_syscall2(IRONOS_SYS_NET_UDP_BIND, (uintptr_t)id, port);
}

long ironos_net_udp_sendto(int id, unsigned int ip, unsigned int port,
			   const void *buf, size_t len)
{
	return ironos_syscall6(IRONOS_SYS_NET_UDP_SENDTO, (uintptr_t)id, ip,
			       port, (uintptr_t)buf, len, 0);
}

long ironos_net_udp_recvfrom(int id, void *buf, size_t len,
			     unsigned int timeout_ms, unsigned int *src_ip,
			     unsigned int *src_port)
{
	unsigned int out[2] = { 0, 0 };
	long ret = ironos_syscall6(IRONOS_SYS_NET_UDP_RECVFROM,
				   (uintptr_t)id, (uintptr_t)buf, len,
				   timeout_ms, (uintptr_t)out, 0);

	if (ret >= 0) {
		if (src_ip)
			*src_ip = out[0];
		if (src_port)
			*src_port = out[1];
	}
	return ret;
}

long ironos_net_udp_poll(int id)
{
	return ironos_syscall2(IRONOS_SYS_NET_UDP_POLL, (uintptr_t)id, 0);
}

long ironos_net_udp_close(int id)
{
	return ironos_syscall2(IRONOS_SYS_NET_UDP_CLOSE, (uintptr_t)id, 0);
}

long ironos_net_udp_local_port(int id)
{
	return ironos_syscall2(IRONOS_SYS_NET_UDP_LOCAL_PORT, (uintptr_t)id, 0);
}

long ironos_madvise(void *addr, size_t length, int advice)
{
	return ironos_syscall3(IRONOS_SYS_MADVISE, (uintptr_t)addr,
			       (uintptr_t)length, (uintptr_t)advice);
}

long ironos_file_lock_query(long handle, int type)
{
	return ironos_syscall2(IRONOS_SYS_FILE_LOCK_QUERY, (uintptr_t)handle,
			       (uintptr_t)type);
}

long ironos_net_listen(unsigned int port)
{
	return ironos_syscall2(IRONOS_SYS_NET_LISTEN, port, 0);
}

long ironos_net_accept(long listen_fd, unsigned int timeout_ms)
{
	return ironos_syscall3(IRONOS_SYS_NET_ACCEPT, (uintptr_t)listen_fd,
			       timeout_ms, 0);
}

long ironos_net_dns(const char *host, unsigned int *out_ip)
{
	return ironos_syscall2(IRONOS_SYS_NET_DNS, (uintptr_t)host,
			       (uintptr_t)out_ip);
}

long ironos_desktop_cmd(unsigned int cmd, const void *in,
				      void *out, size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_DESKTOP_CMD, cmd, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

long ironos_tty_set_login(const char *name)
{
	return ironos_syscall2(IRONOS_SYS_TTY_SET_LOGIN, (uintptr_t)name, 0);
}

long ironos_set_time(long unix_seconds)
{
	return ironos_syscall2(IRONOS_SYS_SETTIME, (uintptr_t)unix_seconds, 0);
}


long ironos_unix_listen(const char *path, int backlog)
{
	return ironos_syscall2(IRONOS_SYS_UNIX_LISTEN, (uintptr_t)path,
			       (uintptr_t)backlog);
}

long ironos_unix_connect(const char *path, int fds[2])
{
	return ironos_syscall2(IRONOS_SYS_UNIX_CONNECT, (uintptr_t)path,
			       (uintptr_t)fds);
}

long ironos_unix_accept(long listener, int fds[2])
{
	return ironos_syscall2(IRONOS_SYS_UNIX_ACCEPT, (uintptr_t)listener,
			       (uintptr_t)fds);
}

long ironos_unix_listener_poll(long listener)
{
	return ironos_syscall2(IRONOS_SYS_UNIX_LISTENER_POLL,
			       (uintptr_t)listener, 0);
}

long ironos_unix_listener_close(long listener)
{
	return ironos_syscall2(IRONOS_SYS_UNIX_LISTENER_CLOSE,
			       (uintptr_t)listener, 0);
}

long ironos_get_affinity(unsigned int pid, uint64_t *mask)
{
	return ironos_syscall2(IRONOS_SYS_GET_AFFINITY, (uintptr_t)pid,
			       (uintptr_t)mask);
}

long ironos_set_affinity(unsigned int pid, uint64_t mask)
{
	return ironos_syscall2(IRONOS_SYS_SET_AFFINITY, (uintptr_t)pid,
			       (uintptr_t)mask);
}

long ironos_lstat(const char *path, struct ironos_stat *out)
{
	return ironos_syscall2(IRONOS_SYS_LSTAT, (uintptr_t)path,
			       (uintptr_t)out);
}

long ironos_symlink(const char *target, const char *linkpath)
{
	return ironos_syscall2(IRONOS_SYS_SYMLINK, (uintptr_t)target,
			       (uintptr_t)linkpath);
}
