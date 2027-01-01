/* SPDX-License-Identifier: GPL-2.0 */
#include <ironos/io/crypto.h>
#include <ironos/io/errno.h>
#include <ironos/io/fs.h>
#include <ironos/io/mexi.h>
#include <ironos/io/memory.h>
#include <ironos/io/pkgdb.h>
#include <ironos/io/pkgrepo.h>
#include <ironos/io/print.h>
#include <ironos/io/auth.h>
#include <ironos/io/string.h>
#include <ironos/io/time.h>

#include "shell.h"


#include "shell-repo-internal.h"

void cmd_pkg_repo_search(const char *term)
{
	struct pkgrepo_config config;
	struct pkgrepo_metadata_header header;
	u64 matches = 0;
	u32 i;
	int ret;
	int cached = 0;

	ret = load_config(&config);
	if (ret < 0) {
		io_print("pkg: repository metadata unavailable (%d); "
		       "run pkg repo update\n", ret);
		return;
	}
	for (i = 0; i < config.count; i++) {
		struct io_node *metadata;
		u64 j;

		if (load_slot_metadata(&config, i, &metadata) < 0)
			continue;
		cached++;
		if (read_exact(metadata, &header, sizeof(header), 0) < 0)
			continue;
		for (j = 0; j < header.count; j++) {
			struct pkgrepo_entry entry;

			if (metadata_entry(metadata, j, &entry) < 0)
				break;
			if (term && *term && !strstr(entry.name, term))
				continue;
			io_print("  %s %s\n", entry.name, entry.version);
			matches++;
		}
	}
	if (!cached) {
		io_print("pkg: repository metadata unavailable (-2); "
		       "run pkg repo update\n");
		return;
	}
	if (!matches)
		io_print("  no matching packages\n");
}

int pkg_repo_install(const char *name, const char *version)
{
	struct pkgrepo_config config;
	int ret;
	u32 i;
	int cached = 0;

	if (io_auth_cred()->uid != 0) {
		io_print("pkg: install requires overlord\n");
		return -EPERM;
	}
	ret = load_config(&config);
	if (ret < 0) {
		io_print("pkg: repository metadata unavailable (%d); "
		       "run pkg repo update\n", ret);
		return ret;
	}
	for (i = 0; i < config.count && !cached; i++) {
		struct io_node *metadata;

		if (load_slot_metadata(&config, i, &metadata) == 0)
			cached = 1;
	}
	if (!cached) {
		io_print("pkg: repository metadata unavailable (-2); "
		       "run pkg repo update\n");
		return -ENOENT;
	}
	ret = repo_install_package(&config, name, version, 0);
	if (ret < 0)
		io_print("pkg: install %s failed (%d)\n", name, ret);
	else
		io_print("pkg: install %s complete\n", name);
	return ret;
}

int pkg_repo_show_entry(const char *name, const char *version)
{
	struct pkgrepo_config config;
	struct pkgrepo_entry entry;
	u32 slot;
	int ret;

	ret = load_config(&config);
	if (ret < 0)
		return ret;
	ret = repo_find_any(&config, name, version, &slot, &entry);
	if (ret < 0)
		return ret;
	io_print("available: %s %s (%s)\n", entry.name, entry.version,
	       entry.path);
	return 0;
}
