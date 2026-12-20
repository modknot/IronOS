/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/native.h>
#include <ironos/io/io.h>

/* ---- security / auth ---- */
static int push_cred(void);
static struct io_cred local_cred;
static int cred_loaded;

void io_auth_refresh(void)
{
	struct io_cred kc;

	memset(&local_cred, 0, sizeof(local_cred));
	if (ironos_getcred((struct ironos_cred *)&kc) == 0) {
		int i;

		local_cred.uid = kc.uid;
		local_cred.gid = kc.gid;
		local_cred.group_count = kc.group_count;
		for (i = 0; i < (int)kc.group_count && i < IO_CRED_GROUP_MAX; i++)
			local_cred.groups[i] = kc.groups[i];
		local_cred.caps = kc.caps;
		memcpy(local_cred.domain, kc.domain, sizeof(local_cred.domain));
		local_cred.domain[IO_CRED_DOMAIN_MAX - 1] = '\0';
	} else {
		local_cred.uid = 65534;
		local_cred.gid = 65534;
		strcpy(local_cred.domain, "user_t");
	}
	cred_loaded = 1;
}

struct io_cred *io_auth_cred(void)
{
	if (!cred_loaded)
		io_auth_refresh();
	return &local_cred;
}

int io_auth_has_cap(u64 capability)
{
	return (io_auth_cred()->caps & capability) == capability;
}

u16 io_auth_umask(void)
{
	long m = ironos_umask(0xffffffffU);

	return m < 0 ? 022 : (u16)m;
}

int io_auth_permission(const struct io_node *inode, int requested)
{
	(void)inode;
	(void)requested;
	return 0;
}

int io_auth_policy_ready(void)
{
	return 1;
}

int io_auth_apply(const struct io_cred *cred)
{
	struct io_cred *c = io_auth_cred();

	if (!cred)
		return -EINVAL;
	*c = *cred;
	return push_cred();
}

static int push_cred(void)
{
	struct io_cred *c = io_auth_cred();
	struct io_cred kc;
	int i;

	memset(&kc, 0, sizeof(kc));
	kc.uid = c->uid;
	kc.gid = c->gid;
	kc.group_count = c->group_count;
	for (i = 0; i < (int)c->group_count && i < 8; i++)
		kc.groups[i] = c->groups[i];
	kc.caps = c->caps;
	memcpy(kc.domain, c->domain, sizeof(kc.domain));
	return (int)ironos_setcred((const struct ironos_cred *)&kc);
}

int io_auth_database_load(void)
{
	return (int)ironos_auth_status();
}

int io_auth_root_setup(const char *password)
{
	return (int)ironos_auth_root_setup(password);
}

int io_auth_login(const char *name, const char *password,
	       struct io_cred *credentials)
{
	int ret = (int)ironos_auth_login(name, password);

	if (ret < 0)
		return ret;
	io_auth_refresh();
	if (credentials)
		*credentials = local_cred;
	return 0;
}

int io_auth_add_user(const char *name, const char *password)
{
	return (int)ironos_auth_add_user(name, password, 0);
}

int io_auth_delete_user(const char *name)
{
	return (int)ironos_auth_del_user(name);
}

int io_auth_change_password(const char *name, const char *old_password,
			 const char *new_password)
{
	return (int)ironos_auth_passwd(name, old_password, new_password);
}

long io_auth_getcred(struct io_cred *out)
{
	return ironos_getcred((struct ironos_cred *)out);
}

long io_auth_whoami(char *buf, size_t size)
{
	return ironos_auth_whoami(buf, size);
}

long io_auth_verify_current(const char *password)
{
	return ironos_auth_verify_current(password);
}

long io_auth_passwd(const char *name, const char *old_password,
		    const char *new_password)
{
	return ironos_auth_passwd(name, old_password, new_password);
}

