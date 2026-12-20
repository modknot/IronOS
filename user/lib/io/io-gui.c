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
