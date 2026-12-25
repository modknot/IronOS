/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_PKGDB_H
#define _IRONOS_PKGDB_H

#ifdef __cplusplus
extern "C" {
#endif

#include <ironos/io/types.h>

#define PKGDB_PATH "/iron/cfg/ironos-packages.bin"
#define PKGDB_NAME_MAX 64
#define PKGDB_VERSION_MAX 32

struct pkgdb_file {
	u32 kind;
	char name[64];
};

struct pkgdb_dependency {
	char name[PKGDB_NAME_MAX];
	char version[PKGDB_VERSION_MAX];
};

struct pkgdb_package {
	char name[PKGDB_NAME_MAX];
	char version[PKGDB_VERSION_MAX];
	struct pkgdb_file *files;
	u64 file_count;
	struct pkgdb_dependency *dependencies;
	u64 dependency_count;
};

struct pkgdb {
	struct pkgdb_package *packages;
	u64 count;
};

void pkgdb_free(struct pkgdb *db);
int pkgdb_load(struct pkgdb *db);
int pkgdb_save(const struct pkgdb *db);
struct pkgdb_package *pkgdb_find(struct pkgdb *db, const char *name);
int pkgdb_remove(struct pkgdb *db, const char *name);
int pkgdb_remove_file(struct pkgdb *db, u32 kind, const char *name);
int pkgdb_add(struct pkgdb *db, const struct pkgdb_package *package);
int pkgdb_dependencies_satisfied(const struct pkgdb *db,
				 const struct pkgdb_package *package);
int pkgdb_package_used(const struct pkgdb *db, const char *name);
int pkgdb_version_compare(const char *a, const char *b);
int pkgdb_version_match(const char *installed, const char *constraint);
int pkg_rollback_save(const struct pkgdb_package *package);
int pkg_rollback_restore(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* _IRONOS_PKGDB_H */
