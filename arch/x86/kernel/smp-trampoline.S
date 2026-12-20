/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Real-mode SIPI landing pad linked at physical 0x8000. The BSP fills the
 * parameter page at 0x6000 with: cr3, entry address, stack top, cpu index.
 */
	.section .text
	.code16
	.globl _start
_start:
	cli
	cld
	xorw	%ax, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %ss
	movw	$0x7c00, %sp
	lgdt	gdt_desc
	movl	%cr0, %eax
	orl	$1, %eax
	movl	%eax, %cr0
	ljmp	$0x18, $pm_entry

	.code32
pm_entry:
	movw	$0x20, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %ss
	movl	$0x7c00, %esp
	movl	0x6010, %eax
	orl	$0x20, %eax
	movl	%eax, %cr4
	movl	0x6000, %eax
	movl	%eax, %cr3
	movl	$0xc0000080, %ecx
	movl	0x6018, %eax
	orl	$0x100, %eax
	xorl	%edx, %edx
	wrmsr
	movl	0x6014, %eax
	movl	%eax, %cr0
	ljmp	$0x08, $lm_entry

	.code64
lm_entry:
	movl	0x6008, %esp
	andl	$0xfffffff0, %esp
	movl	0x600c, %ecx
	movl	0x6004, %eax
	call	*%rax
1:
	hlt
	jmp	1b

	.balign	8
gdt:
	.quad	0
	.quad	0x00af9a000000ffff	/* 0x08: 64-bit code */
	.quad	0x00cf92000000ffff	/* 0x10: 64-bit data */
	.quad	0x00cf9a000000ffff	/* 0x18: 32-bit code */
	.quad	0x00cf92000000ffff	/* 0x20: 32-bit data */
gdt_end:
gdt_desc:
	.word	gdt_end - gdt - 1
	.long	gdt
