/* SPDX-License-Identifier: GPL-2.0 */
/*
 * MSI-X instead of polling: one vector (0x40) to the local APIC, handler
 * clears IMAN.PCD and drains the event ring. The PIT still comes in over
 * the legacy PIC, so LINT0 stays in ExtINT mode. Enabling the APIC adds
 * MSI delivery; it replaces nothing.
 */

#include <asm/io.h>
#include <kernel/printk.h>
#include <kernel/types.h>
#include "xhci.h"

#define PCI_CONFIG_ADDR 0xcf8
#define PCI_CONFIG_DATA 0xcfc
#define PCI_CAP_PTR     0x34
#define PCI_CAP_MSIX    0x11

#define LAPIC_PHYS 0xfee00000UL
#define LAPIC_SVR  0xf0
#define LAPIC_TPR  0x80
#define LAPIC_LVT0 0x350
#define LAPIC_LVT1 0x360

#define XHCI_MSI_VECTOR 0x40

#define IMAN_IP (1u << 0)
#define IMAN_IE (1u << 1)

struct msix_entry {
	u32 addr_low;
	u32 addr_high;
	u32 data;
	u32 control;
};

static volatile u32 *lapic = (volatile u32 *)(uintptr_t)LAPIC_PHYS;

static u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

static void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	outl(val, PCI_CONFIG_DATA);
}

static u64 rdmsr(u32 msr)
{
	u32 lo, hi;

	__asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));

	return ((u64)hi << 32) | lo;
}

static void wrmsr(u32 msr, u64 val)
{
	u32 lo = (u32)val;
	u32 hi = (u32)(val >> 32);

	__asm__ volatile("wrmsr" : : "a"(lo), "d"(hi), "c"(msr));
}

static void apic_enable(void)
{
	/* APIC base 0xfee00000, global enable bit 11. */
	wrmsr(0x1b, 0xfee00000UL | (1u << 11));

	lapic[LAPIC_SVR / 4] = 0x1ff;	/* APIC enable, spurious vector 0xff */
	lapic[LAPIC_TPR / 4] = 0;	/* accept all priorities */
	lapic[LAPIC_LVT0 / 4] = 0x700;	/* ExtINT, unmasked: keep the PIC */
	lapic[LAPIC_LVT1 / 4] = 0x400;	/* NMI */
}

void xhci_irq_setup(void)
{
	u8 cap;
	u32 ctrl;
	u32 tbl;
	u32 nvec;
	u32 id;
	int guard = 0;
	volatile struct msix_entry *ent;

	if (!mmio || !rt_base)
		return;

	apic_enable();

	cap = (u8)(pci_read32(xhci_bus, xhci_dev, xhci_func, PCI_CAP_PTR) & 0xfc);
	while (cap && guard++ < 48) {
		id = pci_read32(xhci_bus, xhci_dev, xhci_func, cap);
		if ((id & 0xff) == PCI_CAP_MSIX)
			break;
		cap = (u8)((id >> 8) & 0xfc);
	}

	if (!cap) {
		printk("xhci: no MSI-X capability, staying polled\n");
		return;
	}

	ctrl = pci_read32(xhci_bus, xhci_dev, xhci_func, cap);
	tbl = pci_read32(xhci_bus, xhci_dev, xhci_func, cap + 4);
	nvec = ((ctrl >> 16) & 0x7ff) + 1;

	if ((tbl & 7) != 0) {
		printk("xhci: MSI-X table in BAR%u, not supported\n", tbl & 7);
		return;
	}

	ent = (volatile struct msix_entry *)((u8 *)mmio + (tbl & ~7UL));
	ent[0].control = 1;		/* mask while we reprogram */
	ent[0].addr_low = LAPIC_PHYS;
	ent[0].addr_high = 0;
	ent[0].data = XHCI_MSI_VECTOR;
	ent[0].control = 0;		/* unmask */

	/* Interrupter 0: no moderation, interrupt enable. */
	mmio_write(rt_base + 0x20 + 0x04, 0);
	mmio_write(rt_base + 0x20 + 0x00, IMAN_IE);

	/* Controller-wide interrupt enable in USBCMD. */
	mmio_write(op_base + 0x00, mmio_read(op_base + 0x00) | (1u << 2));

	/* Enable MSI-X, clear the function mask. */
	pci_write32(xhci_bus, xhci_dev, xhci_func, cap,
		    (ctrl & ~(1u << 14)) | (1u << 15));

	printk("xhci: MSI-X enabled (%u vectors, table at 0x%x, vector 0x%x)\n",
	       (unsigned int)nvec, (unsigned int)(tbl & ~7UL),
	       (unsigned int)XHCI_MSI_VECTOR);
}

void xhci_irq(void)
{
	u32 iman = mmio_read(rt_base + 0x20 + 0x00);

	if (!(iman & IMAN_IP))
		return;

	/* Acknowledge: IP is write-one-to-clear. */
	mmio_write(rt_base + 0x20 + 0x00, iman | IMAN_IP);

	/* Drain the event ring; this also re-arms the HID endpoints. */
	xhci_poll();

	/* Keep interrupt enable asserted. */
	mmio_write(rt_base + 0x20 + 0x00, IMAN_IE);
}
