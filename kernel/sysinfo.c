#include <kernel/printk.h>
#include <kernel/string.h>
/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <ironos/version.h>
#include <kernel/block.h>
#include <kernel/boottime.h>
#include <kernel/display.h>
#include <kernel/errno.h>
#include <kernel/ext2.h>
#include <kernel/fat32.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/nvme.h>
#include <kernel/persist.h>
#include <kernel/rtc.h>
#include <kernel/sysinfo.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/usb.h>
#include <kernel/vmm.h>

int sysinfo_fill(struct ironos_sysinfo *out)
{
	const struct net_stats *ns = net_stats();
	const char *netname = net_device_name();
	struct ironos_display disp;
	u32 flags = 0;

	memset(out, 0, sizeof(*out));
	out->total_mem = total_memory_bytes();
	out->free_mem = free_memory_bytes();
	out->total_pages = total_pages_count();
	out->free_pages = free_pages_count();
	out->uptime_ms = (u64)get_uptime_seconds() * 1000ULL;
	out->block_sectors = block_sectors();
	out->ntfs_count = (u32)ntfs_mount_count();
	out->cpu_count = (u32)(smp_cpu_count > 0 ? smp_cpu_count : 1);
	if (fat32_ready())
		flags |= IRONOS_SYSINFO_F_FAT32;
	if (ext2_wal_ready())
		flags |= IRONOS_SYSINFO_F_WAL;
	if (net_ready())
		flags |= IRONOS_SYSINFO_F_NET;
	if (xhci_keyboard_ready())
		flags |= IRONOS_SYSINFO_F_USB_KBD;
	if (xhci_mouse_ready())
		flags |= IRONOS_SYSINFO_F_USB_MOUSE;
	if (hda_ready())
		flags |= IRONOS_SYSINFO_F_HDA;
	if (out->ntfs_count)
		flags |= IRONOS_SYSINFO_F_NTFS;
	if (!display_info(&disp))
		flags |= IRONOS_SYSINFO_F_DISPLAY;
	out->flags = flags;
	if (netname)
		strncpy(out->net_name, netname, sizeof(out->net_name) - 1);
	net_get_mac(out->mac);
	out->ip = net_local_ip();
	out->netmask = net_netmask();
	out->gateway = net_gateway_ip();
	out->dns = net_dns_ip();
	out->lease_seconds = net_dhcp_lease_seconds();
	out->net_mtu = 1500;
	if (ns) {
		out->rx_packets = ns->rx_packets;
		out->rx_bytes = ns->rx_bytes;
		out->tx_packets = ns->tx_packets;
		out->tx_bytes = ns->tx_bytes;
		out->rx_dropped = ns->rx_dropped;
		out->tx_errors = ns->tx_errors;
	}
	if (!display_info(&disp)) {
		out->display_w = disp.width;
		out->display_h = disp.height;
		out->display_scale = disp.scale;
		out->display_backed = 1;
	}
	return 0;
}

int sysinfo_text(u64 op, const char *arg, char *buf, size_t size)
{
	struct ironos_display disp;
	const struct fat32_info *fi;
	const char *netname = net_device_name();
	u64 cr3 = 0;
	int n;

	(void)arg;
	if (!buf || !size)
		return -EINVAL;
	buf[0] = '\0';

	switch (op) {
	case IRONOS_SYSINFO_TXT_FREE: {
		u64 total = total_memory_bytes();
		u64 free = free_memory_bytes();

		return snprintf(buf, size,
				"              total        used        free\n"
				"Mem:    %10llu %10llu %10llu\n"
				"Pages:  %10llu %10llu %10llu\n",
				(unsigned long long)(total >> 10),
				(unsigned long long)((total - free) >> 10),
				(unsigned long long)(free >> 10),
				(unsigned long long)total_pages_count(),
				(unsigned long long)(total_pages_count() -
						     free_pages_count()),
				(unsigned long long)free_pages_count());
	}
	case IRONOS_SYSINFO_TXT_UNAME:
		return snprintf(buf, size, "IronOS " IRONOS_VERSION
				" x86_64 LP64\n");
	case IRONOS_SYSINFO_TXT_DATE:
		n = rtc_format(buf, (u32)size);
		if (n < 0)
			return -ENODEV;
		if ((size_t)n + 2 < size) {
			buf[n++] = '\n';
			buf[n] = '\0';
		}
		return n;
	case IRONOS_SYSINFO_TXT_DISK:
		if (!block_ready())
			return snprintf(buf, size, "disk: no ahci disk\n");
		n = snprintf(buf, size,
			     "disk: %llu sectors (%llu MiB)\n",
			     (unsigned long long)block_sectors(),
			     (unsigned long long)(block_sectors() >> 11));
		if (fat32_ready()) {
			size_t left = n < (int)size ? size - (size_t)n : 0;

			fi = fat32_get_info();
			n += snprintf(buf + n, left,
				      "fat32: mounted, %u sectors/cluster, root cluster %u, %u clusters\n",
				      fi->sectors_per_cluster, fi->root_cluster,
				      fi->total_clusters);
		} else {
			size_t left = n < (int)size ? size - (size_t)n : 0;

			n += snprintf(buf + n, left, "fat32: not mounted\n");
		}
		return n;
	case IRONOS_SYSINFO_TXT_HW:
		return snprintf(buf, size,
				"hw: memory %llu MiB total, %llu KiB free\n"
				"hw: block %llu sectors, nvme %s (%llu sectors), fat32 %s, ext2 wal %s, ntfs %d\n"
				"hw: usb keyboard %s, usb mouse %s, hda %s, net %s%s%s%s\n",
				(unsigned long long)(total_memory_bytes() >> 20),
				(unsigned long long)(free_memory_bytes() >> 10),
				(unsigned long long)block_sectors(),
				nvme_ready() ? "ready" : "absent",
				(unsigned long long)nvme_sectors(),
				fat32_ready() ? "mounted" : "absent",
				ext2_wal_ready() ? "ready" : "absent",
				ntfs_mount_count(),
				xhci_keyboard_ready() ? "ready" : "absent",
				xhci_mouse_ready() ? "ready" : "absent",
				hda_ready() ? "ready" : "absent",
				net_ready() ? "ready" : "absent",
				netname ? " (" : "", netname ? netname : "",
				netname ? ")" : "");
	case IRONOS_SYSINFO_TXT_VMM:
		__asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
		return snprintf(buf, size,
				"cr3: 0x%llx (firmware identity map)\n"
				"4-level page tables: %s\n",
				(unsigned long long)cr3,
				rust_vmm_selftest() == 0 ?
				"map/unmap/translate OK" : "FAILED");
	case IRONOS_SYSINFO_TXT_SLAB:
		slab_print_stats();
		return 0;
	case IRONOS_SYSINFO_TXT_BOOTINFO:
		n = persist_boot_info(buf, (u32)size);
		if (n < 0)
			return snprintf(buf, size,
					"boot: no confirmed boot record\n");
		return snprintf(buf, size, "boot: %s\n", buf);
	case IRONOS_SYSINFO_TXT_BOOTTIME:
		boot_time_print();
		return 0;
	case IRONOS_SYSINFO_TXT_PERSIST:
		return snprintf(buf, size,
				"persist: fat32 %s, wal %s generation %u recovered %u\n"
				"settings=%s log=%s user=%s boot=%s\n",
				fat32_ready() ? "mounted" : "absent",
				ext2_wal_ready() ? "ready" : "absent",
				(unsigned int)ext2_wal_generation(),
				(unsigned int)ext2_wal_recovered(),
				PERSIST_SETTINGS_PATH, PERSIST_LOG_PATH,
				PERSIST_USER_PATH, PERSIST_BOOT_PATH);
	case IRONOS_SYSINFO_TXT_LOG:
		n = persist_log_lines(buf, (u32)size);
		if (n <= 0)
			return snprintf(buf, size,
					"log: no persistent entries\n");
		return n;
	case IRONOS_SYSINFO_TXT_NET:
		net_print_info();
		return 0;
	case IRONOS_SYSINFO_TXT_HDA:
		hda_print();
		return 0;
	case IRONOS_SYSINFO_TXT_CRASH:
		n = persist_crash_read(buf, (u32)size);
		if (n < 0)
			return snprintf(buf, size, "crash: no crash dump\n");
		return n;
	case IRONOS_SYSINFO_TXT_CRASH_CLEAR:
		(void)persist_crash_clear();
		return snprintf(buf, size, "crash: cleared\n");
	case IRONOS_SYSINFO_TXT_PDATA:
		n = persist_user_read(buf, (u32)size - 1);
		if (n < 0)
			return snprintf(buf, size, "pdata: no user data\n");
		if ((size_t)n >= size)
			n = (int)size - 1;
		buf[n] = '\0';
		return n;
	default:
		(void)disp;
		return -EINVAL;
	}
}