/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"
#include <ironos/signal.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

_Static_assert(sizeof(stack_t) == sizeof(struct ironos_stack),
	       "stack_t layout");
static struct sigaction actions[32];

static void sig_ignore(int sig)
{
	(void)sig;
}

int sigemptyset(sigset_t *set)
{
	if (!set)
		return -1;
	memset(set, 0, sizeof(*set));
	return 0;
}

int sigfillset(sigset_t *set)
{
	if (!set)
		return -1;
	memset(set, 0xff, sizeof(*set));
	return 0;
}

int sigaddset(sigset_t *set, int sig)
{
	if (!set || sig < 1 || sig > 32) {
		errno = EINVAL;
		return -1;
	}
	set->bits[0] |= 1UL << sig;
	return 0;
}

int sigdelset(sigset_t *set, int sig)
{
	if (!set || sig < 1 || sig > 32) {
		errno = EINVAL;
		return -1;
	}
	set->bits[0] &= ~(1UL << sig);
	return 0;
}

int sigismember(const sigset_t *set, int sig)
{
	if (!set || sig < 1 || sig > 32) {
		errno = EINVAL;
		return -1;
	}
	return (set->bits[0] & (1UL << sig)) ? 1 : 0;
}

int sigprocmask(int how, const sigset_t *set, sigset_t *oldset)
{
	uint32_t kset = 0;
	uint32_t kold = 0;
	long ret;

	if (set)
		kset = (uint32_t)set->bits[0];
	ret = ironos_sigprocmask(how, set ? &kset : 0,
				 oldset ? &kold : 0);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	if (oldset) {
		memset(oldset, 0, sizeof(*oldset));
		oldset->bits[0] = kold;
	}
	return 0;
}

int sigaction(int sig, const struct sigaction *act,
	      struct sigaction *oldact)
{
	uint64_t handler = 0;
	uint64_t restorer;
	uint32_t flags = 0;
	long ret;
	sighandler_t raw;

	if (sig < 1 || sig > 31) {
		errno = EINVAL;
		return -1;
	}
	if (oldact)
		*oldact = actions[sig];
	if (!act)
		return 0;
	restorer = act->sa_restorer ?
		(uint64_t)(uintptr_t)act->sa_restorer :
		(uint64_t)(uintptr_t)ironos_sigreturn_restorer;
	raw = act->sa_handler;
	if (!(act->sa_flags & SA_SIGINFO) && raw == SIG_IGN) {
		handler = (uint64_t)(uintptr_t)sig_ignore;
	} else if (!(act->sa_flags & SA_SIGINFO) && raw == SIG_DFL) {
		handler = 0;
	} else if (!(act->sa_flags & SA_SIGINFO) && raw == SIG_ERR) {
		errno = EINVAL;
		return -1;
	} else {
		handler = (uint64_t)(uintptr_t)raw;
	}
	if (act->sa_flags & SA_SIGINFO)
		flags |= IRONOS_SA_SIGINFO;
	if (act->sa_flags & SA_ONSTACK)
		flags |= IRONOS_SA_ONSTACK;
	if (act->sa_flags & SA_NODEFER)
		flags |= IRONOS_SA_NODEFER;
	if (act->sa_flags & SA_RESTART)
		flags |= IRONOS_SA_RESTART;
	ret = ironos_rt_sigaction(sig,
				  (void (*)(int, void *, void *))(uintptr_t)handler,
				  (void (*)(void))(uintptr_t)restorer,
				  flags);
	if (ret < 0) {
		errno = (int)(-ret);
		return -1;
	}
	actions[sig] = *act;
	if (handler == (uint64_t)(uintptr_t)sig_ignore)
		actions[sig].sa_handler = SIG_IGN;
	return 0;
}

sighandler_t signal(int sig, sighandler_t handler)
{
	struct sigaction act;
	struct sigaction old;

	memset(&act, 0, sizeof(act));
	act.sa_handler = handler;
	act.sa_restorer = ironos_sigreturn_restorer;
	if (sigaction(sig, &act, &old) < 0)
		return SIG_ERR;
	return old.sa_handler;
}

int kill(pid_t pid, int sig)
{
	return (int)posix_ret(ironos_kill(pid, sig));
}

int raise(int sig)
{
	return kill(getpid(), sig);
}

int sigaltstack(const stack_t *ss, stack_t *old_ss)
{
	return (int)posix_ret(ironos_sigaltstack(
		(const struct ironos_stack *)ss,
		(struct ironos_stack *)old_ss));
}
