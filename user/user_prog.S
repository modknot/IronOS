	/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ring 3 demo: writes with two sleeps so the scheduler can show the task
 * sleeping, then exits. Position independent.
 */

	.section usertext, "ax"
	.code64

	.globl user_program_start
user_program_start:
	movq $1, %rax		/* SYS_WRITE */
	leaq msg1(%rip), %rdi
	movq $msg1_len, %rsi
	int $0x80

	movq $3, %rax		/* SYS_SLEEP */
	movq $1000, %rdi
	int $0x80

	movq $1, %rax		/* SYS_WRITE */
	leaq msg2(%rip), %rdi
	movq $msg2_len, %rsi
	int $0x80

	movq $3, %rax		/* SYS_SLEEP */
	movq $1000, %rdi
	int $0x80

	movq $1, %rax		/* SYS_WRITE */
	leaq msg3(%rip), %rdi
	movq $msg3_len, %rsi
	int $0x80

	movq $0, %rax		/* SYS_EXIT */
	int $0x80

msg1:
	.ascii "Hello from ring 3 on IronOS!\n"
msg1_end:
	.set msg1_len, msg1_end - msg1

msg2:
	.ascii "The syscall gate and user stack work.\n"
msg2_end:
	.set msg2_len, msg2_end - msg2

msg3:
	.ascii "Exiting to the kernel now.\n"
msg3_end:
	.set msg3_len, msg3_end - msg3

	.globl user_program_end
user_program_end:
