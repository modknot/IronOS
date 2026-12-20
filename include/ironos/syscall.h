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
#define IRONOS_SYS_TTY_SET_FG 35
#define IRONOS_SYS_TTY_FEED 36
#define IRONOS_SYS_TTY_ENABLE 37
#define IRONOS_SYS_INPUT_POLL 38
#define IRONOS_SYS_DISPLAY_INFO 39
#define IRONOS_SYS_DISPLAY_MAP 40
#define IRONOS_SYS_AUTH_STATUS 41
#define IRONOS_SYS_AUTH_ROOT_SETUP 42
#define IRONOS_SYS_AUTH_LOGIN 43
#define IRONOS_SYS_AUTH_WHOAMI 44
#define IRONOS_SYS_AUTH_VERIFY_CURRENT 45
#define IRONOS_SYS_AUTH_ADD_USER 46
#define IRONOS_SYS_AUTH_DEL_USER 47
#define IRONOS_SYS_AUTH_PASSWD 48
#define IRONOS_SYS_AUTH_ESCALATE 49
#define IRONOS_SYS_GETCRED 50
#define IRONOS_SYS_SETCRED 51
#define IRONOS_SYS_UMASK 52
#define IRONOS_SYS_CHMOD 53
#define IRONOS_SYS_CHOWN 54
#define IRONOS_SYS_SETLABEL 55
#define IRONOS_SYS_POWER 56
#define IRONOS_SYS_SYSINFO 57
#define IRONOS_SYS_NET_CMD 58
#define IRONOS_SYS_HDA_CMD 59
#define IRONOS_SYS_SYSCTL 60
#define IRONOS_SYS_NET_CONNECT 61
#define IRONOS_SYS_NET_SEND 62
#define IRONOS_SYS_NET_RECV 63
#define IRONOS_SYS_NET_CLOSE 64
#define IRONOS_SYS_NET_DNS 65
#define IRONOS_SYS_DESKTOP_CMD 66
#define IRONOS_SYS_CONSOLE_POLL 67
#define IRONOS_SYS_TRYWAIT 68
#define IRONOS_SYS_TTY_SET_LOGIN 69
#define IRONOS_SYS_INPUT_WAIT 70
#define IRONOS_SYS_SETNICE 71
#define IRONOS_SYS_CONSOLE_GEN 72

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

#define IRONOS_INPUT_MOUSE 0
#define IRONOS_INPUT_KEY 1

#define IRONOS_SYSINFO_SUMMARY 0
#define IRONOS_SYSINFO_TEXT 1
#define IRONOS_SYSINFO_CONSOLE_COUNT 3
#define IRONOS_SYSINFO_CONSOLE_LINE 4

#define IRONOS_SYSINFO_F_FAT32 1
#define IRONOS_SYSINFO_F_WAL 2
#define IRONOS_SYSINFO_F_NET 4
#define IRONOS_SYSINFO_F_USB_KBD 8
#define IRONOS_SYSINFO_F_USB_MOUSE 16
#define IRONOS_SYSINFO_F_HDA 32
#define IRONOS_SYSINFO_F_NTFS 64
#define IRONOS_SYSINFO_F_DISPLAY 128

#define IRONOS_SYSINFO_TXT_FREE 1
#define IRONOS_SYSINFO_TXT_UNAME 2
#define IRONOS_SYSINFO_TXT_DATE 3
#define IRONOS_SYSINFO_TXT_DISK 4
#define IRONOS_SYSINFO_TXT_HW 5
#define IRONOS_SYSINFO_TXT_VMM 6
#define IRONOS_SYSINFO_TXT_SLAB 7
#define IRONOS_SYSINFO_TXT_BOOTINFO 8
#define IRONOS_SYSINFO_TXT_BOOTTIME 9
#define IRONOS_SYSINFO_TXT_PERSIST 10
#define IRONOS_SYSINFO_TXT_LOG 11
#define IRONOS_SYSINFO_TXT_NET 12
#define IRONOS_SYSINFO_TXT_HDA 13
#define IRONOS_SYSINFO_TXT_PDATA 14

#define IRONOS_SYSCTL_POLICY_LOAD 1
#define IRONOS_SYSCTL_POLICY_STATUS 12
#define IRONOS_SYSCTL_SCHED_DEMO 13

#define IRONOS_NETCMD_DHCP 1
#define IRONOS_NETCMD_PING 2
#define IRONOS_NETCMD_UDP 3
#define IRONOS_NETCMD_TCP 4
#define IRONOS_NETCMD_DNS 5
#define IRONOS_NETCMD_ROUTE 6

#define IRONOS_HDA_INFO 1
#define IRONOS_HDA_BEEP 2
#define IRONOS_HDA_VOLUME 3
#define IRONOS_HDA_SET_VOLUME 4

#define IRONOS_POWER_REBOOT 0
#define IRONOS_POWER_OFF 1

#define IRONOS_DESKTOP_CMD_PERF 1
#define IRONOS_DESKTOP_CMD_LOCK 2
#define IRONOS_DESKTOP_CMD_ACTIVE 3

#define IRONOS_SYSCTL_TEXT_MAX 4096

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
	char label[64];
};

struct ironos_input_event {
	uint32_t type;
	int32_t a;
	int32_t b;
	int32_t c;
};

struct ironos_display {
	uint32_t width;
	uint32_t height;
	uint32_t stride;
	uint32_t format;
	uint32_t scale;
	uint32_t pages;
	uint64_t phys;
	uint32_t pixel_size;
	uint32_t reserved;
};

struct ironos_cred {
	uint32_t uid;
	uint32_t gid;
	uint32_t groups[8];
	uint8_t group_count;
	uint8_t pad[3];
	uint64_t caps;
	char domain[32];
};

struct ironos_sysinfo {
	uint64_t total_mem;
	uint64_t free_mem;
	uint64_t total_pages;
	uint64_t free_pages;
	uint64_t uptime_ms;
	uint64_t block_sectors;
	uint32_t flags;
	uint32_t ntfs_count;
	char net_name[16];
	uint8_t mac[6];
	uint8_t pad[2];
	uint32_t ip;
	uint32_t netmask;
	uint32_t gateway;
	uint32_t dns;
	uint32_t lease_seconds;
	uint32_t net_mtu;
	uint64_t rx_packets;
	uint64_t rx_bytes;
	uint64_t tx_packets;
	uint64_t tx_bytes;
	uint64_t rx_dropped;
	uint64_t tx_errors;
	uint32_t display_w;
	uint32_t display_h;
	uint32_t display_scale;
	uint32_t display_backed;
	uint64_t heap_pages;
};

struct ironos_gui_perf {
	uint64_t full_frames;
	uint64_t region_frames;
	uint64_t cursor_frames;
	uint64_t full_us_total;
	uint64_t region_us_total;
	uint64_t last_full_us;
	uint64_t last_region_us;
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

/* Terminal, display and input. */
static inline long ironos_tty_set_fg(uint32_t pid)
{
	return ironos_syscall2(IRONOS_SYS_TTY_SET_FG, pid, 0);
}

static inline long ironos_tty_feed(int ch)
{
	return ironos_syscall2(IRONOS_SYS_TTY_FEED, (uintptr_t)ch, 0);
}

static inline long ironos_tty_enable(int enabled)
{
	return ironos_syscall2(IRONOS_SYS_TTY_ENABLE, (uintptr_t)enabled, 0);
}

static inline long ironos_input_poll(struct ironos_input_event *events,
				     size_t max)
{
	return ironos_syscall2(IRONOS_SYS_INPUT_POLL, (uintptr_t)events, max);
}

static inline long ironos_input_wait(struct ironos_input_event *events,
				     size_t max, uint32_t timeout_ms)
{
	return ironos_syscall3(IRONOS_SYS_INPUT_WAIT, (uintptr_t)events,
			       max, timeout_ms);
}

static inline long ironos_setnice(uint32_t pid, int32_t nice)
{
	return ironos_syscall2(IRONOS_SYS_SETNICE, pid, (uint32_t)nice);
}

static inline uint32_t ironos_console_generation(void)
{
	return (uint32_t)ironos_syscall0(IRONOS_SYS_CONSOLE_GEN);
}

static inline long ironos_display_info(struct ironos_display *out)
{
	return ironos_syscall2(IRONOS_SYS_DISPLAY_INFO, (uintptr_t)out, 0);
}

static inline void *ironos_display_map(void)
{
	long result = ironos_syscall0(IRONOS_SYS_DISPLAY_MAP);

	return result < 0 ? (void *)0 : (void *)(uintptr_t)result;
}

static inline long ironos_console_poll(char *buffer, size_t length)
{
	return ironos_syscall2(IRONOS_SYS_CONSOLE_POLL, (uintptr_t)buffer,
			       length);
}

static inline long ironos_trywait(long pid, unsigned int *code)
{
	return ironos_syscall2(IRONOS_SYS_TRYWAIT, (uintptr_t)pid,
			       (uintptr_t)code);
}

/* Authentication and credentials. */
static inline long ironos_auth_status(void)
{
	return ironos_syscall0(IRONOS_SYS_AUTH_STATUS);
}

static inline long ironos_auth_root_setup(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_ROOT_SETUP,
			       (uintptr_t)password, 0);
}

static inline long ironos_auth_login(const char *name, const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_LOGIN, (uintptr_t)name,
			       (uintptr_t)password);
}

static inline long ironos_auth_whoami(char *buf, size_t size)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_WHOAMI, (uintptr_t)buf, size);
}

static inline long ironos_auth_verify_current(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_VERIFY_CURRENT,
			       (uintptr_t)password, 0);
}

static inline long ironos_auth_add_user(const char *name, const char *password,
					uint32_t uid)
{
	return ironos_syscall3(IRONOS_SYS_AUTH_ADD_USER, (uintptr_t)name,
			       (uintptr_t)password, uid);
}

static inline long ironos_auth_del_user(const char *name)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_DEL_USER, (uintptr_t)name, 0);
}

static inline long ironos_auth_passwd(const char *name, const char *old_password,
				      const char *new_password)
{
	return ironos_syscall4(IRONOS_SYS_AUTH_PASSWD, (uintptr_t)name,
			       (uintptr_t)old_password,
			       (uintptr_t)new_password, 0);
}

static inline long ironos_auth_escalate(const char *password)
{
	return ironos_syscall2(IRONOS_SYS_AUTH_ESCALATE, (uintptr_t)password, 0);
}

static inline long ironos_getcred(struct ironos_cred *out)
{
	return ironos_syscall2(IRONOS_SYS_GETCRED, (uintptr_t)out, 0);
}

static inline long ironos_setcred(const struct ironos_cred *cred)
{
	return ironos_syscall2(IRONOS_SYS_SETCRED, (uintptr_t)cred, 0);
}

static inline long ironos_umask(unsigned int mask)
{
	return ironos_syscall2(IRONOS_SYS_UMASK, mask, 0);
}

static inline long ironos_chmod(const char *path, unsigned int mode)
{
	return ironos_syscall2(IRONOS_SYS_CHMOD, (uintptr_t)path, mode);
}

static inline long ironos_chown(const char *path, unsigned int uid,
				unsigned int gid)
{
	return ironos_syscall4(IRONOS_SYS_CHOWN, (uintptr_t)path, uid, gid, 0);
}

static inline long ironos_setlabel(const char *path, const char *label)
{
	return ironos_syscall2(IRONOS_SYS_SETLABEL, (uintptr_t)path,
			       (uintptr_t)label);
}

static inline long ironos_power(unsigned int how)
{
	return ironos_syscall2(IRONOS_SYS_POWER, how, 0);
}

/* System information and platform services. */
static inline long ironos_sysinfo(struct ironos_sysinfo *out)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_SUMMARY, 0,
			       (uintptr_t)out, 0);
}

static inline long ironos_sysinfo_text(unsigned int op, char *out, size_t size)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_TEXT, op,
			       (uintptr_t)out, size);
}

static inline long ironos_sysinfo_console_count(void)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_CONSOLE_COUNT,
			       0, 0, 0);
}

static inline long ironos_sysinfo_console_line(unsigned int index, char *out,
					       size_t size)
{
	return ironos_syscall4(IRONOS_SYS_SYSINFO, IRONOS_SYSINFO_CONSOLE_LINE,
			       index, (uintptr_t)out, size);
}

static inline long ironos_net_cmd(unsigned int op, const char *in, char *out,
				  size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_NET_CMD, op, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

static inline long ironos_hda_cmd(unsigned int op, unsigned int arg)
{
	return ironos_syscall2(IRONOS_SYS_HDA_CMD, op, arg);
}

static inline long ironos_sysctl(unsigned int op, const char *in, char *out,
				 size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_SYSCTL, op, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

static inline long ironos_net_connect(unsigned int ip, unsigned int port,
				      unsigned int timeout_ms)
{
	return ironos_syscall4(IRONOS_SYS_NET_CONNECT, ip, port, timeout_ms, 0);
}

static inline long ironos_net_send(long fd, const void *buf, size_t len)
{
	return ironos_syscall3(IRONOS_SYS_NET_SEND, (uintptr_t)fd,
			       (uintptr_t)buf, len);
}

static inline long ironos_net_recv(long fd, void *buf, size_t len,
				   unsigned int timeout_ms)
{
	return ironos_syscall4(IRONOS_SYS_NET_RECV, (uintptr_t)fd,
			       (uintptr_t)buf, len, timeout_ms);
}

static inline long ironos_net_close(long fd)
{
	return ironos_syscall2(IRONOS_SYS_NET_CLOSE, (uintptr_t)fd, 0);
}

static inline long ironos_net_dns(const char *host, unsigned int *out_ip)
{
	return ironos_syscall2(IRONOS_SYS_NET_DNS, (uintptr_t)host,
			       (uintptr_t)out_ip);
}

static inline long ironos_desktop_cmd(unsigned int cmd, const void *in,
				      void *out, size_t outlen)
{
	return ironos_syscall4(IRONOS_SYS_DESKTOP_CMD, cmd, (uintptr_t)in,
			       (uintptr_t)out, outlen);
}

static inline long ironos_tty_set_login(const char *name)
{
	return ironos_syscall2(IRONOS_SYS_TTY_SET_LOGIN, (uintptr_t)name, 0);
}

#endif /* _IRONOS_USER_SYSCALL_H */