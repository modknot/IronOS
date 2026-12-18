/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/boottime.h>
#include <kernel/printk.h>
#include <kernel/timer.h>

#define BOOT_STAGE_MAX 16

static const char *stage_name[BOOT_STAGE_MAX];
static u64 stage_ms[BOOT_STAGE_MAX];
static unsigned int stage_count;
static u64 stage_origin;
static u64 stage_ticks_per_ms;
static int boot_time_ready;

void boot_time_init(void)
{
	if (boot_time_ready)
		return;
	stage_ticks_per_ms = timer_tsc_per_ms();
	stage_origin = timer_tsc_now();
	boot_time_ready = 1;
}

void boot_stage(const char *name)
{
	u64 now;

	if (!boot_time_ready)
		boot_time_init();
	now = (timer_tsc_now() - stage_origin) / stage_ticks_per_ms;
	if (stage_count >= BOOT_STAGE_MAX)
		return;
	stage_name[stage_count] = name;
	stage_ms[stage_count] = now;
	stage_count++;
}

u64 boot_elapsed_ms(void)
{
	if (!boot_time_ready)
		boot_time_init();
	if (!stage_count)
		return (timer_tsc_now() - stage_origin) / stage_ticks_per_ms;
	return stage_ms[stage_count - 1];
}

void boot_time_print(void)
{
	unsigned int i;

	printk("boot timing (ms since kernel entry):\n");
	for (i = 0; i < stage_count; i++)
		printk("  %-14s %llu ms\n", stage_name[i],
		       (unsigned long long)stage_ms[i]);
	if (!stage_count)
		printk("  no stages recorded\n");
}