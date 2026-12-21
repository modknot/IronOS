/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USB_H
#define _IRONOS_USB_H

void usb_probe(void);
int xhci_init(void);
void xhci_poll(void);
int xhci_keyboard_ready(void);
int xhci_mouse_ready(void);
int xhci_msc_ready(void);
u64 xhci_msc_sectors(void);
int xhci_msc_read(u64 lba, u32 count, void *buf);
int xhci_msc_write(u64 lba, u32 count, const void *buf);

/* USB FAT32 mount at /usb (fs/usb/usb-fat32.c). */
int usb_fat32_mount(void);
void xhci_hotplug_poll(void);
void xhci_msc_disconnect(u32 port);
int usb_fat32_ready(void);

#endif /* _IRONOS_USB_H */
