/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _SHELL_REPO_INTERNAL_H
#define _SHELL_REPO_INTERNAL_H

#include <ironos/io/fs.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/pkgrepo.h>

int read_exact(struct io_node *inode, void *buffer, size_t size, u64 offset);
int load_config(struct pkgrepo_config *config);
int metadata_entry(struct io_node *inode, u64 index,
		   struct pkgrepo_entry *out);
int load_slot_metadata(const struct pkgrepo_config *config, u32 index,
		       struct io_node **metadata);
int repo_find_any(const struct pkgrepo_config *config, const char *name,
		  const char *version, u32 *slot, struct pkgrepo_entry *out);
int repo_install_package(const struct pkgrepo_config *config, const char *name,
			 const char *version, int depth);

#endif
