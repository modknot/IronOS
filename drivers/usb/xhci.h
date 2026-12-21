/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_XHCI_INTERNAL_H
#define _IRONOS_XHCI_INTERNAL_H

#include <asm/io.h>
#include <kernel/types.h>

#define PCI_CONFIG_ADDR 0xcf8
#define PCI_CONFIG_DATA 0xcfc
#define XHCI_CLASS 0x0c0330

#define TRB_NORMAL 1
#define TRB_SETUP 2
#define TRB_DATA 3
#define TRB_STATUS 4
#define TRB_ENABLE_SLOT 9
#define TRB_ADDRESS_DEVICE 11
#define TRB_CONFIGURE_EP 12
#define TRB_TRANSFER_EVENT 32
#define TRB_CMD_COMPLETE 33

struct trb {
	u64 param;
	u32 status;
	u32 control;
};

/* Keyboard device state. */
extern struct trb cmd_ring[256];
extern struct trb evt_ring[256];
extern struct trb ep0_ring[256];
extern struct trb ep1_ring[256];
extern u64 dcbaa[64];
extern u64 erst[2];
extern u8 input_ctx[2048];
extern u8 setup_buf[8];
extern u8 hid_buf[8];
extern u8 cfg_buf[256];

extern volatile u32 *mmio;
extern u32 op_base;
extern u32 db_base;
extern u32 rt_base;
extern u32 max_slots;
extern u32 max_ports;
extern u32 slot_id;
extern u8 port_speed;
extern u8 hid_ep_addr;
extern u16 hid_ep_mps;
extern u8 hid_ep_interval;
extern u8 hid_iface;
extern u32 ep0_idx;
extern u32 ep1_idx;
extern int ep1_busy;
extern int keyboard_ready;

extern u8 xhci_bus;
extern u8 xhci_dev;
extern u8 xhci_func;

/* Mouse device state. */
extern struct trb mep0_ring[256];
extern struct trb mep_ring[256];
extern u8 minput_ctx[2048];
extern u8 mhid_buf[8];
extern u32 mep0_idx;
extern u32 mep_idx;
extern u32 mslot_id;
extern u8 mep_addr;
extern u16 mep_mps;
extern u8 mep_interval;
extern u8 miface;
extern u8 mproto;
extern u8 mport_speed;
extern int mep_busy;
extern int mouse_ready;

static inline void delay_loops(u32 n)
{
	volatile u32 i;

	for (i = 0; i < n; i++)
		__asm__ volatile("pause");
}

static inline u32 mmio_read(u32 off)
{
	return mmio[off / 4];
}

static inline void mmio_write(u32 off, u32 val)
{
	mmio[off / 4] = val;
}

static inline u64 mmio_read64(u32 off)
{
	volatile u64 *p = (volatile u64 *)((volatile u8 *)mmio + off);

	return *p;
}

static inline void mmio_write64(u32 off, u64 val)
{
	volatile u64 *p = (volatile u64 *)((volatile u8 *)mmio + off);

	*p = val;
}

int event_poll(struct trb *out);
int wait_event(u32 type, struct trb *out);
int xhci_command(u64 param, u32 type, u8 slot, u32 *slot_out);
int xhci_control_xfer(u8 slot, u8 req_type, u8 req, u16 value, u16 index,
		      void *buf, u16 len);
int xhci_init_mouse(u32 port, u8 speed);
int xhci_init_msc(u32 port, u8 speed);
int xhci_msc_event_hook(const struct trb *ev);
int xhci_msc_ready(void);
void xhci_msc_disconnect(u32 port);
u64 xhci_msc_sectors(void);
int xhci_msc_read(u64 lba, u32 count, void *buf);
int xhci_msc_write(u64 lba, u32 count, const void *buf);

void xhci_poll(void);
void xhci_irq_setup(void);
void xhci_irq(void);
int xhci_mouse_ready(void);

#endif /* _IRONOS_XHCI_INTERNAL_H */
