/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/input.h>
#include <kernel/keyboard.h>
#include <kernel/sched.h>
#include <kernel/string.h>

#define INPUT_MOUSE_QUEUE 128

static struct ironos_input_event mouse_queue[INPUT_MOUSE_QUEUE];
#define INPUT_INJECT_QUEUE 64
static struct ironos_input_event inject_queue[INPUT_INJECT_QUEUE];
static u32 inject_head;
static u32 inject_count;
static u32 mouse_head;
static u32 mouse_tail;
static u32 mouse_count;
static int claimed;

void input_init(void)
{
	mouse_head = 0;
	mouse_tail = 0;
	mouse_count = 0;
	inject_head = 0;
	inject_count = 0;
	claimed = 0;
}

void input_mouse_push_wheel(s8 dx, s8 dy, u8 buttons, s8 wheel)
{
	struct ironos_input_event *ev;

	if (mouse_count >= INPUT_MOUSE_QUEUE)
		return;
	ev = &mouse_queue[mouse_head];
	ev->type = IRONOS_INPUT_MOUSE;
	ev->a = dx;
	ev->b = dy;
	ev->c = (int32_t)((buttons & 0xff) | ((u32)(u8)wheel << 8));
	mouse_head = (mouse_head + 1) % INPUT_MOUSE_QUEUE;
	mouse_count++;
	sched_wake_input();
}

void input_mouse_push(s8 dx, s8 dy, u8 buttons)
{
	input_mouse_push_wheel(dx, dy, buttons, 0);
}

int input_inject(const struct ironos_input_event *ev)
{
	u32 tail;

	if (!ev || inject_count >= INPUT_INJECT_QUEUE)
		return -1;
	tail = (inject_head + inject_count) % INPUT_INJECT_QUEUE;
	inject_queue[tail] = *ev;
	inject_count++;
	sched_wake_input();
	return 0;
}

int input_desktop_claimed(void)
{
	return claimed;
}

int input_poll(struct ironos_input_event *out, size_t max)
{
	size_t n = 0;

	if (!claimed)
		claimed = 1;
	while (n < max && inject_count) {
		out[n++] = inject_queue[inject_head];
		inject_head = (inject_head + 1) % INPUT_INJECT_QUEUE;
		inject_count--;
	}
	while (n < max && mouse_count) {
		out[n++] = mouse_queue[mouse_tail];
		mouse_tail = (mouse_tail + 1) % INPUT_MOUSE_QUEUE;
		mouse_count--;
	}
	while (n < max) {
		int c = keyboard_getc();

		if (c < 0)
			break;
		out[n].type = IRONOS_INPUT_KEY;
		out[n].a = c;
		out[n].b = 0;
		out[n].c = 0;
		n++;
	}
	return (int)n;
}