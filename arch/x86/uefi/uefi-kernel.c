/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/block.h>
#include <kernel/boottime.h>
#include <kernel/console.h>
#include <kernel/fat32.h>
#include <kernel/ext2.h>
#include <kernel/gfx.h>
#include <kernel/gui.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/persist.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/shell.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/usb.h>
#include <kernel/vmm.h>
#include <kernel/wal.h>
#include <ironos/version.h>

#include "uefi-console.h"

void setup_arch(void);
void timer_init(void);
void keyboard_init(void);
void ps2_mouse_init(void);
void usb_probe(void);
int xhci_init(void);
void xhci_irq_setup(void);
void shell_init(void);

extern int rust_alloc_selftest(void);
extern size_t rust_sysinfo(char *buf, size_t len);

void uefi_kernel_main(void)
{
	char rustbuf[160];

	boot_time_init();
	printk("\nIronOS " IRONOS_VERSION " (UEFI)\n");
	printk("firmware is gone, kernel is running\n");

	kernel_pagetable_init();
	if (!page_alloc_init())
		panic("physical page allocator initialization failed");
	kernel_pagetable_reserve();
	if (kernel_image_end > kernel_image_start)
		rust_mm_reserve_pages(kernel_image_start,
				      (u32)((kernel_image_end - kernel_image_start + 4095) / 4096));
	slab_init();

	setup_arch();
	smp_init();
	smp_print_info();
	timer_init();
	boot_stage("timer");
	keyboard_init();
	ps2_mouse_init();
	usb_probe();
	xhci_init();
	xhci_irq_setup();
	boot_stage("input");
	block_init();
	part_scan();
	part_print();
	boot_stage("storage-scan");
	fat32_mount();
	fat32_vfs_init();
	usb_fat32_mount();
	ext2_mount_all();
	persist_log_init();
	boot_stage("filesystems");
	printk("persist: boot log append=%d\n",
	       persist_log_write("kernel boot, wal generation %u recovered %u",
				 (unsigned int)ext2_wal_generation(),
				 (unsigned int)ext2_wal_recovered()));
	ntfs_mount_all();
	net_init();
	hda_init();
	boot_stage("net-hda");

	printk("total memory: %llu MiB, free: %llu KiB\n",
	       (unsigned long long)(total_memory_bytes() >> 20),
	       (unsigned long long)(free_memory_bytes() >> 10));

	if (rust_alloc_selftest() < 0)
		panic("rust allocator self-test failed");
	if (rust_vmm_selftest() < 0)
		panic("vmm self-test failed");
	printk("vmm self-test: OK\n");
	rust_sysinfo(rustbuf, sizeof(rustbuf));
	printk("%s\n", rustbuf);

	printk("boot self-test: OK\n");
	boot_stage("selftests");

	sched_init();
	security_init();
	shell_init();
	boot_stage("sched-shell");

	if (gfx_init((u64)(uintptr_t)fb_ptr, fb_width, fb_height,
		     fb_stride, fb_fmt) < 0)
		panic("gfx init failed");
	gui_init();
	gui_settings_load();
	persist_log_write("desktop initialised, settings from disk");
	persist_boot_mark();
	boot_stage("desktop");
	printk("boot: desktop ready at %llu ms\n",
	       (unsigned long long)boot_elapsed_ms());

	sti();
#ifdef IRONOS_CI_AUTOTERM
	/* CI builds only: keys reach the shell without a click. */
	gui_launch_app(0);
#endif
	gui_run();
}


