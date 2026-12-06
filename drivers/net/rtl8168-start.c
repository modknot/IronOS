/* SPDX-License-Identifier: GPL-2.0 */
/*
 * 8168G EPHY setup and the common transmit/receive enable path.
 */
#include <kernel/net.h>
#include <kernel/types.h>

#include "rtl8168.h"

static void rtl_ephy_init(const struct ephy_info *info, int count)
{
	int i;

	for (i = 0; i < count; i++) {
		u16 value = rtl_ephy_read(info[i].offset);

		rtl_ephy_write(info[i].offset,
			       (value & ~info[i].mask) | info[i].bits);
	}
}

static void rtl_start_8168g(void)
{
	static const struct ephy_info e_info_8168g_1[] = {
		{ 0x00, 0x0008, 0x0000 },
		{ 0x0c, 0x3ff0, 0x0820 },
		{ 0x1e, 0x0000, 0x0001 },
		{ 0x19, 0x8000, 0x0000 },
	};
	static const struct ephy_info e_info_8168g_2[] = {
		{ 0x00, 0x0008, 0x0000 },
		{ 0x0c, 0x3ff0, 0x0820 },
		{ 0x19, 0xffff, 0x7c00 },
		{ 0x1e, 0xffff, 0x20eb },
		{ 0x0d, 0xffff, 0x1666 },
		{ 0x00, 0xffff, 0x10a3 },
		{ 0x06, 0xffff, 0xf050 },
		{ 0x04, 0x0000, 0x0010 },
		{ 0x1d, 0x4000, 0x0000 },
	};
	u32 misc;
	u8 config3;

	rtl_eri_write(0xc8, RTL_ERIAR_MASK_1111,
		      (0x08u << 16) | 0x02u);
	rtl_eri_write(0xe8, RTL_ERIAR_MASK_1111,
		      (0x10u << 16) | 0x06u);
	rtl_eri_write(0xcc, RTL_ERIAR_MASK_0001, 0x38u);
	rtl_eri_write(0xd0, RTL_ERIAR_MASK_0001, 0x48u);

	rtl_eri_clear_bits(0xdc, 1u << 0);
	rtl_eri_set_bits(0xdc, 1u << 0);

	rtl_eri_write(0x2f8, RTL_ERIAR_MASK_0011, 0x1d8fu);

	misc = rtl_read32(RTL_MISC);
	rtl_write32(RTL_MISC, misc & ~RTL_MISC_RXDV_GATED);

	rtl_eri_write(0xc0, RTL_ERIAR_MASK_0011, 0x0000u);
	rtl_eri_write(0xb8, RTL_ERIAR_MASK_0011, 0x0000u);
	rtl_eri_write(0x2fc, RTL_ERIAR_MASK_1111,
		      (rtl_eri_read(0x2fc) & ~0x06u) | 0x01u);
	rtl_eri_clear_bits(0x1b0, 1u << 12);

	config3 = rtl_read8(RTL_CONFIG3);
	rtl_write8(RTL_CONFIG3, config3 & ~(1u << 1));

	if (rtl_chip_xid == 0x509)
		rtl_ephy_init(e_info_8168g_2,
			      sizeof(e_info_8168g_2) / sizeof(e_info_8168g_2[0]));
	else
		rtl_ephy_init(e_info_8168g_1,
			      sizeof(e_info_8168g_1) / sizeof(e_info_8168g_1[0]));
}

void rtl_start(void)
{
	u16 cplus;

	rtl_write8(RTL_CFG9346, RTL_CFG_UNLOCK);

	rtl_write8(RTL_CONFIG5, rtl_read8(RTL_CONFIG5) & ~0x01);
	rtl_write8(RTL_CONFIG2, rtl_read8(RTL_CONFIG2) & ~0x80);
	rtl_write8(RTL_CONFIG3, rtl_read8(RTL_CONFIG3) & ~0x03);

	rtl_write16(RTL_IMR, 0);
	rtl_write16(RTL_ISR, 0xffff);

	if (rtl_family == RTL_FAMILY_8168G)
		rtl_start_8168g();

	{
		u32 tcr = 0x03000700u;

		if (rtl_family >= RTL_FAMILY_8168E)
			tcr |= 1u << 7;
		rtl_write32(RTL_TCR, tcr);
	}

	if (rtl_family >= RTL_FAMILY_8168C) {
		u32 rcr = 0x0000c70eu;

		if (rtl_family >= RTL_FAMILY_8168G)
			rcr |= 1u << 11;
		rtl_write32(RTL_RCR, rcr);
	} else {
		rtl_write32(RTL_RCR, 0x0000e70eu);
	}

	rtl_write16(RTL_RMS, RX_BUFFER_SIZE);
	rtl_write8(RTL_MTPS, 0x3f);

	cplus = rtl_read16(RTL_CPLUSCMD);
	cplus = (u16)((cplus & ~0x3fu) | 0x28u);
	rtl_write16(RTL_CPLUSCMD, cplus);

	rtl_write_mac(rtl_mac_addr);

	rtl_phy_write(4, 0x01e1);
	rtl_phy_write(9, 0x0300);
	rtl_phy_write(0, 0x1200);

	rtl_write8(RTL_CFG9346, RTL_CFG_LOCK);
	__sync_synchronize();
	rtl_write8(RTL_CR, RTL_CR_RX_ENABLE | RTL_CR_TX_ENABLE);
}
