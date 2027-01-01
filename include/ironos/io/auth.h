/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_IO_AUTH_H
#define _IRONOS_IO_AUTH_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define IO_AUTH_NAME_MAX 15
#define IO_AUTH_PASSWORD_MAX 63
#define IO_AUTH_ROOT_NAME "overlord"
#define IO_CRED_GROUP_MAX 8
#define IO_CRED_DOMAIN_MAX 32
#define IO_CRED_LABEL_MAX 64
#define IO_CAP_DAC_OVERRIDE (1ULL << 0)
#define IO_CAP_CHOWN        (1ULL << 1)
#define IO_CAP_SETUID       (1ULL << 2)
#define IO_CAP_MAC_ADMIN    (1ULL << 3)
#define IO_CAP_FOWNER       (1ULL << 4)
#define IO_MAY_READ  4
#define IO_MAY_WRITE 2
#define IO_MAY_EXEC  1

struct io_cred {
	u32 uid;
	u32 gid;
	u32 groups[IO_CRED_GROUP_MAX];
	u8 group_count;
	u8 pad[3];
	u64 caps;
	char domain[IO_CRED_DOMAIN_MAX];
};

struct io_node;

int io_auth_database_load(void);
int io_auth_root_setup(const char *password);
int io_auth_login(const char *name, const char *password,
		  struct io_cred *credentials);
int io_auth_add_user(const char *name, const char *password);
int io_auth_delete_user(const char *name);
int io_auth_change_password(const char *name, const char *old_password,
			    const char *new_password);
struct io_cred *io_auth_cred(void);
void io_auth_refresh(void);
int io_auth_apply(const struct io_cred *cred);
int io_auth_has_cap(u64 capability);
u16 io_auth_umask(void);
int io_auth_permission(const struct io_node *inode, int requested);
int io_auth_policy_ready(void);
long io_auth_getcred(struct io_cred *out);
long io_auth_whoami(char *buf, size_t size);
long io_auth_verify_current(const char *password);
long io_auth_passwd(const char *name, const char *old_password,
		    const char *new_password);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_IO_AUTH_H */
