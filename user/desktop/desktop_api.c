/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/io.h>
#include <ironos/io/shell.h>
#include <ironos/io/string.h>

const char *shell_current_login(void)
{
	static char name[32];
	struct io_cred cred;

	if (io_auth_getcred(&cred) == 0)
		(void)cred;
	if (io_auth_whoami(name, sizeof(name)) < 0 || !name[0])
		return "";
	if (!strcmp(name, "guest"))
		return "";
	return name;
}

int shell_verify_password(const char *password)
{
	if (!password)
		return -1;
	return (int)io_auth_verify_current(password);
}
