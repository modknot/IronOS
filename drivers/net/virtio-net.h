/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_VIRTIO_NET_H
#define _IRONOS_VIRTIO_NET_H

#include <kernel/types.h>

#define VIRTIO_PCI_VENDOR	0x1af4
#define VIRTIO_NET_DEVICE	0x1000
#define VIRTIO_NET_DEVICE_MODERN 0x1041

#define VIRTIO_STATUS_ACK	0x01
#define VIRTIO_STATUS_DRIVER	0x02
#define VIRTIO_STATUS_DRIVER_OK	0x04
#define VIRTIO_STATUS_FEATURES_OK 0x08
#define VIRTIO_STATUS_FAILED	0x80

#define VIRTIO_NET_F_MAC	(1u << 5)

#define VRING_DESC_F_WRITE	0x2

#define VNET_HDR_LEN		10
#define RX_BUFFERS		64
#define TX_BUFFERS		8
#define RX_BUFFER_SIZE		2048
#define TX_BUFFER_SIZE		2048

struct vring_desc {
	u64 addr;
	u32 len;
	u16 flags;
	u16 next;
} __attribute__((packed));

struct vring_used_elem {
	u32 id;
	u32 len;
} __attribute__((packed));

struct vring_used {
	u16 flags;
	u16 idx;
	struct vring_used_elem ring[];
} __attribute__((packed));

struct vnet_hdr {
	u8 flags;
	u8 gso_type;
	u16 hdr_len;
	u16 gso_size;
	u16 csum_start;
	u16 csum_offset;
} __attribute__((packed));

extern u16 virtio_io_base;
extern int virtio_ready;

/* PCI side (virtio-net-pci.c). */
int virtio_net_pci_probe(void);
void virtio_net_pci_enable(void);
void virtio_net_read_mac(u8 mac[6]);

/* Legacy split-ring engine (virtio-net-ring.c). */
int virtio_net_ring_init(void);
u16 virtio_net_rx_qsz(void);
u16 virtio_net_tx_qsz(void);
void virtio_net_rx_fill(void);
int virtio_net_receive(const u8 **frame, u32 *len);
int virtio_net_send_frame(const void *frame, u32 len);

#endif /* _IRONOS_VIRTIO_NET_H */
