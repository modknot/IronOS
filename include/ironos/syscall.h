/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USER_SYSCALL_H
#define _IRONOS_USER_SYSCALL_H

#ifdef __cplusplus
extern "C" {
#endif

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
#define IRONOS_SYS_FSYNC 73
#define IRONOS_SYS_STATFS 74
#define IRONOS_SYS_SYNC 75
#define IRONOS_SYS_CLIP_SET 76
#define IRONOS_SYS_CLIP_GET 77
#define IRONOS_SYS_NET_DNS6 78
#define IRONOS_SYS_FLOCK 79
#define IRONOS_SYS_AUDIT 80
#define IRONOS_SYS_SPAWN_IO 81
#define IRONOS_SYS_SETTIME 82
#define IRONOS_SYS_MPROTECT 83
#define IRONOS_SYS_MUNMAP 84
#define IRONOS_SYS_FUTEX 85
#define IRONOS_SYS_SET_FS_BASE 86
#define IRONOS_SYS_GET_FS_BASE 87
#define IRONOS_SYS_THREAD_CREATE 88
#define IRONOS_SYS_EXIT_GROUP 89
#define IRONOS_SYS_GETTID 90
#define IRONOS_SYS_TKILL 91
#define IRONOS_SYS_RT_SIGACTION 92
#define IRONOS_SYS_DUP 93
#define IRONOS_SYS_FSTAT 94
#define IRONOS_SYS_SIGPROCMASK 95
#define IRONOS_SYS_SIGALTSTACK 96
#define IRONOS_SYS_CLOCK_GETTIME 97
#define IRONOS_SYS_GETRANDOM 98
#define IRONOS_SYS_NET_LISTEN 99
#define IRONOS_SYS_NET_ACCEPT 100
#define IRONOS_SYS_FTRUNCATE 101
#define IRONOS_SYS_NET_POLL 102
#define IRONOS_SYS_FILE_POLL 103
#define IRONOS_SYS_NET_SHUTDOWN 104
#define IRONOS_SYS_NET_UDP_SOCKET 105
#define IRONOS_SYS_NET_UDP_BIND 106
#define IRONOS_SYS_NET_UDP_SENDTO 107
#define IRONOS_SYS_NET_UDP_RECVFROM 108
#define IRONOS_SYS_NET_UDP_POLL 109
#define IRONOS_SYS_NET_UDP_CLOSE 110
#define IRONOS_SYS_NET_UDP_LOCAL_PORT 111
#define IRONOS_SYS_FILE_LOCK_QUERY 112
#define IRONOS_SYS_MADVISE 113
#define IRONOS_SYS_READLINK 114
#define IRONOS_SYS_MMAP_FILE_AT 115
#define IRONOS_SYS_GETCPU 116
#define IRONOS_SYS_UNIX_LISTEN 117
#define IRONOS_SYS_UNIX_CONNECT 118
#define IRONOS_SYS_UNIX_ACCEPT 119
#define IRONOS_SYS_UNIX_LISTENER_POLL 120
#define IRONOS_SYS_UNIX_LISTENER_CLOSE 121
#define IRONOS_SYS_EXIT_FUTEX 122
#define IRONOS_SYS_GET_AFFINITY 123
#define IRONOS_SYS_SET_AFFINITY 124
#define IRONOS_SYS_SYMLINK 125
#define IRONOS_SYS_LSTAT 126
#define IRONOS_SYS_INPUT_INJECT 127

#define IRONOS_SPAWN_OUT_APPEND 1
#define IRONOS_ABI_VERSION 2

struct ironos_spawn_io {
	int32_t in_fd;
	int32_t out_fd;
	uint32_t flags;
	char in_path[256];
	char out_path[256];
};
#define IRONOS_LOCK_SH 1
#define IRONOS_LOCK_EX 2
#define IRONOS_LOCK_NB 4
#define IRONOS_LOCK_UN 8
#define IRONOS_CLIPBOARD_MAX 4096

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
#define IRONOS_MAP_FIXED 4

#define IRONOS_FUTEX_WAIT 0
#define IRONOS_FUTEX_WAKE 1
#define IRONOS_FUTEX_PRIVATE 128

#define IRONOS_INPUT_MOUSE 0
#define IRONOS_INPUT_KEY 1
#define IRONOS_INPUT_MOUSE_ABS 2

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
#define IRONOS_SYSINFO_TXT_CRASH 15
#define IRONOS_SYSINFO_TXT_CRASH_CLEAR 16

#define IRONOS_SYSCTL_POLICY_LOAD 1
#define IRONOS_SYSCTL_POLICY_STATUS 12
#define IRONOS_SYSCTL_SCHED_DEMO 13

#define IRONOS_NETCMD_DHCP 1
#define IRONOS_NETCMD_PING 2
#define IRONOS_NETCMD_UDP 3
#define IRONOS_NETCMD_TCP 4
#define IRONOS_NETCMD_DNS 5
#define IRONOS_NETCMD_ROUTE 6
#define IRONOS_NETCMD_FW 7
#define IRONOS_NETCMD_TCPSTREAM 8
#define IRONOS_NETCMD_NTP 9

#define IRONOS_HDA_INFO 1
#define IRONOS_HDA_BEEP 2
#define IRONOS_HDA_VOLUME 3
#define IRONOS_HDA_SET_VOLUME 4

#define IRONOS_FS_EXT2 1
#define IRONOS_FS_FAT32 2
#define IRONOS_FS_NTFS 3
#define IRONOS_FS_RAMFS 4

#define IRONOS_POWER_REBOOT 0
#define IRONOS_POWER_OFF 1
#define IRONOS_POWER_SLEEP 2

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
	uint64_t cpu_ticks;
	uint64_t start_ms;
	uint32_t rss_pages;
	uint32_t reserved;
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

struct ironos_timespec {
	int64_t tv_sec;
	int64_t tv_nsec;
};

#define IRONOS_CLOCK_REALTIME 0
#define IRONOS_CLOCK_MONOTONIC 1

struct ironos_statfs {
	uint64_t block_size;
	uint64_t total_blocks;
	uint64_t free_blocks;
	uint32_t fs_type;
	uint32_t reserved;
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
	uint32_t monitors;
	uint32_t offset2;
	uint32_t width2;
	uint32_t height2;
	uint32_t stride2;
	uint32_t format2;
	uint64_t phys2;
	uint32_t pages2;
	uint32_t reserved2;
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
	uint32_t cpu_count;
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

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_USER_SYSCALL_H */
