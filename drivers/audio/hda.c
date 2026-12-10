/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#include "hda-priv.h"

#define PCI_CONFIG_ADDR 0xcf8
#define PCI_CONFIG_DATA 0xcfc
#define HDA_PCI_CLASS 0x040300

volatile u8 *hda_mmio;
u8 hda_codec_addr;
u8 hda_afg;
u8 hda_pin;
u8 hda_dac;
u32 hda_sd_base;
u8 hda_path[HDA_MAX_PATH];
int hda_path_len;
int hda_ready_flag;

static u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

static void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	outl(val, PCI_CONFIG_DATA);
}

static int hda_find_pci(u8 *bus_out, u8 *dev_out, u8 *func_out,
			u32 *bar_out)
{
	unsigned int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev,
						    (u8)func, 0);
				u32 cls;
				u32 bar;

				if (id == 0 || id == 0xffffffff)
					continue;

				cls = pci_read32((u8)bus, (u8)dev,
						 (u8)func, 0x08) >> 8;
				if (cls != HDA_PCI_CLASS)
					continue;

				bar = pci_read32((u8)bus, (u8)dev,
						 (u8)func, 0x10);
				printk("hda: pci %x:%x.%x class %x bar0 %x\n",
				       bus, dev, func, cls, bar);
				if (bar & 0x1) {
					printk("hda: bar0 is not mmio\n");
					continue;
				}

				*bus_out = (u8)bus;
				*dev_out = (u8)dev;
				*func_out = (u8)func;
				*bar_out = bar & ~0xf;
				return 0;
			}
		}
	}

	return -1;
}

int hda_init(void)
{
	u8 bus, dev, func;
	u32 bar;
	u32 gcap;
	u32 gctl;
	u16 states;
	u32 i;
	u32 iss;

	if (hda_ready_flag)
		return 0;

	if (hda_find_pci(&bus, &dev, &func, &bar) < 0)
		return -1;

	/* Memory space and bus mastering are needed for CORB/RIRB and BDL. */
	pci_write32(bus, dev, func, 0x04,
		    pci_read32(bus, dev, func, 0x04) | 0x6);

	if (kernel_map_mmio(bar, 0x4000) != 0) {
		printk("hda: bar %llx has no mapping window\n",
		       (unsigned long long)bar);
		return -1;
	}

	hda_mmio = (volatile u8 *)(uintptr_t)bar;
	gcap = hda_read32(HDA_GCAP);
	iss = (gcap >> 8) & 0xf;
	hda_sd_base = HDA_SD_BASE + iss * HDA_SD_STRIDE;
	printk("hda: gcap %08x gctl %08x states %04x\n", gcap,
	       hda_read32(HDA_GCTL), hda_read16(HDA_STATESTS));
	printk("hda: output stream descriptor at %x\n", hda_sd_base);

	/* Follow the Linux link-reset sequence: bit 0 is reset#. */
	hda_write32(HDA_GCTL, hda_read32(HDA_GCTL) & ~HDA_GCTL_RESET);
	for (i = 0; i < 200; i++) {
		if (!(hda_read32(HDA_GCTL) & HDA_GCTL_RESET))
			break;
		timer_delay_ms(1);
	}
	timer_delay_ms(1);
	hda_write32(HDA_GCTL, hda_read32(HDA_GCTL) | HDA_GCTL_RESET);
	for (i = 0; i < 200; i++) {
		gctl = hda_read32(HDA_GCTL);

		if (gctl & HDA_GCTL_RESET)
			break;
		timer_delay_ms(1);
	}
	printk("hda: after reset gctl %08x states %04x\n",
	       hda_read32(HDA_GCTL), hda_read16(HDA_STATESTS));

	states = hda_read16(HDA_STATESTS);
	hda_codec_addr = 0;
	for (i = 0; i < 4; i++) {
		if (states & (1 << i)) {
			hda_codec_addr = (u8)i;
			break;
		}
	}

	if (hda_ring_init() < 0) {
		printk("hda: command ring init failed\n");
		return -1;
	}

	if (hda_codec_probe() < 0) {
		printk("hda: codec probe failed\n");
		return -1;
	}

	if (hda_codec_setup_output() < 0) {
		printk("hda: no usable output path\n");
		return -1;
	}

	hda_ready_flag = 1;
	printk("hda: codec %u afg %u, ready\n", hda_codec_addr, hda_afg);
	return 0;
}

int hda_ready(void)
{
	return hda_ready_flag;
}

void hda_print(void)
{
	printk("hda: codec %u afg %u pin %u dac %u path %d stream %x\n",
	       hda_codec_addr, hda_afg, hda_pin, hda_dac, hda_path_len,
	       hda_sd_base);
}

int hda_beep(u32 ms)
{
	if (!hda_ready_flag || !hda_dac)
		return -1;

	if (!ms)
		ms = 200;

	return hda_stream_play(ms);
}
