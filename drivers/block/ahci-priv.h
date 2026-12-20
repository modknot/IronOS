/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_AHCI_PRIV_H
#define _IRONOS_AHCI_PRIV_H

#include <kernel/block.h>
#include <kernel/types.h>

#define PCI_CONFIG_ADDR	0xcf8
#define PCI_CONFIG_DATA	0xcfc
#define AHCI_CLASS	0x010601

#define ATA_READ_DMA_EXT	0x25
#define ATA_WRITE_DMA_EXT	0x35
#define ATA_FLUSH_CACHE_EXT	0xea
#define ATA_IDENTIFY		0xec

#define AHCI_SLOTS		32

#define HBA_CAP		0x00
#define HBA_GHC		0x04
#define HBA_PI		0x0c
#define HBA_BOH		0x14
#define HBA_AHCI	0x18

#define PORT_BASE(p)	(0x100 + (p) * 0x80)
#define PX_CLB		0x00
#define PX_CLBU		0x04
#define PX_FB		0x08
#define PX_FBU		0x0c
#define PX_IS		0x10
#define PX_IE		0x14
#define PX_CMD		0x18
#define PX_TFD		0x20
#define PX_SIG		0x24
#define PX_SSTS		0x28
#define PX_SCTL		0x2c
#define PX_SERR		0x30
#define PX_SACT		0x34
#define PX_CI		0x38

extern volatile u32 *abar;
extern u32 port_num;
extern u32 port_base;
extern u8 clb[1024];
extern u8 fis[256];
extern u8 ahci_cts[AHCI_SLOTS][1024];
extern u8 ahci_pci_bus;
extern u8 ahci_pci_dev;
extern u8 ahci_pci_func;
extern volatile u32 ahci_irq_count;
extern u8 idbuf[512];

u32 r32(u32 off);
void w32(u32 off, u32 val);
void delay_loops(u32 n);
u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off);
void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val);
u64 find_ahci(u8 *bus_out, u8 *dev_out, u8 *func_out);
int wait_idle(u32 bit, int set);
int ahci_command(u64 lba, u32 count, void *buf, int is_write);
int ahci_flush(void);

void ahci_irq_setup(void);

#endif /* _IRONOS_AHCI_PRIV_H */
