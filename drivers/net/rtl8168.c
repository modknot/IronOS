/* SPDX-License-Identifier: GPL-2.0 */
/*
 * RTL8168/8111: PCI probe, MAC and netdev registration.
 */
#include <asm/io.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "rtl8168.h"

#define PCI_CONFIG_ADDR	0xcf8
#define PCI_CONFIG_DATA	0xcfc

static u32 pci_cfg_read(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

static void pci_cfg_write(u8 bus, u8 dev, u8 func, u8 off, u32 value)
{
	u32 addr = 0x80000000u | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	outl(value, PCI_CONFIG_DATA);
}

volatile u8 *rtl_mmio;
u8 rtl_pci_bus;
u8 rtl_pci_dev;
u8 rtl_pci_func;
u8 rtl_mac_addr[ETH_ALEN];
int rtl_ready;
enum rtl_family rtl_family;
const char *rtl_family_name = "unknown";
u32 rtl_chip_xid;

static int rtl_probe_pci(void)
{
	int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u16 vendor = (u16)pci_cfg_read(bus, dev, func, 0x00);
				u16 device = (u16)(pci_cfg_read(bus, dev, func, 0x00) >> 16);

				if (vendor != RTL_VENDOR || device != RTL_DEVICE_8168)
					continue;

				rtl_pci_bus = (u8)bus;
				rtl_pci_dev = (u8)dev;
				rtl_pci_func = (u8)func;
				printk("rtl8168: pci %02x:%02x.%u\n",
				       rtl_pci_bus, rtl_pci_dev, rtl_pci_func);
				return 0;
			}
		}
	}

	return -1;
}

static void rtl_enable_pci(void)
{
	u32 bar;
	u32 cmd;
	u64 base;

	cmd = pci_cfg_read(rtl_pci_bus, rtl_pci_dev, rtl_pci_func, 0x04);
	cmd |= 0x0006;
	cmd |= 1u << 10;
	pci_cfg_write(rtl_pci_bus, rtl_pci_dev, rtl_pci_func, 0x04, cmd);

	bar = pci_cfg_read(rtl_pci_bus, rtl_pci_dev, rtl_pci_func, 0x10);
	if ((bar & 0x6) == 0x4) {
		u32 high = pci_cfg_read(rtl_pci_bus, rtl_pci_dev,
					rtl_pci_func, 0x14);

		base = ((u64)high << 32) | (u64)(bar & ~0xfu);
	} else {
		base = (u64)(bar & ~0xfu);
	}

	if (kernel_map_mmio(base, 0x100) != 0) {
		rtl_mmio = 0;
		return;
	}

	rtl_mmio = (volatile u8 *)(uintptr_t)base;
}


static int rtl_mac_valid(const u8 *mac)
{
	u32 first = ((u32)mac[0] << 16) | ((u32)mac[1] << 8) | mac[2];
	u32 last = ((u32)mac[3] << 16) | ((u32)mac[4] << 8) | mac[5];

	if (first == 0 && last == 0)
		return 0;
	if (first == 0x00e04c)
		return 0;
	if (mac[0] & 0x01)
		return 0;
	return 1;
}

static void rtl_read_mac(void)
{
	u32 lo = rtl_read32(RTL_IDR0);
	u32 hi = rtl_read32(RTL_IDR4);

	rtl_mac_addr[0] = (u8)(lo & 0xff);
	rtl_mac_addr[1] = (u8)((lo >> 8) & 0xff);
	rtl_mac_addr[2] = (u8)((lo >> 16) & 0xff);
	rtl_mac_addr[3] = (u8)((lo >> 24) & 0xff);
	rtl_mac_addr[4] = (u8)(hi & 0xff);
	rtl_mac_addr[5] = (u8)((hi >> 8) & 0xff);
}

void rtl_write_mac(const u8 mac[ETH_ALEN])
{
	rtl_write32(RTL_IDR0, (u32)mac[0] | ((u32)mac[1] << 8) |
		    ((u32)mac[2] << 16) | ((u32)mac[3] << 24));
	rtl_write32(RTL_IDR4, (u32)mac[4] | ((u32)mac[5] << 8));
}

static void rtl_get_mac(u8 mac[ETH_ALEN])
{
	memcpy(mac, rtl_mac_addr, ETH_ALEN);
}

static int rtl_wait_link(void)
{
	int i;

	for (i = 0; i < 500; i++) {
		u16 bmsr = rtl_phy_read(1);

		if (bmsr != 0xffff && (bmsr & 0x0004))
			return 0;
		timer_delay_ms(10);
	}

	return -1;
}

static const struct netdev_ops rtl_ops = {
	.name = "rtl8168",
	.send = rtl_send,
	.receive = rtl_receive,
	.get_mac = rtl_get_mac,
};

int rtl8168_init(void)
{
	rtl_ready = 0;
	rtl_family = RTL_FAMILY_UNKNOWN;

	if (rtl_probe_pci() < 0)
		return -1;

	rtl_enable_pci();
	if (!rtl_mmio)
		return -1;

	if (rtl_detect_chip() < 0) {
		printk("rtl8168: chip id read failed\n");
		return -1;
	}

	if (rtl_family == RTL_FAMILY_8168G)
		rtl_hw_init_8168g();

	if (rtl_reset() < 0) {
		printk("rtl8168: reset timeout\n");
		return -1;
	}

	rtl_read_mac();
	if (!rtl_mac_valid(rtl_mac_addr)) {
		rtl_mac_addr[0] = 0x02;
		rtl_mac_addr[1] = 0x49;
		rtl_mac_addr[2] = 0x52;
		rtl_mac_addr[3] = 0x4f;
		rtl_mac_addr[4] = 0x53;
		rtl_mac_addr[5] = 0x01;
		printk("rtl8168: invalid MAC, using local address\n");
	}

	rtl_setup_rings();
	rtl_start();
	rtl_ready = 1;

	if (rtl_wait_link() < 0)
		printk("rtl8168: link down, DHCP may fail\n");
	else
		printk("rtl8168: link up\n");

	if (net_register_device(&rtl_ops) < 0) {
		rtl_ready = 0;
		return -1;
	}

	printk("rtl8168: %02x:%02x:%02x:%02x:%02x:%02x\n",
	       rtl_mac_addr[0], rtl_mac_addr[1], rtl_mac_addr[2],
	       rtl_mac_addr[3], rtl_mac_addr[4], rtl_mac_addr[5]);

	return 0;
}
