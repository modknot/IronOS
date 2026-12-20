/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/ed25519.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/mexi.h>
#include <kernel/mm.h>
#include <kernel/pkgdb.h>
#include <kernel/pkgrepo.h>
#include <kernel/printk.h>
#include <kernel/security.h>
#include <kernel/string.h>

#include "shell.h"

#define PKGREPO_SIGNATURE_SIZE 64
#define PKGREPO_METADATA_HEADER_SIZE sizeof(struct pkgrepo_metadata_header)
#define PKGREPO_METADATA_MAX (1024 * 1024)

static int hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int parse_hex(const char *text, u8 *data, size_t size)
{
	size_t i;

	if (strlen(text) != size * 2)
		return -EINVAL;
	for (i = 0; i < size; i++) {
		int high = hex_value(text[i * 2]);
		int low = hex_value(text[i * 2 + 1]);

		if (high < 0 || low < 0)
			return -EINVAL;
		data[i] = (u8)((high << 4) | low);
	}
	return 0;
}

static void format_hex(const u8 *data, size_t size, char *text)
{
	static const char digits[] = "0123456789abcdef";
	size_t i;

	for (i = 0; i < size; i++) {
		text[i * 2] = digits[data[i] >> 4];
		text[i * 2 + 1] = digits[data[i] & 15];
	}
	text[size * 2] = '\0';
}

static int valid_field(const char *value, size_t size)
{
	size_t i;
	size_t length = 0;

	while (length < size && value[length])
		length++;
	if (!length || length == size)
		return 0;
	for (i = 0; i < length; i++) {
		char c = value[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+'))
			return 0;
	}
	return strcmp(value, ".") && strcmp(value, "..");
}

static int valid_url(const char *url)
{
	size_t length = strlen(url);
	size_t i;

	if (length < 8 || length >= PKGREPO_URL_MAX ||
	    strncmp(url, "http://", 7))
		return 0;
	for (i = 7; i < length; i++) {
		if (url[i] <= 0x20 || url[i] >= 0x7f ||
		    url[i] == '#' || url[i] == '?')
			return 0;
	}
	return 1;
}

static int valid_package_path(const char *path)
{
	size_t i;
	size_t length = strlen(path);

	if (!length || length >= PKGREPO_ENTRY_PATH_MAX ||
	    path[0] == '/' || path[0] == '.' || strchr(path, '?') ||
	    strchr(path, '#'))
		return 0;
	for (i = 0; i < length; i++) {
		char c = path[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' ||
		      c == '-' || c == '+' || c == '/'))
			return 0;
	}
	return 1;
}

static int read_exact(struct inode *inode, void *buffer, size_t size,
		      u64 offset)
{
	u8 *out = buffer;
	size_t done = 0;

	while (done < size) {
		ssize_t n = vfs_read(inode, out + done, size - done,
				     offset + done);

		if (n <= 0)
			return n < 0 ? (int)n : -EIO;
		done += (size_t)n;
	}
	return 0;
}

static void repo_cache_path(u32 index, char *path, size_t size)
{
	if (index == 0)
		snprintf(path, size, "%s", PKGREPO_CACHE_PATH);
	else
		snprintf(path, size, PKGREPO_CACHE_ALT_PATH, index);
}

static int load_config(struct pkgrepo_config *config)
{
	struct inode *inode = vfs_lookup_path(PKGREPO_CONFIG_PATH,
					      ramfs_root());
	u32 i;
	int ret;

	if (!inode || !S_ISREG(inode->mode) ||
	    inode->size != sizeof(*config))
		return -ENOENT;
	ret = read_exact(inode, config, sizeof(*config), 0);
	if (ret < 0 || memcmp(config->magic, "IPREPO02", 8) ||
	    config->version != 2)
		return -EINVAL;
	if (!config->count || config->count > PKGREPO_MAX_REPOS)
		return -EINVAL;
	for (i = 0; i < config->count; i++) {
		if (!valid_url(config->slots[i].base_url))
			return -EINVAL;
	}
	return 0;
}

static int ensure_cfg_dir(void)
{
	struct inode *dir = vfs_lookup_path("/iron/cfg", ramfs_root());
	int ret;

	if (dir)
		return S_ISDIR(dir->mode) ? 0 : -ENOTDIR;
	ret = vfs_mkdir(ramfs_root(), "/iron/cfg");
	if (ret < 0 && ret != -EEXIST)
		return ret;
	dir = vfs_lookup_path("/iron/cfg", ramfs_root());
	return dir && S_ISDIR(dir->mode) ? 0 : -ENOENT;
}

static int save_config(const struct pkgrepo_config *config)
{
	struct inode *inode;
	ssize_t n;
	int ret;

	ret = ensure_cfg_dir();
	if (ret < 0)
		return ret;
	inode = vfs_lookup_path(PKGREPO_CONFIG_PATH, ramfs_root());
	if (!inode)
		inode = vfs_create_file(ramfs_root(), PKGREPO_CONFIG_PATH);
	if (!inode)
		return -EIO;
	n = vfs_truncate(inode, 0);
	if (n < 0)
		return (int)n;
	n = vfs_write(inode, config, sizeof(*config), 0);
	if (n != (ssize_t)sizeof(*config))
		return n < 0 ? (int)n : -EIO;
	return vfs_chmod(inode, 0600);
}

static int metadata_entry(struct inode *inode, u64 index,
			  struct pkgrepo_entry *entry)
{
	u64 offset = PKGREPO_METADATA_HEADER_SIZE +
		     index * sizeof(*entry);

	return read_exact(inode, entry, sizeof(*entry), offset);
}

static int verify_metadata(struct inode *inode,
			   const struct pkgrepo_slot *slot)
{
	struct pkgrepo_metadata_header header;
	u8 signature[PKGREPO_SIGNATURE_SIZE];
	u64 count;
	u64 metadata_size;
	u64 i;
	int ret;

	if (inode->size < PKGREPO_METADATA_HEADER_SIZE +
	    PKGREPO_SIGNATURE_SIZE)
		return -EINVAL;
	ret = read_exact(inode, &header, sizeof(header), 0);
	if (ret < 0 || memcmp(header.magic, "IPREPO01", 8) ||
	    header.version != 1)
		return -EINVAL;
	count = header.count;
	if (count > (inode->size - PKGREPO_METADATA_HEADER_SIZE -
		     PKGREPO_SIGNATURE_SIZE) / sizeof(struct pkgrepo_entry))
		return -EINVAL;
	metadata_size = PKGREPO_METADATA_HEADER_SIZE +
			count * sizeof(struct pkgrepo_entry);
	if (metadata_size > inode->size - PKGREPO_SIGNATURE_SIZE)
		return -EINVAL;
	ret = read_exact(inode, signature, sizeof(signature), metadata_size);
	if (ret < 0)
		return ret;
	for (i = 0; i < count; i++) {
		struct pkgrepo_entry entry;

		ret = metadata_entry(inode, i, &entry);
		if (ret < 0 ||
		    !valid_field(entry.name, sizeof(entry.name)) ||
		    !valid_field(entry.version, sizeof(entry.version)) ||
		    !valid_package_path(entry.path))
			return -EINVAL;
	}
	{
		u8 *message;
		int ok;

		if (metadata_size > PKGREPO_METADATA_MAX)
			return -EINVAL;
		message = kmalloc((size_t)metadata_size);
		if (!message)
			return -ENOMEM;
		ret = read_exact(inode, message, (size_t)metadata_size, 0);
		if (ret < 0) {
			kfree(message);
			return ret;
		}
		ok = iron_ed25519_verify(slot->public_key, signature, message,
					 (size_t)metadata_size);
		kfree(message);
		return ok ? 0 : -EACCES;
	}
}

static int version_compare(const char *a, const char *b)
{
	const char *pa = a;
	const char *pb = b;

	while (*pa || *pb) {
		u64 va = 0;
		u64 vb = 0;

		while (*pa >= '0' && *pa <= '9')
			va = va * 10 + (u64)(*pa++ - '0');
		while (*pb >= '0' && *pb <= '9')
			vb = vb * 10 + (u64)(*pb++ - '0');
		if (va < vb)
			return -1;
		if (va > vb)
			return 1;
		if (*pa == '.')
			pa++;
		if (*pb == '.')
			pb++;
		if (*pa && *pa != '.' && (*pa < '0' || *pa > '9'))
			return strcmp(pa, pb);
		if (*pb && *pb != '.' && (*pb < '0' || *pb > '9'))
			return strcmp(pa, pb);
	}
	return 0;
}

static int build_url(const struct pkgrepo_slot *slot, const char *path,
		     char *url, size_t size)
{
	size_t base_length = strlen(slot->base_url);
	size_t path_length = strlen(path);
	int slash = base_length && slot->base_url[base_length - 1] == '/';

	if (base_length + path_length + (slash ? 0 : 1) >= size)
		return -ENAMETOOLONG;
	strcpy(url, slot->base_url);
	if (!slash)
		url[base_length++] = '/';
	memcpy(url + base_length, path, path_length + 1);
	return 0;
}

static int repo_install_package(const struct pkgrepo_config *config,
				const char *name, const char *version,
				int depth);

static int repo_reverse_conflict(struct pkgdb *db, const char *name,
				 const char *version)
{
	u64 i, j;

	for (i = 0; i < db->count; i++) {
		const struct pkgdb_package *package = &db->packages[i];

		if (!strcmp(package->name, name))
			continue;
		for (j = 0; j < package->dependency_count; j++) {
			const struct pkgdb_dependency *dep =
				&package->dependencies[j];

			if (!strcmp(dep->name, name) &&
			    strcmp(dep->version, version)) {
				printk("pkg: dependency conflict: %s %s requires %s %s\n",
				       package->name, package->version,
				       dep->name, dep->version);
				return 1;
			}
		}
	}
	return 0;
}

static int update_one(const struct pkgrepo_config *config,
		      const struct pkgrepo_entry *entry)
{
	struct pkgdb db;
	struct pkgdb_package *installed;
	int ret;

	ret = pkgdb_load(&db);
	if (ret < 0)
		return ret;
	installed = pkgdb_find(&db, entry->name);
	if (installed && version_compare(installed->version,
					 entry->version) >= 0) {
		pkgdb_free(&db);
		return 0;
	}
	pkgdb_free(&db);
	return repo_install_package(config, entry->name,
				    entry->version, 0);
}

static int ensure_work_dir(void)
{
	struct inode *dir = vfs_lookup_path("/iron/work", ramfs_root());
	int ret;

	if (dir)
		return S_ISDIR(dir->mode) ? 0 : -ENOTDIR;
	ret = vfs_mkdir(ramfs_root(), "/iron/work");
	if (ret < 0 && ret != -EEXIST)
		return ret;
	dir = vfs_lookup_path("/iron/work", ramfs_root());
	return dir && S_ISDIR(dir->mode) ? 0 : -ENOENT;
}

static int load_slot_metadata(const struct pkgrepo_config *config, u32 index,
			      struct inode **metadata)
{
	char path[64];
	struct inode *inode;
	int ret;

	repo_cache_path(index, path, sizeof(path));
	inode = vfs_lookup_path(path, ramfs_root());
	if (!inode || !S_ISREG(inode->mode))
		return -ENOENT;
	ret = verify_metadata(inode, &config->slots[index]);
	if (ret < 0)
		return ret;
	*metadata = inode;
	return 0;
}

static int repo_find_entry(struct inode *metadata, const char *name,
			   const char *version, struct pkgrepo_entry *out)
{
	struct pkgrepo_metadata_header header;
	u64 i;
	int found = 0;
	int ret;

	ret = read_exact(metadata, &header, sizeof(header), 0);
	if (ret < 0)
		return ret;
	for (i = 0; i < header.count; i++) {
		struct pkgrepo_entry entry;

		ret = metadata_entry(metadata, i, &entry);
		if (ret < 0)
			return ret;
		if (strcmp(entry.name, name))
			continue;
		if (version && *version && strcmp(entry.version, version))
			continue;
		if (!found || version_compare(entry.version, out->version) > 0)
			*out = entry;
		found = 1;
	}
	return found ? 0 : -ENOENT;
}

static int repo_find_any(const struct pkgrepo_config *config,
			 const char *name, const char *version,
			 u32 *slot_out, struct pkgrepo_entry *out)
{
	struct pkgrepo_entry best;
	u32 best_slot = 0;
	int found = 0;
	u32 i;

	for (i = 0; i < config->count; i++) {
		struct pkgrepo_entry entry;
		struct inode *metadata;
		int ret;

		ret = load_slot_metadata(config, i, &metadata);
		if (ret < 0)
			continue;
		ret = repo_find_entry(metadata, name, version, &entry);
		if (ret < 0)
			continue;
		if (!found || version_compare(entry.version, best.version) > 0) {
			best = entry;
			best_slot = i;
			found = 1;
		}
	}
	if (!found)
		return -ENOENT;
	*slot_out = best_slot;
	*out = best;
	return 0;
}

static int repo_fetch_entry(const struct pkgrepo_slot *slot,
			    const struct pkgrepo_entry *entry, char *target,
			    size_t target_size)
{
	char url[PKGREPO_URL_MAX + PKGREPO_ENTRY_PATH_MAX];
	char sha256[65];
	char name[NAME_MAX + 1];
	const char *slash = strrchr(entry->path, '/');
	int ret;

	strcpy(name, slash ? slash + 1 : entry->path);
	if (strlen(name) < 6 ||
	    strcmp(name + strlen(name) - 5, ".mexi"))
		return -EINVAL;
	snprintf(target, target_size, "/iron/work/repo-%s", name);
	if (vfs_lookup_path(target, ramfs_root()))
		(void)vfs_unlink(ramfs_root(), target);
	ret = build_url(slot, entry->path, url, sizeof(url));
	if (ret < 0)
		return ret;
	format_hex(entry->sha256, sizeof(entry->sha256), sha256);
	ret = pkg_fetch_to(url, sha256, target);
	if (ret < 0)
		return ret;
	return 0;
}

static int repo_install_package(const struct pkgrepo_config *config,
				const char *name, const char *version,
				int depth)
{
	struct pkgrepo_entry entry;
	struct mexi_archive_info info;
	u32 slot;
	char target[NAME_MAX + 32];
	u64 i;
	int ret;

	if (depth > 8)
		return -EINVAL;
	ret = repo_find_any(config, name, version, &slot, &entry);
	if (ret < 0) {
		printk("pkg: %s%s%s not found in repository\n", name,
		       version ? " " : "", version ? version : "");
		return ret;
	}
	{
		struct pkgdb db;
		struct pkgdb_package *installed;

		if (pkgdb_load(&db) == 0) {
			installed = pkgdb_find(&db, entry.name);
			if (installed) {
				int cmp = version_compare(installed->version,
							  entry.version);

				if (cmp > 0) {
					printk("pkg: %s %s is newer than %s; "
					       "refusing downgrade\n",
					       entry.name, installed->version,
					       entry.version);
					pkgdb_free(&db);
					return -EINVAL;
				}
				if (cmp == 0 && repo_reverse_conflict(&db,
						entry.name, entry.version)) {
					pkgdb_free(&db);
					return -EBUSY;
				}
				if (cmp == 0) {
					printk("pkg: %s %s already installed\n",
					       entry.name, entry.version);
					pkgdb_free(&db);
					return 0;
				}
				if (repo_reverse_conflict(&db, entry.name,
							  entry.version)) {
					pkgdb_free(&db);
					return -EBUSY;
				}
			}
			pkgdb_free(&db);
		}
	}
	ret = ensure_work_dir();
	if (ret < 0)
		return ret;
	ret = repo_fetch_entry(&config->slots[slot], &entry, target,
			       sizeof(target));
	if (ret < 0) {
		printk("pkg: cannot fetch %s %s (%d)\n", entry.name,
		       entry.version, ret);
		return ret;
	}
	ret = mexi_archive_info(target, &info);
	if (ret < 0) {
		printk("pkg: cannot read %s metadata (%d)\n", name, ret);
		(void)vfs_unlink(ramfs_root(), target);
		return ret;
	}
	for (i = 0; i < info.dependency_count; i++) {
		struct pkgdb db;
		struct pkgdb_package *installed;
		int satisfied = 0;

		if (pkgdb_load(&db) == 0) {
			installed = pkgdb_find(&db, info.dependencies[i].name);
			if (installed) {
				int cmp = version_compare(installed->version,
							  info.dependencies[i].version);

				if (cmp > 0) {
					printk("pkg: dependency conflict: %s %s "
					       "required, %s installed\n",
					       info.dependencies[i].name,
					       info.dependencies[i].version,
					       installed->version);
					pkgdb_free(&db);
					(void)vfs_unlink(ramfs_root(), target);
					return -EINVAL;
				}
				if (cmp == 0)
					satisfied = 1;
			}
			pkgdb_free(&db);
		}
		if (satisfied)
			continue;
		ret = repo_install_package(config,
					   info.dependencies[i].name,
					   info.dependencies[i].version, depth + 1);
		if (ret < 0) {
			(void)vfs_unlink(ramfs_root(), target);
			return ret;
		}
	}
	ret = mexi_install_file(target);
	(void)vfs_unlink(ramfs_root(), target);
	return ret;
}

static int repo_update_slot(const struct pkgrepo_config *config, u32 index)
{
	char cache[64];
	char url[PKGREPO_URL_MAX];
	struct inode *metadata;
	struct pkgrepo_metadata_header header;
	u64 count;
	u64 i;
	int failed = 0;
	int ret;

	repo_cache_path(index, cache, sizeof(cache));
	if (vfs_lookup_path(cache, ramfs_root()))
		(void)vfs_unlink(ramfs_root(), cache);
	ret = build_url(&config->slots[index], "repo.meta", url, sizeof(url));
	if (ret < 0) {
		printk("pkg: repository %u URL is too long\n", index + 1);
		return ret;
	}
	ret = pkg_fetch_to(url, NULL, cache);
	if (ret < 0) {
		printk("pkg: repository %u update failed (%d)\n", index + 1, ret);
		return ret;
	}
	metadata = vfs_lookup_path(cache, ramfs_root());
	ret = verify_metadata(metadata, &config->slots[index]);
	if (ret < 0) {
		(void)vfs_unlink(ramfs_root(), cache);
		printk("pkg: repository metadata signature rejected (%d)\n", ret);
		return ret;
	}
	ret = read_exact(metadata, &header, sizeof(header), 0);
	if (ret < 0)
		return ret;
	count = header.count;
	for (i = 0; i < count; i++) {
		struct pkgrepo_entry entry;

		ret = metadata_entry(metadata, i, &entry);
		if (ret < 0)
			break;
		ret = update_one(config, &entry);
		if (ret < 0) {
			failed = 1;
			printk("pkg: update %s %s failed (%d)\n",
			       entry.name, entry.version, ret);
		}
	}
	printk("pkg: repository %u: %llu entries\n", index + 1,
	       (unsigned long long)count);
	return failed ? -EIO : (int)count;
}

void cmd_pkg_repo(struct inode *cwd, int argc, char **argv)
{
	struct pkgrepo_config config;
	u64 total = 0;
	u32 i;
	int failed = 0;
	int ret;

	(void)cwd;
	if (security_current_cred()->uid != 0) {
		printk("pkg: repository management requires root\n");
		return;
	}
	if (argc == 4 && !strcmp(argv[1], "add")) {
		struct pkgrepo_slot slot;

		memset(&slot, 0, sizeof(slot));
		if (!valid_url(argv[2]) ||
		    parse_hex(argv[3], slot.public_key,
			      sizeof(slot.public_key)) < 0) {
			printk("pkg: repository URL or public key is invalid\n");
			return;
		}
		strcpy(slot.base_url, argv[2]);
		memset(&config, 0, sizeof(config));
		ret = load_config(&config);
		if (ret < 0 && ret != -ENOENT) {
			memset(&config, 0, sizeof(config));
			ret = 0;
		}
		for (i = 0; i < config.count; i++) {
			if (!strcmp(config.slots[i].base_url, argv[2])) {
				config.slots[i] = slot;
				break;
			}
		}
		if (i == config.count) {
			if (config.count >= PKGREPO_MAX_REPOS) {
				printk("pkg: repository table is full (%u max)\n",
				       PKGREPO_MAX_REPOS);
				return;
			}
			config.slots[config.count++] = slot;
		}
		memcpy(config.magic, "IPREPO02", 8);
		config.version = 2;
		ret = save_config(&config);
		printk("pkg: repository %s (%u configured)\n",
		       ret < 0 ? "configuration failed" : "configured",
		       config.count);
		return;
	}
	if (argc == 2 && !strcmp(argv[1], "list")) {
		ret = load_config(&config);
		if (ret < 0) {
			printk("pkg: repository is not configured (%d)\n", ret);
			return;
		}
		for (i = 0; i < config.count; i++) {
			char cache[64];
			struct inode *meta;

			repo_cache_path(i, cache, sizeof(cache));
			meta = vfs_lookup_path(cache, ramfs_root());
			printk("  %u: %s (%s)\n", i + 1,
			       config.slots[i].base_url,
			       meta ? "cached" : "no cache");
		}
		return;
	}
	if (argc == 3 && !strcmp(argv[1], "remove")) {
		u32 remove_index = config.count;

		ret = load_config(&config);
		if (ret < 0) {
			printk("pkg: repository is not configured (%d)\n", ret);
			return;
		}
		for (i = 0; i < config.count; i++) {
			if (!strcmp(config.slots[i].base_url, argv[2])) {
				remove_index = i;
				break;
			}
		}
		if (remove_index == config.count && argv[2][0] >= '1' &&
		    argv[2][0] <= '9' && !argv[2][1]) {
			remove_index = (u32)(argv[2][0] - '1');
		}
		if (remove_index >= config.count) {
			printk("pkg: no such repository %s\n", argv[2]);
			return;
		}
		for (i = remove_index; i + 1 < config.count; i++)
			config.slots[i] = config.slots[i + 1];
		memset(&config.slots[config.count - 1], 0,
		       sizeof(config.slots[0]));
		config.count--;
		{
			char old_cache[64];

			for (i = remove_index; i < config.count; i++) {
				char from[64];
				char to[64];
				struct inode *src;
				struct inode *dst;
				u8 *buffer;
				u64 pos = 0;

				repo_cache_path(i + 1, from, sizeof(from));
				repo_cache_path(i, to, sizeof(to));
				src = vfs_lookup_path(from, ramfs_root());
				if (!src || !S_ISREG(src->mode))
					continue;
				if (vfs_lookup_path(to, ramfs_root()))
					(void)vfs_unlink(ramfs_root(), to);
				dst = vfs_create_file(ramfs_root(), to);
				if (!dst)
					continue;
				buffer = kmalloc(2048);
				if (!buffer)
					continue;
				while (pos < src->size) {
					size_t chunk = sizeof(buffer);
					ssize_t n;

					if (chunk > src->size - pos)
						chunk = (size_t)(src->size - pos);
					n = vfs_read(src, buffer, chunk, pos);
					if (n <= 0)
						break;
					if (vfs_write(dst, buffer, (size_t)n,
						      pos) != n)
						break;
					pos += (u64)n;
				}
				kfree(buffer);
				(void)vfs_unlink(ramfs_root(), from);
			}
			repo_cache_path(config.count, old_cache, sizeof(old_cache));
			if (vfs_lookup_path(old_cache, ramfs_root()))
				(void)vfs_unlink(ramfs_root(), old_cache);
		}
		if (!config.count) {
			if (vfs_lookup_path(PKGREPO_CONFIG_PATH, ramfs_root()))
				(void)vfs_unlink(ramfs_root(),
						 PKGREPO_CONFIG_PATH);
		} else {
			ret = save_config(&config);
			if (ret < 0) {
				printk("pkg: repository save failed (%d)\n", ret);
				return;
			}
		}
		printk("pkg: repository removed\n");
		return;
	}
	if (argc != 2 || strcmp(argv[1], "update")) {
		printk("usage: pkg repo add <http-url> <ed25519-public-key> | "
		       "pkg repo list | pkg repo remove <url|index> | "
		       "pkg repo update\n");
		return;
	}
	ret = load_config(&config);
	if (ret < 0) {
		printk("pkg: repository is not configured (%d)\n", ret);
		return;
	}
	ret = ensure_cfg_dir();
	if (ret < 0) {
		printk("pkg: cannot create repository cache directory (%d)\n", ret);
		return;
	}
	for (i = 0; i < config.count; i++) {
		ret = repo_update_slot(&config, i);
		if (ret < 0)
			failed = 1;
		else
			total += (u64)ret;
	}
	if (failed)
		printk("pkg: repository update incomplete\n");
	else
		printk("pkg: repository update complete (%llu entries)\n",
		       (unsigned long long)total);
}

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
		printk("pkg: repository metadata unavailable (%d); "
		       "run pkg repo update\n", ret);
		return;
	}
	for (i = 0; i < config.count; i++) {
		struct inode *metadata;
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
			printk("  %s %s\n", entry.name, entry.version);
			matches++;
		}
	}
	if (!cached) {
		printk("pkg: repository metadata unavailable (-2); "
		       "run pkg repo update\n");
		return;
	}
	if (!matches)
		printk("  no matching packages\n");
}

int pkg_repo_install(const char *name, const char *version)
{
	struct pkgrepo_config config;
	int ret;
	u32 i;
	int cached = 0;

	if (security_current_cred()->uid != 0) {
		printk("pkg: install requires root\n");
		return -EPERM;
	}
	ret = load_config(&config);
	if (ret < 0) {
		printk("pkg: repository metadata unavailable (%d); "
		       "run pkg repo update\n", ret);
		return ret;
	}
	for (i = 0; i < config.count && !cached; i++) {
		struct inode *metadata;

		if (load_slot_metadata(&config, i, &metadata) == 0)
			cached = 1;
	}
	if (!cached) {
		printk("pkg: repository metadata unavailable (-2); "
		       "run pkg repo update\n");
		return -ENOENT;
	}
	ret = repo_install_package(&config, name, version, 0);
	if (ret < 0)
		printk("pkg: install %s failed (%d)\n", name, ret);
	else
		printk("pkg: install %s complete\n", name);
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
	printk("available: %s %s (%s)\n", entry.name, entry.version,
	       entry.path);
	return 0;
}