/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_MM_H
#define _IRONOS_MM_H

#include <kernel/compiler.h>
#include <kernel/types.h>

#define PAGE_SHIFT 12
#define PAGE_SIZE  (1ULL << PAGE_SHIFT)
#define PAGE_MASK  (~(PAGE_SIZE - 1))

#define MAX_BOOTMEM_REGIONS 32

struct bootmem_region {
	u64 start;
	u64 end;
};

struct bootmem_info {
	u64 total_usable;
	u64 max_addr;
	u64 usable_start;
	u64 usable_end;
	unsigned int nr_regions;
	struct bootmem_region regions[MAX_BOOTMEM_REGIONS];
};

struct slab_stat {
	u32 size;
	u32 objects;
	u64 allocated;
	u64 slabs;
};

extern struct bootmem_info bootmem;

void bootmem_parse(u64 mbi);
void bootmem_reset(void);
void bootmem_add_region(u64 start, u64 len);

extern u64 kernel_image_start;
extern u64 kernel_image_end;

/*
 * Memory management lives in the Rust kernel crate. These C ABI entry
 * points keep existing C callers intact across the UEFI and Multiboot paths.
 */
u64 rust_mm_init(const struct bootmem_region *regions, u32 nr_regions,
		 u64 kernel_start, u64 kernel_end, u64 max_addr);
int rust_bootmem_parse_uefi(const void *map, u64 map_size, u64 desc_size);
u64 rust_alloc_pages(u32 count);
void rust_mm_reserve_pages(u64 addr, u32 count);

/*
 * Above 64 GiB the identity map stops, so a device BAR handed out there has
 * to be mapped before the first register read. Cached attributes would make
 * the reads return stale data, so the window is mapped PWT+PCD.
 */
int kernel_map_mmio(u64 phys, u64 size);
void kernel_pagetable_init(void);
u64 kernel_pagetable_cr3(void);
void kernel_pagetable_reserve(void);
void rust_free_pages(u64 addr, u32 count);
u64 rust_total_pages(void);
u64 rust_free_pages_count(void);
u64 rust_total_memory_bytes(void);
u64 rust_free_memory_bytes(void);

void rust_slab_init(void);
void *rust_kmalloc(size_t size);
void *rust_kzalloc(size_t size);
void *rust_krealloc(const void *ptr, size_t size);
void rust_kfree(const void *ptr);
u32 rust_slab_stats(struct slab_stat *out, u32 max);
void slab_print_stats(void);

static __always_inline u64 page_alloc_init(void)
{
	return rust_mm_init(bootmem.regions, bootmem.nr_regions,
			    kernel_image_start, kernel_image_end,
			    bootmem.max_addr);
}

static __always_inline u64 alloc_pages(u32 count)
{
	return rust_alloc_pages(count);
}

static __always_inline void free_pages(u64 addr, u32 count)
{
	rust_free_pages(addr, count);
}

static __always_inline void slab_init(void)
{
	rust_slab_init();
}

static __always_inline void *kmalloc(size_t size)
{
	return rust_kmalloc(size);
}

static __always_inline void *kzalloc(size_t size)
{
	return rust_kzalloc(size);
}

static __always_inline void *krealloc(const void *ptr, size_t size)
{
	return rust_krealloc(ptr, size);
}

static __always_inline void kfree(const void *ptr)
{
	rust_kfree(ptr);
}

static __always_inline u64 total_memory_bytes(void)
{
	return rust_total_memory_bytes();
}

static __always_inline u64 free_memory_bytes(void)
{
	return rust_free_memory_bytes();
}

static __always_inline u64 total_pages_count(void)
{
	return rust_total_pages();
}

static __always_inline u64 free_pages_count(void)
{
	return rust_free_pages_count();
}

static __always_inline void *phys_to_virt(u64 phys)
{
	return (void *)(uintptr_t)phys;
}

static __always_inline u64 virt_to_phys(const void *virt)
{
	return (u64)(uintptr_t)virt;
}

#endif /* _IRONOS_MM_H */
