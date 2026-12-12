/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/cpu.h>
#include <asm/desc.h>
#include <asm/irq.h>
#include <kernel/printk.h>
#include <kernel/types.h>

extern u64 isr_stub_table[32];
extern u64 irq_stub_table[16];
extern u8 irq64[];

/*
 * One spare entry follows the TSS descriptor: some CPUs (and QEMU) compare
 * the descriptor end offset against the GDT limit with >=, so a table that
 * ends exactly on the TSS descriptor rejects the ltr with #GP.
 */
static struct gdt_entry gdt[8];
static struct idt_entry idt[256];
static struct desc_ptr gdt_ptr;
static struct desc_ptr idt_ptr;
static struct tss_entry tss;

static u64 read_msr(u32 index)
{
	u32 low;
	u32 high;

	asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(index));
	return ((u64)high << 32) | low;
}

static void write_msr(u32 index, u64 value)
{
	asm volatile("wrmsr" :
		     : "c"(index), "a"((u32)value), "d"((u32)(value >> 32)));
}

static void syscall_init(void)
{
	extern u8 linux_syscall_entry[];
	u64 efer = read_msr(0xc0000080);
	u64 star = (u64)__KERNEL_CS << 32;
	u64 fmask = (1ULL << 8) | (1ULL << 9) | (1ULL << 10) |
		    (1ULL << 14) | (1ULL << 18);

	write_msr(0xc0000080, efer | 1);
	write_msr(0xc0000081, star);
	write_msr(0xc0000082, (u64)(uintptr_t)linux_syscall_entry);
	write_msr(0xc0000084, fmask);
}

void tss_set_rsp0(u64 rsp0)
{
	if (rsp0 < 0x100000)
		printk("tss: rejecting bad rsp0 0x%llx\n",
		       (unsigned long long)rsp0);
	else
		tss.rsp0 = rsp0;
}

u64 tss_get_rsp0(void)
{
	return tss.rsp0;
}

static void gdt_set_entry(struct gdt_entry *entry, u32 base, u32 limit,
			  u8 access, u8 granularity)
{
	entry->limit_low = (u16)(limit & 0xffff);
	entry->base_low = (u16)(base & 0xffff);
	entry->base_middle = (u8)((base >> 16) & 0xff);
	entry->access = access;
	entry->granularity = (u8)(((limit >> 16) & 0x0f) | (granularity & 0xf0));
	entry->base_high = (u8)((base >> 24) & 0xff);
}

static void reload_cs(void)
{
	/*
	 * A far return reloads CS from the GDT descriptor we just installed.
	 * Firmware may keep CS on a selector that does not exist in our table.
	 */
	asm volatile(
		"leaq 1f(%%rip), %%rax\n\t"
		"pushq $0x08\n\t"
		"pushq %%rax\n\t"
		"lretq\n"
		"1:\n"
		:
		:
		: "rax", "memory");
}

static void gdt_init(void)
{
	u64 rsp;

	gdt[0] = (struct gdt_entry){ 0 };
	gdt_set_entry(&gdt[GDT_ENTRY_KERNEL_CS], 0, 0xfffff, SEG_TYPE_CODE, 0xa0);
	gdt_set_entry(&gdt[GDT_ENTRY_KERNEL_DS], 0, 0xfffff, SEG_TYPE_DATA, 0xa0);
	gdt_set_entry(&gdt[GDT_ENTRY_USER_CS], 0, 0xfffff, SEG_TYPE_CODE_USER, 0xa0);
	gdt_set_entry(&gdt[GDT_ENTRY_USER_DS], 0, 0xfffff, SEG_TYPE_DATA_USER, 0xa0);

	tss.iomap_base = sizeof(tss);
	asm volatile("movq %%rsp, %0" : "=r"(rsp));
	tss.rsp0 = rsp;
	{
		u8 *d = (u8 *)&gdt[GDT_ENTRY_TSS];
		u32 tb = (u32)(uintptr_t)&tss;
		u16 tl = (u16)(sizeof(tss) - 1);

		d[0] = (u8)(tl & 0xff);
		d[1] = (u8)((tl >> 8) & 0xff);
		d[2] = (u8)(tb & 0xff);
		d[3] = (u8)((tb >> 8) & 0xff);
		d[4] = (u8)((tb >> 16) & 0xff);
		d[5] = 0x89;
		d[6] = 0x00;
		d[7] = (u8)((tb >> 24) & 0xff);
	}

	gdt_ptr.size = (u16)(sizeof(gdt) - 1);
	gdt_ptr.address = (u64)(uintptr_t)gdt;
	load_gdt(&gdt_ptr);
	reload_cs();

	asm volatile("movw %0, %%ds\n\t"
		     "movw %0, %%es\n\t"
		     "movw %0, %%fs\n\t"
		     "movw %0, %%gs\n\t"
		     "movw %0, %%ss"
		     :
		     : "r"((u16)__KERNEL_DS)
		     : "memory");

	printk("gdt: done\n");
}

static void idt_set_gate(unsigned int vector, u64 handler, u8 type)
{
	struct idt_entry *entry = &idt[vector];

	entry->offset_low = (u16)(handler & 0xffff);
	entry->selector = __KERNEL_CS;
	entry->ist = 0;
	entry->type_attr = type;
	entry->offset_middle = (u16)((handler >> 16) & 0xffff);
	entry->offset_high = (u32)((handler >> 32) & 0xffffffff);
	entry->reserved = 0;
}

static void idt_init(void)
{
	unsigned int i;
	extern u8 isr80[];

	for (i = 0; i < 256; i++)
		idt[i] = (struct idt_entry){ 0 };

	for (i = 0; i < 32; i++)
		idt_set_gate(i, isr_stub_table[i], IDT_GATE_INTERRUPT);

	for (i = 0; i < 16; i++)
		idt_set_gate(32 + i, irq_stub_table[i], IDT_GATE_INTERRUPT);

	/* int 0x80 is the user to kernel syscall gate. */
	idt_set_gate(0x80, (u64)(uintptr_t)isr80, IDT_GATE_USER);

	/* Vector 0x40 carries the xHCI MSI interrupt. */
	idt_set_gate(0x40, (u64)(uintptr_t)irq64, IDT_GATE_INTERRUPT);
	idt_ptr.size = (u16)(sizeof(idt) - 1);
	idt_ptr.address = (u64)(uintptr_t)idt;
	load_idt(&idt_ptr);
}

void setup_arch(void)
{
	u16 tss_sel = (u16)__TSS;

	printk("arch: gdt\n");
	gdt_init();
	printk("arch: idt\n");
	idt_init();
	syscall_init();
	printk("arch: syscall\n");
	printk("arch: ltr\n");
	asm volatile("ltr %w0" : : "r"(tss_sel));
	printk("ltr: task register loaded (tss at 0x%llx)\n",
	       (unsigned long long)(u64)(uintptr_t)&tss);
	printk("arch: pic\n");
	pic_init();
	printk("arch: ready\n");
}
