/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/mm.h>
#include <kernel/types.h>

#define KERNEL_MAP_LIMIT	0x1000000000ULL	/* 64 GiB */
#define PAGE_2M			(2ULL * 1024 * 1024)

static u64 kernel_pml4[512] __attribute__((aligned(4096))) = { 0 };
static u64 kernel_pdpt[512] __attribute__((aligned(4096))) = { 0 };
static u64 kernel_pd[64][512] __attribute__((aligned(4096))) = { { 0 } };

extern u64 kernel_cr3_save;

/*
 * The firmware tables sit in memory ExitBootServices can recycle, so build
 * a private identity map before the first allocation. The PD array is
 * static, which pins the map at 64 GiB; OVMF on q35 reports usable RAM
 * above 16 GiB and a large buffer can land up there.
 */
void kernel_pagetable_init(void)
{
	u64 limit = KERNEL_MAP_LIMIT;
	u64 i;
	u64 j;

	kernel_pml4[0] = (u64)(uintptr_t)kernel_pdpt | 0x3;
	for (i = 0; i < limit / 0x40000000ULL; i++) {
		kernel_pdpt[i] = (u64)(uintptr_t)kernel_pd[i] | 0x3;
		for (j = 0; j < 512; j++)
			kernel_pd[i][j] = i * 0x40000000ULL + j * PAGE_2M | 0x83;
	}
	kernel_cr3_save = (u64)(uintptr_t)kernel_pml4;
	write_cr3(kernel_cr3_save);
}

u64 kernel_pagetable_cr3(void)
{
	return (u64)(uintptr_t)kernel_pml4;
}

void kernel_pagetable_reserve(void)
{
	u64 bytes = sizeof(kernel_pml4) + sizeof(kernel_pdpt) + sizeof(kernel_pd);

	rust_mm_reserve_pages((u64)(uintptr_t)kernel_pml4,
			      (u32)((bytes + 4095) / 4096));
}
