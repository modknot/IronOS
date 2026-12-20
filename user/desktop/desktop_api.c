/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/syscall.h>
#include <kernel/shell.h>
#include <kernel/string.h>

const char *shell_current_login(void)
{
	static char name[32];
	struct ironos_cred cred;

	if (ironos_getcred(&cred) == 0)
		(void)cred;
	if (ironos_auth_whoami(name, sizeof(name)) < 0 || !name[0])
		return "";
	if (!strcmp(name, "guest"))
		return "";
	return name;
}

int shell_verify_password(const char *password)
{
	if (!password)
		return -1;
	return (int)ironos_auth_verify_current(password);
}
