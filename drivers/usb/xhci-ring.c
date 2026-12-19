/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/printk.h>
#include <kernel/types.h>

#include "xhci.h"

static u32 evt_idx;
static u32 evt_cycle = 1;

int event_poll(struct trb *out)
{
	for (;;) {
		struct trb *t = &evt_ring[evt_idx];
		struct trb ev;

		if ((t->control & 1) != evt_cycle)
			return -1;

		ev = *t;
		evt_idx++;
		if (evt_idx == 256) {
			evt_idx = 0;
			evt_cycle ^= 1;
		}

		mmio_write64(rt_base + 0x20 + 0x18, (u64)(uintptr_t)&evt_ring[evt_idx]);

		if (xhci_msc_event_hook(&ev))
			continue;
		*out = ev;
		return 0;
	}
}

int wait_event(u32 type, struct trb *out)
{
	u32 i;

	for (i = 0; i < 200000; i++) {
		struct trb ev;

		if (event_poll(&ev) == 0) {
			if (((ev.control >> 10) & 0x3f) == type) {
				*out = ev;
				return 0;
			}
			continue;
		}
		delay_loops(10);
	}

	return -1;
}

static u32 cmd_idx;

int xhci_command(u64 param, u32 type, u8 slot, u32 *slot_out)
{
	struct trb *t = &cmd_ring[cmd_idx];
	struct trb ev;
	u32 code;

	t->param = param;
	t->status = 0;
	t->control = (type << 10) | ((u32)slot << 24) | 1;
	cmd_idx = (cmd_idx + 1) % 256;

	__asm__ volatile("mfence" ::: "memory");
	mmio_write(db_base + 0, 0);

	if (wait_event(TRB_CMD_COMPLETE, &ev) < 0) {
		printk("xhci: command %u timed out (cmd %x sts %x crcr %llx dcbaap %llx)\n",
		       type, mmio_read(op_base + 0x00), mmio_read(op_base + 0x04),
		       (unsigned long long)mmio_read64(op_base + 0x10),
		       (unsigned long long)mmio_read64(op_base + 0x18));
		return -1;
	}

	code = (ev.status >> 24) & 0xff;
	if (code != 1) {
		printk("xhci: command %u failed, code %u\n", type, code);
		return -1;
	}

	if (slot_out)
		*slot_out = (ev.control >> 24) & 0xff;

	return 0;
}
