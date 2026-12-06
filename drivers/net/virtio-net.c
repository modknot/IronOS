/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/io.h>
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "virtio-net.h"

u16 virtio_io_base;
int virtio_ready;

static u8 mac_addr[ETH_ALEN];

static void virtio_get_mac(u8 mac[ETH_ALEN])
{
	memcpy(mac, mac_addr, ETH_ALEN);
}

static const struct netdev_ops virtio_ops = {
	.name = "virtio-net",
	.send = virtio_net_send_frame,
	.receive = virtio_net_receive,
	.get_mac = virtio_get_mac,
};

int virtio_net_init(void)
{
	u32 features;
	u32 guest;
	int i;

	if (virtio_net_pci_probe() < 0) {
		printk("net: no virtio-net device found\n");
		return -1;
	}

	virtio_net_pci_enable();

	/* Reset the device. */
	outb(0, virtio_io_base + 0x12);
	for (i = 0; i < 1000; i++)
		io_wait();

	outb(VIRTIO_STATUS_ACK, virtio_io_base + 0x12);
	outb(VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER, virtio_io_base + 0x12);

	features = inl(virtio_io_base + 0x00);
	guest = features & VIRTIO_NET_F_MAC;
	outl(guest, virtio_io_base + 0x04);

	outb(VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER |
	     VIRTIO_STATUS_FEATURES_OK, virtio_io_base + 0x12);
	if (!(inb(virtio_io_base + 0x12) & VIRTIO_STATUS_FEATURES_OK)) {
		/* Transitional device without FEATURES_OK support. */
		outb(VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER, virtio_io_base + 0x12);
		outl(0, virtio_io_base + 0x04);
	}

	if (virtio_net_ring_init() < 0) {
		printk("net: queue setup failed (rx %u, tx %u)\n",
		       (unsigned int)virtio_net_rx_qsz(),
		       (unsigned int)virtio_net_tx_qsz());
		outb(VIRTIO_STATUS_FAILED, virtio_io_base + 0x12);
		return -1;
	}

	virtio_net_read_mac(mac_addr);

	outb(VIRTIO_STATUS_ACK | VIRTIO_STATUS_DRIVER |
	     VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK,
	     virtio_io_base + 0x12);

	virtio_ready = 1;
	virtio_net_rx_fill();

	if (net_register_device(&virtio_ops) < 0) {
		printk("net: another device is already registered\n");
		virtio_ready = 0;
		return -1;
	}

	printk("net: virtio-net %02x:%02x:%02x:%02x:%02x:%02x queues %u/%u\n",
	       (unsigned int)mac_addr[0], (unsigned int)mac_addr[1],
	       (unsigned int)mac_addr[2], (unsigned int)mac_addr[3],
	       (unsigned int)mac_addr[4], (unsigned int)mac_addr[5],
	       (unsigned int)virtio_net_rx_qsz(),
	       (unsigned int)virtio_net_tx_qsz());

	return 0;
}
