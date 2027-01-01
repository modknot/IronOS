/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/authsys.h>
#include <kernel/audit.h>
#include <kernel/auth.h>
#include <kernel/errno.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/string.h>
#include <kernel/tty.h>

int authsys_status(void)
{
	return auth_database_load();
}

int authsys_root_setup(const char *password)
{
	if (!password)
		return -EINVAL;
	return auth_root_setup(password);
}

int authsys_login(const char *name, const char *password)
{
	struct security_cred cred;
	struct security_cred *current;
	int ret;

	memset(&cred, 0, sizeof(cred));
	if (!name || !password)
		return -EINVAL;
	ret = auth_login(name, password, &cred);
	if (ret < 0) {
		audit_log(AUDIT_AUTH, cred.uid, task_current()->pid, ret,
			  "login failed");
		return ret;
	}
	current = security_current_cred();
	if (!current)
		return -EPERM;
	*current = cred;
	tty_set_login(name);
	audit_log(AUDIT_AUTH, cred.uid, task_current()->pid, 0, "login ok");
	return 0;
}

int authsys_whoami(char *buf, size_t size)
{
	const char *name = tty_get_login();

	if (!buf || !size)
		return -EINVAL;
	if (!name || !name[0])
		name = "guest";
	if (strlen(name) + 1 > size)
		return -ENAMETOOLONG;
	strcpy(buf, name);
	return 0;
}

int authsys_verify_current(const char *password)
{
	const char *name = tty_get_login();
	struct security_cred cred;

	if (!name || !name[0])
		return -ENOENT;
	if (!password)
		return -EINVAL;
	return auth_login(name, password, &cred);
}

int authsys_add_user(const char *name, const char *password)
{
	int ret;

	if (!name || !password)
		return -EINVAL;
	ret = auth_add_user(name, password);
	audit_log(AUDIT_AUTH, security_current_cred() ? security_current_cred()->uid : 0,
		  task_current()->pid, ret, ret < 0 ? "add-user failed" : "add-user ok");
	return ret;
}

int authsys_del_user(const char *name)
{
	int ret;

	if (!name)
		return -EINVAL;
	ret = auth_delete_user(name);
	audit_log(AUDIT_AUTH, security_current_cred() ? security_current_cred()->uid : 0,
		  task_current()->pid, ret, ret < 0 ? "del-user failed" : "del-user ok");
	return ret;
}

int authsys_passwd(const char *name, const char *old_password,
		   const char *new_password)
{
	if (!name || !name[0])
		name = tty_get_login();
	if (!name || !name[0])
		return -ENOENT;
	if (!old_password || !new_password)
		return -EINVAL;
	return auth_change_password(name, old_password, new_password);
}

int authsys_escalate(const char *password)
{
	struct security_cred cred;
	struct security_cred *current;
	int ret;

	if (!password)
		return -EINVAL;
	ret = auth_login(AUTH_ROOT_NAME, password, &cred);
	if (ret < 0)
		return ret;
	current = security_current_cred();
	if (!current)
		return -EPERM;
	*current = cred;
	return 0;
}

int authsys_getcred(struct ironos_cred *out)
{
	struct security_cred *current = security_current_cred();
	struct security_cred copy;
	size_t i;

	if (!out)
		return -EINVAL;
	if (!current)
		return -ENOENT;
	copy = *current;
	memset(out, 0, sizeof(*out));
	out->uid = copy.uid;
	out->gid = copy.gid;
	out->group_count = copy.group_count;
	if (out->group_count > SECURITY_GROUP_MAX)
		out->group_count = SECURITY_GROUP_MAX;
	for (i = 0; i < out->group_count; i++)
		out->groups[i] = copy.groups[i];
	out->caps = copy.caps;
	strncpy(out->domain, copy.domain, sizeof(out->domain) - 1);
	return 0;
}

int authsys_setcred(const struct ironos_cred *cred)
{
	struct security_cred *current = security_current_cred();
	struct security_cred copy;
	size_t i;

	if (!cred || !current)
		return -EINVAL;
	memset(&copy, 0, sizeof(copy));
	copy.uid = cred->uid;
	copy.gid = cred->gid;
	copy.group_count = cred->group_count;
	if (copy.group_count > SECURITY_GROUP_MAX)
		return -EINVAL;
	for (i = 0; i < copy.group_count; i++) {
		if (!cred->groups[i])
			return -EINVAL;
		copy.groups[i] = cred->groups[i];
	}
	copy.caps = cred->caps;
	memcpy(copy.domain, cred->domain, sizeof(copy.domain));
	copy.domain[sizeof(copy.domain) - 1] = '\0';
	if (current->uid != 0) {
		int is_guest_drop = copy.uid == 65534 && copy.gid == 65534 &&
				    !copy.caps && !copy.group_count;

		if (!is_guest_drop)
			return -EPERM;
	}
	*current = copy;
	return 0;
}