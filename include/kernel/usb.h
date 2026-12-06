/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_USB_H
#define _IRONOS_USB_H

void usb_probe(void);
int xhci_init(void);
void xhci_poll(void);
int xhci_keyboard_ready(void);
int xhci_mouse_ready(void);

#endif /* _IRONOS_USB_H */
