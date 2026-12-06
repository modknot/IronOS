/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Descriptor rings and the transmit/receive paths.
 */
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "rtl8168.h"

static struct rtl_desc tx_ring[TX_DESC_COUNT] __attribute__((aligned(256)));
static struct rtl_desc rx_ring[RX_DESC_COUNT] __attribute__((aligned(256)));
static u8 tx_buffer[TX_DESC_COUNT][TX_BUFFER_SIZE]
	__attribute__((aligned(16)));
static u8 rx_buffer[RX_DESC_COUNT][RX_BUFFER_SIZE]
	__attribute__((aligned(16)));

static u32 tx_next;
static u32 rx_next;
static int rx_pending = -1;

void rtl_setup_rings(void)
{
	int i;

	for (i = 0; i < TX_DESC_COUNT; i++) {
		tx_ring[i].addr = (u64)(uintptr_t)tx_buffer[i];
		tx_ring[i].opts1 = 0;
		tx_ring[i].opts2 = 0;
	}
	tx_ring[TX_DESC_COUNT - 1].opts1 = RTL_DESC_EOR;

	for (i = 0; i < RX_DESC_COUNT; i++) {
		rx_ring[i].addr = (u64)(uintptr_t)rx_buffer[i];
		rx_ring[i].opts2 = 0;
		__sync_synchronize();
		rx_ring[i].opts1 = RTL_DESC_OWN | RX_BUFFER_SIZE;
	}
	__sync_synchronize();

	rx_ring[RX_DESC_COUNT - 1].opts1 |= RTL_DESC_EOR;

	rtl_write32(RTL_TNPDS, (u32)(uintptr_t)tx_ring);
	rtl_write32(RTL_TNPDS_H, (u32)((u64)(uintptr_t)tx_ring >> 32));
	rtl_write32(RTL_RDSAR, (u32)(uintptr_t)rx_ring);
	rtl_write32(RTL_RDSAR_H, (u32)((u64)(uintptr_t)rx_ring >> 32));

	tx_next = 0;
	rx_next = 0;
	rx_pending = -1;
}

int rtl_send(const void *frame, u32 len)
{
	struct rtl_desc *desc;
	int i;
	u32 slot;

	if (!rtl_ready || len > TX_BUFFER_SIZE)
		return -1;

	slot = tx_next;
	desc = &tx_ring[slot];

	if (desc->opts1 & RTL_DESC_OWN)
		return -1;

	memcpy(tx_buffer[slot], frame, len);

	desc->opts2 = 0;
	__sync_synchronize();
	desc->opts1 = RTL_DESC_OWN | RTL_DESC_FS | RTL_DESC_LS | len;
	if (slot == TX_DESC_COUNT - 1)
		desc->opts1 |= RTL_DESC_EOR;
	__sync_synchronize();

	tx_next = (slot + 1) % TX_DESC_COUNT;
	rtl_write8(RTL_TPPOLL, 0x40);

	for (i = 0; i < 20000; i++) {
		if (!(desc->opts1 & RTL_DESC_OWN))
			break;
	}

	if (desc->opts1 & RTL_DESC_OWN) {
		printk("rtl8168: tx timeout\n");
		return -1;
	}

	return 0;
}

static void rtl_repost_rx(struct rtl_desc *desc, u32 index)
{
	__sync_synchronize();
	desc->opts1 = RTL_DESC_OWN | RX_BUFFER_SIZE;
	if (index == RX_DESC_COUNT - 1)
		desc->opts1 |= RTL_DESC_EOR;
	__sync_synchronize();
}

int rtl_receive(const u8 **frame, u32 *len)
{
	int scanned;

	if (!rtl_ready)
		return -1;

	if (rx_pending >= 0) {
		rtl_repost_rx(&rx_ring[rx_pending], (u32)rx_pending);
		rx_pending = -1;
	}

	for (scanned = 0; scanned < RX_DESC_COUNT; scanned++) {
		struct rtl_desc *desc = &rx_ring[rx_next];
		u32 opts1;

		__sync_synchronize();
		opts1 = desc->opts1;

		if (opts1 & RTL_DESC_OWN)
			return -1;

		if (opts1 & 0x00000001u) {
			u32 size = opts1 & RTL_RX_LEN_MASK;

			if (size >= 4 && size <= RX_BUFFER_SIZE) {
				*frame = rx_buffer[rx_next];
				*len = size - 4;
				rx_pending = (int)rx_next;
				rx_next = (rx_next + 1) % RX_DESC_COUNT;
				return 0;
			}
		}

		rtl_repost_rx(desc, rx_next);
		rx_next = (rx_next + 1) % RX_DESC_COUNT;
	}

	return -1;
}
