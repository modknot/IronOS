/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_SYSTEM_H
#define _IRONOS_IO_SYSTEM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_SYSINFO_SUMMARY 0
#define IO_SYSINFO_TEXT 1
#define IO_SYSINFO_CONSOLE_COUNT 3
#define IO_SYSINFO_CONSOLE_LINE 4

#define IO_SYSINFO_F_FAT32 1
#define IO_SYSINFO_F_WAL 2
#define IO_SYSINFO_F_NET 4
#define IO_SYSINFO_F_USB_KBD 8
#define IO_SYSINFO_F_USB_MOUSE 16
#define IO_SYSINFO_F_HDA 32
#define IO_SYSINFO_F_NTFS 64
#define IO_SYSINFO_F_DISPLAY 128

#define IO_SYSINFO_TXT_FREE 1
#define IO_SYSINFO_TXT_UNAME 2
#define IO_SYSINFO_TXT_DATE 3
#define IO_SYSINFO_TXT_DISK 4
#define IO_SYSINFO_TXT_HW 5
#define IO_SYSINFO_TXT_VMM 6
#define IO_SYSINFO_TXT_SLAB 7
#define IO_SYSINFO_TXT_BOOTINFO 8
#define IO_SYSINFO_TXT_BOOTTIME 9
#define IO_SYSINFO_TXT_PERSIST 10
#define IO_SYSINFO_TXT_LOG 11
#define IO_SYSINFO_TXT_NET 12
#define IO_SYSINFO_TXT_HDA 13
#define IO_SYSINFO_TXT_PDATA 14
#define IO_SYSINFO_TXT_CRASH 15
#define IO_SYSINFO_TXT_CRASH_CLEAR 16

#define IO_SYSCTL_POLICY_LOAD 1
#define IO_SYSCTL_POLICY_STATUS 12
#define IO_SYSCTL_SCHED_DEMO 13
#define IO_SYSCTL_TEXT_MAX 4096

#define IO_POWER_REBOOT 0
#define IO_POWER_OFF 1
#define IO_POWER_SLEEP 2

struct io_sysinfo {
	u64 total_mem;
	u64 free_mem;
	u64 total_pages;
	u64 free_pages;
	u64 uptime_ms;
	u64 block_sectors;
	u32 flags;
	u32 ntfs_count;
	char net_name[16];
	u8 mac[6];
	u8 pad[2];
	u32 ip;
	u32 netmask;
	u32 gateway;
	u32 dns;
	u32 lease_seconds;
	u32 net_mtu;
	u64 rx_packets;
	u64 rx_bytes;
	u64 tx_packets;
	u64 tx_bytes;
	u64 rx_dropped;
	u64 tx_errors;
	u32 display_w;
	u32 display_h;
	u32 display_scale;
	u32 display_backed;
	u64 heap_pages;
};

long io_sysinfo_get(struct io_sysinfo *out);
long io_sysinfo_text(unsigned int op, char *out, size_t size);
long io_sysinfo_console_count(void);
long io_sysinfo_console_line(unsigned int index, char *out, size_t size);
long io_sysctl(unsigned int op, const char *in, char *out, size_t outlen);
long io_power(unsigned int action);
long io_audit(char *buf, size_t cap, int clear);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_SYSTEM_H */
