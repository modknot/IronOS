/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/irq.h>
#include <kernel/keyboard.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/types.h>

#define KBD_DATA_PORT   0x60
#define KBD_STATUS_PORT 0x64

#define SC_LSHIFT 0x2a
#define SC_RSHIFT 0x36
#define SC_CAPSLOCK 0x3a
#define SC_NUMLOCK 0x45

/* Scan code set 1, 16 entries per row, straight index into the code. */
static const char keymap[128] = {
	0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
	'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's',
	'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
	'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

static const char shift_keymap[128] = {
	0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
	'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0, 'A', 'S',
	'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
	'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/*
 * Numeric keypad, NumLock on.  Set 1 delivers these without an E0 prefix;
 * with NumLock off they are arrows/Home/End and produce no character.
 */
static const char keypad_keymap[128] = {
	[0x47] = '7', [0x48] = '8', [0x49] = '9', [0x4a] = '-',
	[0x4b] = '4', [0x4c] = '5', [0x4d] = '6', [0x4e] = '+',
	[0x4f] = '1', [0x50] = '2', [0x51] = '3',
	[0x52] = '0', [0x53] = '.',
};

#define KBD_BUFFER_SIZE 256

static char kbd_buffer[KBD_BUFFER_SIZE];
static volatile unsigned int kbd_head;
static volatile unsigned int kbd_tail;

static int shift_down;
static int ctrl_down;
static int caps_lock;
static int num_lock = 1;
extern int gui_keyboard_filter(char c) __attribute__((weak));
static int e0_prefix;
static int e1_skip;

static void keyboard_push(char c)
{
	unsigned int next = (kbd_head + 1) % KBD_BUFFER_SIZE;

	if (gui_keyboard_filter && gui_keyboard_filter(c))
		return;
	if (next == kbd_tail)
		return;

	kbd_buffer[kbd_head] = c;
	kbd_head = next;
	sched_wake_input();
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

	/* Pause/Break is E1 followed by five bytes; nothing there is text. */
	if (e1_skip) {
		e1_skip--;
		return;
	}

	if (scancode == 0xe0) {
		e0_prefix = 1;
		return;
	}

	if (scancode == 0xe1) {
		e1_skip = 5;
		return;
	}

	if (scancode & 0x80) {
		u8 released = scancode & 0x7f;

		e0_prefix = 0;
		if (released == SC_LSHIFT || released == SC_RSHIFT)
			shift_down = 0;
		if (released == 0x1d)
			ctrl_down = 0;
		return;
	}

	if (e0_prefix) {
		e0_prefix = 0;

		/* Keypad Enter and keypad slash share the main-key codes. */
		if (scancode == 0x1c)
			keyboard_push('\n');
		else if (scancode == 0x35)
			keyboard_push('/');
		return;
	}

	if (scancode == SC_LSHIFT || scancode == SC_RSHIFT) {
		shift_down = 1;
		return;
	}
	if (scancode == 0x1d) {
		ctrl_down = 1;
		return;
	}

	if (scancode == SC_CAPSLOCK) {
		caps_lock ^= 1;
		return;
	}

	if (scancode == SC_NUMLOCK) {
		num_lock ^= 1;
		return;
	}

	if (num_lock) {
		c = keypad_keymap[scancode];
		if (c) {
			keyboard_push(c);
			return;
		}
	}

	c = shift_down ? shift_keymap[scancode] : keymap[scancode];

	if (!c)
		return;

	if (caps_lock && c >= 'a' && c <= 'z')
		c = (char)(c - 'a' + 'A');
	else if (caps_lock && c >= 'A' && c <= 'Z')
		c = (char)(c - 'A' + 'a');
	if (ctrl_down) {
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 'a' + 1);
		else if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 1);
		else if (c == ' ')
			c = 0;
		else
			return;
	}
	keyboard_push(c);
}

/*
 * Boot-time coverage check.  A missing entry here means a key that cannot
 * be typed at all, which the QEMU key-injection test would otherwise only
 * catch one character at a time.
 */
void keyboard_selftest(void)
{
	static const char need_shift[] = "!@#$%^&*()_+{}|:\"<>?~";
	static const char need_pad[] = "0123456789+-.";
	int missing = 0;
	int i, k;

	for (i = 0; need_shift[i]; i++) {
		int found = 0;

		for (k = 0; k < 128; k++)
			if (shift_keymap[k] == need_shift[i]) {
				found = 1;
				break;
			}
		if (!found) {
			printk("kbd: missing shift '%c'\n", need_shift[i]);
			missing++;
		}
	}

	for (i = 0; need_pad[i]; i++) {
		int found = 0;

		for (k = 0; k < 128; k++)
			if (keypad_keymap[k] == need_pad[i]) {
				found = 1;
				break;
			}
		if (!found) {
			printk("kbd: missing keypad '%c'\n", need_pad[i]);
			missing++;
		}
	}

	if (keymap[0x37] != '*') {
		printk("kbd: missing keypad '*'\n");
		missing++;
	}

	if (missing)
		printk("kbd: selftest FAILED (%d missing)\n", missing);
	else
		printk("kbd: selftest ok shift=21 pad=15\n");
}

void keyboard_init(void)
{
	irq_set_handler(IRQ_KEYBOARD, keyboard_interrupt);
	irq_enable(IRQ_KEYBOARD);
	keyboard_selftest();
}
