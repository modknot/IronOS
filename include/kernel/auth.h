/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_AUTH_H
#define _IRONOS_AUTH_H

#include <kernel/security.h>

#define AUTH_NAME_MAX 15
#define AUTH_PASSWORD_MAX 63
#define AUTH_ROOT_NAME "overlord"

int auth_database_load(void);
int auth_root_setup(const char *password);
int auth_login(const char *name, const char *password,
	       struct security_cred *credentials);
int auth_add_user(const char *name, const char *password);
int auth_delete_user(const char *name);
int auth_change_password(const char *name, const char *old_password,
			 const char *new_password);

#endif /* _IRONOS_AUTH_H */
