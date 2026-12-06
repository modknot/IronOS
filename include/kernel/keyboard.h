/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_KEYBOARD_H
#define _IRONOS_KEYBOARD_H

void keyboard_init(void);
int keyboard_getc(void);
void keyboard_feed(char c);

void ps2_mouse_init(void);
int ps2_mouse_poll(void);

#endif /* _IRONOS_KEYBOARD_H */
