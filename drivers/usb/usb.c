/* SPDX-License-Identifier: GPL-2.0 */
/*
 * PCI scan for USB host controllers. Enough to pick one; the HID stack
 * lives on xHCI.
 */

#include <asm/io.h>
#include <kernel/printk.h>
#include <kernel/types.h>

#define PCI_CONFIG_ADDR 0xcf8
#define PCI_CONFIG_DATA 0xcfc

#define PCI_CLASS_XHCI 0x0c0330
#define PCI_CLASS_EHCI 0x0c0320
#define PCI_CLASS_UHCI 0x0c0300

static u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

void usb_probe(void)
{
	unsigned int bus, dev, func;
	unsigned int found = 0;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev, (u8)func, 0);
				u32 cls;
				const char *name;

				if (id == 0 || id == 0xffffffff)
					continue;

				cls = pci_read32((u8)bus, (u8)dev, (u8)func, 0x08) >> 8;

				if (cls == PCI_CLASS_XHCI)
					name = "xHCI";
				else if (cls == PCI_CLASS_EHCI)
					name = "EHCI";
				else if (cls == PCI_CLASS_UHCI)
					name = "UHCI";
				else
					continue;

				printk("usb: %s at %u:%u.%u (id %04x:%04x)\n",
				       name, bus, dev, func, id >> 16, id & 0xffff);
				found++;
			}
		}
	}

	if (!found)
		printk("usb: no host controller found\n");
}
