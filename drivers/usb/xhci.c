/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/types.h>
#include <kernel/usb.h>

#include "xhci.h"

struct trb cmd_ring[256] __attribute__((aligned(64)));
struct trb evt_ring[256] __attribute__((aligned(64)));
struct trb ep0_ring[256] __attribute__((aligned(64)));
struct trb ep1_ring[256] __attribute__((aligned(64)));
u64 dcbaa[64] __attribute__((aligned(64)));
u64 erst[2] __attribute__((aligned(64)));
u8 input_ctx[2048] __attribute__((aligned(64)));
u8 setup_buf[8] __attribute__((aligned(16)));
u8 hid_buf[8] __attribute__((aligned(64)));
u8 cfg_buf[256] __attribute__((aligned(16)));

volatile u32 *mmio;
u32 op_base;
u32 db_base;
u32 rt_base;
u32 max_slots;
u32 max_ports;
u32 slot_id;
u8 port_speed;
u8 hid_ep_addr;
u16 hid_ep_mps;
u8 hid_ep_interval;
u8 hid_iface;
u32 ep0_idx;
u32 ep1_idx;
int ep1_busy;
int keyboard_ready;

static u8 port_was_connected[256];
u8 xhci_bus;
u8 xhci_dev;
u8 xhci_func;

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

static u64 find_xhci(void)
{
	unsigned int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev, (u8)func, 0);
				u32 cls;
				u32 bar0;
				u64 base;

				if (id == 0 || id == 0xffffffff)
					continue;

				cls = pci_read32((u8)bus, (u8)dev, (u8)func, 0x08) >> 8;
				if (cls != XHCI_CLASS)
					continue;

				bar0 = pci_read32((u8)bus, (u8)dev, (u8)func, 0x10);
				base = (u64)(bar0 & ~0xfUL);
				if (bar0 & 0x4) {
					u32 bar1 = pci_read32((u8)bus, (u8)dev, (u8)func, 0x14);

					base |= ((u64)bar1 << 32);
				}

				xhci_bus = (u8)bus;
				xhci_dev = (u8)dev;
				xhci_func = (u8)func;
				return base;
			}
		}
	}

	return 0;
}

int xhci_control_xfer(u8 slot, u8 req_type, u8 req, u16 value, u16 index,
			void *buf, u16 len)
{
	struct trb *t;
	struct trb ev;
	u32 code;
	int in = req_type & 0x80;

	setup_buf[0] = req_type;
	setup_buf[1] = req;
	setup_buf[2] = (u8)(value & 0xff);
	setup_buf[3] = (u8)(value >> 8);
	setup_buf[4] = (u8)(index & 0xff);
	setup_buf[5] = (u8)(index >> 8);
	setup_buf[6] = (u8)(len & 0xff);
	setup_buf[7] = (u8)(len >> 8);

	t = &ep0_ring[ep0_idx];
	t->param = (u64)setup_buf[0] | ((u64)setup_buf[1] << 8) |
		   ((u64)setup_buf[2] << 16) | ((u64)setup_buf[3] << 24) |
		   ((u64)setup_buf[4] << 32) | ((u64)setup_buf[5] << 40) |
		   ((u64)setup_buf[6] << 48) | ((u64)setup_buf[7] << 56);
	t->status = 8;
	/*
	 * QEMU refuses control transfers whose Setup TRB lacks the IDT bit,
	 * and still takes the packed setup bytes from the parameter field.
	 */
	t->control = (TRB_SETUP << 10) | (1 << 6) | 1;
	ep0_idx = (ep0_idx + 1) % 256;

	if (len) {
		t = &ep0_ring[ep0_idx];
		t->param = (u64)(uintptr_t)buf;
		t->status = len;
		t->control = (TRB_DATA << 10) | (in ? (1 << 16) : 0) | 1;
		ep0_idx = (ep0_idx + 1) % 256;
	}

	t = &ep0_ring[ep0_idx];
	t->param = 0;
	t->status = 0;
	t->control = (TRB_STATUS << 10) | (1 << 5) | (in ? 0 : (1 << 16)) | 1;
	ep0_idx = (ep0_idx + 1) % 256;

	__asm__ volatile("mfence" ::: "memory");
	mmio_write(db_base + slot * 4, 1);

	if (wait_event(TRB_TRANSFER_EVENT, &ev) < 0) {
		printk("xhci: control transfer timed out\n");
		return -1;
	}

	code = (ev.status >> 24) & 0xff;
	if (code != 1 && code != 13) {
		printk("xhci: control transfer failed, code %u\n", code);
		return -1;
	}

	return 0;
}

static int get_descriptor(u8 slot, u8 type, u8 index, void *buf, u16 len)
{
	return xhci_control_xfer(slot, 0x80, 6, ((u16)type << 8) | index, 0, buf, len);
}

static void build_address_input(u32 port, u8 speed, u16 maxp)
{
	u32 *icc = (u32 *)input_ctx;
	u32 *slot;
	u32 *ep0;

	for (u32 i = 0; i < 2048 / 4; i++)
		((u32 *)input_ctx)[i] = 0;

	icc[1] = (1 << 0) | (1 << 1);

	slot = (u32 *)(input_ctx + 32);
	slot[0] = ((u32)speed << 20) | (1 << 27);
	slot[1] = (port << 16);

	ep0 = (u32 *)(input_ctx + 64);
	ep0[0] = (4 << 3);
	ep0[1] = ((u32)maxp << 16);
	ep0[2] = (u32)(uintptr_t)ep0_ring | 1;
	ep0[3] = (u32)((u64)(uintptr_t)ep0_ring >> 32);
	ep0[4] = 0;
}

static void parse_config(u16 total)
{
	u8 *p = cfg_buf;
	u8 *end = cfg_buf + total;

	while (p + 2 < end && p[0] >= 2) {
		u8 dlen = p[0];
		u8 dtype = p[1];

		if (dtype == 4 && dlen >= 9) {
			hid_iface = p[2];
			hid_ep_addr = 0;
		} else if (dtype == 5 && dlen >= 7) {
			u8 addr = p[2];
			u8 attr = p[3];
			u16 mps = (u16)(p[4] | (p[5] << 8));
			u8 interval = p[6];

			if ((addr & 0x80) && (attr & 3) == 3 && !hid_ep_addr) {
				hid_ep_addr = addr;
				hid_ep_mps = mps;
				hid_ep_interval = interval;
			}
		}

		p += dlen;
	}
}

static void configure_ep1(void)
{
	u32 *icc = (u32 *)input_ctx;
	u32 *slot;
	u32 *ep;

	for (u32 i = 0; i < 2048 / 4; i++)
		((u32 *)input_ctx)[i] = 0;

	/*
	 * QEMU's Configure Endpoint walks context indices 2..31 and reads the
	 * endpoint context at 32 + 32*i, so index 3 maps to offset 128.  The
	 * doorbell for EP1 IN is 3, which matches both the enable slot used
	 * here and the endpoint lookup QEMU performs on interrupt wakeups.
	 */
	icc[1] = (1 << 0) | (1 << 3);

	slot = (u32 *)(input_ctx + 32);
	slot[0] = ((u32)port_speed << 20) | (2 << 27);
	slot[1] = 0;

	ep = (u32 *)(input_ctx + 128);
	ep[0] = ((u32)hid_ep_interval << 16);
	/* Endpoint type 7 = interrupt IN; max packet size in the upper half. */
	ep[1] = (7 << 3) | ((u32)hid_ep_mps << 16);
	ep[2] = (u32)(uintptr_t)ep1_ring | 1;
	ep[3] = (u32)((u64)(uintptr_t)ep1_ring >> 32);
	ep[4] = 0;

	xhci_command((u64)(uintptr_t)input_ctx, TRB_CONFIGURE_EP, (u8)slot_id, 0);
}

int xhci_keyboard_ready(void)
{
	return keyboard_ready;
}

int xhci_init(void)
{
	u64 bar;
	u8 caplen;
	u32 hcs1;
	u32 i, p;
	u32 port = 0;
	u8 dev_desc[18];
	u16 maxp;
	u16 total;
	u32 conn_port[8];
	u8 conn_speed[8];
	u32 nconn = 0;

	bar = find_xhci();
	if (!bar) {
		printk("xhci: controller not found\n");
		return -1;
	}
	if (kernel_map_mmio(bar, 0x4000) != 0) {
		printk("xhci: bar 0x%llx has no mapping window\n",
		       (unsigned long long)bar);
		return -1;
	}

	mmio = (volatile u32 *)(uintptr_t)bar;
	caplen = (u8)(mmio_read(0) & 0xff);
	op_base = caplen;

	/* Memory space and bus master must be enabled before the rings work. */
	{
		u32 cmd = pci_read32(xhci_bus, xhci_dev, xhci_func, 0x04);

		cmd |= 0x6;
		pci_write32(xhci_bus, xhci_dev, xhci_func, 0x04, cmd);
		printk("xhci: pci command 0x%x\n", pci_read32(xhci_bus, xhci_dev, xhci_func, 0x04) & 0xffff);
	}

	hcs1 = mmio_read(0x04);
	max_slots = hcs1 & 0xff;
	max_ports = (hcs1 >> 24) & 0xff;

	db_base = mmio_read(0x14);
	rt_base = mmio_read(0x18);

	printk("xhci: mmio 0x%llx caplen %u slots %u ports %u\n",
	       (unsigned long long)bar, (unsigned int)caplen, max_slots, max_ports);

	/* Reset the controller. */
	mmio_write(op_base + 0x00, 2);
	for (i = 0; i < 10000; i++) {
		if (!(mmio_read(op_base + 0x00) & 2))
			break;
		delay_loops(100);
	}
	/* Clear HSE/EINT and any port change bits left by firmware. A set HSE
	 * keeps the controller halted and makes every later register write
	 * effectively a no-op. */
	mmio_write(op_base + 0x04, 0xffffffff);
	delay_loops(1000);
	for (i = 0; i < 10000; i++) {
		if (!(mmio_read(op_base + 0x04) & 1))
			break;
		delay_loops(100);
	}

	mmio_write(op_base + 0x38, max_slots);
	mmio_write64(op_base + 0x30, (u64)(uintptr_t)dcbaa);
	printk("xhci: dcbaap wrote %llx read %llx\n",
	       (unsigned long long)(u64)(uintptr_t)dcbaa,
	       (unsigned long long)mmio_read64(op_base + 0x30));

	mmio_write(op_base + 0x18, (u32)((u64)(uintptr_t)cmd_ring | 1));
	mmio_write(op_base + 0x1c, (u32)((u64)(uintptr_t)cmd_ring >> 32));
	printk("xhci: crcr wrote %llx read %llx\n",
	       (unsigned long long)((u64)(uintptr_t)cmd_ring | 1),
	       (unsigned long long)mmio_read64(op_base + 0x18));

	erst[0] = (u64)(uintptr_t)evt_ring;
	erst[1] = 256;
	mmio_write(rt_base + 0x20 + 0x08, 1);
	mmio_write64(rt_base + 0x20 + 0x10, (u64)(uintptr_t)erst);
	mmio_write64(rt_base + 0x20 + 0x18, (u64)(uintptr_t)evt_ring);

	mmio_write(op_base + 0x00, 1);
	delay_loops(10000);

	printk("xhci: rings cmd 0x%llx evt 0x%llx dcbaa 0x%llx\n",
	       (unsigned long long)(u64)(uintptr_t)cmd_ring,
	       (unsigned long long)(u64)(uintptr_t)evt_ring,
	       (unsigned long long)(u64)(uintptr_t)dcbaa);
	printk("xhci: input 0x%llx ep0 0x%llx ep1 0x%llx\n",
	       (unsigned long long)(u64)(uintptr_t)input_ctx,
	       (unsigned long long)(u64)(uintptr_t)ep0_ring,
	       (unsigned long long)(u64)(uintptr_t)ep1_ring);
	printk("xhci: portsc %x %x %x %x\n", mmio_read(0x400), mmio_read(0x440),
	       mmio_read(0x480), mmio_read(0x4c0));

	/* Port registers start at 0x480 on this controller. */
	for (p = 1; p <= max_ports && nconn < 8; p++) {
		u32 reg = 0x480 + (p - 1) * 0x10;
		u32 sc = mmio_read(reg);

		if (!(sc & 1))
			continue;

		mmio_write(reg, (sc & 0xffff0000UL) | (1 << 4));

		for (i = 0; i < 20000; i++) {
			sc = mmio_read(reg);
			if (!(sc & (1 << 4)))
				break;
			delay_loops(100);
		}
		for (i = 0; i < 20000; i++) {
			sc = mmio_read(reg);
			if (sc & 2)
				break;
			delay_loops(100);
		}

		conn_port[nconn] = p;
		conn_speed[nconn] = (u8)((sc >> 10) & 0xf);
		printk("xhci: port %u connected, speed %u\n",
		       p, conn_speed[nconn]);
		port_was_connected[p] = 1;
		nconn++;
	}

	port = nconn ? conn_port[0] : 0;
	port_speed = nconn ? conn_speed[0] : 0;

	if (!port) {
		printk("xhci: no connected device\n");
		return -1;
	}

	if (xhci_command(0, TRB_ENABLE_SLOT, 0, &slot_id) < 0)
		return -1;

	printk("xhci: enabled slot %u\n", slot_id);

	maxp = (port_speed == 3) ? 64 : 8;
	build_address_input(port, port_speed, maxp);
	printk("xhci: ictl %x %x slot %x %x ep0 %x %x %x %x %x\n",
	       ((u32 *)input_ctx)[0], ((u32 *)input_ctx)[1],
	       ((u32 *)input_ctx)[8], ((u32 *)input_ctx)[9],
	       ((u32 *)input_ctx)[16], ((u32 *)input_ctx)[17],
	       ((u32 *)input_ctx)[18], ((u32 *)input_ctx)[19],
	       ((u32 *)input_ctx)[20]);
	if (xhci_command((u64)(uintptr_t)input_ctx, TRB_ADDRESS_DEVICE,
			 (u8)slot_id, 0) < 0)
		return -1;

	if (get_descriptor((u8)slot_id, 1, 0, dev_desc, 18) < 0)
		return -1;

	printk("xhci: device %04x:%04x\n",
	       (unsigned int)(dev_desc[8] | (dev_desc[9] << 8)),
	       (unsigned int)(dev_desc[10] | (dev_desc[11] << 8)));

	if (get_descriptor((u8)slot_id, 2, 0, cfg_buf, 9) < 0)
		return -1;

	total = (u16)(cfg_buf[2] | (cfg_buf[3] << 8));
	if (total > sizeof(cfg_buf))
		total = sizeof(cfg_buf);
	if (get_descriptor((u8)slot_id, 2, 0, cfg_buf, total) < 0)
		return -1;

	parse_config(total);
	if (!hid_ep_addr) {
		printk("xhci: no interrupt IN endpoint\n");
		return -1;
	}

	printk("xhci: HID interface %u endpoint 0x%x mps %u\n",
	       hid_iface, hid_ep_addr, hid_ep_mps);

	if (xhci_control_xfer((u8)slot_id, 0x00, 9, 1, 0, 0, 0) < 0)
		return -1;

	if (xhci_control_xfer((u8)slot_id, 0x21, 0x0b, 0, hid_iface, 0, 0) < 0)
		return -1;

	configure_ep1();

	keyboard_ready = 1;
	printk("xhci: keyboard ready\n");

	if (nconn >= 2)
		xhci_init_mouse(conn_port[1], conn_speed[1]);
	for (i = 2; i < nconn; i++)
		xhci_init_msc(conn_port[i], conn_speed[i]);

	return 0;
}

void xhci_hotplug_poll(void)
{
	u32 p;

	if (!mmio || !max_ports || max_ports > 255)
		return;
	for (p = 1; p <= max_ports; p++) {
		u32 reg = 0x480 + (p - 1) * 0x10;
		u32 sc = mmio_read(reg);
		int present = (sc & 1) != 0;

		if (port_was_connected[p] && !present) {
			port_was_connected[p] = 0;
			xhci_msc_disconnect(p);
			continue;
		}
		if (!port_was_connected[p] && present) {
			u8 speed = (u8)((sc >> 10) & 0xf);

			printk("xhci: hotplug port %u speed %u\n", p, speed);
			if (xhci_init_msc(p, speed) == 0) {
				port_was_connected[p] = 1;
				if (usb_fat32_mount() < 0)
					printk("usb: inserted drive has no FAT32 volume\n");
			}
		}
	}
}
