/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/printk.h>
#include <kernel/sched.h>

static void worker_sleep(void)
{
	int i;

	for (i = 0; i < 5; i++) {
		printk("[worker-sleep] beat %d\n", i + 1);
		task_sleep_ms(500);
	}

	printk("[worker-sleep] done\n");
	task_exit();
}

static void worker_yield(void)
{
	int i;

	for (i = 0; i < 5; i++) {
		printk("[worker-yield] beat %d\n", i + 1);
		task_yield();
	}

	printk("[worker-yield] done\n");
	task_exit();
}

void sched_demo_start(void)
{
	task_create(worker_sleep, "worker-sleep");
	task_create(worker_yield, "worker-yield");
}
