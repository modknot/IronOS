/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/lapic.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ahci-priv.h"

#define AHCI_IRQ_VECTOR 0x41
#define AHCI_SLOT_TIMEOUT 400000
#define PX_IS_DHRS (1u << 0)
#define PX_IS_DSS  (1u << 2)
#define PX_IS_TFES (1u << 30)

volatile u32 *abar;
u32 port_num;
u32 port_base;
u8 clb[1024] __attribute__((aligned(1024)));
u8 ahci_cts[AHCI_SLOTS][1024] __attribute__((aligned(1024)));
u8 fis[256] __attribute__((aligned(256)));
u8 idbuf[512] __attribute__((aligned(16)));

u8 ahci_pci_bus;
u8 ahci_pci_dev;
u8 ahci_pci_func;

static u8 slot_state[AHCI_SLOTS];	/* 0 free, 1 busy, 2 done, 3 error */
volatile u32 ahci_irq_count;

static u64 ahci_flags_save(void)
{
	u64 flags;

	__asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
	return flags;
}

static void ahci_flags_restore(u64 flags)
{
	__asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory");
}

u32 r32(u32 off)
{
	return abar[off / 4];
}

void w32(u32 off, u32 val)
{
	abar[off / 4] = val;
}

void delay_loops(u32 n)
{
	volatile u32 i;

	for (i = 0; i < n; i++)
		__asm__ volatile("pause");
}

u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	outl(val, PCI_CONFIG_DATA);
}

u64 find_ahci(u8 *bus_out, u8 *dev_out, u8 *func_out)
{
	unsigned int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev, (u8)func, 0);
				u32 cls;
				u32 bar5;

				if (id == 0 || id == 0xffffffff)
					continue;

				cls = pci_read32((u8)bus, (u8)dev, (u8)func, 0x08) >> 8;
				if (cls != AHCI_CLASS)
					continue;

				bar5 = pci_read32((u8)bus, (u8)dev, (u8)func, 0x24);
				printk("ahci: pci %x:%x.%x class %x bar5 %x\n",
				       bus, dev, func, cls, bar5);
				if (bar5 & 0x1) {
					printk("ahci: bar5 is not an mmio bar\n");
					continue;
				}

				*bus_out = (u8)bus;
				*dev_out = (u8)dev;
				*func_out = (u8)func;
				return (u64)(bar5 & ~0xfUL);
			}
		}
	}

	return 0;
}

int wait_idle(u32 bit, int set)
{
	u32 i;

	for (i = 0; i < 200000; i++) {
		u32 v = r32(port_base + PX_CMD);

		if (set ? (v & bit) : !(v & bit))
			return 0;
		delay_loops(10);
	}

	return -1;
}

static int slot_alloc(void)
{
	u64 flags = ahci_flags_save();
	int slot;

	for (slot = 0; slot < AHCI_SLOTS; slot++) {
		if (slot_state[slot] == 0) {
			slot_state[slot] = 1;
			ahci_flags_restore(flags);
			return slot;
		}
	}
	ahci_flags_restore(flags);
	return -1;
}

static void slot_free(int slot)
{
	u64 flags = ahci_flags_save();

	slot_state[slot] = 0;
	ahci_flags_restore(flags);
}

static int ahci_complete_slot(int slot)
{
	u64 flags = ahci_flags_save();
	u32 is = r32(port_base + PX_IS);
	u32 ci = r32(port_base + PX_CI);
	int ret = 0;

	if (is) {
		w32(port_base + PX_IS, is);
		if (is & PX_IS_TFES) {
			printk("ahci: task file error, TFD %x SERR %x\n",
			       r32(port_base + PX_TFD), r32(port_base + PX_SERR));
			if (slot_state[slot] == 1)
				slot_state[slot] = 3;
		}
	}
	if (slot_state[slot] == 1 && !(ci & (1u << slot)))
		slot_state[slot] = 2;
	if (slot_state[slot] == 3)
		ret = -1;
	ahci_flags_restore(flags);
	return ret;
}

void ahci_irq(void)
{
	u32 is = r32(port_base + PX_IS);
	u32 ci;
	int slot;

	if (!is)
		return;
	w32(port_base + PX_IS, is);
	ci = r32(port_base + PX_CI);
	ahci_irq_count++;
	for (slot = 0; slot < AHCI_SLOTS; slot++) {
		if (slot_state[slot] == 1 && !(ci & (1u << slot)))
			slot_state[slot] = (is & PX_IS_TFES) ? 3 : 2;
	}
}

static void ahci_irq_setup(void)
{
	u8 cap;
	u32 ctrl;
	u32 addr_lo;
	u32 addr_hi = 0;
	u32 data;
	u32 id;
	u32 spins;
	int guard = 0;

	lapic_init();
	lapic_register_vector(AHCI_IRQ_VECTOR, ahci_irq);

	cap = (u8)(pci_read32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func,
			      0x34) & 0xfc);
	while (cap && guard++ < 48) {
		id = pci_read32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func, cap);
		if ((id & 0xff) == 0x05)
			break;
		cap = (u8)((id >> 8) & 0xfc);
	}
	if (!cap) {
		printk("ahci: no MSI capability, staying polled\n");
		return;
	}

	ctrl = pci_read32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func, cap);
	{
		u32 dword = ctrl;
		u32 control = (dword >> 16) & 0xffff;

		addr_lo = cap + 4;
		if (control & (1u << 7)) {
			addr_hi = addr_lo + 4;
			data = addr_lo + 8;
		} else {
			data = addr_lo + 4;
		}
		pci_write32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func,
			    addr_lo, LAPIC_APIC_BASE);
		if (addr_hi)
			pci_write32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func,
				    addr_hi, 0);
		pci_write32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func,
			    data, AHCI_IRQ_VECTOR);
		pci_write32(ahci_pci_bus, ahci_pci_dev, ahci_pci_func, cap,
			    (dword & 0xffff) | ((control | 1u) << 16));
	}

	w32(HBA_GHC, r32(HBA_GHC) | (1u << 1));
	w32(port_base + PX_IS, 0xffffffff);
	w32(port_base + PX_IE, PX_IS_DHRS | PX_IS_DSS | PX_IS_TFES);
	printk("ahci: MSI vector 0x%x enabled, %d slots\n",
	       AHCI_IRQ_VECTOR, AHCI_SLOTS);
	spins = 1000;
	while (spins--)
		__asm__ volatile("pause");
}

static int ahci_submit(u64 lba, u32 count, void *buf, int is_write, int flush,
		       int *slot_out)
{
	int slot = slot_alloc();
	u8 *ch;
	u8 *tab;
	u8 *f;
	u8 *prd;
	u64 ctba;
	u64 dba;
	u32 cfl = flush ? 5 : 5;
	u32 prdtl = flush ? 0 : 1;

	if (slot < 0) {
		printk("ahci: no free command slot\n");
		return -1;
	}
	ch = clb + slot * 32;
	tab = ahci_cts[slot];
	memset(ch, 0, 32);
	memset(tab, 0, 1024);

	((u32 *)ch)[0] = cfl | (1 << 7) |
			 (!flush && is_write ? (1 << 6) : 0) |
			 (prdtl << 16);
	((u32 *)ch)[1] = 0;
	ctba = (u64)(uintptr_t)tab;
	((u32 *)ch)[2] = (u32)ctba;
	((u32 *)ch)[3] = (u32)(ctba >> 32);

	f = tab;
	f[0] = 0x27;
	f[1] = 0x80;
	f[2] = flush ? ATA_FLUSH_CACHE_EXT :
	       (is_write ? ATA_WRITE_DMA_EXT : ATA_READ_DMA_EXT);
	f[3] = 0;
	f[4] = (u8)(lba & 0xff);
	f[5] = (u8)((lba >> 8) & 0xff);
	f[6] = (u8)((lba >> 16) & 0xff);
	f[7] = 0x40;
	f[8] = (u8)((lba >> 24) & 0xff);
	f[9] = (u8)((lba >> 32) & 0xff);
	f[10] = (u8)((lba >> 40) & 0xff);
	f[11] = 0;
	f[12] = flush ? 0 : (u8)(count & 0xff);
	f[13] = flush ? 0 : (u8)(count >> 8);

	if (!flush) {
		prd = tab + 0x80;
		dba = (u64)(uintptr_t)buf;
		((u32 *)prd)[0] = (u32)dba;
		((u32 *)prd)[1] = (u32)(dba >> 32);
		((u32 *)prd)[2] = 0;
		((u32 *)prd)[3] = (count * BLOCK_SECTOR_SIZE - 1) | (1u << 31);
	}

	__asm__ volatile("mfence" ::: "memory");
	w32(port_base + PX_CI, r32(port_base + PX_CI) | (1u << slot));
	*slot_out = slot;
	return 0;
}

static int ahci_wait_slot(int slot, int flush)
{
	struct task *task_first(void);
	u32 i;
	int ret = 0;
	int early = !task_first();
	u64 saved = ahci_flags_save();

	/* Before sched_init the boot path runs with IF clear; open it briefly
	 * so the MSI completion path is exercised instead of only polling. */
	if (early)
		__asm__ volatile("sti" ::: "memory");

	for (i = 0; i < AHCI_SLOT_TIMEOUT; i++) {
		u64 flags = ahci_flags_save();
		u8 state = slot_state[slot];

		ahci_flags_restore(flags);
		if (state >= 2) {
			static int reported;

			if (!reported && ahci_irq_count) {
				reported = 1;
				printk("ahci: MSI completions %u\n",
				       ahci_irq_count);
			}
			if (state == 3)
				ret = -1;
			slot_free(slot);
			goto out;
		}
		if (!(r32(port_base + PX_CI) & (1u << slot)))
			ret = ahci_complete_slot(slot);
		if (ret < 0) {
			slot_free(slot);
			goto out;
		}
		delay_loops(10);
	}

	printk("ahci: %s timed out, IS %x TFD %x\n",
	       flush ? "flush" : "command", r32(port_base + PX_IS),
	       r32(port_base + PX_TFD));
	w32(port_base + PX_CI, r32(port_base + PX_CI) & ~(1u << slot));
	slot_free(slot);
	ret = -1;
out:
	if (early)
		__asm__ volatile("cli" ::: "memory");
	ahci_flags_restore(saved);
	return ret;
}

int ahci_command(u64 lba, u32 count, void *buf, int is_write)
{
	int slot;
	int ret;

	ret = ahci_submit(lba, count, buf, is_write, 0, &slot);
	if (ret < 0)
		return ret;
	return ahci_wait_slot(slot, 0);
}

int ahci_flush(void)
{
	int slot;
	int ret;

	ret = ahci_submit(0, 0, 0, 0, 1, &slot);
	if (ret < 0)
		return ret;
	return ahci_wait_slot(slot, 1);
}
