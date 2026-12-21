/* SPDX-License-Identifier: GPL-2.0 */
/*
 * FPU/SIMD state primitives. UEFI target is Microsoft x64: the state
 * pointer arrives in RCX and FXSAVE/FXRSTOR require 16-byte alignment.
 */

	.text
	.globl fpu_enable
fpu_enable:
	movq	%cr0, %rax
	andq	$~0x0c, %rax		/* clear EM and TS */
	orq	$0x02, %rax		/* set MP */
	movq	%rax, %cr0
	movq	%cr4, %rax
	orq	$0x600, %rax		/* OSFXSR | OSXMMEXCPT */
	movq	%rax, %cr4
	ret

	.globl fpu_save
fpu_save:
	fxsave64 (%rcx)
	ret

	.globl fpu_restore
fpu_restore:
	fxrstor64 (%rcx)
	ret

	.globl fpu_default_init
fpu_default_init:
	subq	$520, %rsp
	fxsave64 (%rsp)
	fninit
	movl	$0x1f80, 512(%rsp)
	ldmxcsr	512(%rsp)
	fxsave64 (%rcx)
	fxrstor64 (%rsp)
	addq	$520, %rsp
	ret
