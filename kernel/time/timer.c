/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <asm/irq.h>
#include <kernel/sched.h>
#include <kernel/lapic.h>
#include <kernel/printk.h>
#include <kernel/timer.h>
#include <kernel/types.h>

#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43
#define PIT_FREQUENCY 1193182

#define HZ 1000

volatile u64 jiffies;
static u64 tsc_per_ms_value;

u64 timer_tsc_now(void)
{
	u32 lo;
	u32 hi;

	__asm__ __volatile__("lfence; rdtsc" : "=a"(lo), "=d"(hi) :: "memory");
	return ((u64)hi << 32) | lo;
}

u64 timer_tsc_per_ms(void)
{
	if (!tsc_per_ms_value) {
		u64 start = timer_tsc_now();
		u64 elapsed;

		timer_delay_ms(5);
		elapsed = timer_tsc_now() - start;
		tsc_per_ms_value = elapsed / 5;
		if (!tsc_per_ms_value)
			tsc_per_ms_value = 1;
	}
	return tsc_per_ms_value;
}

static void timer_tick(void)
{
	jiffies++;
	sched_tick();
	if (sched_needs_resched())
		schedule();
}

static void timer_interrupt(void)
{
	timer_tick();
}

static void lapic_timer_interrupt(void)
{
	lapic_timer_start(lapic_timer_period());
	timer_tick();
}

void timer_init(void)
{
	u32 divisor = PIT_FREQUENCY / HZ;

	if (lapic_timer_calibrate() == 0) {
		lapic_register_vector(LAPIC_TIMER_VECTOR, lapic_timer_interrupt);
		lapic_timer_start(lapic_timer_period());
		printk("timer: lapic one-shot (%llu cycles/tick)\n",
		       (unsigned long long)lapic_timer_period());
		return;
	}

	irq_set_handler(IRQ_TIMER, timer_interrupt);

	outb(0x36, PIT_COMMAND);
	outb((u8)(divisor & 0xff), PIT_CHANNEL0);
	outb((u8)((divisor >> 8) & 0xff), PIT_CHANNEL0);

	irq_enable(IRQ_TIMER);
	printk("timer: PIT periodic fallback\n");
}

u64 get_jiffies(void)
{
	return jiffies;
}

unsigned int get_uptime_seconds(void)
{
	return (unsigned int)(jiffies / HZ);
}

/*
 * Blocking delay that does not depend on interrupts.  PIT channel 2 is
 * used in one-shot mode and its output bit is polled through port 0x61.
 * Needed before the timer IRQ is unmasked.
 */
void timer_delay_ms(u32 ms)
{
	while (ms) {
		u32 chunk = ms > 50 ? 50 : ms;
		u32 divisor = (PIT_FREQUENCY / 1000) * chunk;
		u8 port61;

		if (divisor > 0xffff)
			divisor = 0xffff;

		outb(0xb0, PIT_COMMAND);	/* channel 2, mode 0, 16-bit */
		outb((u8)(divisor & 0xff), 0x42);
		outb((u8)((divisor >> 8) & 0xff), 0x42);

		port61 = inb(0x61);
		outb((u8)((port61 | 0x01) & ~0x02), 0x61);

		while (!(inb(0x61) & 0x20))
			;

		ms -= chunk;
	}
}
