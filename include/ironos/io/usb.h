/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_USB_H
#define _IRONOS_IO_USB_H

int xhci_keyboard_ready(void);
int xhci_mouse_ready(void);
void xhci_poll(void);

#endif /* _IRONOS_IO_USB_H */
