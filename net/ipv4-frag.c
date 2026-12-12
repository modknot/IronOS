/* SPDX-License-Identifier: GPL-2.0 */
/*
 * IPv4 fragment reassembly.  Four fixed slots keep the receive path
 * allocation-free; a slot is evicted by timeout or by the oldest fragment.
 */

#include <kernel/net.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "ipv4-priv.h"

#define FRAG_SLOTS	4
#define FRAG_TTL_MS	30000

struct frag_slot {
	int used;
	u32 src;
	u32 dst;
	u16 id;
	u8 proto;
	u8 bitmap[IP_REASS_MAX / 8];
	u8 data[IP_REASS_MAX];
	u32 total;
	u32 max_end;
	int have_total;
	u64 updated;
};

static struct frag_slot slots[FRAG_SLOTS];

static int slot_complete(const struct frag_slot *s)
{
	u32 i;

	if (!s->have_total || !s->total)
		return 0;
	for (i = 0; i < s->total; i++) {
		if (!(s->bitmap[i / 8] & (1u << (i % 8))))
			return 0;
	}
	return 1;
}

static void slot_reset(struct frag_slot *s)
{
	memset(s, 0, sizeof(*s));
}

static struct frag_slot *slot_for(u32 src, u32 dst, u16 id, u8 proto)
{
	int i;
	int free_slot = -1;
	int oldest = 0;

	for (i = 0; i < FRAG_SLOTS; i++) {
		if (slots[i].used && get_jiffies() - slots[i].updated >
		    FRAG_TTL_MS)
			slot_reset(&slots[i]);
		if (slots[i].used && slots[i].src == src &&
		    slots[i].dst == dst && slots[i].id == id &&
		    slots[i].proto == proto)
			return &slots[i];
		if (!slots[i].used && free_slot < 0)
			free_slot = i;
	}
	if (free_slot < 0) {
		for (i = 1; i < FRAG_SLOTS; i++) {
			if (slots[i].updated < slots[oldest].updated)
				oldest = i;
		}
		free_slot = oldest;
		slot_reset(&slots[free_slot]);
	}

	slots[free_slot].used = 1;
	slots[free_slot].src = src;
	slots[free_slot].dst = dst;
	slots[free_slot].id = id;
	slots[free_slot].proto = proto;
	slots[free_slot].updated = get_jiffies();
	return &slots[free_slot];
}

int ip_frag_input(u32 src, u32 dst, u8 proto, u16 id, u16 frag,
		  const u8 *payload, u32 len)
{
	u32 offset = (u32)(frag & 0x1fff) * 8;
	int more = (frag & 0x2000) != 0;
	struct frag_slot *s;
	u32 i;

	if (!len || offset > IP_REASS_MAX || len > IP_REASS_MAX - offset)
		return 0;
	if (more && (len & 7))
		return 0;

	s = slot_for(src, dst, id, proto);
	if (!s)
		return 0;

	if (s->have_total &&
	    (offset + len > s->total ||
	     (more && offset + len >= s->total))) {
		slot_reset(s);
		return 0;
	}

	for (i = offset; i < offset + len; i++) {
		if (s->bitmap[i / 8] & (1u << (i % 8))) {
			slot_reset(s);
			return 0;
		}
	}

	memcpy(s->data + offset, payload, len);
	for (i = offset; i < offset + len; i++)
		s->bitmap[i / 8] |= (u8)(1u << (i % 8));
	if (offset + len > s->max_end)
		s->max_end = offset + len;
	s->updated = get_jiffies();

	if (!more) {
		if ((s->have_total && s->total != offset + len) ||
		    s->max_end > offset + len) {
			slot_reset(s);
			return 0;
		}
		s->total = offset + len;
		s->have_total = 1;
	}

	if (!slot_complete(s))
		return 0;

	ip_deliver(s->src, s->dst, s->proto, s->data, s->total);
	slot_reset(s);
	return 1;
}
