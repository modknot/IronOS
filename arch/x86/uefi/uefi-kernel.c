/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/acpi.h>
#include <kernel/block.h>
#include <kernel/boottime.h>
#include <kernel/console.h>
#include <kernel/display.h>
#include <kernel/input.h>
#include <kernel/initramfs.h>
#include <kernel/procfs.h>
#include <kernel/nvme.h>
#include <kernel/proc.h>
#include <kernel/tty.h>
#include <kernel/fat32.h>
#include <kernel/ext2.h>
#include <kernel/exfat.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/persist.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/lapic.h>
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

extern int rust_alloc_selftest(void);
extern size_t rust_sysinfo(char *buf, size_t len);

void uefi_kernel_main(void)
{
	char rustbuf[160];

	boot_time_init();
	fb_splash_show(12, "Starting kernel");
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
	fb_splash_show(22, "Initializing memory");

	setup_arch();
	sched_early_init();
	lapic_init();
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
	fb_splash_show(36, "Bringing up devices");
	acpi_init();
	nvme_init();
	block_init();
	part_scan();
	part_print();
	boot_stage("storage-scan");
	fb_splash_show(50, "Scanning storage");
	fat32_mount();
	fat32_vfs_init();
	exfat_mount();
	usb_fat32_mount();
	ext2_mount_all();
	fb_splash_show(62, "Mounting filesystems");
	persist_log_init();
	{
		char crash_buf[256];

		if (persist_crash_read(crash_buf, sizeof(crash_buf)) > 0)
			printk("persist: previous crash dump found (%s); run 'crash'\n",
			       crash_buf);
	}
	boot_stage("filesystems");
	printk("persist: boot log append=%d\n",
	       persist_log_write("kernel boot, wal generation %u recovered %u",
				 (unsigned int)ext2_wal_generation(),
				 (unsigned int)ext2_wal_recovered()));
	ntfs_mount_all();
	net_init();
	hda_init();
	boot_stage("net-hda");
	fb_splash_show(74, "Preparing system");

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
	fb_splash_show(86, "Checking kernel");

	sched_init();
	smp_start_aps();
	security_init();
	tty_init();
	input_init();
	display_init((u64)(uintptr_t)fb_ptr, fb_width, fb_height,
		      fb_stride, fb_fmt);
	if (fb2_ptr && fb2_width && fb2_height)
		display_init_second((u64)(uintptr_t)fb2_ptr, fb2_width,
				    fb2_height, fb2_stride, fb2_fmt);
	if (initramfs_seed() < 0)
		panic("initramfs seed failed");
	if (procfs_init() < 0)
		panic("procfs init failed");
	boot_stage("sched-initramfs");
	fb_splash_show(95, "Starting desktop");

	/* The desktop owns the framebuffer from here on; kernel messages still
	 * land in the VT ring and UART for the terminal panel and logs. */
	console_detach_fb();
	{
		char *argv[] = { "/bin/init.apc", 0 };
		int ret = user_exec("/bin/init.apc", 1, argv);

		if (ret < 0)
			panic("cannot start /bin/init.apc: %d", ret);
	}
	persist_log_write("userland init started");
	persist_boot_mark();
	boot_stage("userspace");
	fb_splash_show(100, "Starting desktop");
	printk("boot: userspace started at %llu ms\n",
	       (unsigned long long)boot_elapsed_ms());

	sti();
	{
		u64 last_hotplug = 0;
		u64 last_power = 0;

	for (;;) {
		u64 now = boot_elapsed_ms();

		if (now - last_hotplug >= 1000) {
			last_hotplug = now;
			xhci_hotplug_poll();
		}
		if (now - last_power >= 200) {
			last_power = now;
			if (acpi_poll_power_button()) {
				printk("acpi: power button pressed, powering off\n");
				persist_log_write("acpi power button");
				(void)acpi_poweroff();
			}
		}
#ifdef IRONOS_CI_ACPI_POWEROFF
		if (boot_elapsed_ms() > 6000) {
			printk("ci: requesting ACPI poweroff\n");
			if (acpi_poweroff() < 0)
				panic("ACPI poweroff unavailable");
		}
#endif
		tty_poll_idle();
		__asm__ volatile("hlt");
	}
	}
}
