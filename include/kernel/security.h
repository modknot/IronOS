/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_SECURITY_H
#define _IRONOS_SECURITY_H

#include <kernel/types.h>

#define SECURITY_GROUP_MAX 8
#define SECURITY_DOMAIN_MAX 32
#define SECURITY_LABEL_MAX 64

#define CAP_DAC_OVERRIDE (1ULL << 0)
#define CAP_CHOWN        (1ULL << 1)
#define CAP_SETUID       (1ULL << 2)
#define CAP_MAC_ADMIN    (1ULL << 3)
#define CAP_FOWNER       (1ULL << 4)
#define CAP_NET_ADMIN    (1ULL << 5)
#define CAP_SYS_TIME     (1ULL << 6)
#define CAP_SYS_ADMIN    (1ULL << 7)
#define SECURITY_ROOT_CAPS (CAP_DAC_OVERRIDE | CAP_CHOWN | CAP_SETUID | \
			    CAP_MAC_ADMIN | CAP_FOWNER | CAP_NET_ADMIN | \
			    CAP_SYS_TIME | CAP_SYS_ADMIN)

#define MAY_READ  4
#define MAY_WRITE 2
#define MAY_EXEC  1

struct security_cred {
	u32 uid;
	u32 gid;
	u32 groups[SECURITY_GROUP_MAX];
	u8 group_count;
	u64 caps;
	char domain[SECURITY_DOMAIN_MAX];
};

struct inode;

void security_init(void);
struct security_cred *security_current_cred(void);
int security_has_cap(u64 capability);
u16 security_current_umask(void);
int security_mac_permission(const struct inode *inode, int requested);
int security_inode_permission(const struct inode *inode, int requested);
int security_load_policy(const char *text, size_t length);
int security_load_persistent_policy(void);
int security_policy_ready(void);

#endif /* _IRONOS_SECURITY_H */
