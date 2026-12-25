/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Advisory whole-file locks keyed by inode identity.  Blocking requests
 * sleep briefly in the caller until a conflicting holder releases through
 * unlock, close or task exit.
 */

#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/locks.h>
#include <kernel/sched.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define VFS_LOCK_SLOTS 64

struct vfs_lock_entry {
	const struct inode_ops *ops;
	u64 ino;
	u32 owner;
	u8 type;
	u8 used;
};

static struct vfs_lock_entry lock_slots[VFS_LOCK_SLOTS];
static spinlock_t lock_mutex = SPINLOCK_INIT;

static int same_inode(const struct inode *inode,
		      const struct vfs_lock_entry *entry)
{
	return entry->ops == inode->ops && entry->ino == inode->ino;
}

static int conflicts(struct inode *inode, u32 owner, int type)
{
	int i;

	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		struct vfs_lock_entry *entry = &lock_slots[i];

		if (!entry->used || entry->owner == owner ||
		    !same_inode(inode, entry))
			continue;
		if (type == VFS_LOCK_EX || entry->type == VFS_LOCK_EX)
			return 1;
	}
	return 0;
}

int vfs_lock_file(struct inode *inode, u32 owner, int op)
{
	int type = op & 3;
	int nb = op & VFS_LOCK_NB;
	int i;
	int found = -1;

	if (!inode)
		return -EINVAL;
	if (op & VFS_LOCK_UN) {
		vfs_lock_release_inode(inode, owner);
		return 0;
	}
	if (type != VFS_LOCK_SH && type != VFS_LOCK_EX)
		return -EINVAL;
	for (;;) {
		spin_lock(&lock_mutex);
		if (!conflicts(inode, owner, type))
			break;
		spin_unlock(&lock_mutex);
		if (nb)
			return -EAGAIN;
		task_sleep_ms(10);
	}
	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		struct vfs_lock_entry *entry = &lock_slots[i];

		if (!entry->used) {
			if (found < 0)
				found = i;
			continue;
		}
		if (entry->owner == owner && same_inode(inode, entry)) {
			entry->type = (u8)type;
			spin_unlock(&lock_mutex);
			return 0;
		}
	}
	if (found < 0) {
		spin_unlock(&lock_mutex);
		return -ENOSPC;
	}
	lock_slots[found].used = 1;
	lock_slots[found].type = (u8)type;
	lock_slots[found].owner = owner;
	lock_slots[found].ops = inode->ops;
	lock_slots[found].ino = inode->ino;
	spin_unlock(&lock_mutex);
	return 0;
}

void vfs_lock_release_inode(struct inode *inode, u32 owner)
{
	int i;

	if (!inode)
		return;
	spin_lock(&lock_mutex);
	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		struct vfs_lock_entry *entry = &lock_slots[i];

		if (entry->used && entry->owner == owner &&
		    same_inode(inode, entry))
			entry->used = 0;
	}
	spin_unlock(&lock_mutex);
}

void vfs_lock_release_owner(u32 owner)
{
	int i;

	spin_lock(&lock_mutex);
	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		if (lock_slots[i].used && lock_slots[i].owner == owner)
			lock_slots[i].used = 0;
	}
	spin_unlock(&lock_mutex);
}

int vfs_lock_query(struct inode *inode, u32 owner, int type, u32 *holder)
{
	int i;
	int conflict = 0;

	if (!inode || (type != VFS_LOCK_SH && type != VFS_LOCK_EX))
		return -EINVAL;
	spin_lock(&lock_mutex);
	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		struct vfs_lock_entry *entry = &lock_slots[i];

		if (!entry->used || entry->owner == owner ||
		    !same_inode(inode, entry))
			continue;
		if (type == VFS_LOCK_EX || entry->type == VFS_LOCK_EX) {
			conflict = entry->type;
			if (holder)
				*holder = entry->owner;
			break;
		}
	}
	spin_unlock(&lock_mutex);
	return conflict;
}

int vfs_lock_is_locked(struct inode *inode)
{
	int i;
	int locked = 0;

	spin_lock(&lock_mutex);
	for (i = 0; i < VFS_LOCK_SLOTS; i++) {
		if (lock_slots[i].used && same_inode(inode, &lock_slots[i])) {
			locked = 1;
			break;
		}
	}
	spin_unlock(&lock_mutex);
	return locked;
}
