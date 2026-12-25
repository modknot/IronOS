/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_LOCKS_H
#define _IRONOS_LOCKS_H

#include <kernel/types.h>

struct inode;

#define VFS_LOCK_SH 1
#define VFS_LOCK_EX 2
#define VFS_LOCK_NB 4
#define VFS_LOCK_UN 8

int vfs_lock_file(struct inode *inode, u32 owner, int op);
void vfs_lock_release_inode(struct inode *inode, u32 owner);
void vfs_lock_release_owner(u32 owner);
int vfs_lock_is_locked(struct inode *inode);
int vfs_lock_query(struct inode *inode, u32 owner, int type, u32 *holder);

#endif /* _IRONOS_LOCKS_H */
