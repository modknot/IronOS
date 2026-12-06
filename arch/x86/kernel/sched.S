/* SPDX-License-Identifier: GPL-2.0 */
/*
 * switch_to and the irq flag helpers. The UEFI target is Microsoft x64,
 * so the first argument arrives in RCX and the second in RDX.
 * void switch_to(u64 save_rsp, u64 new_rsp);
 */

	.text
	.globl switch_to
switch_to:
	pushq	%rbp
	pushq	%rbx
	pushq	%r12
	pushq	%r13
	pushq	%r14
	pushq	%r15
	movq	%rsp, (%rcx)
	movq	%rdx, %rsp
	popq	%r15
	popq	%r14
	popq	%r13
	popq	%r12
	popq	%rbx
	popq	%rbp
	ret

/* unsigned long irq_save_flags(void); disable interrupts, return RFLAGS */
	.globl irq_save_flags
irq_save_flags:
	pushfq
	popq	%rax
	cli
	ret

/* void irq_restore_flags(unsigned long flags); flags arrives in RCX */
	.globl irq_restore_flags
irq_restore_flags:
	pushq	%rcx
	popfq
	ret
