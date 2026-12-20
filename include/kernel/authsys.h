/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_AUTHSYS_H
#define _IRONOS_AUTHSYS_H

#include <ironos/syscall.h>
#include <kernel/types.h>

int authsys_status(void);
int authsys_root_setup(const char *password);
int authsys_login(const char *name, const char *password);
int authsys_whoami(char *buf, size_t size);
int authsys_verify_current(const char *password);
int authsys_add_user(const char *name, const char *password);
int authsys_del_user(const char *name);
int authsys_passwd(const char *name, const char *old_password,
		   const char *new_password);
int authsys_escalate(const char *password);
int authsys_setcred(const struct ironos_cred *cred);
int authsys_getcred(struct ironos_cred *cred);

#endif