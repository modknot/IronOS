/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/irq.h>
#include <kernel/keyboard.h>
#include <kernel/types.h>

#define KBD_DATA_PORT   0x60
#define KBD_STATUS_PORT 0x64

#define SC_LSHIFT 0x2a
#define SC_RSHIFT 0x36
#define SC_CAPSLOCK 0x3a

static const char keymap[128] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
	'\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
	0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\',
	'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ', 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	'-', 0, 0, 0, '+', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

static const char shift_keymap[128] = {
	0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
	'\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
	0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|',
	'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ', 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	'-', 0, 0, 0, '+', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

#define KBD_BUFFER_SIZE 256

static char kbd_buffer[KBD_BUFFER_SIZE];
static volatile unsigned int kbd_head;
static volatile unsigned int kbd_tail;

static int shift_down;
static int caps_lock;

static void keyboard_push(char c)
{
	unsigned int next = (kbd_head + 1) % KBD_BUFFER_SIZE;

	if (next == kbd_tail)
		return;

	kbd_buffer[kbd_head] = c;
	kbd_head = next;
}

int keyboard_getc(void)
{
	int c;

	if (kbd_tail == kbd_head)
		return -1;

	c = (unsigned char)kbd_buffer[kbd_tail];
	kbd_tail = (kbd_tail + 1) % KBD_BUFFER_SIZE;

	return c;
}

/* Used by the USB HID driver to inject decoded characters. */
void keyboard_feed(char c)
{
	keyboard_push(c);
}

static void keyboard_interrupt(void)
{
	u8 scancode = inb(KBD_DATA_PORT);
	char c;

	if (scancode & 0x80) {
		u8 released = scancode & 0x7f;

		if (released == SC_LSHIFT || released == SC_RSHIFT)
			shift_down = 0;
		return;
	}

	if (scancode == SC_LSHIFT || scancode == SC_RSHIFT) {
		shift_down = 1;
		return;
	}

	if (scancode == SC_CAPSLOCK) {
		caps_lock ^= 1;
		return;
	}

	c = shift_down ? shift_keymap[scancode] : keymap[scancode];

	if (!c)
		return;

	if (caps_lock && c >= 'a' && c <= 'z')
		c = (char)(c - 'a' + 'A');
	else if (caps_lock && c >= 'A' && c <= 'Z')
		c = (char)(c - 'A' + 'a');

	keyboard_push(c);
}

void keyboard_init(void)
{
	irq_set_handler(IRQ_KEYBOARD, keyboard_interrupt);
	irq_enable(IRQ_KEYBOARD);
}
