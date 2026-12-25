/* SPDX-License-Identifier: GPL-2.0 */
#include "posix-internal.h"

static int main_errno;

int *__errno_location(void)
{
	struct posix_tcb *tcb = ironos_get_fs_base();

	if (tcb && tcb->self == tcb)
		return &tcb->err;
	return &main_errno;
}
