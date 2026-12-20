/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_LAPIC_H
#define _IRONOS_LAPIC_H

#include <kernel/types.h>

#define LAPIC_APIC_BASE		0xfee00000UL
#define LAPIC_VECTOR_BASE	0x40
#define LAPIC_VECTOR_COUNT	16
#define LAPIC_TIMER_VECTOR	0x42

typedef void (*lapic_handler_t)(void);

void lapic_init(void);
void lapic_enable(void);
void lapic_eoi(void);
u32 lapic_id(void);
void lapic_register_vector(u8 vector, lapic_handler_t handler);
void lapic_dispatch(u64 vector);
void lapic_send_ipi(u32 apic_id, u8 vector);
void lapic_broadcast_ipi(u8 vector);
int lapic_timer_available(void);
int lapic_timer_calibrate(void);
u64 lapic_timer_period(void);
void lapic_timer_start(u64 count);

#endif /* _IRONOS_LAPIC_H */
