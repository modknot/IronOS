/* SPDX-License-Identifier: GPL-2.0 */
#include "ironos_rt.h"
#include <ironos/io/io.h>

static const char *procs_state(unsigned int state)
{
	switch (state) {
	case 0:
		return "run";
	case 1:
		return "rdy";
	case 2:
		return "slp";
	case 3:
		return "dead";
	default:
		return "?";
	}
}

static int procs_dump(void)
{
	struct io_proc_info list[128];
	long count;
	long i;

	count = io_process_list(list, 128);
	if (count < 0) {
		rt_printf("procs: failed (%ld)\n", count);
		return -1;
	}
	rt_puts("  PID  PPID STATE   CPU(ms)  RSS(KiB) NAME\n");
	for (i = 0; i < count; i++) {
		struct io_proc_info *p = &list[i];

		rt_printf("%5lu %5lu %s %8llu %9llu %s\n",
			  (unsigned long)p->pid,
			  (unsigned long)p->parent_pid,
			  procs_state(p->state),
			  (unsigned long long)p->cpu_ticks,
			  (unsigned long long)p->rss_pages * 4UL,
			  p->name);
	}
	rt_printf("procs: %ld tasks\n", count);
	return 0;
}

int ironos_main(int argc, char **argv)
{
	int watch = 0;
	unsigned int limit = 0;
	unsigned int round = 0;
	unsigned int i;

	for (i = 1; i < (unsigned int)argc; i++) {
		if (!rt_strcmp(argv[i], "-w") || !rt_strcmp(argv[i], "--watch"))
			watch = 1;
		else if (!rt_strcmp(argv[i], "-n") && i + 1 < (unsigned int)argc) {
			int n = rt_atoi(argv[++i]);

			if (n > 0)
				limit = (unsigned int)n;
		}
	}
	for (;;) {
		if (procs_dump() < 0)
			return 1;
		round++;
		if (!watch || (limit && round >= limit))
			break;
		(void)io_sleep(1000);
	}
	return 0;
}