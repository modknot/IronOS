/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdio.h>

#ifdef PATH_MAX
#undef PATH_MAX
#endif

#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/sched.h>
#include <kernel/security.h>

static struct task test_task;

struct task *task_current(void)
{
	return &test_task;
}

void printk(const char *fmt, ...)
{
	(void)fmt;
}

void *rust_kzalloc(size_t size)
{
	return calloc(1, size);
}

void *rust_kmalloc(size_t size)
{
	return malloc(size);
}

void rust_kfree(const void *ptr)
{
	free((void *)ptr);
}

int main(void)
{
	struct inode home = {
		.mode = S_IFDIR | 0770,
		.uid = 1000,
		.gid = 100,
		.label = "user_home_t",
	};
	struct inode public_file = {
		.mode = S_IFREG | 0666,
		.uid = 1000,
		.gid = 100,
		.label = "public_content_t",
	};
	struct inode secret_file = {
		.mode = S_IFREG | 0666,
		.uid = 1000,
		.gid = 100,
		.label = "secret_t",
	};
	struct inode readonly_file = {
		.mode = S_IFREG | 0400,
		.uid = 0,
		.gid = 0,
		.label = "user_home_t",
	};
	const char policy[] = "allow user_t secret_t r\n";
	const char invalid_policy[] = "allow user_t secret_t q\n";
	struct inode *home_dir;
	struct inode *home_file;
	struct inode *sticky_file;
	const char value[] = "x";

	security_init();
	assert(security_inode_permission(&home, MAY_READ | MAY_WRITE |
					 MAY_EXEC) == 0);

	test_task.cred.caps = 0;
	assert(security_inode_permission(&readonly_file, MAY_WRITE) < 0);
	test_task.cred.uid = 1001;
	test_task.cred.gid = 200;
	test_task.cred.caps = 0;
	test_task.cred.group_count = 0;
	snprintf(test_task.cred.domain, sizeof(test_task.cred.domain), "user_t");
	assert(security_inode_permission(&home, MAY_READ) < 0);
	assert(security_mac_permission(&home, MAY_WRITE) == 0);
	assert(security_inode_permission(&public_file, MAY_READ) == 0);
	assert(security_inode_permission(&public_file, MAY_WRITE) < 0);

	test_task.cred.uid = 0;
	test_task.cred.gid = 0;
	test_task.cred.caps = CAP_MAC_ADMIN;
	assert(security_load_policy(policy, sizeof(policy) - 1) == 0);
	test_task.cred.uid = 1001;
	test_task.cred.gid = 200;
	test_task.cred.caps = 0;
	assert(security_inode_permission(&secret_file, MAY_READ) == 0);
	assert(security_inode_permission(&secret_file, MAY_WRITE) < 0);

	test_task.cred.uid = 0;
	test_task.cred.caps = CAP_MAC_ADMIN;
	assert(security_load_policy(invalid_policy,
				    sizeof(invalid_policy) - 1) < 0);
	assert(!security_policy_ready());
	test_task.cred.uid = 1001;
	test_task.cred.caps = 0;
	assert(security_inode_permission(&secret_file, MAY_READ) < 0);

	security_init();
	home_dir = ramfs_create(ramfs_root(), "home", S_IFDIR | 0700);
	assert(home_dir);
	home_file = ramfs_create(home_dir, "note", S_IFREG | 0644);
	assert(home_file);
	assert(vfs_chown(home_file, 1001, 200) == 0);
	assert(vfs_set_label(home_file, "user_home_t") == 0);
	assert(vfs_chmod(home_file, 0400) == 0);

	test_task.cred.uid = 1001;
	test_task.cred.gid = 200;
	test_task.cred.group_count = 0;
	test_task.cred.caps = 0;
	snprintf(test_task.cred.domain, sizeof(test_task.cred.domain), "user_t");
	assert(vfs_write(home_file, value, sizeof(value) - 1, 0) < 0);
	assert(vfs_chmod(home_file, 0600) == 0);
	assert(vfs_write(home_file, value, sizeof(value) - 1, 0) == 1);
	assert(vfs_chown(home_file, 1002, 200) < 0);

	security_init();
	ramfs_root()->mode = S_IFDIR | 01777;
	assert(vfs_set_label(ramfs_root(), "user_home_t") == 0);
	sticky_file = ramfs_create(ramfs_root(), "sticky", S_IFREG | 0666);
	assert(sticky_file);
	test_task.cred.uid = 1001;
	test_task.cred.gid = 200;
	test_task.cred.caps = 0;
	snprintf(test_task.cred.domain, sizeof(test_task.cred.domain), "user_t");
	assert(vfs_unlink(ramfs_root(), "/sticky") < 0);

	puts("security tests: ok");
	return 0;
}
