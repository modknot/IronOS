/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Application-processor bring-up through the real-mode SIPI trampoline.
 * User tasks stay on the BSP; kernel threads may be pulled by idle APs
 * through their per-CPU runqueues.
 */

#include <kernel/lapic.h>
#include <kernel/mm.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/smp.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define SMP_PARAM_PHYS	0x6000UL
#define SMP_TRAMP_PHYS	0x8000UL
#define SMP_TRAMP_PAGE	0x08

struct smp_boot_param {
	u32 cr3;
	u32 entry;
	u32 stack_top;
	u32 cpu_index;
	u32 cr4;
	u32 cr0;
	u32 efer;
};

struct smp_cpu smp_cpus[SMP_MAX_CPUS];
int smp_cpu_count = 1;

static u8 ap_stacks[SMP_MAX_CPUS][16384] __attribute__((aligned(16)));
static volatile u32 tlb_acks;
static volatile int probe_done;
static volatile int probe_cpu;

extern u8 smp_trampoline_blob_start[];
extern u8 smp_trampoline_blob_end[];
extern u64 kernel_cr3_save;
extern void arch_load_cpu_tables(void);

static inline void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
	__asm__ volatile("cpuid"
			 : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
			 : "a"(leaf), "c"(0));
}

u32 smp_cpu_index(void)
{
	u32 id = lapic_id();
	int i;

	for (i = 0; i < smp_cpu_count && i < SMP_MAX_CPUS; i++) {
		if (smp_cpus[i].apic_id == id)
			return (u32)i;
	}
	return 0;
}

int smp_online_count(void)
{
	int i, n = 0;

	for (i = 0; i < smp_cpu_count && i < SMP_MAX_CPUS; i++) {
		if (smp_cpus[i].online)
			n++;
	}
	return n;
}

void smp_tlb_flush_local(void)
{
	u64 cr3;

	__asm__ volatile("mov %%cr3, %0" : "=r"(cr3) :: "memory");
	__asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
}

static void smp_tlb_ipi(void)
{
	smp_tlb_flush_local();
	__sync_fetch_and_add(&tlb_acks, 1);
}

int smp_tlb_flush_all(void)
{
	int target, timeout = 50000000;

	if (!lapic_timer_available())
		return 0;
	tlb_acks = 0;
	__sync_synchronize();
	target = 0;
	for (int i = 0; i < smp_cpu_count && i < SMP_MAX_CPUS; i++) {
		if (!smp_cpus[i].online || smp_cpus[i].bsp)
			continue;
		target++;
		lapic_send_ipi(smp_cpus[i].apic_id, SMP_IPI_TLB);
	}
	smp_tlb_flush_local();
	while ((int)tlb_acks < target && timeout-- > 0)
		__asm__ volatile("pause" ::: "memory");
	return (int)tlb_acks;
}

void smp_send_resched(u32 cpu)
{
	if (cpu >= (u32)smp_cpu_count || cpu >= SMP_MAX_CPUS)
		return;
	if (!smp_cpus[cpu].online || smp_cpus[cpu].bsp)
		return;
	lapic_send_ipi(smp_cpus[cpu].apic_id, SMP_IPI_RESCHED);
}

static void smp_resched_ipi(void)
{
	if (sched_needs_resched())
		schedule();
}

static void smp_timer_handler(void)
{
	lapic_timer_start_vector(SMP_IPI_TIMER, lapic_timer_period());
	sched_tick();
	if (sched_needs_resched())
		schedule();
}

static void smp_probe_worker(void)
{
	probe_cpu = (int)smp_cpu_index();
	__sync_synchronize();
	probe_done = 1;
	task_exit();
}

void smp_ap_entry(u32 cpu_index)
{
	arch_load_cpu_tables();
	lapic_enable();
	smp_cpus[cpu_index].online = 1;
	__sync_synchronize();
	lapic_timer_start_vector(SMP_IPI_TIMER, lapic_timer_period());
	sched_enter_ap_cpu(cpu_index);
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
	rust_mm_reserve_pages(SMP_PARAM_PHYS, 4);
}

void smp_start_aps(void)
{
	struct smp_boot_param *param = (struct smp_boot_param *)(uintptr_t)SMP_PARAM_PHYS;
	u32 blob_len = (u32)(smp_trampoline_blob_end - smp_trampoline_blob_start);
	int online = 0;

	if (smp_cpu_count <= 1) {
		printk("smp: single CPU, AP bring-up skipped\n");
		return;
	}
	if (blob_len > 0x1000) {
		printk("smp: trampoline too large\n");
		return;
	}
	for (u32 i = 0; i < blob_len; i++)
		((u8 *)(uintptr_t)SMP_TRAMP_PHYS)[i] = smp_trampoline_blob_start[i];
	param->cr3 = (u32)(kernel_cr3_save & 0xffffffffu);
	param->entry = (u32)(uintptr_t)smp_ap_entry;
	{
		u32 lo, hi;
		u64 v;

		__asm__ volatile("mov %%cr4, %0" : "=r"(v));
		param->cr4 = (u32)v;
		__asm__ volatile("mov %%cr0, %0" : "=r"(v));
		param->cr0 = (u32)v;
		__asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi)
				 : "c"(0xc0000080));
		param->efer = lo & ~0x400u;
	}

	lapic_register_vector(SMP_IPI_RESCHED, smp_resched_ipi);
	lapic_register_vector(SMP_IPI_TLB, smp_tlb_ipi);
	lapic_register_vector(SMP_IPI_TIMER, smp_timer_handler);

	for (int i = 1; i < smp_cpu_count; i++) {
		u32 wait;

		sched_prepare_ap_cpu((u32)i);
		param->stack_top = (u32)(uintptr_t)(ap_stacks[i] + sizeof(ap_stacks[i]));
		param->cpu_index = (u32)i;
		__sync_synchronize();
		lapic_send_init(smp_cpus[i].apic_id);
		timer_delay_ms(10);
		lapic_send_sipi(smp_cpus[i].apic_id, SMP_TRAMP_PAGE);
		timer_delay_ms(1);
		lapic_send_sipi(smp_cpus[i].apic_id, SMP_TRAMP_PAGE);
		for (wait = 0; wait < 500 && !smp_cpus[i].online; wait++)
			timer_delay_ms(1);
		if (smp_cpus[i].online) {
			online++;
			printk("smp: cpu %d apic %u online\n", i,
			       (unsigned int)smp_cpus[i].apic_id);
		} else {
			printk("smp: cpu %d apic %u failed to start\n", i,
			       (unsigned int)smp_cpus[i].apic_id);
		}
	}

	if (online > 0) {
		int acks = smp_tlb_flush_all();

		printk("smp: TLB shootdown acks %d/%d\n", acks, online);
		probe_done = 0;
		probe_cpu = -1;
		task_create(smp_probe_worker, "smp-probe");
		for (int t = 0; t < 200 && !probe_done; t++)
			timer_delay_ms(1);
		if (probe_done)
			printk("smp: per-cpu runqueue ok, worker cpu %d\n",
			       probe_cpu);
		else
			printk("smp: per-cpu runqueue probe timed out\n");
	}
	printk("smp: %d CPU(s) online\n", online + 1);
}

void smp_print_info(void)
{
	printk("smp: detected %d CPU(s), %d online, BSP apic %u\n",
	       smp_cpu_count, smp_online_count(),
	       (unsigned int)smp_cpus[0].apic_id);
}
