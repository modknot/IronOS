/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_NATIVE_H
#define _IRONOS_NATIVE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>
#include <ironos/syscall.h>
#include <ironos/signal.h>

/* IronOS native layer: the only user-mode code allowed to issue system calls. */

long ironos_syscall0(long number);
long ironos_syscall2(long number, uintptr_t arg0, uintptr_t arg1);
long ironos_syscall3(long number, uintptr_t arg0, uintptr_t arg1,
		      uintptr_t arg2);
long ironos_syscall4(long number, uintptr_t arg0, uintptr_t arg1,
		      uintptr_t arg2, uintptr_t arg3);
long ironos_syscall6(long number, uintptr_t arg0, uintptr_t arg1,
		      uintptr_t arg2, uintptr_t arg3, uintptr_t arg4,
		      uintptr_t arg5);

long ironos_write(const void *buffer, size_t length);

long ironos_getpid(void);

long ironos_sleep(unsigned long milliseconds);

long ironos_time(struct ironos_time *out);

unsigned long ironos_uptime(void);

void *ironos_mem_alloc(size_t size);

long ironos_file_open(const char *path, unsigned int flags);

long ironos_file_read(long handle, void *buffer, size_t length);

long ironos_file_write(long handle, const void *buffer,
				     size_t length);

long ironos_file_close(long handle);

long ironos_file_seek(long handle, long offset, int whence);

long ironos_ftruncate(long handle, unsigned long length);

long ironos_unlink(const char *path);

long ironos_mkdir(const char *path);

long ironos_stat(const char *path, struct ironos_stat *out);
long ironos_lstat(const char *path, struct ironos_stat *out);
long ironos_symlink(const char *target, const char *linkpath);

long ironos_readdir(const char *path, unsigned long index,
				  char *name, size_t size);

long ironos_spawn(const char *path, char **argv);

long ironos_spawn_io(const char *path, char **argv,
		     const struct ironos_spawn_io *io);

long ironos_chdir(const char *path);

long ironos_getcwd(char *buf, size_t size);
long ironos_readlink(const char *path, char *buf, size_t size);
long ironos_getcpu(void);

long ironos_rename(const char *oldpath, const char *newpath);

long ironos_fsync(long handle);

long ironos_sync(void);

long ironos_clip_set(const char *data, size_t len);

long ironos_clip_get(char *out, size_t cap);

long ironos_statfs(const char *path, struct ironos_statfs *out);

long ironos_wait(long pid, unsigned int *code);

long ironos_redirect(const char *path, unsigned int flags);

long ironos_rmdir(const char *path);

long ironos_pipe(int fds[2]);

long ironos_dup2(long oldfd, long newfd);
long ironos_dup(long oldfd);

long ironos_fstat(long handle, struct ironos_stat *out);

long ironos_sigprocmask(int how, const uint32_t *set, uint32_t *oldset);

long ironos_sigaltstack(const struct ironos_stack *ss,
			struct ironos_stack *old);

long ironos_rt_sigaction(int signal, void (*handler)(int, void *, void *),
			 void (*restorer)(void), uint32_t flags);

long ironos_clock_gettime(int clock, struct ironos_timespec *ts);

long ironos_getrandom(void *buf, size_t len, unsigned int flags);

long ironos_net_listen(unsigned int port);

long ironos_unix_listen(const char *path, int backlog);
long ironos_unix_connect(const char *path, int fds[2]);
long ironos_unix_accept(long listener, int fds[2]);
long ironos_unix_listener_poll(long listener);
long ironos_unix_listener_close(long listener);

long ironos_net_accept(long listen_fd, unsigned int timeout_ms);

void *ironos_mmap(void *addr, size_t length, int prot, int flags);

long ironos_mprotect(void *addr, size_t length, int prot);

long ironos_munmap(void *addr, size_t length);

long ironos_futex(void *addr, int op, unsigned int value,
		  unsigned long timeout_ms);

long ironos_set_fs_base(void *base);

void *ironos_get_fs_base(void);

long ironos_thread_create(void (*entry)(void *), void *stack_top,
			  void *arg, void *fs_base);
void ironos_exit_group(int code) __attribute__((noreturn));
int ironos_gettid(void);
long ironos_tkill(int tid, int sig);

long ironos_console_read(char *buffer, size_t length);

void *ironos_mmap_file(long handle, size_t length, int prot);
void *ironos_mmap_file_at(long handle, size_t length, int prot, size_t offset);

long ironos_msync_file(long handle, const void *addr,
				     size_t length, size_t offset);

long ironos_shm_open(unsigned int key, size_t pages);

void *ironos_shm_map(long id, int prot);

long ironos_procs(struct ironos_proc_info *out, size_t max);

long ironos_kill(long pid, int signal);

long ironos_sigaction(int signal, void (*handler)(int),
				    void (*restorer)(void));

long ironos_sigaction_info(int signal,
			   void (*handler)(int, void *, void *),
			   void (*restorer)(void));

__attribute__((naked, noreturn)) void
ironos_sigreturn_restorer(void);

__attribute__((noreturn)) void ironos_exit_code(int code);

__attribute__((noreturn)) void ironos_exit(void);
__attribute__((noreturn)) void ironos_thread_exit_futex(void *done, int code);
long ironos_get_affinity(unsigned int pid, uint64_t *mask);
long ironos_set_affinity(unsigned int pid, uint64_t mask);

long ironos_tty_set_fg(uint32_t pid);

long ironos_tty_feed(int ch);

long ironos_tty_enable(int enabled);

long ironos_input_poll(struct ironos_input_event *events,
				     size_t max);

long ironos_input_wait(struct ironos_input_event *events,
				     size_t max, uint32_t timeout_ms);

long ironos_input_inject(const struct ironos_input_event *ev);

long ironos_setnice(uint32_t pid, int32_t nice);

uint32_t ironos_console_generation(void);

long ironos_display_info(struct ironos_display *out);

void *ironos_display_map(void);

long ironos_console_poll(char *buffer, size_t length);

long ironos_trywait(long pid, unsigned int *code);

long ironos_auth_status(void);

long ironos_auth_root_setup(const char *password);

long ironos_auth_login(const char *name, const char *password);

long ironos_auth_whoami(char *buf, size_t size);

long ironos_auth_verify_current(const char *password);

long ironos_auth_add_user(const char *name, const char *password,
					uint32_t uid);

long ironos_auth_del_user(const char *name);

long ironos_auth_passwd(const char *name, const char *old_password,
				      const char *new_password);

long ironos_auth_escalate(const char *password);

long ironos_getcred(struct ironos_cred *out);

long ironos_setcred(const struct ironos_cred *cred);

long ironos_umask(unsigned int mask);

long ironos_chmod(const char *path, unsigned int mode);

long ironos_chown(const char *path, unsigned int uid,
				unsigned int gid);

long ironos_setlabel(const char *path, const char *label);

long ironos_power(unsigned int how);

long ironos_sysinfo(struct ironos_sysinfo *out);

long ironos_sysinfo_text(unsigned int op, char *out, size_t size);

long ironos_sysinfo_console_count(void);

long ironos_sysinfo_console_line(unsigned int index, char *out,
					       size_t size);

long ironos_set_time(long unix_seconds);
long ironos_net_cmd(unsigned int op, const char *in, char *out,
				  size_t outlen);

long ironos_hda_cmd(unsigned int op, unsigned int arg);

long ironos_sysctl(unsigned int op, const char *in, char *out,
				 size_t outlen);

long ironos_net_connect(unsigned int ip, unsigned int port,
				      unsigned int timeout_ms);

long ironos_net_send(long fd, const void *buf, size_t len);

long ironos_net_recv(long fd, void *buf, size_t len,
				   unsigned int timeout_ms);

long ironos_net_close(long fd);
long ironos_net_shutdown(long fd, int how);

long ironos_net_poll(long fd);

long ironos_net_udp_socket(void);
long ironos_net_udp_bind(int id, unsigned int port);
long ironos_net_udp_sendto(int id, unsigned int ip, unsigned int port,
			   const void *buf, size_t len);
long ironos_net_udp_recvfrom(int id, void *buf, size_t len,
			     unsigned int timeout_ms, unsigned int *src_ip,
			     unsigned int *src_port);
long ironos_net_udp_poll(int id);
long ironos_net_udp_close(int id);
long ironos_net_udp_local_port(int id);
long ironos_file_poll(long handle);

long ironos_net_dns(const char *host, unsigned int *out_ip);

long ironos_net_dns6(const char *host, unsigned char out_ip6[16]);

long ironos_flock(long handle, int op);
long ironos_file_lock_query(long handle, int type);
long ironos_madvise(void *addr, size_t length, int advice);

long ironos_audit(int op, char *buf, size_t cap);

long ironos_desktop_cmd(unsigned int cmd, const void *in,
				      void *out, size_t outlen);

long ironos_tty_set_login(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_NATIVE_H */
