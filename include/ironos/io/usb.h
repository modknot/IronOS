/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_USB_H
#define _IRONOS_IO_USB_H

#ifdef __cplusplus
extern "C" {
#endif

int xhci_keyboard_ready(void);
int xhci_mouse_ready(void);
void xhci_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_USB_H */
