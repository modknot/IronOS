/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _SYSCALL_INTERNAL_H
#define _SYSCALL_INTERNAL_H

#include <kernel/mm.h>
#include <kernel/net.h>
#include <asm/io.h>
#include <kernel/acpi.h>
#include <asm/ptrace.h>
#include <ironos/signal.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/pipe.h>
#include <kernel/authsys.h>
#include <kernel/audit.h>
#include <kernel/console.h>
#include <kernel/display.h>
#include <kernel/hda.h>
#include <kernel/input.h>
#include <kernel/locks.h>
#include <kernel/net_svc.h>
#include <kernel/printk.h>
#include <kernel/random.h>
#include <kernel/proc.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/syscall.h>
#include <kernel/sysinfo.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/tty.h>
#include <kernel/vmm.h>
#include <kernel/types.h>
#include <kernel/unix.h>

#define USER_IO_MAX 4096
#define USER_COPY_MAX (16U * 1024U * 1024U)

/* Must match include/ironos/syscall.h. */
#define OPEN_READ 1
#define OPEN_WRITE 2
#define OPEN_CREATE 4
#define OPEN_TRUNC 8

struct user_time_block {
	u32 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 minute;
	u8 second;
	u8 reserved[2];
};

struct user_stat_block {
	u64 size;
	u32 mode;
	u32 uid;
	u32 gid;
	u32 reserved;
	u64 ino;
	char label[64];
};

struct user_proc_block {
	u32 pid;
	u32 parent_pid;
	u32 state;
	u32 flags;
	char name[TASK_NAME_LEN];
	u64 cpu_ticks;
	u64 start_ms;
	u32 rss_pages;
	u32 reserved;
};

_Static_assert(sizeof(struct user_stat_block) == 96,
	       "stat layout must match include/ironos/syscall.h");
_Static_assert(sizeof(struct ironos_cred) == sizeof(struct security_cred),
	       "cred layout must match include/ironos/syscall.h");
_Static_assert(sizeof(struct user_proc_block) == 56,
	       "proc layout must match include/ironos/syscall.h");

u64 rust_vmm_translate(u64 space, u64 virt);

int user_range_mapped_limit(u64 space, u64 addr, u64 len, u64 max);
int user_range_mapped(u64 space, u64 addr, u64 len);
int user_range_writable(u64 space, u64 addr, u64 len);
int copy_user_path(u64 addr, char *dst, size_t size);
int normalize_path(const struct task *task, const char *in, char *out, size_t size);
int copy_normalized_path(struct task *task, u64 addr, char *out, size_t size);
struct task_file *file_handle(struct task *task, u64 handle);
void task_file_pos_put(struct task_file_pos *pos);
struct task_file_pos *task_file_pos_new(u64 pos);
u64 task_file_pos_get(struct task_file *file);
void task_file_pos_set(struct task_file *file, u64 pos);
void task_file_clear(struct task_file *file);
long sys_file_open(struct task *task, u64 addr, u64 flags);
long sys_file_read(struct task *task, u64 handle, u64 addr, u64 len);
long sys_file_write(struct task *task, u64 handle, u64 addr, u64 len);
long sys_file_close(struct task *task, u64 handle);
s64 sys_file_seek(struct task *task, u64 handle, s64 offset, u64 whence);
long sys_mkdir(struct task *task, u64 addr);
long sys_unlink(struct task *task, u64 addr);
long sys_fsync(struct task *task, u64 handle);
long sys_sync(void);
long sys_statfs(struct task *task, u64 addr, u64 out_addr);
long sys_stat_common(struct task *task, u64 addr, u64 out_addr, int follow);
long sys_stat(struct task *task, u64 addr, u64 out_addr);
long sys_lstat(struct task *task, u64 addr, u64 out_addr);
long sys_symlink(struct task *task, u64 target_addr, u64 link_addr);
long sys_readdir(struct task *task, u64 path_addr, u64 index, u64 name_addr, u64 size);
long sys_chdir(struct task *task, u64 addr);
long sys_readlink(struct task *task, u64 path_addr, u64 buf_addr, u64 size);
long sys_getcwd(struct task *task, u64 addr, u64 size);
long sys_rename(struct task *task, u64 old_addr, u64 new_addr);
long sys_rmdir(struct task *task, u64 addr);
long sys_get_affinity(u64 pid, u64 out_addr);
long sys_set_affinity(u64 pid, u64 mask);
long sys_unix_listen(struct task *task, u64 addr, u64 backlog);
long sys_unix_connect(struct task *task, u64 addr, u64 out_addr);
long sys_unix_accept(struct task *task, u64 listener, u64 out_addr);
long sys_pipe(struct task *task, u64 addr);
long sys_dup2(struct task *task, u64 oldfd, u64 newfd);
long sys_fstat(struct task *task, u64 handle, u64 out_addr);
long sys_dup(struct task *task, u64 oldfd);
s64 sys_mmap(u64 addr, u64 length, u64 prot, u64 flags);
long sys_mprotect(u64 addr, u64 length, u64 prot);
long sys_munmap(u64 addr, u64 length);
__attribute__((noreturn)) void sys_exit_futex(struct task *task, u64 done_addr,
					      u64 code);
long sys_futex(struct task *task, u64 uaddr, u64 op, u64 val, u64 timeout_ms);
u64 sys_mmap_file_at(struct task *task, u64 fd, u64 length, u64 prot, u64 offset);
u64 sys_mmap_file(struct task *task, u64 fd, u64 length, u64 prot, u64 flags);
long sys_msync_file(struct task *task, u64 fd, u64 addr, u64 length, u64 offset);
long sys_procs(struct task *task, u64 addr, u64 max);
long sys_kill(struct task *task, u64 pid, u64 sig);
long sys_tkill(struct task *task, u64 tid, u64 sig);
long sys_sigaction(struct task *task, u64 sig, u64 handler, u64 restorer);
long sys_rt_sigaction(struct task *task, u64 sig, u64 handler, u64 restorer, u64 flags);
long sys_sigprocmask(struct task *task, u64 how, u64 set_addr, u64 old_addr);
long sys_sigaltstack(struct task *task, u64 ss_addr, u64 old_addr);
long sys_console_read(struct task *task, u64 addr, u64 length);
long sys_console_poll(struct task *task, u64 addr, u64 length);
long sys_trywait(u64 pid, u64 code_addr);
long sys_tty_set_fg(u64 pid);
long sys_tty_set_login(u64 addr);
long sys_tty_feed(u64 c);
long sys_tty_enable(u64 enabled);
long sys_input_poll(u64 addr, u64 max);
long sys_input_inject(struct task *task, u64 addr);
long sys_input_wait(u64 addr, u64 max, u64 timeout_ms);
long sys_setnice(u32 pid, s64 value);
long sys_console_generation(void);
long sys_display_info(u64 addr);
s64 sys_display_map(void);
long sys_auth_status(void);
long sys_auth_root_setup(u64 pw_addr);
long sys_auth_login(u64 name_addr, u64 pw_addr);
long sys_auth_whoami(u64 addr, u64 size);
long sys_auth_verify_current(u64 pw_addr);
long sys_auth_add_user(u64 name_addr, u64 pw_addr);
long sys_auth_del_user(u64 name_addr);
long sys_auth_passwd(u64 name_addr, u64 old_addr, u64 new_addr);
long sys_auth_escalate(u64 pw_addr);
long sys_getcred(u64 addr);
long sys_setcred(u64 addr);
long sys_umask(struct task *task, u64 mask);
long sys_chmod(struct task *task, u64 path_addr, u64 mode);
long sys_chown(struct task *task, u64 path_addr, u64 uid, u64 gid);
long sys_setlabel(struct task *task, u64 path_addr, u64 label_addr);
long sys_settime(struct task *task, u64 unix_seconds);
long sys_power(struct task *task, u64 how);
long sys_sysinfo(struct task *task, u64 op, u64 arg, u64 addr, u64 size);
long sys_net_cmd(struct task *task, u64 op, u64 in_addr, u64 out_addr, u64 outlen);
long sys_hda_cmd(u64 op, u64 arg);
long sys_sysctl(struct task *task, u64 op, u64 in_addr, u64 out_addr, u64 outlen);
long sys_ftruncate(struct task *task, u64 handle, u64 length);
long sys_net_connect(u64 ip, u64 port, u64 timeout);
long sys_net_listen(u64 port);
long sys_net_accept(u64 fd, u64 timeout);
long sys_net_send(struct task *task, u64 fd, u64 addr, u64 len);
long sys_net_recv(struct task *task, u64 fd, u64 addr, u64 len, u64 timeout);
long sys_audit(u64 op, u64 addr, u64 cap);
long sys_flock(struct task *task, u64 handle, u64 op);
long sys_file_lock_query(struct task *task, u64 handle, u64 type);
long sys_file_poll(struct task *task, u64 handle);
long sys_net_poll(u64 fd);
long sys_net_shutdown(u64 fd, u64 how);
long sys_net_close(u64 fd);
long sys_net_udp_socket(void);
long sys_net_udp_bind(u64 id, u64 port);
long sys_net_udp_sendto(struct task *task, u64 id, u64 ip, u64 port, u64 addr, u64 len);
long sys_net_udp_recvfrom(struct task *task, u64 id, u64 addr, u64 len, u64 timeout, u64 out_addr);
long sys_net_udp_poll(u64 id);
long sys_net_udp_close(u64 id);
long sys_net_udp_local_port(u64 id);
long sys_net_dns(u64 host_addr, u64 out_addr);
long sys_net_dns6(u64 host_addr, u64 out_addr);
long sys_clip_set(struct task *task, u64 addr, u64 len);
long sys_clip_get(struct task *task, u64 addr, u64 cap);
long sys_desktop_cmd(struct task *task, u64 cmd, u64 in_addr, u64 out_addr, u64 outlen);
long sys_redirect(struct task *task, u64 path_addr, u64 flags);
long sys_spawn(struct task *task, u64 path_addr, u64 argv_addr);
long sys_spawn_io(struct task *task, u64 path_addr, u64 argv_addr, u64 io_addr);

#endif
