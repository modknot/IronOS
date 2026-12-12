/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Interrupt stubs. Vectors that don't push an error code get a synthetic
 * one, then everything falls into the common path, saves pt_regs and calls
 * the C dispatcher.
 */

	.code64
	.section .text, "ax"

.macro ISR_NOERR num
	.globl isr\num
isr\num:
	cli
	pushq $0
	pushq $\num
	jmp isr_common
.endm

.macro ISR_ERR num
	.globl isr\num
isr\num:
	cli
	pushq $\num
	jmp isr_common
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

.macro IRQ num, vector
	.globl irq\num
irq\num:
	cli
	pushq $0
	pushq $\vector
	jmp isr_common
.endm

IRQ 0, 32
IRQ 1, 33
IRQ 2, 34
IRQ 3, 35
IRQ 4, 36
IRQ 5, 37
IRQ 6, 38
IRQ 7, 39
IRQ 8, 40
IRQ 9, 41
IRQ 10, 42
IRQ 11, 43
IRQ 12, 44
IRQ 13, 45
IRQ 14, 46
IRQ 15, 47

	/* User syscall gate. */
	.globl isr80
isr80:
	cli
	pushq $0
	pushq $0x80
	jmp isr_common

	/*
	 * The x86-64 SYSCALL instruction does not switch stacks. The kernel
	 * uses one non-preemptible stack because FMASK clears IF on entry.
	 */
	.globl linux_syscall_entry
linux_syscall_entry:
	cli
	movq %rsp, linux_syscall_user_rsp(%rip)
	movq %rcx, linux_syscall_user_rip(%rip)
	movq %r11, linux_syscall_user_rflags(%rip)
	leaq linux_syscall_stack_top(%rip), %rsp

	pushq %rbx
	pushq %rbp
	pushq %r12
	pushq %r13
	pushq %r14
	pushq %r15
	pushq %rdi
	pushq %rsi
	pushq %rdx
	pushq %r10
	pushq %r8
	pushq %r9

	subq $16, %rsp
	movq %r9, (%rsp)
	movq %r8, %r9
	movq %r10, %r8
	movq %rdx, %rcx
	movq %rsi, %rdx
	movq %rdi, %rsi
	movq %rax, %rdi
	call linux_syscall_dispatch
	addq $16, %rsp

	popq %r9
	popq %r8
	popq %r10
	popq %rdx
	popq %rsi
	popq %rdi
	popq %r15
	popq %r14
	popq %r13
	popq %r12
	popq %rbp
	popq %rbx

	movq linux_syscall_user_rflags(%rip), %rcx
	andq $0x8d5, %rcx
	orq $0x202, %rcx
	pushq $0x23
	movq linux_syscall_user_rsp(%rip), %rdx
	pushq %rdx
	pushq %rcx
	pushq $0x1b
	pushq linux_syscall_user_rip(%rip)
	iretq

/* MSI vector used by the xHCI controller (vector 64). */
	.globl irq64
irq64:
	cli
	pushq $0
	pushq $64
	jmp isr_common

	.globl isr_common
isr_common:
	/*
	 * Interrupts may arrive while the user page table is active. The
	 * kernel needs its own address space then: MMIO (xHCI, AHCI) lives
	 * far above the identity mapped range of the user table. The syscall
	 * gate keeps the user table so write() can read the buffer.
	 */
	cmpl $0x80, (%rsp)
	je 7f
	pushq %rax
	pushq %rdx
	movq %cr3, %rax
	movq kernel_cr3_save(%rip), %rdx
	testq %rdx, %rdx
	je 8f
	cmpq %rdx, %rax
	je 8f
	movq %rdx, %cr3
8:
	popq %rdx
	popq %rax
7:
	pushq %rax
	pushq %rbx
	pushq %rcx
	pushq %rdx
	pushq %rsi
	pushq %rdi
	pushq %rbp
	pushq %r8
	pushq %r9
	pushq %r10
	pushq %r11
	pushq %r12
	pushq %r13
	pushq %r14
	pushq %r15

	movq %rsp, %rdi
	call do_interrupt

	popq %r15
	popq %r14
	popq %r13
	popq %r12
	popq %r11
	popq %r10
	popq %r9
	popq %r8
	popq %rbp
	popq %rdi
	popq %rsi
	popq %rdx
	popq %rcx
	popq %rbx
	popq %rax

 addq $16, %rsp
	/*
	 * Pick the page table from the privilege level in the frame, not
	 * from a global saved during entry: schedule() may have run while
	 * this frame was on the stack.  Keep the application's RAX across
	 * the CR3 load; it is no longer on the stack at this point.
	 */
	pushq %rax
	testb $3, 16(%rsp)
	jz 5f
	movq sched_current_cr3(%rip), %rax
	jmp 9f
5:
	movq kernel_cr3_save(%rip), %rax
9:
	testq %rax, %rax
	je 6f
	movq %rax, %cr3
6:
	popq %rax
	iretq

	.section .rodata
	.align 8
	.globl isr_stub_table
isr_stub_table:
	.quad isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7
	.quad isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15
	.quad isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
	.quad isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31

	.globl irq_stub_table
irq_stub_table:
	.quad irq0, irq1, irq2, irq3, irq4, irq5, irq6, irq7
	.quad irq8, irq9, irq10, irq11, irq12, irq13, irq14, irq15

/*
 * Enter ring 3 from a freshly created task. No kernel context is saved:
 * the only way back is a syscall, and exit marks the task dead before
 * schedule() picks another stack.
 */
	.globl user_enter_task
user_enter_task:
	movq %rdi, %cr3
	pushq $0x23		/* user SS */
	pushq %rdx		/* user RSP */
	pushq $0x202		/* RFLAGS, IF set */
	pushq $0x1b		/* user CS */
	pushq %rsi		/* user RIP */
	xorq %rax, %rax
	xorq %rbx, %rbx
	xorq %rcx, %rcx
	xorq %rdx, %rdx
	xorq %rsi, %rsi
	xorq %rdi, %rdi
	xorq %rbp, %rbp
	xorq %r8, %r8
	xorq %r9, %r9
	xorq %r10, %r10
	xorq %r11, %r11
	xorq %r12, %r12
	xorq %r13, %r13
	xorq %r14, %r14
	xorq %r15, %r15
	iretq

	.section .bss
	.align 8
	.globl kernel_cr3_save
kernel_cr3_save:
	.zero 8
	.align 16
linux_syscall_stack:
	.skip 16384
linux_syscall_stack_top:
linux_syscall_user_rsp:
	.zero 8
linux_syscall_user_rip:
	.zero 8
linux_syscall_user_rflags:
	.zero 8
