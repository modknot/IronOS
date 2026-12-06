/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/net.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "virtio-net.h"

static u8 rx_ring[12288] __attribute__((aligned(4096)));
static u8 tx_ring[12288] __attribute__((aligned(4096)));
static u8 rx_buffers[RX_BUFFERS][RX_BUFFER_SIZE] __attribute__((aligned(16)));
static u8 tx_buffers[TX_BUFFERS][TX_BUFFER_SIZE] __attribute__((aligned(16)));

static u16 rx_qsz;
static u16 tx_qsz;
static u16 rx_used_seen;
static u16 tx_used_seen;
static u16 tx_next;
static u16 tx_avail_idx;
static u16 rx_avail_idx;
static int rx_held = -1;

static inline void net_fence(void)
{
	asm volatile("mfence" ::: "memory");
}

static inline struct vring_desc *vring_desc(u8 *base)
{
	return (struct vring_desc *)base;
}

static inline u16 *vring_avail(u8 *base, u16 qsz)
{
	return (u16 *)(base + 16u * qsz);
}

static inline struct vring_used *vring_used(u8 *base, u16 qsz)
{
	u64 addr = (u64)(uintptr_t)(base + 16u * qsz + 6 + 2u * qsz);

	/* Legacy virtio aligns the used ring to 4096, not 4. */
	addr = (addr + 4095) & ~4095ULL;
	return (struct vring_used *)addr;
}

static void rx_recycle(u16 id)
{
	u16 *avail = vring_avail(rx_ring, rx_qsz);

	avail[2 + (rx_avail_idx % rx_qsz)] = id;
	net_fence();
	avail[1] = ++rx_avail_idx;
	net_fence();
	outw(0, virtio_io_base + 0x10);
}

static void queue_setup(u16 index, u8 *ring, u16 *qsz_out)
{
	outw(index, virtio_io_base + 0x0e);
	*qsz_out = inw(virtio_io_base + 0x0c);
	outl((u32)((u64)(uintptr_t)ring >> 12), virtio_io_base + 0x08);
}

int virtio_net_ring_init(void)
{
	queue_setup(0, rx_ring, &rx_qsz);
	queue_setup(1, tx_ring, &tx_qsz);

	if (rx_qsz < RX_BUFFERS || tx_qsz < TX_BUFFERS)
		return -1;

	if (16u * rx_qsz + 6 + 2u * rx_qsz + 4096 >
	    sizeof(rx_ring) - 6 - 8u * rx_qsz)
		return -1;

	return 0;
}

u16 virtio_net_rx_qsz(void)
{
	return rx_qsz;
}

u16 virtio_net_tx_qsz(void)
{
	return tx_qsz;
}

void virtio_net_rx_fill(void)
{
	struct vring_desc *desc = vring_desc(rx_ring);
	u16 *avail = vring_avail(rx_ring, rx_qsz);
	int i;

	for (i = 0; i < RX_BUFFERS; i++) {
		desc[i].addr = (u64)(uintptr_t)&rx_buffers[i][0];
		desc[i].len = RX_BUFFER_SIZE;
		desc[i].flags = VRING_DESC_F_WRITE;
		desc[i].next = 0;
		avail[2 + i] = (u16)i;
	}

	net_fence();
	avail[1] = RX_BUFFERS;
	rx_avail_idx = RX_BUFFERS;
	net_fence();
	outw(0, virtio_io_base + 0x10);
}

int virtio_net_receive(const u8 **frame, u32 *len)
{
	struct vring_used *used = vring_used(rx_ring, rx_qsz);
	u16 idx;

	if (!virtio_ready)
		return -1;

	if (rx_held >= 0) {
		rx_recycle((u16)rx_held);
		rx_held = -1;
	}

	net_fence();
	idx = used->idx;
	if (idx == rx_used_seen)
		return -1;

	while (rx_used_seen != idx) {
		struct vring_used_elem *e =
			&used->ring[rx_used_seen % rx_qsz];
		u16 id = (u16)e->id;
		u32 total = e->len;

		if (id < RX_BUFFERS && total > VNET_HDR_LEN) {
			*frame = rx_buffers[id] + VNET_HDR_LEN;
			*len = total - VNET_HDR_LEN;
			rx_held = (int)id;
			rx_used_seen++;
			return 0;
		}

		/* Malformed descriptor: recycle it and keep draining. */
		rx_recycle(id);
		rx_used_seen++;
	}

	return -1;
}

static int wait_tx(u16 slot)
{
	u64 deadline = get_jiffies() + 20;
	struct vring_used *used = vring_used(tx_ring, tx_qsz);

	while (get_jiffies() < deadline) {
		net_fence();
		if (used->idx != tx_used_seen) {
			while (tx_used_seen != used->idx) {
				u32 id = used->ring[tx_used_seen % tx_qsz].id;

				if (id == slot) {
					tx_used_seen++;
					return 0;
				}
				tx_used_seen++;
			}
		}
	}

	return -1;
}

int virtio_net_send_frame(const void *frame, u32 len)
{
	struct vring_desc *desc;
	u16 *avail;
	struct vnet_hdr *vh;
	u8 *buf;
	u16 slot;
	u32 total;

	if (!virtio_ready || len > NET_FRAME_MAX)
		return -1;

	slot = tx_next % TX_BUFFERS;
	tx_next++;

	buf = tx_buffers[slot];
	vh = (struct vnet_hdr *)buf;
	memset(vh, 0, sizeof(*vh));
	memcpy(buf + VNET_HDR_LEN, frame, len);
	total = VNET_HDR_LEN + len;

	/* Pad short frames to the Ethernet minimum. */
	if (total < 60) {
		memset(buf + total, 0, 60 - total);
		total = 60;
	}

	desc = vring_desc(tx_ring);
	desc[slot].addr = (u64)(uintptr_t)buf;
	desc[slot].len = total;
	desc[slot].flags = 0;
	desc[slot].next = 0;

	avail = vring_avail(tx_ring, tx_qsz);
	avail[2 + (tx_avail_idx % tx_qsz)] = slot;
	net_fence();
	avail[1] = ++tx_avail_idx;
	net_fence();
	outw(1, virtio_io_base + 0x10);

	wait_tx(slot);

	return 0;
}
