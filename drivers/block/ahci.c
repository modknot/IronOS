/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/block.h>
#include <kernel/nvme.h>
#include <kernel/usb.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ahci-priv.h"

static int ready;
static int primary_dev;
static u64 disk_sectors;

static u8 probe_buf[512] __attribute__((aligned(16)));
static u8 ext2_probe_buf[1024] __attribute__((aligned(16)));

static int port_setup(u32 p)
{
	port_num = p;
	port_base = PORT_BASE(p);

	{
		u32 cmd = r32(port_base + PX_CMD);

		cmd &= ~1u;
		w32(port_base + PX_CMD, cmd);
		if (wait_idle(0x8000, 0) < 0) {
			printk("ahci: port %u did not stop\n", p);
			return -1;
		}
	}

	w32(port_base + PX_CLB, (u32)(uintptr_t)clb);
	w32(port_base + PX_CLBU, (u32)((u64)(uintptr_t)clb >> 32));
	w32(port_base + PX_FB, (u32)(uintptr_t)fis);
	w32(port_base + PX_FBU, (u32)((u64)(uintptr_t)fis >> 32));
	w32(port_base + PX_IS, 0xffffffff);
	w32(port_base + PX_SERR, 0xffffffff);
	w32(port_base + PX_IE, 0);

	{
		u32 cmd = r32(port_base + PX_CMD);

		w32(port_base + PX_CMD, cmd | 1 | (1u << 4));
	}

	memset(fis, 0, sizeof(fis));
	memset(clb, 0, sizeof(clb));

	/* Give the device a moment to become ready. */
	delay_loops(200000);

	return 0;
}

static int looks_like_fat32(const u8 *b)
{
	if (b[510] != 0x55 || b[511] != 0xaa)
		return 0;
	if (*(const u16 *)(b + 22) != 0)
		return 0;
	if (*(const u32 *)(b + 36) == 0 || b[13] == 0)
		return 0;
	if (*(const u32 *)(b + 44) < 2)
		return 0;
	return 1;
}

static int looks_like_ext2_disk(const u8 *b)
{
	int i;

	if (b[510] != 0x55 || b[511] != 0xaa)
		return 0;

	for (i = 0; i < 4; i++) {
		const u8 *entry = b + 0x1be + i * 16;
		u32 start;
		u32 sectors;

		if (entry[4] != 0x83)
			continue;
		start = *(const u32 *)(entry + 8);
		sectors = *(const u32 *)(entry + 12);
		if (!start || sectors <= 3)
			continue;
		if (ahci_command((u64)start + 2, 2, ext2_probe_buf, 0) == 0 &&
		    *(const u16 *)(ext2_probe_buf + 56) == 0xef53)
			return 1;
	}

	return 0;
}

int block_init(void)
{
	u8 bus = 0, dev = 0, func = 0;
	u64 bar;
	u32 pi;
	u32 p;
	u32 i;
	u32 sig;
	u32 det;
	u16 *id = (u16 *)idbuf;
	u32 first_ata = 0xffffffff;
	u32 first_ext2 = 0xffffffff;
	u32 chosen = 0xffffffff;

	primary_dev = BLOCK_DEV_AHCI;
	bar = find_ahci(&bus, &dev, &func);
	if (!bar) {
		printk("ahci: controller not found\n");
		if (nvme_ready()) {
			primary_dev = BLOCK_DEV_NVME;
			printk("block: using NVMe as primary disk\n");
			return 0;
		}
		return -1;
	}

	if (kernel_map_mmio(bar, 0x2000) != 0) {
		printk("ahci: bar %llx has no mapping window\n",
		       (unsigned long long)bar);
		return -1;
	}

	abar = (volatile u32 *)(uintptr_t)bar;
	ahci_pci_bus = bus;
	ahci_pci_dev = dev;
	ahci_pci_func = func;

	{
		u32 cmd = pci_read32(bus, dev, func, 0x04);

		pci_write32(bus, dev, func, 0x04, cmd | 0x6);
	}

	/* Enable AHCI mode and reset the HBA. */
	w32(HBA_GHC, r32(HBA_GHC) | (1u << 31));
	w32(HBA_GHC, r32(HBA_GHC) | 1);
	for (i = 0; i < 100000; i++) {
		if (!(r32(HBA_GHC) & 1))
			break;
		delay_loops(100);
	}

	pi = r32(HBA_PI);
	printk("ahci: pi %x cap %x\n", pi, r32(HBA_CAP));

	/*
	 * Prefer a port whose disk carries a FAT32 volume so the boot
	 * medium (a plain FAT EFI partition) is skipped.
	 */
	for (p = 0; p < 32; p++) {
		u32 base;
		u32 tries;

		if (!(pi & (1u << p)))
			continue;

		base = PORT_BASE(p);
		printk("ahci: port %u ssts %x sig %x cmd %x\n", p,
		       r32(base + PX_SSTS), r32(base + PX_SIG),
		       r32(base + PX_CMD));

		/* A device needs a moment to report presence after a reset. */
		det = 0;
		for (tries = 0; tries < 2000; tries++) {
			det = r32(base + PX_SSTS) & 0xf;
			if (det == 3)
				break;
			delay_loops(100);
		}

		if (det != 3)
			continue;

		/* PxSIG reads as all ones until the port is running. */
		if (port_setup(p) < 0)
			continue;

		sig = r32(base + PX_SIG);
		if (sig != 0x00000101)
			continue;

		if (first_ata == 0xffffffff)
			first_ata = p;

		{
			int rc = ahci_command(0, 1, probe_buf, 0);

			printk("ahci: port %u cmd %x probe %d sig %x prdbc %x is %x tfd %x b510 %x f16 %x f32 %x\n",
			       p, r32(port_base + PX_CMD), rc, sig,
			       ((u32 *)clb)[1], r32(base + PX_IS),
			       r32(base + PX_TFD), probe_buf[510],
			       *(u16 *)(probe_buf + 22), *(u32 *)(probe_buf + 36));
			if (rc == 0 && looks_like_fat32(probe_buf)) {
				chosen = p;
				break;
			}
			if (rc == 0 && first_ext2 == 0xffffffff &&
			    looks_like_ext2_disk(probe_buf))
				first_ext2 = p;
		}
	}

	if (chosen == 0xffffffff && first_ext2 != 0xffffffff) {
		if (port_setup(first_ext2) == 0)
			chosen = first_ext2;
	}

	if (chosen == 0xffffffff && first_ata != 0xffffffff) {
		if (port_setup(first_ata) == 0)
			chosen = first_ata;
	}

	if (chosen == 0xffffffff) {
		printk("ahci: no ata disk on any port\n");
		if (nvme_ready()) {
			primary_dev = BLOCK_DEV_NVME;
			printk("block: using NVMe as primary disk\n");
			return 0;
		}
		return -1;
	}

	port_num = chosen;
	port_base = PORT_BASE(port_num);
	printk("ahci: disk on port %u\n", port_num);
	ahci_irq_setup();

	/* IDENTIFY DEVICE through slot 0 (the IRQ poll path is active). */
	{
		u8 *ch = clb;
		u8 *f = ahci_cts[0];

		memset(ch, 0, 32);
		memset(ahci_cts[0], 0, 1024);
		((u32 *)ch)[0] = 5 | (1 << 7) | (1u << 16);
		((u32 *)ch)[1] = 0;
		{
			u64 ctba = (u64)(uintptr_t)ahci_cts[0];

			((u32 *)ch)[2] = (u32)ctba;
			((u32 *)ch)[3] = (u32)(ctba >> 32);
		}
		f[0] = 0x27;
		f[1] = 0x80;
		f[2] = ATA_IDENTIFY;
		f[3] = 0;
		f[4] = 0;
		f[5] = 1;
		f[6] = 0;
		f[7] = 0;
		f[8] = 0;
		f[9] = 0;
		f[10] = 0x40;
		f[11] = 0;
		f[12] = 0;
		f[13] = 0;
		f[14] = 0;
		f[15] = 0;
		((u32 *)ahci_cts[0])[0x80 / 4 + 0] = (u32)(uintptr_t)idbuf;
		((u32 *)ahci_cts[0])[0x80 / 4 + 1] = 0;
		((u32 *)ahci_cts[0])[0x80 / 4 + 2] = 0;
		((u32 *)ahci_cts[0])[0x80 / 4 + 3] = (512 - 1) | (1u << 31);

		w32(port_base + PX_CI, 1);
		for (i = 0; i < 200000; i++) {
			if (!(r32(port_base + PX_CI) & 1))
				break;
			delay_loops(10);
		}

		{
			u32 is = r32(port_base + PX_IS);

			w32(port_base + PX_IS, is);
			if (is & (1 << 30))
				printk("ahci: identify failed, TFD %x\n",
				       r32(port_base + PX_TFD));
		}
	}

	disk_sectors = (u64)id[60] | ((u64)id[61] << 16);
	if (!disk_sectors)
		disk_sectors = (u64)id[100] | ((u64)id[101] << 16) |
			       ((u64)id[102] << 32) | ((u64)id[103] << 48);

	ready = 1;
	printk("ahci: disk %llu sectors (%llu MiB)\n",
	       (unsigned long long)disk_sectors,
	       (unsigned long long)(disk_sectors >> 11));

	return 0;
}

int block_ready(void)
{
	if (primary_dev == BLOCK_DEV_NVME)
		return nvme_ready();
	return ready;
}

u64 block_sectors(void)
{
	if (primary_dev == BLOCK_DEV_NVME)
		return nvme_sectors();
	return disk_sectors;
}

int block_read(u64 lba, u32 count, void *buf)
{
	if (primary_dev == BLOCK_DEV_NVME)
		return nvme_read(lba, count, buf);
	if (!ready || !count)
		return -1;
	if (lba + count > disk_sectors)
		return -1;
	return ahci_command(lba, count, buf, 0);
}

int block_write(u64 lba, u32 count, const void *buf)
{
	if (primary_dev == BLOCK_DEV_NVME)
		return nvme_write(lba, count, buf);
	if (!ready || !count)
		return -1;
	if (lba + count > disk_sectors)
		return -1;
	return ahci_command(lba, count, (void *)buf, 1);
}

int block_flush(void)
{
	if (primary_dev == BLOCK_DEV_NVME)
		return nvme_flush();
	if (!ready)
		return -1;
	return ahci_flush();
}

int block_dev_ready(int dev)
{
	if (dev == BLOCK_DEV_USB)
		return xhci_msc_ready();
	if (dev == BLOCK_DEV_NVME)
		return nvme_ready();
	return block_ready();
}

u64 block_dev_sectors(int dev)
{
	if (dev == BLOCK_DEV_USB)
		return xhci_msc_sectors();
	if (dev == BLOCK_DEV_NVME)
		return nvme_sectors();
	return block_sectors();
}

int block_dev_read(int dev, u64 lba, u32 count, void *buf)
{
	if (dev == BLOCK_DEV_USB)
		return xhci_msc_read(lba, count, buf);
	if (dev == BLOCK_DEV_NVME)
		return nvme_read(lba, count, buf);
	return block_read(lba, count, buf);
}

int block_dev_write(int dev, u64 lba, u32 count, const void *buf)
{
	if (dev == BLOCK_DEV_USB)
		return xhci_msc_write(lba, count, buf);
	if (dev == BLOCK_DEV_NVME)
		return nvme_write(lba, count, buf);
	return block_write(lba, count, buf);
}