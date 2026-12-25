/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <setjmp.h>

__attribute__((naked)) int setjmp(jmp_buf env)
{
	__asm__ volatile(
		"mov %rbx, 0(%rdi)\n\t"
		"mov %rbp, 8(%rdi)\n\t"
		"mov %r12, 16(%rdi)\n\t"
		"mov %r13, 24(%rdi)\n\t"
		"mov %r14, 32(%rdi)\n\t"
		"mov %r15, 40(%rdi)\n\t"
		"mov (%rsp), %rax\n\t"
		"mov %rax, 56(%rdi)\n\t"
		"lea 8(%rsp), %rax\n\t"
		"mov %rax, 48(%rdi)\n\t"
		"xor %eax, %eax\n\t"
		"ret\n\t");
}

__attribute__((naked)) int _setjmp(jmp_buf env)
{
	__asm__ volatile("jmp setjmp\n\t");
}

__attribute__((naked, noreturn)) void longjmp(jmp_buf env, int val)
{
	__asm__ volatile(
		"mov %esi, %eax\n\t"
		"test %eax, %eax\n\t"
		"jnz 1f\n\t"
		"mov $1, %eax\n\t"
		"1:\n\t"
		"mov 0(%rdi), %rbx\n\t"
		"mov 8(%rdi), %rbp\n\t"
		"mov 16(%rdi), %r12\n\t"
		"mov 24(%rdi), %r13\n\t"
		"mov 32(%rdi), %r14\n\t"
		"mov 40(%rdi), %r15\n\t"
		"mov 48(%rdi), %rsp\n\t"
		"mov 56(%rdi), %rcx\n\t"
		"jmp *%rcx\n\t");
}

__attribute__((naked, noreturn)) void _longjmp(jmp_buf env, int val)
{
	__asm__ volatile("jmp longjmp\n\t");
}

__attribute__((naked)) int __sigsetjmp(sigjmp_buf *env, int savemask)
{
	__asm__ volatile(
		"mov %rbx, 0(%rdi)\n\t"
		"mov %rbp, 8(%rdi)\n\t"
		"mov %r12, 16(%rdi)\n\t"
		"mov %r13, 24(%rdi)\n\t"
		"mov %r14, 32(%rdi)\n\t"
		"mov %r15, 40(%rdi)\n\t"
		"mov (%rsp), %rax\n\t"
		"mov %rax, 56(%rdi)\n\t"
		"lea 8(%rsp), %rax\n\t"
		"mov %rax, 48(%rdi)\n\t"
		"movl $0, 192(%rdi)\n\t"
		"test %esi, %esi\n\t"
		"jz 1f\n\t"
		"push %rdi\n\t"
		"lea 64(%rdi), %rdx\n\t"
		"xor %edi, %edi\n\t"
		"xor %esi, %esi\n\t"
		"call sigprocmask@PLT\n\t"
		"pop %rdi\n\t"
		"test %eax, %eax\n\t"
		"js 2f\n\t"
		"movl $1, 192(%rdi)\n\t"
		"2:\n\t"
		"1:\n\t"
		"xor %eax, %eax\n\t"
		"ret\n\t");
}

void siglongjmp(sigjmp_buf env, int val)
{
	if (env.__saved)
		(void)sigprocmask(SIG_SETMASK, &env.__mask, 0);
	longjmp(env.__env, val);
}
