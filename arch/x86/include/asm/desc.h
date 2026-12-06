/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_DESC_H
#define _ASM_X86_DESC_H

#include <kernel/compiler.h>
#include <kernel/types.h>

struct gdt_entry {
	u16 limit_low;
	u16 base_low;
	u8 base_middle;
	u8 access;
	u8 granularity;
	u8 base_high;
} __packed;

struct idt_entry {
	u16 offset_low;
	u16 selector;
	u8 ist;
	u8 type_attr;
	u16 offset_middle;
	u32 offset_high;
	u32 reserved;
} __packed;

struct desc_ptr {
	u16 size;
	u64 address;
} __packed;

#define GDT_ENTRY_KERNEL_CS 1
#define GDT_ENTRY_KERNEL_DS 2
#define GDT_ENTRY_USER_CS   3
#define GDT_ENTRY_USER_DS   4
#define GDT_ENTRY_TSS       5

#define __KERNEL_CS (GDT_ENTRY_KERNEL_CS * 8)
#define __KERNEL_DS (GDT_ENTRY_KERNEL_DS * 8)
#define __USER_CS ((GDT_ENTRY_USER_CS * 8) | 3)
#define __USER_DS ((GDT_ENTRY_USER_DS * 8) | 3)
#define __TSS (GDT_ENTRY_TSS * 8)

#define SEG_TYPE_CODE 0x9a
#define SEG_TYPE_DATA 0x92
#define SEG_TYPE_CODE_USER 0xfa
#define SEG_TYPE_DATA_USER 0xf2
#define SEG_TYPE_TSS 0x89

#define IDT_GATE_INTERRUPT 0x8e
#define IDT_GATE_TRAP 0x8f
#define IDT_GATE_USER 0xee

/* 64-bit task state segment, 104 bytes. */
struct tss_entry {
	u32 reserved0;
	u64 rsp0;
	u64 rsp1;
	u64 rsp2;
	u64 reserved1;
	u64 ist[7];
	u64 reserved2;
	u16 reserved3;
	u16 iomap_base;
} __packed;

static __always_inline void load_gdt(const struct desc_ptr *ptr)
{
	asm volatile("lgdt %0" : : "m"(*ptr) : "memory");
}

static __always_inline void load_idt(const struct desc_ptr *ptr)
{
	asm volatile("lidt %0" : : "m"(*ptr) : "memory");
}

#endif /* _ASM_X86_DESC_H */
