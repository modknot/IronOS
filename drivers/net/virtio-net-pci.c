/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/types.h>

#include "virtio-net.h"

static u8 pci_bus;
static u8 pci_dev;
static u8 pci_func;

static u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, 0xcf8);
	return inl(0xcfc);
}

static void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, 0xcf8);
	outl(val, 0xcfc);
}

int virtio_net_pci_probe(void)
{
	unsigned int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev,
						    (u8)func, 0);
				u32 devid;
				u32 bar0;

				if (id == 0 || id == 0xffffffff)
					continue;

				devid = id >> 16;
				if ((id & 0xffff) != VIRTIO_PCI_VENDOR)
					continue;
				if (devid != VIRTIO_NET_DEVICE &&
				    devid != VIRTIO_NET_DEVICE_MODERN)
					continue;

				bar0 = pci_read32((u8)bus, (u8)dev, (u8)func, 0x10);
				if (!(bar0 & 0x1)) {
					/* Prefer a port-mapped legacy window. */
					continue;
				}

				pci_bus = (u8)bus;
				pci_dev = (u8)dev;
				pci_func = (u8)func;
				virtio_io_base = (u16)(bar0 & ~0x3UL);
				return 0;
			}
		}
	}

	return -1;
}

void virtio_net_pci_enable(void)
{
	u32 cmd = pci_read32(pci_bus, pci_dev, pci_func, 0x04);

	cmd |= 0x7;		/* I/O space, memory space, bus master */
	cmd |= (1u << 10);	/* disable INTx, the driver polls */
	pci_write32(pci_bus, pci_dev, pci_func, 0x04, cmd);
}

void virtio_net_read_mac(u8 mac[6])
{
	int i;

	/* Device config starts right after the legacy register window. */
	for (i = 0; i < 6; i++)
		mac[i] = inb(virtio_io_base + 0x14 + (u16)i);
}
