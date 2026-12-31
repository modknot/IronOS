/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>

long io_desktop_cmd(unsigned int cmd, const void *in, void *out,
		    size_t outlen)
{
	return ironos_desktop_cmd(cmd, in, out, outlen);
}

long io_display_info(struct io_display *out)
{
	if (!out)
		return -EINVAL;
	return ironos_display_info((struct ironos_display *)out);
}

void *io_display_map(void)
{
	return ironos_display_map();
}

long io_input_poll(struct io_input_event *events, size_t max)
{
	return ironos_input_poll((struct ironos_input_event *)events, max);
}

long io_input_wait(struct io_input_event *events, size_t max,
		   unsigned int wait_ms)
{
	return ironos_input_wait((struct ironos_input_event *)events, max,
				 wait_ms);
}

long io_input_inject(const struct io_input_event *ev)
{
	return ironos_input_inject((const struct ironos_input_event *)ev);
}

long io_clipboard_set(const char *text)
{
	size_t len = 0;

	if (!text)
		return -EINVAL;
	while (len < 4096 && text[len])
		len++;
	return ironos_clip_set(text, len);
}

long io_clipboard_get(char *buf, size_t cap)
{
	return ironos_clip_get(buf, cap);
}

long io_clipboard_clear(void)
{
	return ironos_clip_set("", 0);
}
