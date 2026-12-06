/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define MULTIBOOT_INFO_MEMORY 0x00000001
#define MULTIBOOT_INFO_MMAP   0x00000040

#define MULTIBOOT_MEMORY_AVAILABLE 1

struct multiboot_info {
	u32 flags;
	u32 mem_lower;
	u32 mem_upper;
	u32 boot_device;
	u32 cmdline;
	u32 mods_count;
	u32 mods_addr;
	u32 syms[4];
	u32 mmap_length;
	u32 mmap_addr;
};

struct multiboot_mmap_entry {
	u32 size;
	u64 addr;
	u64 len;
	u32 type;
	u32 reserved;
} __attribute__((packed));

struct bootmem_info bootmem;

u64 multiboot_info_addr;
u64 kernel_image_start = 0x100000;
u64 kernel_image_end;

static void add_region(u64 start, u64 len)
{
	if (!len)
		return;

	bootmem.total_usable += len;
	if (start + len > bootmem.max_addr)
		bootmem.max_addr = start + len;
	if (!bootmem.usable_start || start < bootmem.usable_start)
		bootmem.usable_start = start;
	if (start + len > bootmem.usable_end)
		bootmem.usable_end = start + len;

	if (bootmem.nr_regions < MAX_BOOTMEM_REGIONS) {
		bootmem.regions[bootmem.nr_regions].start = start;
		bootmem.regions[bootmem.nr_regions].end = start + len;
		bootmem.nr_regions++;
	}
}

void bootmem_reset(void)
{
	memset(&bootmem, 0, sizeof(bootmem));
}

void bootmem_add_region(u64 start, u64 len)
{
	add_region(start, len);
}

void bootmem_parse(u64 mbi_addr)
{
	const struct multiboot_info *mbi = (const void *)(uintptr_t)mbi_addr;

	bootmem_reset();

	printk("mb: flags=0x%x mem_upper=%u mmap_len=%u mmap_addr=0x%x\n",
	       (unsigned int)mbi->flags, (unsigned int)mbi->mem_upper,
	       (unsigned int)mbi->mmap_length, (unsigned int)mbi->mmap_addr);

	if (mbi->flags & MULTIBOOT_INFO_MMAP) {
		u64 addr = mbi->mmap_addr;
		u64 end = addr + mbi->mmap_length;

		while (addr + sizeof(struct multiboot_mmap_entry) <= end) {
			const struct multiboot_mmap_entry *entry =
				(const void *)(uintptr_t)addr;

			if (entry->size < 20)
				break;

			if (entry->type == MULTIBOOT_MEMORY_AVAILABLE)
				add_region(entry->addr, entry->len);

			addr += entry->size + 4;
		}
	} else if (mbi->flags & MULTIBOOT_INFO_MEMORY) {
		add_region(0x100000, (u64)mbi->mem_upper * 1024);
	}

	printk("memory: usable %llu KiB, highest 0x%llx, %u regions\n",
	       (unsigned long long)(bootmem.total_usable / 1024),
	       (unsigned long long)bootmem.max_addr, bootmem.nr_regions);
}

void slab_print_stats(void)
{
	struct slab_stat stats[16];
	u32 n = rust_slab_stats(stats, 16);
	unsigned long long total = 0;
	u32 i;

	for (i = 0; i < n; i++) {
		if (!stats[i].allocated)
			continue;

		printk("slab: size %4u: %llu allocated in %llu slabs\n",
		       stats[i].size, (unsigned long long)stats[i].allocated,
		       (unsigned long long)stats[i].slabs);
		total += stats[i].allocated;
	}

	printk("slab: %llu objects allocated in total\n", total);
}
