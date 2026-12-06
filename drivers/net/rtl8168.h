/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_RTL8168_H
#define _IRONOS_RTL8168_H

#include <kernel/net.h>
#include <kernel/types.h>

#define RTL_VENDOR		0x10ec
#define RTL_DEVICE_8168		0x8168

#define RTL_IDR0		0x00
#define RTL_IDR4		0x04
#define RTL_TNPDS		0x20
#define RTL_TNPDS_H		0x24
#define RTL_CR			0x37
#define RTL_TPPOLL		0x38
#define RTL_IMR			0x3c
#define RTL_ISR			0x3e
#define RTL_TCR			0x40
#define RTL_RCR			0x44
#define RTL_CFG9346		0x50
#define RTL_CONFIG1		0x52
#define RTL_CONFIG2		0x53
#define RTL_CONFIG3		0x54
#define RTL_CONFIG5		0x56
#define RTL_PHYAR		0x60
#define RTL_ERIDR		0x70
#define RTL_ERIAR		0x74
#define RTL_EPHYAR		0x80
#define RTL_GPHY_OCP		0xb8
#define RTL_OCPDR		0xb0
#define RTL_OCPAR		0xb4
#define RTL_MCU			0xd3
#define RTL_RMS			0xda
#define RTL_CPLUSCMD		0xe0
#define RTL_RDSAR		0xe4
#define RTL_RDSAR_H		0xe8
#define RTL_MTPS		0xec
#define RTL_MISC		0xf0

#define RTL_CR_RESET		0x10
#define RTL_CR_RX_ENABLE	0x08
#define RTL_CR_TX_ENABLE	0x04

#define RTL_CFG_UNLOCK		0xc0
#define RTL_CFG_LOCK		0x00

#define RTL_ERIAR_FLAG		0x80000000u
#define RTL_ERIAR_WRITE		0x80000000u
#define RTL_ERIAR_MASK_0001	0x00001000u
#define RTL_ERIAR_MASK_0011	0x00003000u
#define RTL_ERIAR_MASK_1111	0x0000f000u

#define RTL_EPHYAR_FLAG	0x80000000u
#define RTL_EPHYAR_WRITE	0x80000000u
#define RTL_EPHYAR_REG_MASK	0x1fu
#define RTL_EPHYAR_REG_SHIFT	16
#define RTL_EPHYAR_DATA_MASK	0xffffu

#define RTL_GPHYAR_FLAG	0x80000000u
#define RTL_OCP_STD_PHY_BASE	0xa400u

#define RTL_MISC_RXDV_GATED	(1u << 19)

#define RTL_DESC_OWN		0x80000000u
#define RTL_DESC_EOR		0x40000000u
#define RTL_DESC_FS		0x20000000u
#define RTL_DESC_LS		0x10000000u
#define RTL_RX_LEN_MASK		0x3fffu

#define TX_DESC_COUNT		8
#define RX_DESC_COUNT		64
#define TX_BUFFER_SIZE		1536
#define RX_BUFFER_SIZE		2048

struct rtl_desc {
	u32 opts1;
	u32 opts2;
	u64 addr;
} __attribute__((packed));

struct ephy_info {
	u8 offset;
	u16 mask;
	u16 bits;
};

enum rtl_family {
	RTL_FAMILY_UNKNOWN,
	RTL_FAMILY_8168B,
	RTL_FAMILY_8168C,
	RTL_FAMILY_8168D,
	RTL_FAMILY_8168E,
	RTL_FAMILY_8168F,
	RTL_FAMILY_8168G,
	RTL_FAMILY_8168H,
	RTL_FAMILY_8168EP,
};

extern volatile u8 *rtl_mmio;
extern u8 rtl_pci_bus;
extern u8 rtl_pci_dev;
extern u8 rtl_pci_func;
extern u8 rtl_mac_addr[ETH_ALEN];
extern int rtl_ready;
extern enum rtl_family rtl_family;
extern const char *rtl_family_name;
extern u32 rtl_chip_xid;

static inline u8 rtl_read8(u16 off)
{
	return *(volatile u8 *)(rtl_mmio + off);
}

static inline u16 rtl_read16(u16 off)
{
	return *(volatile u16 *)(rtl_mmio + off);
}

static inline u32 rtl_read32(u16 off)
{
	return *(volatile u32 *)(rtl_mmio + off);
}

static inline void rtl_write8(u16 off, u8 value)
{
	*(volatile u8 *)(rtl_mmio + off) = value;
}

static inline void rtl_write16(u16 off, u16 value)
{
	*(volatile u16 *)(rtl_mmio + off) = value;
}

static inline void rtl_write32(u16 off, u32 value)
{
	*(volatile u32 *)(rtl_mmio + off) = value;
}

/* Hardware access functions implemented in rtl8168-hw.c. */
u32 rtl_eri_read(u16 addr);
void rtl_eri_write(u16 addr, u32 mask, u32 value);
void rtl_eri_set_bits(u16 addr, u32 bits);
void rtl_eri_clear_bits(u16 addr, u32 bits);
u16 rtl_ephy_read(u8 reg);
void rtl_ephy_write(u8 reg, u16 data);
u16 rtl_phy_read(u8 reg);
void rtl_phy_write(u8 reg, u16 data);
int rtl_reset(void);
int rtl_detect_chip(void);
void rtl_write_mac(const u8 mac[ETH_ALEN]);

/* Start-up sequence implemented in rtl8168-start.c. */
void rtl_hw_init_8168g(void);
void rtl_start(void);

/* Descriptor rings implemented in rtl8168-ring.c. */
void rtl_setup_rings(void);
int rtl_send(const void *frame, u32 len);
int rtl_receive(const u8 **frame, u32 *len);

#endif /* _IRONOS_RTL8168_H */
