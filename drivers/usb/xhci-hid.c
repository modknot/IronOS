/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Boot-protocol keyboard and mouse over xHCI. Report decoding and
 * endpoint polling only.
 */

#include <kernel/input.h>
#include <kernel/keyboard.h>
#include <kernel/printk.h>
#include <kernel/types.h>
#include <kernel/string.h>
#include <kernel/usb.h>

#include "xhci.h"

struct trb mep0_ring[256] __attribute__((aligned(64)));
struct trb mep_ring[256] __attribute__((aligned(64)));
u8 minput_ctx[2048] __attribute__((aligned(64)));
u8 mhid_buf[8] __attribute__((aligned(64)));
u32 mep0_idx;
u32 mep_idx;
u32 mslot_id;
u8 mep_addr;
u16 mep_mps;
u8 mep_interval;
u8 miface;
u8 mproto;
u8 mport_speed;
int mep_busy;
int mouse_ready;

int xhci_mouse_ready(void)
{
	return mouse_ready;
}

static int mxhci_control(u8 slot, u8 req_type, u8 req, u16 value, u16 index,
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

	t = &mep0_ring[mep0_idx];
	t->param = (u64)setup_buf[0] | ((u64)setup_buf[1] << 8) |
		   ((u64)setup_buf[2] << 16) | ((u64)setup_buf[3] << 24) |
		   ((u64)setup_buf[4] << 32) | ((u64)setup_buf[5] << 40) |
		   ((u64)setup_buf[6] << 48) | ((u64)setup_buf[7] << 56);
	t->status = 8;
	t->control = (TRB_SETUP << 10) | (1 << 6) | 1;
	mep0_idx = (mep0_idx + 1) % 256;

	if (len) {
		t = &mep0_ring[mep0_idx];
		t->param = (u64)(uintptr_t)buf;
		t->status = len;
		t->control = (TRB_DATA << 10) | (in ? (1 << 16) : 0) | 1;
		mep0_idx = (mep0_idx + 1) % 256;
	}

	t = &mep0_ring[mep0_idx];
	t->param = 0;
	t->status = 0;
	t->control = (TRB_STATUS << 10) | (1 << 5) | (in ? 0 : (1 << 16)) | 1;
	mep0_idx = (mep0_idx + 1) % 256;

	__asm__ volatile("mfence" ::: "memory");
	mmio_write(db_base + slot * 4, 1);

	if (wait_event(TRB_TRANSFER_EVENT, &ev) < 0) {
		printk("xhci: mouse control transfer timed out\n");
		return -1;
	}

	code = (ev.status >> 24) & 0xff;
	if (code != 1 && code != 13) {
		printk("xhci: mouse control transfer failed, code %u\n", code);
		return -1;
	}

	return 0;
}

static int mget_descriptor(u8 type, u8 index, void *buf, u16 len)
{
	return mxhci_control((u8)mslot_id, 0x80, 6, ((u16)type << 8) | index,
			     0, buf, len);
}

static void m_build_address_input(u32 port, u8 speed, u16 maxp)
{
	u32 *icc = (u32 *)minput_ctx;
	u32 *slot;
	u32 *ep0;

	for (u32 i = 0; i < 2048 / 4; i++)
		((u32 *)minput_ctx)[i] = 0;

	icc[1] = (1 << 0) | (1 << 1);

	slot = (u32 *)(minput_ctx + 32);
	slot[0] = ((u32)speed << 20) | (1 << 27);
	slot[1] = (port << 16);

	ep0 = (u32 *)(minput_ctx + 64);
	ep0[0] = (4 << 3);
	ep0[1] = ((u32)maxp << 16);
	ep0[2] = (u32)(uintptr_t)mep0_ring | 1;
	ep0[3] = (u32)((u64)(uintptr_t)mep0_ring >> 32);
	ep0[4] = 0;
}

static void mparse_config(u16 total)
{
	u8 *p = cfg_buf;
	u8 *end = cfg_buf + total;

	mep_addr = 0;
	mproto = 0;
	miface = 0;

	while (p + 2 < end && p[0] >= 2) {
		u8 dlen = p[0];
		u8 dtype = p[1];

		if (dtype == 4 && dlen >= 9) {
			miface = p[2];
			mproto = p[7];
			mep_addr = 0;
		} else if (dtype == 5 && dlen >= 7 && mproto == 2) {
			u8 addr = p[2];
			u8 attr = p[3];
			u16 mps = (u16)(p[4] | (p[5] << 8));

			if ((addr & 0x80) && (attr & 3) == 3 && !mep_addr) {
				mep_addr = addr;
				mep_mps = mps;
				mep_interval = p[6];
			}
		}

		p += dlen;
	}
}

static void m_configure_ep(void)
{
	u32 *icc = (u32 *)minput_ctx;
	u32 *slot;
	u32 *ep;

	for (u32 i = 0; i < 2048 / 4; i++)
		((u32 *)minput_ctx)[i] = 0;

	/* Same context index and doorbell layout as the keyboard endpoint. */
	icc[1] = (1 << 0) | (1 << 3);

	slot = (u32 *)(minput_ctx + 32);
	slot[0] = ((u32)mport_speed << 20) | (2 << 27);
	slot[1] = 0;

	ep = (u32 *)(minput_ctx + 128);
	ep[0] = ((u32)mep_interval << 16);
	ep[1] = (7 << 3) | ((u32)mep_mps << 16);
	ep[2] = (u32)(uintptr_t)mep_ring | 1;
	ep[3] = (u32)((u64)(uintptr_t)mep_ring >> 32);
	ep[4] = 0;

	xhci_command((u64)(uintptr_t)minput_ctx, TRB_CONFIGURE_EP,
		     (u8)mslot_id, 0);
}

static void mouse_submit(void)
{
	struct trb *t = &mep_ring[mep_idx];

	t->param = (u64)(uintptr_t)mhid_buf;
	t->status = 3;
	t->control = (TRB_NORMAL << 10) | (1 << 5) | 1;
	mep_idx = (mep_idx + 1) % 256;

	__asm__ volatile("mfence" ::: "memory");
	mmio_write(db_base + mslot_id * 4, 3);
	mep_busy = 1;
}

static void mouse_parse(u8 *r)
{
	s8 dx = (s8)r[1];
	s8 dy = (s8)r[2];
	s8 wheel = (s8)r[3];

	input_mouse_push_wheel(dx, dy, r[0], wheel);
	memset(mhid_buf, 0, sizeof(mhid_buf));
}

int xhci_init_mouse(u32 port, u8 speed)
{
	u8 dev_desc[18];
	u16 maxp;
	u16 total;

	mport_speed = speed;

	if (xhci_command(0, TRB_ENABLE_SLOT, 0, &mslot_id) < 0)
		return -1;

	maxp = (speed == 3) ? 64 : 8;
	m_build_address_input(port, speed, maxp);

	if (xhci_command((u64)(uintptr_t)minput_ctx, TRB_ADDRESS_DEVICE,
			 (u8)mslot_id, 0) < 0)
		return -1;

	if (mget_descriptor(1, 0, dev_desc, 18) < 0)
		return -1;

	if (mget_descriptor(2, 0, cfg_buf, 9) < 0)
		return -1;

	total = (u16)(cfg_buf[2] | (cfg_buf[3] << 8));
	if (total > sizeof(cfg_buf))
		total = sizeof(cfg_buf);
	if (mget_descriptor(2, 0, cfg_buf, total) < 0)
		return -1;

	mparse_config(total);
	if (mproto != 2 || !mep_addr) {
		printk("xhci: port %u is not a boot mouse (proto %u)\n",
		       port, mproto);
		return -1;
	}

	if (mxhci_control((u8)mslot_id, 0x00, 9, 1, 0, 0, 0) < 0)
		return -1;

	if (mxhci_control((u8)mslot_id, 0x21, 0x0b, 0, miface, 0, 0) < 0)
		return -1;

	m_configure_ep();

	mouse_ready = 1;
	printk("xhci: mouse ready (endpoint 0x%x mps %u)\n", mep_addr, mep_mps);

	return 0;
}

static char keycode_to_ascii(u8 code, u8 mods)
{
	u8 shift = mods & 0x22;
	u8 ctrl = mods & 0x11;

	if (code >= 0x04 && code <= 0x1d) {
		char c = (char)('a' + (code - 0x04));

		if (ctrl)
			return (char)(c - 'a' + 1);
		return shift ? (char)(c - 32) : c;
	}

	if (code >= 0x1e && code <= 0x27) {
		static const char digits[] = "1234567890";
		static const char shifted[] = "!@#$%^&*()";

		return shift ? shifted[code - 0x1e] : digits[code - 0x1e];
	}

	if (code >= 0x59 && code <= 0x61)
		return (char)('1' + (code - 0x59));
	if (code == 0x2c && ctrl)
		return (char)0;

	switch (code) {
	case 0x28:
		return '\n';
	case 0x2a:
		return '\b';
	case 0x2c:
		return ' ';
	case 0x2d:
		return shift ? '_' : '-';
	case 0x2e:
		return shift ? '+' : '=';
	case 0x2f:
		return shift ? '{' : '[';
	case 0x30:
		return shift ? '}' : ']';
	case 0x31:
		return shift ? '|' : '\\';
	case 0x33:
		return shift ? ':' : ';';
	case 0x34:
		return shift ? '"' : '\'';
	case 0x35:
		return shift ? '~' : '`';
	case 0x36:
		return shift ? '<' : ',';
	case 0x37:
		return shift ? '>' : '.';
	case 0x38:
		return shift ? '?' : '/';
	case 0x54:
		return '/';
	case 0x55:
		return '*';
	case 0x56:
		return '-';
	case 0x57:
		return '+';
	case 0x58:
		return '\n';
	case 0x62:
		return '0';
	case 0x63:
		return '.';
	default:
		return 0;
	}
}

static u8 prev_report[8];

static void hid_parse(u8 *r)
{
	int i, j;

	for (i = 0; i < 6; i++) {
		u8 k = r[2 + i];
		int seen = 0;
		char c;

		if (!k)
			continue;

		for (j = 0; j < 6; j++) {
			if (prev_report[2 + j] == k) {
				seen = 1;
				break;
			}
		}

		if (seen)
			continue;

		c = keycode_to_ascii(k, r[0]);
		if (c)
			keyboard_feed(c);
	}

	for (i = 0; i < 8; i++)
		prev_report[i] = r[i];
}

static void ep1_submit(void)
{
	struct trb *t = &ep1_ring[ep1_idx];

	t->param = (u64)(uintptr_t)hid_buf;
	t->status = hid_ep_mps;
	t->control = (TRB_NORMAL << 10) | (1 << 5) | 1;
	ep1_idx = (ep1_idx + 1) % 256;

	__asm__ volatile("mfence" ::: "memory");
	/* Doorbell value 3 is the EP1 IN endpoint id. */
	mmio_write(db_base + slot_id * 4, 3);
	ep1_busy = 1;
}

void xhci_poll(void)
{
	struct trb ev;
	u32 i;

	/*
	 * Keep one interrupt TRB armed on each HID endpoint.  Both devices
	 * share a single event ring, so every completion is dispatched by
	 * its slot id; the old code let the keyboard path consume mouse
	 * completions, which left the mouse TRB busy forever and made the
	 * pointer freeze until the next key press produced a new event.
	 */
	if (keyboard_ready && slot_id && !ep1_busy)
		ep1_submit();
	if (mouse_ready && mslot_id && !mep_busy)
		mouse_submit();

	for (i = 0; i < 256; i++) {
		u32 slot;
		u32 code;

		if (event_poll(&ev) < 0)
			break;

		if (((ev.control >> 10) & 0x3f) != TRB_TRANSFER_EVENT)
			continue;

		slot = (ev.control >> 24) & 0xff;
		code = (ev.status >> 24) & 0xff;

		if (slot == slot_id) {
			if (code == 1 || code == 13)
				hid_parse(hid_buf);
			ep1_busy = 0;
		} else if (slot == mslot_id) {
			if (code == 1 || code == 13)
				mouse_parse(mhid_buf);
			mep_busy = 0;
		}
	}
}
