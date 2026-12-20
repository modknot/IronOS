/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SMP_H
#define _IRONOS_SMP_H

#include <kernel/types.h>

#define SMP_MAX_CPUS 16
#define SMP_IPI_RESCHED 0x43
#define SMP_IPI_TLB 0x44
#define SMP_IPI_TIMER 0x45

struct smp_cpu {
	u32 apic_id;
	volatile int online;
	int bsp;
};

extern struct smp_cpu smp_cpus[SMP_MAX_CPUS];
extern int smp_cpu_count;

void smp_init(void);
void smp_start_aps(void);
void smp_print_info(void);
u32 smp_cpu_index(void);
int smp_online_count(void);
void smp_send_resched(u32 cpu);
int smp_tlb_flush_all(void);
void smp_tlb_flush_local(void);

#endif /* _IRONOS_SMP_H */
