/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SIGNAL_H
#define _IRONOS_SIGNAL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define IRONOS_SIG_MAX 31
#define IRONOS_SA_SIGINFO 4
#define IRONOS_SA_ONSTACK 0x08000000
#define IRONOS_SA_RESTART 0x10000000
#define IRONOS_SA_NODEFER 0x40000000

#define IRONOS_SS_ONSTACK 1
#define IRONOS_SS_DISABLE 2
/* Internal: use the user-stack sigframe/restorer ABI. */
#define IRONOS_SA_FRAME 0x100

#define IRONOS_REG_R8 0
#define IRONOS_REG_R9 1
#define IRONOS_REG_R10 2
#define IRONOS_REG_R11 3
#define IRONOS_REG_R12 4
#define IRONOS_REG_R13 5
#define IRONOS_REG_R14 6
#define IRONOS_REG_R15 7
#define IRONOS_REG_RDI 8
#define IRONOS_REG_RSI 9
#define IRONOS_REG_RBP 10
#define IRONOS_REG_RBX 11
#define IRONOS_REG_RDX 12
#define IRONOS_REG_RAX 13
#define IRONOS_REG_RCX 14
#define IRONOS_REG_RSP 15
#define IRONOS_REG_RIP 16
#define IRONOS_REG_EFL 17
#define IRONOS_REG_CSGSFS 18
#define IRONOS_REG_ERR 19
#define IRONOS_REG_TRAPNO 20
#define IRONOS_REG_OLDMASK 21
#define IRONOS_REG_CR2 22
#define IRONOS_REG_COUNT 23

#define IRONOS_SIGKILL 9
#define IRONOS_SIGUSR1 10
#define IRONOS_SIGSEGV 11
#define IRONOS_SIGTERM 15

#define IRONOS_SIG_BLOCK 0
#define IRONOS_SIG_UNBLOCK 1
#define IRONOS_SIG_SETMASK 2

#define IRONOS_SI_USER 0
#define IRONOS_SEGV_MAPERR 1
#define IRONOS_SEGV_ACCERR 2

struct ironos_sigcontext {
	uint64_t gregs[IRONOS_REG_COUNT];
};

struct ironos_stack {
	void *ss_sp;
	int32_t ss_flags;
	int32_t __pad;
	uint64_t ss_size;
};

struct ironos_ucontext {
	uint64_t uc_flags;
	struct ironos_ucontext *uc_link;
	struct ironos_stack uc_stack;
	struct ironos_sigcontext uc_mcontext;
	uint64_t uc_fpregs;
	uint64_t uc_reserved[8];
	uint64_t uc_sigmask[16];
};

struct ironos_siginfo {
	int32_t si_signo;
	int32_t si_errno;
	int32_t si_code;
	int32_t __pad;
	union {
		struct {
			int32_t si_pid;
			uint32_t si_uid;
		} kill;
		struct {
			void *si_addr;
		} fault;
		uint8_t __pad[112];
	} fields;
};

struct ironos_sigframe {
	struct ironos_ucontext uc;
	struct ironos_siginfo info;
	uint64_t magic;
};

#define IRONOS_SIGFRAME_MAGIC 0x4f5349474652414dULL

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_SIGNAL_H */