/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _POSIX_UCONTEXT_H
#define _POSIX_UCONTEXT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <signal.h>
#include <stdint.h>

#define REG_R8 0
#define REG_R9 1
#define REG_R10 2
#define REG_R11 3
#define REG_R12 4
#define REG_R13 5
#define REG_R14 6
#define REG_R15 7
#define REG_RDI 8
#define REG_RSI 9
#define REG_RBP 10
#define REG_RBX 11
#define REG_RDX 12
#define REG_RAX 13
#define REG_RCX 14
#define REG_RSP 15
#define REG_RIP 16
#define REG_EFL 17
#define REG_CSGSFS 18
#define REG_ERR 19
#define REG_TRAPNO 20
#define REG_OLDMASK 21
#define REG_CR2 22

typedef struct {
	uint64_t gregs[23];
} mcontext_t;

typedef struct ucontext_t {
	uint64_t uc_flags;
	struct ucontext_t *uc_link;
	stack_t uc_stack;
	mcontext_t uc_mcontext;
	uint64_t __fpregs;
	uint64_t __reserved[8];
	sigset_t uc_sigmask;
} ucontext_t;

int getcontext(ucontext_t *ucp);
int setcontext(const ucontext_t *ucp);
int swapcontext(ucontext_t *oucp, const ucontext_t *ucp);
void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...);

#ifdef __cplusplus
}
#endif

#endif
