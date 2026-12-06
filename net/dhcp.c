/* SPDX-License-Identifier: GPL-2.0 */

#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "dhcp-priv.h"

static int dhcp_wait(u8 want, struct dhcp_offer *o, u32 timeout_ms, u8 *got)
{
	u32 elapsed;

	for (elapsed = 0; elapsed < timeout_ms; elapsed += 10) {
		int i;

		for (i = 0; i < 32; i++) {
			const u8 *frame;
			u32 len;
			u8 type = 0;
			struct dhcp_offer candidate;

			if (net_receive_raw(&frame, &len) < 0)
				break;

			memset(&candidate, 0, sizeof(candidate));
			if (dhcp_parse(frame, len, &type, &candidate) < 0)
				continue;
			if (type != want &&
			    !(want == DHCP_OFFER && type == DHCP_ACK))
				continue;

			*o = candidate;
			if (got)
				*got = type;
			return 0;
		}

		timer_delay_ms(10);
	}

	return -1;
}

static struct dhcp_offer dhcp_lease;
static u64 dhcp_lease_at;

static void dhcp_store(const struct dhcp_offer *o)
{
	dhcp_lease = *o;
	dhcp_lease_at = get_jiffies();
}

u32 net_dhcp_lease_seconds(void)
{
	u64 elapsed;

	if (!dhcp_lease.have_lease || !dhcp_lease.lease_seconds)
		return 0;

	elapsed = (get_jiffies() - dhcp_lease_at) / 1000;
	if (elapsed >= dhcp_lease.lease_seconds)
		return 0;
	return dhcp_lease.lease_seconds - (u32)elapsed;
}

static void dhcp_apply(const struct dhcp_offer *o)
{
	net_set_ip(o->have_ip ? o->ip : net_ip4(0, 0, 0, 0),
		   o->have_mask ? o->mask : net_ip4(255, 255, 255, 0),
		   o->have_gateway ? o->gateway : 0,
		   o->have_dns ? o->dns : 0);
}

int net_dhcp_renew(void)
{
	struct dhcp_offer ack;

	if (!dhcp_lease.have_ip || !dhcp_lease.have_server)
		return -1;

	memset(&ack, 0, sizeof(ack));
	if (dhcp_send(DHCP_REQUEST, dhcp_lease.ip, dhcp_lease.server, 1) < 0)
		return -1;
	if (dhcp_wait(DHCP_ACK, &ack, 1500, NULL) < 0)
		return -1;
	if (!ack.have_ip)
		ack = dhcp_lease;

	dhcp_apply(&ack);
	dhcp_store(&ack);
	printk("dhcp: lease renewed %u.%u.%u.%u\n",
	       (unsigned int)(net_local_ip() & 0xff),
	       (unsigned int)((net_local_ip() >> 8) & 0xff),
	       (unsigned int)((net_local_ip() >> 16) & 0xff),
	       (unsigned int)((net_local_ip() >> 24) & 0xff));
	return 0;
}

int net_dhcp_release(void)
{
	if (!dhcp_lease.have_ip || !dhcp_lease.have_server)
		return -1;

	if (dhcp_send(DHCP_RELEASE, dhcp_lease.ip, dhcp_lease.server, 1) < 0)
		return -1;

	printk("dhcp: lease released %u.%u.%u.%u\n",
	       (unsigned int)(dhcp_lease.ip & 0xff),
	       (unsigned int)((dhcp_lease.ip >> 8) & 0xff),
	       (unsigned int)((dhcp_lease.ip >> 16) & 0xff),
	       (unsigned int)((dhcp_lease.ip >> 24) & 0xff));
	memset(&dhcp_lease, 0, sizeof(dhcp_lease));
	dhcp_lease_at = 0;
	net_set_ip(0, 0, 0, 0);
	return 0;
}

int net_dhcp_configure(void)
{
	struct dhcp_offer offer;
	struct dhcp_offer ack;
	u8 got;
	int attempt;

	if (!net_ready())
		return -1;

	for (attempt = 0; attempt < 3; attempt++) {
		memset(&offer, 0, sizeof(offer));
		got = 0;
		if (dhcp_send(DHCP_DISCOVER, 0, 0, 0) < 0)
			continue;

		if (dhcp_wait(DHCP_OFFER, &offer, 1500, &got) < 0)
			continue;
		if (!offer.have_ip)
			continue;

		/* Some servers (including QEMU slirp) answer DISCOVER with
		 * a full ACK instead of a separate OFFER. */
		if (got == DHCP_ACK) {
			dhcp_apply(&offer);
			dhcp_store(&offer);
			goto leased;
		}

		if (dhcp_send(DHCP_REQUEST, offer.ip,
			      offer.have_server ? offer.server : 0, 0) < 0)
			continue;

		memset(&ack, 0, sizeof(ack));
		if (dhcp_wait(DHCP_ACK, &ack, 1500, NULL) < 0)
			continue;

		dhcp_apply(&ack);
		if (ack.have_ip && !ack.have_gateway && offer.have_gateway)
			net_set_ip(ack.ip,
				   ack.have_mask ? ack.mask : offer.mask,
				   offer.gateway,
				   ack.have_dns ? ack.dns : offer.dns);
		if (!ack.have_ip)
			dhcp_apply(&offer);
		dhcp_store(ack.have_ip ? &ack : &offer);

leased:
		printk("dhcp: lease %u.%u.%u.%u\n",
		       (unsigned int)(net_local_ip() & 0xff),
		       (unsigned int)((net_local_ip() >> 8) & 0xff),
		       (unsigned int)((net_local_ip() >> 16) & 0xff),
		       (unsigned int)((net_local_ip() >> 24) & 0xff));
		return 0;
	}

	return -1;
}
