/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SMP_H
#define _IRONOS_SMP_H

#include <kernel/types.h>

#define SMP_MAX_CPUS 16

struct smp_cpu {
	u32 apic_id;
	int online;
	int bsp;
};

extern struct smp_cpu smp_cpus[SMP_MAX_CPUS];
extern int smp_cpu_count;

void smp_init(void);
void smp_print_info(void);

#endif /* _IRONOS_SMP_H */