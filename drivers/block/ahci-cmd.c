/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ahci-priv.h"

volatile u32 *abar;
u32 port_num;
u32 port_base;
u8 clb[1024] __attribute__((aligned(1024)));
u8 fis[256] __attribute__((aligned(256)));
u8 ct[1024] __attribute__((aligned(1024)));
u8 idbuf[512] __attribute__((aligned(16)));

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

int ahci_command(u64 lba, u32 count, void *buf, int is_write)
{
	u8 *ch = clb;
	u8 *f = ct;
	u8 *prd = ct + 0x80;
	u64 ctba;
	u64 dba;
	u32 i;
	u32 is;

	memset(ch, 0, 32);
	memset(ct, 0, 1024);

	/* DW0: CFL = 5, prefetch, direction, PRDTL = 1. */
	((u32 *)ch)[0] = 5 | (1 << 7) | (is_write ? (1 << 6) : 0) |
			 (1u << 16);
	((u32 *)ch)[1] = 0;
	ctba = (u64)(uintptr_t)ct;
	((u32 *)ch)[2] = (u32)ctba;
	((u32 *)ch)[3] = (u32)(ctba >> 32);

	/*
	 * SATA H2D register FIS layout (SATA spec 10.6):
	 *   3 featurel, 4 lba0, 5 lba1, 6 lba2, 7 device,
	 *   8 lba3, 9 lba4, 10 lba5, 11 featureh, 12 countl, 13 counth.
	 */
	f[0] = 0x27;
	f[1] = 0x80;
	f[2] = is_write ? ATA_WRITE_DMA_EXT : ATA_READ_DMA_EXT;
	f[3] = 0;
	f[4] = (u8)(lba & 0xff);
	f[5] = (u8)((lba >> 8) & 0xff);
	f[6] = (u8)((lba >> 16) & 0xff);
	f[7] = 0x40;
	f[8] = (u8)((lba >> 24) & 0xff);
	f[9] = (u8)((lba >> 32) & 0xff);
	f[10] = (u8)((lba >> 40) & 0xff);
	f[11] = 0;
	f[12] = (u8)(count & 0xff);
	f[13] = (u8)(count >> 8);
	f[14] = 0;
	f[15] = 0;

	dba = (u64)(uintptr_t)buf;
	((u32 *)prd)[0] = (u32)dba;
	((u32 *)prd)[1] = (u32)(dba >> 32);
	((u32 *)prd)[2] = 0;
	((u32 *)prd)[3] = (count * BLOCK_SECTOR_SIZE - 1) | (1u << 31);

	__asm__ volatile("mfence" ::: "memory");
	w32(port_base + PX_CI, 1);

	for (i = 0; i < 400000; i++) {
		if (!(r32(port_base + PX_CI) & 1))
			break;
		delay_loops(10);
	}

	if (r32(port_base + PX_CI) & 1) {
		printk("ahci: command timed out, IS %x TFD %x\n",
		       r32(port_base + PX_IS), r32(port_base + PX_TFD));
		return -1;
	}

	is = r32(port_base + PX_IS);
	w32(port_base + PX_IS, is);

	if (is & (1 << 30)) {
		printk("ahci: task file error, TFD %x SERR %x\n",
		       r32(port_base + PX_TFD), r32(port_base + PX_SERR));
		return -1;
	}

	return 0;
}

int ahci_flush(void)
{
	u8 *ch = clb;
	u8 *f = ct;
	u64 ctba;
	u32 i;
	u32 is;

	memset(ch, 0, 32);
	memset(ct, 0, 1024);

	/* CFL = 5, prefetch, no data transfer. */
	((u32 *)ch)[0] = 5 | (1 << 7);
	((u32 *)ch)[1] = 0;
	ctba = (u64)(uintptr_t)ct;
	((u32 *)ch)[2] = (u32)ctba;
	((u32 *)ch)[3] = (u32)(ctba >> 32);

	f[0] = 0x27;
	f[1] = 0x80;
	f[2] = ATA_FLUSH_CACHE_EXT;
	f[7] = 0x40;
	f[15] = 0;

	__asm__ volatile("mfence" ::: "memory");
	w32(port_base + PX_CI, 1);

	for (i = 0; i < 400000; i++) {
		if (!(r32(port_base + PX_CI) & 1))
			break;
		delay_loops(10);
	}

	if (r32(port_base + PX_CI) & 1) {
		printk("ahci: flush timed out, IS %x TFD %x\n",
		       r32(port_base + PX_IS), r32(port_base + PX_TFD));
		return -1;
	}

	is = r32(port_base + PX_IS);
	w32(port_base + PX_IS, is);

	if (is & (1 << 30)) {
		printk("ahci: flush error, TFD %x SERR %x\n",
		       r32(port_base + PX_TFD), r32(port_base + PX_SERR));
		return -1;
	}

	return 0;
}
