/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/lapic.h>
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define LAPIC_ID		0x20
#define LAPIC_EOI		0xb0
#define LAPIC_SVR		0xf0
#define LAPIC_TPR		0x80
#define LAPIC_LVT0		0x350
#define LAPIC_LVT1		0x360
#define LAPIC_ICR_LO		0x300
#define LAPIC_ICR_HI		0x310
#define LAPIC_LVT_TIMER		0x320
#define LAPIC_TIMER_INIT	0x380
#define LAPIC_TIMER_CUR		0x390
#define LAPIC_TIMER_DIV		0x3e0

#define MSR_APIC_BASE		0x1b
#define MSR_EFER		0xc0000080

#define APIC_ENABLE		0x800

static volatile u32 *lapic = (volatile u32 *)(uintptr_t)LAPIC_APIC_BASE;
static lapic_handler_t handlers[LAPIC_VECTOR_COUNT];
static int enabled;
static u64 timer_period;

static inline u32 lapic_read(u32 reg)
{
	return lapic[reg / 4];
}

static inline void lapic_write(u32 reg, u32 value)
{
	lapic[reg / 4] = value;
}

static u64 rdmsr(u32 msr)
{
	u32 lo, hi;

	__asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
	return ((u64)hi << 32) | lo;
}

static void wrmsr(u32 msr, u64 value)
{
	u32 lo = (u32)value;
	u32 hi = (u32)(value >> 32);

	__asm__ volatile("wrmsr" : : "a"(lo), "d"(hi), "c"(msr));
}

void lapic_enable(void)
{
	wrmsr(MSR_APIC_BASE, (rdmsr(MSR_APIC_BASE) & 0xfffff000ULL) |
				  APIC_ENABLE);
	lapic_write(LAPIC_SVR, 0x100 | 0xff);
	lapic_write(LAPIC_TPR, 0);
	lapic_write(LAPIC_LVT0, 0x700);
	lapic_write(LAPIC_LVT1, 0x400);
	enabled = 1;
}

void lapic_init(void)
{
	if (enabled)
		return;
	lapic_enable();
	printk("lapic: enabled apic %u\n", (unsigned int)(lapic_read(LAPIC_ID) >> 24));
}

void lapic_eoi(void)
{
	if (enabled)
		lapic_write(LAPIC_EOI, 0);
}

u32 lapic_id(void)
{
	return lapic_read(LAPIC_ID) >> 24;
}

void lapic_register_vector(u8 vector, lapic_handler_t handler)
{
	if (vector >= LAPIC_VECTOR_BASE &&
	    vector < LAPIC_VECTOR_BASE + LAPIC_VECTOR_COUNT)
		handlers[vector - LAPIC_VECTOR_BASE] = handler;
}

void lapic_dispatch(u64 vector)
{
	lapic_handler_t handler;

	if (vector < LAPIC_VECTOR_BASE ||
	    vector >= LAPIC_VECTOR_BASE + LAPIC_VECTOR_COUNT) {
		lapic_eoi();
		return;
	}
	handler = handlers[vector - LAPIC_VECTOR_BASE];
	/* Acknowledge before the handler: the timer path may switch tasks. */
	lapic_eoi();
	if (handler)
		handler();
}

static void lapic_wait_icr_idle(void)
{
	u32 spins = 1000000;

	while ((lapic_read(LAPIC_ICR_LO) & (1u << 12)) && spins--)
		__asm__ volatile("pause");
}

static void lapic_write_icr(u32 high, u32 low)
{
	lapic_write(LAPIC_ICR_HI, high);
	lapic_write(LAPIC_ICR_LO, low);
	lapic_wait_icr_idle();
}

void lapic_send_ipi(u32 apic_id, u8 vector)
{
	lapic_write_icr(apic_id << 24, vector);
}

void lapic_broadcast_ipi(u8 vector)
{
	lapic_write_icr(0, 0x80000 | vector);
}

void lapic_send_init(u32 apic_id)
{
	lapic_write_icr(apic_id << 24, 0x4500);
	timer_delay_ms(10);
	lapic_write_icr(apic_id << 24, 0x8500);
}

void lapic_send_sipi(u32 apic_id, u8 page)
{
	lapic_write_icr(apic_id << 24, 0x4600 | page);
}

int lapic_timer_available(void)
{
	return timer_period != 0;
}

u64 lapic_timer_period(void)
{
	return timer_period;
}

void lapic_timer_start_vector(u8 vector, u64 count)
{
	lapic_write(LAPIC_TIMER_DIV, 0xb);
	lapic_write(LAPIC_LVT_TIMER, vector);
	lapic_write(LAPIC_TIMER_INIT, (u32)count);
}

void lapic_timer_start(u64 count)
{
	lapic_timer_start_vector(LAPIC_TIMER_VECTOR, count);
}

int lapic_timer_calibrate(void)
{
	u32 start;
	u32 end;
	u64 delta;

	if (!enabled)
		lapic_enable();
	lapic_write(LAPIC_LVT_TIMER, 1u << 16);
	lapic_write(LAPIC_TIMER_DIV, 0xb);
	lapic_write(LAPIC_TIMER_INIT, 0xffffffffu);
	start = lapic_read(LAPIC_TIMER_CUR);
	timer_delay_ms(10);
	end = lapic_read(LAPIC_TIMER_CUR);
	lapic_write(LAPIC_TIMER_INIT, 0);
	delta = start >= end ? (u64)(start - end) : (u64)(0xffffffffu - end + start);
	if (delta < 10000)
		return -1;
	timer_period = delta / 10;
	if (!timer_period)
		timer_period = 1;
	return 0;
}
