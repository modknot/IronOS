/* SPDX-License-Identifier: GPL-2.0 */
/*
 * SMP foundation.  Enumerates logical CPUs with CPUID and records the BSP
 * local-APIC id.  Application-processor INIT/SIPI bring-up is not wired
 * yet; the scheduler continues to run on the BSP only.
 */

#include <kernel/printk.h>
#include <kernel/smp.h>
#include <kernel/types.h>

struct smp_cpu smp_cpus[SMP_MAX_CPUS];
int smp_cpu_count = 1;

static inline void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
	__asm__ volatile("cpuid"
			 : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
			 : "a"(leaf), "c"(0));
}

void smp_init(void)
{
	u32 a, b, c, d;
	u32 logical;
	u8 bsp_apic;

	cpuid(1, &a, &b, &c, &d);
	logical = (b >> 16) & 0xff;
	bsp_apic = (u8)((b >> 24) & 0xff);
	if (logical < 1)
		logical = 1;
	if (logical > SMP_MAX_CPUS)
		logical = SMP_MAX_CPUS;
	smp_cpu_count = (int)logical;
	for (int i = 0; i < SMP_MAX_CPUS; i++) {
		smp_cpus[i].apic_id = 0;
		smp_cpus[i].online = 0;
		smp_cpus[i].bsp = 0;
	}
	smp_cpus[0].apic_id = bsp_apic;
	smp_cpus[0].online = 1;
	smp_cpus[0].bsp = 1;
	for (int i = 1; i < smp_cpu_count; i++)
		smp_cpus[i].apic_id = bsp_apic + (u32)i;
}

void smp_print_info(void)
{
	printk("smp: detected %d CPU(s), BSP apic %u, AP bring-up pending\n",
	       smp_cpu_count, (unsigned int)smp_cpus[0].apic_id);
}