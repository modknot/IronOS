/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/cpu.h>
#include <asm/io.h>
#include <kernel/console.h>
#include <kernel/boottime.h>
#include <kernel/block.h>
#include <kernel/ext2.h>
#include <kernel/fs.h>
#include <kernel/keyboard.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/vmm.h>
#include <kernel/wal.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <ironos/version.h>

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2badb002

extern char __kernel_start[];
extern char __kernel_end[];
extern char __bss_start[];
extern char __bss_end[];

void shell_init(void);
void xhci_irq_setup(void);
void shell_run(void);
void usb_probe(void);
int xhci_init(void);

extern u64 kernel_image_start;
extern u64 kernel_image_end;

extern int rust_alloc_selftest(void);
extern size_t rust_sysinfo(char *buf, size_t len);
extern void panic_rust(const char *msg);

void kernel_main(u64 magic, u64 info)
{
	char rustbuf[160];

	console_init();
	boot_time_init();

	printk("\nIronOS " IRONOS_VERSION "\n");
	printk("kernel: [0x%p, 0x%p) bss: [0x%p, 0x%p)\n",
	       __kernel_start, __kernel_end, __bss_start, __bss_end);

	if (magic != MULTIBOOT_BOOTLOADER_MAGIC)
		panic("bad multiboot magic 0x%llx", (unsigned long long)magic);

	printk("multiboot info at 0x%llx\n", (unsigned long long)info);

	kernel_image_start = 0x100000;
	kernel_image_end = (u64)(uintptr_t)__kernel_end;

	bootmem_parse(info);
	kernel_pagetable_init();
	if (!page_alloc_init())
		panic("physical page allocator initialization failed");
	kernel_pagetable_reserve();
	slab_init();

	setup_arch();
	timer_init();
	net_init();
	keyboard_init();
	usb_probe();
	xhci_init();
	xhci_irq_setup();
	if (block_init() == 0) {
		part_scan();
		ext2_mount_all();
	}

	printk("total memory: %llu MiB, free: %llu KiB\n",
	       (unsigned long long)(total_memory_bytes() >> 20),
	       (unsigned long long)(free_memory_bytes() >> 10));

	if (rust_alloc_selftest() < 0)
		panic("rust allocator self-test failed");
	if (rust_vmm_selftest() < 0)
		panic("vmm self-test failed");
	rust_sysinfo(rustbuf, sizeof(rustbuf));
	printk("%s\n", rustbuf);

	printk("boot self-test: OK\n");

	sched_init();
	security_init();
	shell_init();
	sched_demo_start();

	sti();
	shell_run();
}
