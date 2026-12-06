/* SPDX-License-Identifier: GPL-2.0 */
/*
 * 32-bit Multiboot stub. Builds the first page tables, turns on PAE and
 * long mode, jumps to the 64-bit entry with %ebx still pointing at the
 * Multiboot info block.
 */

	.section .multiboot, "a"
	.align 4
	.globl mb_header
mb_header:
	.long 0x1badb002			/* multiboot magic */
	.long 0x00000003			/* page align + memory info */
	.long -(0x1badb002 + 0x00000003)	/* checksum */

	.section .text.boot, "ax"
	.code32
	.globl _start
	.type _start, @function
_start:
	cli
	movl %eax, %edx			/* save the Multiboot magic value */

	movl %cr0, %eax
	orl $0x00000001, %eax			/* protected mode */
	movl %eax, %cr0

	movl $stack_top, %esp
	xorl %ebp, %ebp

	/* Clear the BSS before any C code runs. */
	movl $__bss_start, %edi
	movl $__bss_end, %ecx
	subl %edi, %ecx
	xorl %eax, %eax
	cld
	rep stosb

	/* Save Multiboot registers for the 64-bit entry. */
	pushl %ebx				/* multiboot info address */
	pushl %edx				/* magic value */

	call setup_paging

	/* Enable PAE. */
	movl %cr4, %eax
	orl $0x00000020, %eax
	movl %eax, %cr4

	/* Enable long mode in EFER. */
	movl $0xc0000080, %ecx
	rdmsr
	orl $0x00000100, %eax
	wrmsr

	/* Point CR3 at the PML4. */
	movl $pml4, %eax
	movl %eax, %cr3

	/* Enable paging and protection. */
	movl %cr0, %eax
	orl $0x80000001, %eax
	movl %eax, %cr0

	/* Load our 64-bit GDT and far jump into long mode. */
	lgdt gdt64_ptr
	.byte 0xea				/* ljmp $0x08, $start64 */
	.long start64
	.word 0x08

/*
 * Build an identity map of the first 1 GiB using 2 MiB pages.
 * Clobbers %eax, %ecx, %edi.
 */
setup_paging:
	movl $pml4, %edi
	movl $(3 * 4096 / 4), %ecx
	xorl %eax, %eax
	cld
	rep stosl

	movl $pdpt, %eax
	orl $0x3, %eax				/* present + writable */
	movl %eax, pml4

	movl $pd, %eax
	orl $0x3, %eax
	movl %eax, pdpt

	movl $pd, %edi
	movl $0x83, %eax			/* present + writable + 2 MiB */
	movl $512, %ecx
1:
	movl %eax, (%edi)
	movl $0x0, 4(%edi)
	addl $0x200000, %eax
	addl $0x8, %edi
	loop 1b

	ret

	.code64
	.globl start64
start64:
	movw $0x10, %ax
	movw %ax, %ds
	movw %ax, %es
	movw %ax, %fs
	movw %ax, %gs
	movw %ax, %ss

	movl (%rsp), %edi			/* magic */
	movl 4(%rsp), %esi			/* multiboot info */

	movq $stack_top, %rsp
	andq $-16, %rsp
	xorq %rbp, %rbp

	call kernel_main

1:
	cli
	hlt
	jmp 1b

	.section .rodata
	.align 16
gdt64:
	.quad 0x0000000000000000		/* null */
	.quad 0x00af9a000000ffff		/* 0x08: 64-bit code, DPL 0 */
	.quad 0x00af92000000ffff		/* 0x10: data, DPL 0 */
gdt64_end:

	.align 16
gdt64_ptr:
	.word gdt64_end - gdt64 - 1
	.quad gdt64

	.section .bss, "aw", @nobits
	.align 4096
pml4:
	.skip 4096
pdpt:
	.skip 4096
pd:
	.skip 4096

	.align 16
stack_bottom:
	.skip 16384
stack_top:
