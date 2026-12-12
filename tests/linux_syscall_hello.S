/* SPDX-License-Identifier: GPL-2.0 */

	.text
	.globl _start
	.type _start, @function
_start:
	movq $39, %rax
	syscall
	testq %rax, %rax
	jle .Lfailed

	movq $999, %rax
	syscall
	cmpq $-38, %rax
	jne .Lfailed

	movq $1, %rax
	movq $1, %rdi
	leaq message(%rip), %rsi
	movq $(message_end - message), %rdx
	syscall

	movq $60, %rax
	xorq %rdi, %rdi
	syscall
	hlt

.Lfailed:
	movq $1, %rax
	movq $1, %rdi
	leaq failure(%rip), %rsi
	movq $(failure_end - failure), %rdx
	syscall
	movq $60, %rax
	movq $1, %rdi
	syscall
	hlt

	.section .rodata
message:
	.ascii "Hello from a Linux x86-64 syscall ELF!\n"
message_end:
failure:
	.ascii "Linux syscall ABI test failed\n"
failure_end:
