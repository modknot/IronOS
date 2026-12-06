/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Register helpers: ERI, EPHY and PHY indirect access, MAC OCP, chip
 * reset, family detection and the 8168G pre-start sequence.
 */
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "rtl8168.h"

u32 rtl_eri_read(u16 addr)
{
	u32 cmd = RTL_ERIAR_MASK_1111 | (u32)addr;
	int i;

	rtl_write32(RTL_ERIAR, cmd);
	for (i = 0; i < 10000; i++) {
		if (rtl_read32(RTL_ERIAR) & RTL_ERIAR_FLAG)
			return rtl_read32(RTL_ERIDR);
	}

	return 0xffffffffu;
}

void rtl_eri_write(u16 addr, u32 mask, u32 value)
{
	u32 cmd = RTL_ERIAR_WRITE | mask | (u32)addr;
	int i;

	rtl_write32(RTL_ERIDR, value);
	rtl_write32(RTL_ERIAR, cmd);
	for (i = 0; i < 10000; i++) {
		if (!(rtl_read32(RTL_ERIAR) & RTL_ERIAR_FLAG))
			break;
	}
}

void rtl_eri_set_bits(u16 addr, u32 bits)
{
	u32 value = rtl_eri_read(addr);

	rtl_eri_write(addr, RTL_ERIAR_MASK_1111, value | bits);
}

void rtl_eri_clear_bits(u16 addr, u32 bits)
{
	u32 value = rtl_eri_read(addr);

	rtl_eri_write(addr, RTL_ERIAR_MASK_1111, value & ~bits);
}

u16 rtl_ephy_read(u8 reg)
{
	u32 value;
	int i;

	rtl_write32(RTL_EPHYAR, ((u32)reg & RTL_EPHYAR_REG_MASK) <<
		    RTL_EPHYAR_REG_SHIFT);
	for (i = 0; i < 10000; i++) {
		value = rtl_read32(RTL_EPHYAR);
		if (value & RTL_EPHYAR_FLAG)
			return (u16)(value & RTL_EPHYAR_DATA_MASK);
	}

	return 0xffff;
}

void rtl_ephy_write(u8 reg, u16 data)
{
	int i;

	rtl_write32(RTL_EPHYAR, RTL_EPHYAR_FLAG |
		    ((u32)reg & RTL_EPHYAR_REG_MASK) << RTL_EPHYAR_REG_SHIFT |
		    ((u32)data & RTL_EPHYAR_DATA_MASK));
	for (i = 0; i < 10000; i++) {
		if (!(rtl_read32(RTL_EPHYAR) & RTL_EPHYAR_FLAG))
			break;
	}
}

u16 rtl_phy_read(u8 reg)
{
	u32 value;
	int i;

	rtl_write32(RTL_PHYAR, ((u32)reg << 16) | 0x80000000u);
	for (i = 0; i < 1000; i++) {
		value = rtl_read32(RTL_PHYAR);
		if (!(value & 0x80000000u))
			return (u16)(value & 0xffff);
	}

	return 0xffff;
}

void rtl_phy_write(u8 reg, u16 data)
{
	u32 value;
	int i;

	rtl_write32(RTL_PHYAR, ((u32)reg << 16) | 0x80000000u |
		    (u32)(data & 0xffff));
	for (i = 0; i < 1000; i++) {
		value = rtl_read32(RTL_PHYAR);
		if (!(value & 0x80000000u))
			break;
	}
}

static u32 rtl_mac_ocp_read(u16 addr)
{
	rtl_write16(RTL_OCPAR, addr);
	return rtl_read32(RTL_OCPDR);
}

static void rtl_mac_ocp_write(u16 addr, u32 value)
{
	rtl_write16(RTL_OCPAR, addr);
	rtl_write32(RTL_OCPDR, value);
}

static void rtl_mac_ocp_modify(u16 addr, u32 mask, u32 value)
{
	u32 reg = rtl_mac_ocp_read(addr);

	rtl_mac_ocp_write(addr, (reg & ~mask) | value);
}

static void rtl_wait_txrx_empty(void)
{
	int i;

	for (i = 0; i < 1000; i++) {
		if (rtl_read32(RTL_TCR) & (1u << 11))
			break;
		timer_delay_ms(1);
	}

	for (i = 0; i < 1000; i++) {
		if ((rtl_read8(RTL_MCU) & 0x30) == 0x30)
			return;
		timer_delay_ms(1);
	}
}

static void rtl_wait_ll_ready(void)
{
	int i;

	for (i = 0; i < 1000; i++) {
		if (rtl_read8(RTL_MCU) & 0x02)
			return;
		timer_delay_ms(1);
	}
}

int rtl_reset(void)
{
	int i;

	rtl_write8(RTL_CFG9346, RTL_CFG_UNLOCK);
	rtl_write8(RTL_CR, RTL_CR_RESET);

	for (i = 0; i < 10000; i++) {
		if (!(rtl_read8(RTL_CR) & RTL_CR_RESET))
			return 0;
	}

	return -1;
}

int rtl_detect_chip(void)
{
	u32 txcfg = rtl_read32(RTL_TCR);

	if (txcfg == 0xffffffffu)
		return -1;

	rtl_chip_xid = (txcfg >> 20) & 0xfcfu;
	switch (rtl_chip_xid) {
	case 0x380:
		rtl_family = RTL_FAMILY_8168B;
		rtl_family_name = "RTL8168B/8111B";
		break;
	case 0x3c0:
	case 0x3c2:
	case 0x3c3:
	case 0x3c8:
	case 0x3c9:
		rtl_family = RTL_FAMILY_8168C;
		rtl_family_name = "RTL8168C/8111C";
		break;
	case 0x280:
	case 0x281:
		rtl_family = RTL_FAMILY_8168D;
		rtl_family_name = "RTL8168D/8111D";
		break;
	case 0x28a:
	case 0x28b:
		rtl_family = RTL_FAMILY_8168D;
		rtl_family_name = "RTL8168DP/8111DP";
		break;
	case 0x2c0:
	case 0x2c1:
	case 0x2c8:
		rtl_family = RTL_FAMILY_8168E;
		rtl_family_name = "RTL8168E/8111E";
		break;
	case 0x480:
	case 0x481:
	case 0x488:
		rtl_family = RTL_FAMILY_8168F;
		rtl_family_name = "RTL8168F/8111F";
		break;
	case 0x4c0:
	case 0x509:
	case 0x5c8:
		rtl_family = RTL_FAMILY_8168G;
		rtl_family_name = "RTL8168G/8111G";
		break;
	case 0x541:
	case 0x6c0:
		rtl_family = RTL_FAMILY_8168H;
		rtl_family_name = "RTL8168H/8111H";
		break;
	case 0x502:
	case 0x54a:
	case 0x54b:
		rtl_family = RTL_FAMILY_8168EP;
		rtl_family_name = "RTL8168EP/8111EP";
		break;
	default:
		rtl_family = RTL_FAMILY_UNKNOWN;
		rtl_family_name = "unknown 8168 variant";
		break;
	}

	printk("rtl8168: chip %s xid %03x\n", rtl_family_name,
	       (unsigned int)rtl_chip_xid);
	return 0;
}

void rtl_hw_init_8168g(void)
{
	u32 misc;
	u8 cmd;

	misc = rtl_read32(RTL_MISC);
	rtl_write32(RTL_MISC, misc | RTL_MISC_RXDV_GATED);
	timer_delay_ms(2);
	rtl_wait_txrx_empty();

	cmd = rtl_read8(RTL_CR);
	rtl_write8(RTL_CR, cmd & ~(RTL_CR_RX_ENABLE | RTL_CR_TX_ENABLE));
	timer_delay_ms(1);

	rtl_write8(RTL_MCU, rtl_read8(RTL_MCU) & ~0x80);

	rtl_mac_ocp_modify(0xe8de, 0x4000, 0x0000);
	rtl_wait_ll_ready();
	rtl_mac_ocp_modify(0xe8de, 0x0000, 0x8000);
	rtl_wait_ll_ready();
}
