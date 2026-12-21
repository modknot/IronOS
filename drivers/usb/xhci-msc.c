/* SPDX-License-Identifier: GPL-2.0 */
/*
 * USB Mass Storage Bulk-Only Transport on xHCI.  One LUN, 512-byte
 * sectors, synchronous CBW/data/CSW transactions.
 */

#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "xhci.h"

#define MSC_CBW_SIG 0x43425355u
#define MSC_CSW_SIG 0x53425355u
#define MSC_QUEUE_LEN 32

static u8 msc_slot;
static u8 msc_ep_in;
static u8 msc_ep_out;
static u16 msc_mps_in;
static u16 msc_mps_out;
static u8 msc_speed;
static u32 msc_out_idx;
static u32 msc_in_idx;
static u8 msc_out_cycle = 1;
static u8 msc_in_cycle = 1;
static u32 msc_tag = 1;
static int msc_bulk_ready;
static int msc_ready;
static u64 msc_sector_count;
static u8 msc_port;

#define MSC_RING_LEN 32
#define MSC_RING_TRBS (MSC_RING_LEN - 1)

static struct trb msc_out_ring[MSC_RING_LEN] __attribute__((aligned(64)));
static struct trb msc_in_ring[MSC_RING_LEN] __attribute__((aligned(64)));
static u8 msc_cfg[256] __attribute__((aligned(64)));
static u8 msc_cbw[32] __attribute__((aligned(64)));
static u8 msc_csw[16] __attribute__((aligned(64)));
static u8 msc_in_buf[512] __attribute__((aligned(64)));
static u8 msc_out_buf[512] __attribute__((aligned(64)));

static struct trb msc_events[MSC_QUEUE_LEN];
static u32 msc_ev_head;
static u32 msc_ev_tail;

int xhci_msc_ready(void)
{
	return msc_ready;
}

u64 xhci_msc_sectors(void)
{
	return msc_ready ? msc_sector_count : 0;
}

int xhci_msc_event_hook(const struct trb *ev)
{
	u32 type;
	u32 slot;

	if (!msc_bulk_ready)
		return 0;
	type = (ev->control >> 10) & 0x3f;
	if (type != TRB_TRANSFER_EVENT)
		return 0;
	slot = (ev->control >> 24) & 0xff;
	if (slot != msc_slot)
		return 0;
	if ((msc_ev_tail + 1) % MSC_QUEUE_LEN == msc_ev_head)
		return 1;
	msc_events[msc_ev_tail] = *ev;
	msc_ev_tail = (msc_ev_tail + 1) % MSC_QUEUE_LEN;
	return 1;
}

static int msc_pop_event(struct trb *out)
{
	if (msc_ev_head == msc_ev_tail)
		return -1;
	*out = msc_events[msc_ev_head];
	msc_ev_head = (msc_ev_head + 1) % MSC_QUEUE_LEN;
	return 0;
}

static int msc_wait_transfer(void)
{
	u32 i;
	struct trb ev;

	for (i = 0; i < 400000; i++) {
		if (msc_pop_event(&ev) == 0) {
			u32 code = (ev.status >> 24) & 0xff;

			return (code == 1 || code == 13) ? 0 : -1;
		}
		xhci_poll();
		if (msc_pop_event(&ev) == 0) {
			u32 code = (ev.status >> 24) & 0xff;

			return (code == 1 || code == 13) ? 0 : -1;
		}
		delay_loops(20);
	}
	printk("usb-msc: bulk transfer timed out\n");
	return -1;
}

static int msc_bulk(int in, const void *obuf, void *ibuf, u32 len)
{
	struct trb *ring = in ? msc_in_ring : msc_out_ring;
	u32 *idx = in ? &msc_in_idx : &msc_out_idx;
	u8 *cycle = in ? &msc_in_cycle : &msc_out_cycle;
	struct trb *t = &ring[*idx];

	memset(t, 0, sizeof(*t));
	t->param = (u64)(uintptr_t)(in ? ibuf : obuf);
	t->status = len;
	t->control = (TRB_NORMAL << 10) | (1 << 5) | *cycle;
	(*idx)++;
	if (*idx >= MSC_RING_TRBS) {
		struct trb *link = &ring[MSC_RING_TRBS];

		memset(link, 0, sizeof(*link));
		link->param = (u64)(uintptr_t)ring;
		link->control = (6u << 10) | (1 << 5) | (1 << 6) | *cycle;
		*idx = 0;
		*cycle ^= 1;
	}
	__asm__ volatile("mfence" ::: "memory");
	mmio_write(db_base + msc_slot * 4, in ? 3 : 2);
	return msc_wait_transfer();
}

static int msc_command(const u8 *cdb, u32 cdb_len, u32 data_len, int data_in,
		       const void *wbuf, void *rbuf)
{
	u32 tag = msc_tag++;
	u32 i;

	memset(msc_cbw, 0, sizeof(msc_cbw));
	msc_cbw[0] = MSC_CBW_SIG & 0xff;
	msc_cbw[1] = (MSC_CBW_SIG >> 8) & 0xff;
	msc_cbw[2] = (MSC_CBW_SIG >> 16) & 0xff;
	msc_cbw[3] = (MSC_CBW_SIG >> 24) & 0xff;
	for (i = 0; i < 4; i++)
		msc_cbw[4 + i] = (u8)(tag >> (8 * i));
	for (i = 0; i < 4; i++)
		msc_cbw[8 + i] = (u8)(data_len >> (8 * i));
	msc_cbw[12] = data_in ? 0x80 : 0x00;
	msc_cbw[13] = 0;
	msc_cbw[14] = (u8)cdb_len;
	for (i = 0; i < cdb_len && i < 16; i++)
		msc_cbw[15 + i] = cdb[i];

	if (msc_bulk(0, msc_cbw, 0, 31) < 0)
		return -1;
	if (data_len) {
		if (data_in) {
			if (msc_bulk(1, 0, msc_in_buf, data_len) < 0)
				return -1;
			if (rbuf)
				memcpy(rbuf, msc_in_buf, data_len);
		} else {
			if (wbuf)
				memcpy(msc_out_buf, wbuf, data_len);
			if (msc_bulk(0, msc_out_buf, 0, data_len) < 0)
				return -1;
		}
	}
	if (msc_bulk(1, 0, msc_csw, 13) < 0)
		return -1;
	if (msc_csw[0] != 0x55 || msc_csw[1] != 0x53 ||
	    msc_csw[2] != 0x42 || msc_csw[3] != 0x53)
		return -1;
	return msc_csw[12] == 0 ? 0 : -1;
}

int xhci_msc_read(u64 lba, u32 count, void *buf)
{
	u8 *out = buf;
	u32 i;

	if (!msc_ready || !count || !buf)
		return -1;
	if (lba + count > msc_sector_count)
		return -1;
	for (i = 0; i < count; i++) {
		u64 cur = lba + i;
		u8 cdb[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };

		cdb[2] = (u8)(cur >> 24);
		cdb[3] = (u8)(cur >> 16);
		cdb[4] = (u8)(cur >> 8);
		cdb[5] = (u8)cur;
		if (msc_command(cdb, 10, 512, 1, 0, msc_in_buf) < 0)
			return -1;
		memcpy(out + (u64)i * 512, msc_in_buf, 512);
	}
	return 0;
}

int xhci_msc_write(u64 lba, u32 count, const void *buf)
{
	const u8 *in = buf;
	u32 i;

	if (!msc_ready || !count || !buf)
		return -1;
	if (lba + count > msc_sector_count)
		return -1;
	for (i = 0; i < count; i++) {
		u64 cur = lba + i;
		u8 cdb[10] = { 0x2a, 0, 0, 0, 0, 0, 0, 0, 1, 0 };

		cdb[2] = (u8)(cur >> 24);
		cdb[3] = (u8)(cur >> 16);
		cdb[4] = (u8)(cur >> 8);
		cdb[5] = (u8)cur;
		if (msc_command(cdb, 10, 512, 0,
				in + (u64)i * 512, 0) < 0)
			return -1;
	}
	return 0;
}

static void msc_build_address(u32 port, u8 speed, u16 maxp)
{
	u32 *icc = (u32 *)input_ctx;
	u32 *slot;
	u32 *ep0;
	u32 i;

	for (i = 0; i < 2048 / 4; i++)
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

static int msc_parse_config(u16 total)
{
	u8 *p = msc_cfg;
	u8 *end = msc_cfg + total;
	int in_iface = 0;
	int is_storage = 0;

	msc_ep_in = 0;
	msc_ep_out = 0;
	while (p + 2 <= end && p[0] >= 2 && p + p[0] <= end) {
		u8 len = p[0];
		u8 type = p[1];

		if (type == 4 && len >= 9) {
			in_iface = (p[5] == 8 && p[6] == 6 && p[7] == 0x50);
			if (in_iface)
				is_storage = 1;
		} else if (type == 5 && len >= 7 && in_iface) {
			u8 addr = p[2];
			u8 attr = p[3];
			u16 mps = (u16)(p[4] | (p[5] << 8));

			if ((attr & 3) == 2) {
				if ((addr & 0x80) && !msc_ep_in) {
					msc_ep_in = addr;
					msc_mps_in = mps;
				} else if (!(addr & 0x80) && !msc_ep_out) {
					msc_ep_out = addr;
					msc_mps_out = mps;
				}
			}
		}
		p += len;
	}
	return is_storage && msc_ep_in && msc_ep_out ? 0 : -1;
}

static void msc_init_ring(struct trb *ring)
{
	u32 i;

	for (i = 0; i < MSC_RING_LEN; i++)
		memset(&ring[i], 0, sizeof(ring[i]));
	ring[MSC_RING_TRBS].param = (u64)(uintptr_t)ring;
	ring[MSC_RING_TRBS].control = (6u << 10) | (1 << 5) | (1 << 6) | 1;
}

static void msc_configure_endpoints(void)
{
	u32 *icc = (u32 *)input_ctx;
	u32 *slot;
	u32 *ep;
	u32 i;

	msc_out_idx = 0;
	msc_in_idx = 0;
	msc_out_cycle = 1;
	msc_in_cycle = 1;
	msc_init_ring(msc_out_ring);
	msc_init_ring(msc_in_ring);

	for (i = 0; i < 2048 / 4; i++)
		((u32 *)input_ctx)[i] = 0;
	icc[1] = (1 << 0) | (1 << 2) | (1 << 3);
	slot = (u32 *)(input_ctx + 32);
	slot[0] = ((u32)msc_speed << 20) | (3 << 27);
	slot[1] = 0;

	/* Context index 2: bulk OUT. */
	ep = (u32 *)(input_ctx + 96);
	ep[0] = 0;
	ep[1] = (2 << 3) | ((u32)msc_mps_out << 16);
	ep[2] = (u32)(uintptr_t)msc_out_ring | 1;
	ep[3] = (u32)((u64)(uintptr_t)msc_out_ring >> 32);
	ep[4] = 0;

	/* Context index 3: bulk IN. */
	ep = (u32 *)(input_ctx + 128);
	ep[0] = 0;
	ep[1] = (6 << 3) | ((u32)msc_mps_in << 16);
	ep[2] = (u32)(uintptr_t)msc_in_ring | 1;
	ep[3] = (u32)((u64)(uintptr_t)msc_in_ring >> 32);
	ep[4] = 0;

	xhci_command((u64)(uintptr_t)input_ctx, TRB_CONFIGURE_EP, msc_slot, 0);
}

int xhci_init_msc(u32 port, u8 speed)
{
	u8 dev_desc[18];
	u16 maxp;
	u16 total;
	u8 cdb[10];
	u8 cap[8];
	u32 last;
	u32 block_len;

	msc_speed = speed;
	msc_port = (u8)port;
	if (xhci_command(0, TRB_ENABLE_SLOT, 0, (u32 *)&msc_slot) < 0)
		return -1;
	maxp = (speed == 3) ? 64 : 8;
	msc_build_address(port, speed, maxp);
	if (xhci_command((u64)(uintptr_t)input_ctx, TRB_ADDRESS_DEVICE,
			 msc_slot, 0) < 0)
		return -1;
	if (xhci_control_xfer(msc_slot, 0x80, 6, 0x0100, 0, dev_desc, 18) < 0)
		return -1;
	if (xhci_control_xfer(msc_slot, 0x80, 6, 0x0200, 0, msc_cfg, 9) < 0)
		return -1;
	total = (u16)(msc_cfg[2] | (msc_cfg[3] << 8));
	if (total > sizeof(msc_cfg))
		total = sizeof(msc_cfg);
	if (xhci_control_xfer(msc_slot, 0x80, 6, 0x0200, 0, msc_cfg, total) < 0)
		return -1;
	if (msc_parse_config(total) < 0) {
		printk("xhci: port %u is not bulk-only mass storage\n", port);
		return -1;
	}
	if (xhci_control_xfer(msc_slot, 0x00, 9, 1, 0, 0, 0) < 0)
		return -1;
	if (xhci_control_xfer(msc_slot, 0x21, 0x0b, 0, 0, 0, 0) < 0)
		return -1;
	msc_configure_endpoints();
	msc_bulk_ready = 1;

	memset(cdb, 0, sizeof(cdb));
	cdb[0] = 0x00;
	(void)msc_command(cdb, 6, 0, 1, 0, 0);
	memset(cdb, 0, sizeof(cdb));
	cdb[0] = 0x25;
	if (msc_command(cdb, 10, 8, 1, 0, cap) < 0) {
		printk("usb-msc: READ CAPACITY failed\n");
		msc_bulk_ready = 0;
		return -1;
	}
	last = ((u32)cap[0] << 24) | ((u32)cap[1] << 16) |
	       ((u32)cap[2] << 8) | cap[3];
	block_len = ((u32)cap[4] << 24) | ((u32)cap[5] << 16) |
		    ((u32)cap[6] << 8) | cap[7];
	if (block_len != 512) {
		printk("usb-msc: unsupported block size %u\n", block_len);
		msc_bulk_ready = 0;
		return -1;
	}
	msc_sector_count = (u64)last + 1;
	msc_ready = 1;
	printk("usb-msc: ready slot %u, %llu sectors (%llu MiB)\n",
	       msc_slot, (unsigned long long)msc_sector_count,
	       (unsigned long long)(msc_sector_count >> 11));
	return 0;
}
void xhci_msc_disconnect(u32 port)
{
	if (msc_port && port == msc_port) {
		msc_ready = 0;
		msc_bulk_ready = 0;
		printk("usb-msc: port %u disconnected\n", (unsigned int)port);
	}
}
