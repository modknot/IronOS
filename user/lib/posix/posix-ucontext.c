/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <stdarg.h>
#include <string.h>
#include <ucontext.h>

__attribute__((used, noreturn)) void uc_exit_trampoline_c(ucontext_t *self)
{
	if (self && self->uc_link)
		(void)setcontext(self->uc_link);
	ironos_exit_group(0);
	for (;;)
		;
}

__attribute__((naked, noreturn, used)) static void uc_exit_trampoline(void)
{
	__asm__ volatile("mov %r12, %rdi\n\t"
			 "call uc_exit_trampoline_c\n\t"
			 "ud2");
}

__attribute__((naked)) int getcontext(ucontext_t *ucp)
{
	__asm__ volatile(
		"mov %r8, 40(%rdi)\n\t"
		"mov %r9, 48(%rdi)\n\t"
		"mov %r10, 56(%rdi)\n\t"
		"mov %r11, 64(%rdi)\n\t"
		"mov %r12, 72(%rdi)\n\t"
		"mov %r13, 80(%rdi)\n\t"
		"mov %r14, 88(%rdi)\n\t"
		"mov %r15, 96(%rdi)\n\t"
		"mov %rdi, 104(%rdi)\n\t"
		"mov %rsi, 112(%rdi)\n\t"
		"mov %rbp, 120(%rdi)\n\t"
		"mov %rbx, 128(%rdi)\n\t"
		"mov %rdx, 136(%rdi)\n\t"
		"xor %eax, %eax\n\t"
		"mov %rax, 144(%rdi)\n\t"
		"mov %rcx, 152(%rdi)\n\t"
		"lea 8(%rsp), %rcx\n\t"
		"mov %rcx, 160(%rdi)\n\t"
		"mov (%rsp), %rcx\n\t"
		"mov %rcx, 168(%rdi)\n\t"
		"pushfq\n\t"
		"pop %rcx\n\t"
		"mov %rcx, 176(%rdi)\n\t"
		"movq $0, 0(%rdi)\n\t"
		"movq $0, 8(%rdi)\n\t"
		"xor %eax, %eax\n\t"
		"ret");
}

__attribute__((naked, noreturn)) int setcontext(const ucontext_t *ucp)
{
	__asm__ volatile(
		"mov 160(%rdi), %rsp\n\t"
		"pushq 168(%rdi)\n\t"
		"pushq 176(%rdi)\n\t"
		"popfq\n\t"
		"mov 40(%rdi), %r8\n\t"
		"mov 48(%rdi), %r9\n\t"
		"mov 56(%rdi), %r10\n\t"
		"mov 64(%rdi), %r11\n\t"
		"mov 72(%rdi), %r12\n\t"
		"mov 80(%rdi), %r13\n\t"
		"mov 88(%rdi), %r14\n\t"
		"mov 96(%rdi), %r15\n\t"
		"mov 112(%rdi), %rsi\n\t"
		"mov 120(%rdi), %rbp\n\t"
		"mov 128(%rdi), %rbx\n\t"
		"mov 136(%rdi), %rdx\n\t"
		"mov 144(%rdi), %rax\n\t"
		"mov 152(%rdi), %rcx\n\t"
		"mov 104(%rdi), %rdi\n\t"
		"ret");
}

__attribute__((naked)) int swapcontext(ucontext_t *oucp, const ucontext_t *ucp)
{
	__asm__ volatile(
		"push %rbx\n\t"
		"push %r12\n\t"
		"push %r13\n\t"
		"mov %rdi, %r13\n\t"
		"mov %rsi, %r12\n\t"
		"call getcontext\n\t"
		"lea 1f(%rip), %rax\n\t"
		"mov %rax, 168(%r13)\n\t"
		"mov %r12, %rdi\n\t"
		"call setcontext\n\t"
		"1:\n\t"
		"xor %eax, %eax\n\t"
		"pop %r13\n\t"
		"pop %r12\n\t"
		"pop %rbx\n\t"
		"ret");
}

void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...)
{
	va_list ap;
	uintptr_t top;
	uint64_t *sp;
	int i;

	if (!ucp || !func)
		return;
	memset(ucp->uc_mcontext.gregs, 0, sizeof(ucp->uc_mcontext.gregs));
	top = ((uintptr_t)ucp->uc_stack.ss_sp + ucp->uc_stack.ss_size) & ~15UL;
	sp = (uint64_t *)(top - 8);
	*sp = (uint64_t)(uintptr_t)uc_exit_trampoline;
	ucp->uc_mcontext.gregs[REG_RSP] = (uint64_t)(uintptr_t)sp;
	ucp->uc_mcontext.gregs[REG_RIP] = (uint64_t)(uintptr_t)func;
	ucp->uc_mcontext.gregs[REG_R12] = (uint64_t)(uintptr_t)ucp;
	va_start(ap, argc);
	for (i = 0; i < argc; i++) {
		int arg = va_arg(ap, int);

		if (i == 0)
			ucp->uc_mcontext.gregs[REG_RDI] = (uint64_t)(int64_t)arg;
		else if (i == 1)
			ucp->uc_mcontext.gregs[REG_RSI] = (uint64_t)(int64_t)arg;
		else if (i == 2)
			ucp->uc_mcontext.gregs[REG_RDX] = (uint64_t)(int64_t)arg;
		else if (i == 3)
			ucp->uc_mcontext.gregs[REG_RCX] = (uint64_t)(int64_t)arg;
		else if (i == 4)
			ucp->uc_mcontext.gregs[REG_R8] = (uint64_t)(int64_t)arg;
		else if (i == 5)
			ucp->uc_mcontext.gregs[REG_R9] = (uint64_t)(int64_t)arg;
	}
	va_end(ap);
}
