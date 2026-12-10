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

/*
 * Device BARs on q35 sit above the 64 GiB identity map once the firmware has
 * more than 4 GiB of MMIO space to hand out; QEMU puts qemu-xhci at
 * 0xc000000000. Each window covers one 1 GiB slot: a PDPT entry plus the PD
 * that backs it, both static because this runs before the allocator is safe
 * to call from a fault path.
 */
#define MMIO_WINDOWS		4
#define MMIO_WINDOW_SIZE	0x40000000ULL
#define PAGE_PWT_PCD_PS		0x9bULL	/* P | RW | PWT | PCD | PS */

static u64 mmio_pdpt[MMIO_WINDOWS][512] __attribute__((aligned(4096)));
static u64 mmio_pd[MMIO_WINDOWS][512] __attribute__((aligned(4096)));
static u64 mmio_base[MMIO_WINDOWS];
static int mmio_windows;

int kernel_map_mmio(u64 phys, u64 size)
{
	u64 base = phys & ~(PAGE_2M - 1);
	u64 top = (phys + size + PAGE_2M - 1) & ~(PAGE_2M - 1);
	u64 off = base & (MMIO_WINDOW_SIZE - 1);
	u64 a;
	int i;

	if (!size)
		return 0;
	if (top <= KERNEL_MAP_LIMIT)
		return 0;
	if (off + (top - base) > MMIO_WINDOW_SIZE)
		return -1;

	for (i = 0; i < mmio_windows; i++) {
		if (base >= mmio_base[i] &&
		    top <= mmio_base[i] + MMIO_WINDOW_SIZE)
			return 0;
	}
	if (mmio_windows == MMIO_WINDOWS)
		return -1;

	i = mmio_windows++;
	mmio_base[i] = base;
	kernel_pml4[base >> 39] = (u64)(uintptr_t)mmio_pdpt[i] | 0x3;
	mmio_pdpt[i][(base >> 30) & 0x1ff] =
		(u64)(uintptr_t)mmio_pd[i] | 0x3;
	for (a = base; a < top; a += PAGE_2M)
		mmio_pd[i][(a >> 21) & 0x1ff] = a | PAGE_PWT_PCD_PS;
	write_cr3(kernel_cr3_save);
	return 0;
}

void kernel_pagetable_reserve(void)
{
	u64 bytes = sizeof(kernel_pml4) + sizeof(kernel_pdpt) + sizeof(kernel_pd);

	rust_mm_reserve_pages((u64)(uintptr_t)kernel_pml4,
			      (u32)((bytes + 4095) / 4096));
}
