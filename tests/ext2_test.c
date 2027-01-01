/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

#ifdef PATH_MAX
#undef PATH_MAX
#endif

#include <kernel/block.h>
#include <kernel/auth.h>
#include <kernel/errno.h>
#include <kernel/crc32.h>
#include <kernel/ext2.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/partition.h>
#include <kernel/pkgdb.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/sha256.h>
#include <kernel/string.h>
#include <kernel/wal.h>

static u8 disk_image[256 * BLOCK_SECTOR_SIZE];
static struct task test_task;
struct test_auth_account {
	char name[16];
	u32 uid;
	u32 gid;
	u32 rounds;
	u8 salt[16];
	u8 digest[32];
};

struct test_auth_database_v1 {
	char magic[8];
	u32 version;
	u32 count;
	struct test_auth_account accounts[4];
	u32 crc;
};

struct test_auth_database_v2 {
	char magic[8];
	u32 version;
	u32 count;
	u32 next_uid;
	struct test_auth_account accounts[4];
	u32 crc;
};

static struct partition_info test_partition = {
	.used = 1,
	.start_lba = 0,
	.sectors = 256,
	.fs = PART_FS_EXT2,
};

static void put16(u8 *p, u16 value)
{
	p[0] = (u8)value;
	p[1] = (u8)(value >> 8);
}

static void put32(u8 *p, u32 value)
{
	p[0] = (u8)value;
	p[1] = (u8)(value >> 8);
	p[2] = (u8)(value >> 16);
	p[3] = (u8)(value >> 24);
}

static void test_sha256_streaming(void)
{
	static const u8 expected[32] = {
		0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
		0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
		0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
		0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad,
	};
	struct iron_sha256_ctx context;
	u8 digest[32];

	iron_sha256_init(&context);
	iron_sha256_update(&context, "a", 1);
	iron_sha256_update(&context, "bc", 2);
	iron_sha256_final(&context, digest);
	assert(memcmp(digest, expected, sizeof(expected)) == 0);
}

static void test_crc32_streaming(void)
{
	static const char data[] = "123456789";
	u32 crc = CRC32_INITIAL;

	crc = crc32_update(crc, data, 4);
	crc = crc32_update(crc, data + 4, sizeof(data) - 1 - 4);
	assert(crc32_finish(crc) == 0xcbf43926);
}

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

void *rust_krealloc(const void *ptr, size_t size)
{
	return realloc((void *)ptr, size);
}

void rust_kfree(const void *ptr)
{
	free((void *)ptr);
}

int block_read(u64 lba, u32 count, void *buffer)
{
	if (lba + count > ARRAY_SIZE(disk_image) / BLOCK_SECTOR_SIZE)
		return -1;
	memcpy(buffer, disk_image + lba * BLOCK_SECTOR_SIZE,
	       count * BLOCK_SECTOR_SIZE);
	return 0;
}

int block_write(u64 lba, u32 count, const void *buffer)
{
	if (lba + count > ARRAY_SIZE(disk_image) / BLOCK_SECTOR_SIZE)
		return -1;
	memcpy(disk_image + lba * BLOCK_SECTOR_SIZE, buffer,
	       count * BLOCK_SECTOR_SIZE);
	return 0;
}

int block_flush(void)
{
	return 0;
}

u64 block_sectors(void)
{
	return ARRAY_SIZE(disk_image) / BLOCK_SECTOR_SIZE;
}

int part_count(void)
{
	return 1;
}

const struct partition_info *part_get(int index)
{
	return index == 0 ? &test_partition : NULL;
}

static int write_qemu_fixture(const char *path)
{
	u8 mbr[BLOCK_SECTOR_SIZE] = { 0 };
	FILE *image;
	u8 *entry = mbr + 0x1be;

	entry[4] = 0x83;
	put32(entry + 8, 2048);
	put32(entry + 12, ARRAY_SIZE(disk_image) / BLOCK_SECTOR_SIZE);
	mbr[510] = 0x55;
	mbr[511] = 0xaa;

	image = fopen(path, "wb");
	if (!image)
		return -1;
	if (fwrite(mbr, sizeof(mbr), 1, image) != 1 ||
	    fseek(image, 2048 * BLOCK_SECTOR_SIZE, SEEK_SET) != 0 ||
	    fwrite(disk_image, sizeof(disk_image), 1, image) != 1) {
		fclose(image);
		return -1;
	}
	return fclose(image);
}

static void add_qemu_file_fixture(const char *source_path,
				  const char *target_path)
{
	struct inode *inode;
	FILE *file;
	long size;
	u8 *data;

	file = fopen(source_path, "rb");
	assert(file);
	assert(fseek(file, 0, SEEK_END) == 0);
	size = ftell(file);
	assert(size > 0);
	assert(fseek(file, 0, SEEK_SET) == 0);
	data = malloc((size_t)size);
	assert(data);
	assert(fread(data, (size_t)size, 1, file) == 1);
	assert(fclose(file) == 0);

	inode = vfs_create_file(ramfs_root(), target_path);
	assert(inode);
	assert(vfs_write(inode, data, (size_t)size, 0) == size);
	assert(vfs_chmod(inode, 0755) == 0);
	assert(vfs_set_label(inode, "public_content_t") == 0);
	free(data);
}

static void add_qemu_elf_fixture(void)
{
	const char *elf_path = getenv("IRONOS_QEMU_ELF");
	const char *library_path = getenv("IRONOS_QEMU_SO");
	const char *package_path = getenv("IRONOS_QEMU_MEXI");

	if (elf_path)
		add_qemu_file_fixture(elf_path, "/iron/work/hello.apc");
	if (library_path) {
		struct inode *libs = vfs_lookup_path("/iron/libs", ramfs_root());

		if (!libs) {
			assert(vfs_mkdir(ramfs_root(), "/iron/libs") == 0);
			libs = vfs_lookup_path("/iron/libs", ramfs_root());
			assert(libs);
			assert(vfs_chmod(libs, 0755) == 0);
			assert(vfs_set_label(libs, "public_content_t") == 0);
		}
		add_qemu_file_fixture(library_path, "/iron/libs/libhello.so");
	}
	if (package_path)
		add_qemu_file_fixture(package_path, "/iron/work/demo.mexi");
}

int main(void)
{
	u8 *super = disk_image + 2 * BLOCK_SECTOR_SIZE;
	u8 *group = disk_image + 2 * 1024;
	u8 *inode_table = disk_image + 5 * 1024;
	u8 *root_dir = disk_image + 13 * 1024;
	u8 *file_data = disk_image + 14 * 1024;
	struct inode *file;
	struct inode *shadow;
	char content[8] = { 0 };
	struct inode *home;
	struct inode *policy_inode;
	struct inode *sticky_dir;
	struct inode *sticky_file;
	struct inode *large_file;
	struct inode *auth_file;
	struct test_auth_database_v1 legacy_database;
	struct test_auth_database_v2 current_database;
	u8 large_data[13 * 1024 + 32];
	u8 verify_data[32];
	const char shadow_data[] = "root-hash-record";
	const char policy_text[] =
		"allow sysadm_t * rwx\n"
		"allow user_t user_home_t rwx\n"
		"allow user_t public_content_t rx\n"
		"allow user_t unlabeled_t rx\n";
	const char invalid_policy[] = "allow user_t secret_t q\n";
	struct security_cred credentials;
	u8 *xattr;
	u32 allocated_block;

	test_sha256_streaming();
	test_crc32_streaming();
	put32(super, 64);
	put32(super + 4, 124);
	put32(super + 12, 110);
	put32(super + 16, 54);
	put32(super + 20, 1);
	put32(super + 24, 0);
	put32(super + 32, 123);
	put32(super + 40, 64);
	put16(super + 56, 0xef53);
	put32(super + 76, 1);
	put16(super + 88, 128);
	put32(super + 92, 0x0008);
	put32(super + 96, 2);

	put32(group, 3);
	put32(group + 4, 4);
	put32(group + 8, 5);
	put16(group + 12, 110);
	put16(group + 14, 54);
	for (u32 block = 1; block <= 14; block++)
		disk_image[3 * 1024 + ((block - 1) >> 3)] |=
			(u8)(1U << ((block - 1) & 7));
	disk_image[4 * 1024] = 0xff;
	disk_image[4 * 1024 + 1] = 0x03;

	put16(inode_table + 128, S_IFDIR | 0755);
	put32(inode_table + 128 + 4, 1024);
	put32(inode_table + 128 + 28, 2);
	put32(inode_table + 128 + 40, 13);
	put16(inode_table + 256, S_IFREG | 0644);
	put16(inode_table + 256 + 2, 1000);
	put32(inode_table + 256 + 4, 5);
	put16(inode_table + 256 + 24, 100);
	put32(inode_table + 256 + 28, 2);
	put32(inode_table + 256 + 40, 14);

	put32(root_dir, 2);
	put16(root_dir + 4, 12);
	root_dir[6] = 1;
	root_dir[7] = 2;
	root_dir[8] = '.';
	put32(root_dir + 12, 2);
	put16(root_dir + 16, 12);
	root_dir[18] = 2;
	root_dir[19] = 2;
	root_dir[20] = '.';
	root_dir[21] = '.';
	put32(root_dir + 24, 3);
	put16(root_dir + 28, 1000);
	root_dir[30] = 5;
	root_dir[31] = 1;
	memcpy(root_dir + 32, "hello", 5);
	memcpy(file_data, "test\n", 5);

	security_init();
	assert(ext2_mount_all() == 1);
	{
		struct vfs_statfs st;

		assert(vfs_statfs_path("/iron", &st) == 0);
		assert(st.fs_type == VFS_FS_EXT2);
		assert(st.block_size == 1024);
		assert(st.total_blocks > 0);
		assert(st.free_blocks <= st.total_blocks);
		assert(vfs_statfs_path("/", &st) == 0);
		assert(st.fs_type == VFS_FS_RAMFS);
		assert(st.block_size == 4096);
		assert(vfs_fsync(NULL) == 0);
	}
	file = vfs_lookup_path("/iron/hello", ramfs_root());
	assert(file);
	assert(file->uid == 1000 && file->gid == 100);
	assert(vfs_read(file, content, sizeof(content), 0) == 5);
	assert(!memcmp(content, "test\n", 5));

	assert(vfs_chmod(file, 0600) == 0);
	assert(vfs_chown(file, 123456, 56789) == 0);
	assert(vfs_set_label(file, "user_home_t") == 0);

	inode_table = disk_image + 5 * 1024 + 256;
	assert((inode_table[0] | ((u16)inode_table[1] << 8)) ==
	       (S_IFREG | 0600));
	assert(((u32)inode_table[2] | ((u32)inode_table[3] << 8) |
		((u32)inode_table[120] << 16) |
		((u32)inode_table[121] << 24)) == 123456);
	allocated_block = inode_table[104] | ((u32)inode_table[105] << 8) |
			  ((u32)inode_table[106] << 16) |
			  ((u32)inode_table[107] << 24);
	assert(allocated_block == 15);
	xattr = disk_image + allocated_block * 1024;
	assert(xattr[0] == 0x00 && xattr[1] == 0x00 &&
	       xattr[2] == 0x02 && xattr[3] == 0xea);

	file = vfs_lookup_path("/iron/hello", ramfs_root());
	assert(file);
	assert(!strcmp(file->label, "user_home_t"));
	assert(file->uid == 123456 && file->gid == 56789);

	assert(vfs_mkdir(ramfs_root(), "/iron/cfg") == 0);
	shadow = vfs_create_file(ramfs_root(), "/iron/cfg/shadow");
	assert(shadow);
	assert(vfs_chmod(shadow, 0600) == 0);
	assert(vfs_write(shadow, shadow_data, sizeof(shadow_data) - 1, 0) ==
	       sizeof(shadow_data) - 1);
	memset(content, 0, sizeof(content));
	assert(vfs_read(shadow, content, sizeof(content), 0) == sizeof(content));
	assert(!memcmp(content, shadow_data, sizeof(content)));
	assert(auth_root_setup("root-test-password") == 0);
	assert(auth_database_load() == 0);
	assert(auth_login("overlord", "wrong-password", &credentials) == -EACCES);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	assert(credentials.uid == 0 && (credentials.caps & CAP_SETUID));
	assert(auth_add_user("alice", "alice-test-password") == 0);
	assert(auth_add_user("bob", "bob-test-password") == 0);
	assert(vfs_mkdir(ramfs_root(), "/iron/work") == 0);
	sticky_dir = vfs_lookup_path("/iron/work", ramfs_root());
	assert(sticky_dir);
	assert(vfs_chmod(sticky_dir, 01777) == 0);
	assert(vfs_set_label(sticky_dir, "user_home_t") == 0);
	assert(auth_login("alice", "alice-test-password", &credentials) == 0);
	assert(credentials.uid == 1000 && credentials.caps == 0);
	*security_current_cred() = credentials;
	home = vfs_lookup_path("/iron/users/alice", ramfs_root());
	assert(home && home->uid == credentials.uid && home->mode == (S_IFDIR | 0700));
	assert(!strcmp(home->label, "user_home_t"));
	assert(vfs_mkdir(ramfs_root(), "/iron/users/alice/docs") == 0);
	sticky_file = vfs_create_file(ramfs_root(), "/iron/work/alice-file");
	assert(sticky_file);
	assert(vfs_write(sticky_file, "x", 1, 0) == 1);
	assert(auth_change_password("alice", "alice-test-password",
				    "alice-new-password") == 0);
	assert(auth_login("alice", "alice-test-password", &credentials) ==
	       -EACCES);
	assert(auth_login("alice", "alice-new-password", &credentials) == 0);
	memset(&credentials, 0, sizeof(credentials));
	credentials.uid = 1001;
	credentials.gid = 1001;
	strcpy(credentials.domain, "user_t");
	*security_current_cred() = credentials;
	assert(vfs_unlink(ramfs_root(), "/iron/work/alice-file") == -EPERM);
	assert(vfs_lookup_path("/iron/users/alice/docs", ramfs_root()) == NULL);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	*security_current_cred() = credentials;
	assert(auth_login("alice", "alice-new-password", &credentials) == 0);
	*security_current_cred() = credentials;
	for (u32 i = 0; i < sizeof(large_data); i++)
		large_data[i] = (u8)(i * 17);
	large_file = vfs_create_file(ramfs_root(), "/iron/users/alice/big");
	assert(large_file);
	assert(vfs_write(large_file, large_data, sizeof(large_data), 0) ==
	       sizeof(large_data));
	memset(verify_data, 0, sizeof(verify_data));
	assert(vfs_read(large_file, verify_data, sizeof(verify_data),
			12 * 1024 + 5) == sizeof(verify_data));
	assert(!memcmp(verify_data, large_data + 12 * 1024 + 5,
		       sizeof(verify_data)));
	assert(vfs_unlink(ramfs_root(), "/iron/users/alice/big") == 0);
	assert(vfs_unlink(ramfs_root(), "/iron/work/alice-file") == 0);
	assert(vfs_lookup_path("/iron/work/alice-file", ramfs_root()) == NULL);
	assert(vfs_rmdir(ramfs_root(), "/iron/users/alice/docs") == 0);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	*security_current_cred() = credentials;
	{
		struct inode *dir;
		struct inode *file;
		struct inode *loaded;

		assert(vfs_mkdir(ramfs_root(), "/iron/users/alice/rdir") == 0);
		file = vfs_create_file(ramfs_root(),
				       "/iron/users/alice/rdir/f.txt");
		assert(file);
		assert(vfs_write(file, "rename-data", 11, 0) == 11);
		assert(vfs_unlink(ramfs_root(),
				  "/iron/users/alice/rdir") == -EISDIR);
		assert(vfs_rmdir(ramfs_root(),
				 "/iron/users/alice/rdir") == -ENOTEMPTY);
		assert(vfs_rmdir(ramfs_root(),
				 "/iron/users/alice/rdir/f.txt") == -ENOTDIR);
		assert(vfs_rename(ramfs_root(),
				  "/iron/users/alice/rdir/f.txt",
				  "/iron/users/alice/rdir/g.txt") == 0);
		loaded = vfs_lookup_path("/iron/users/alice/rdir/g.txt",
					 ramfs_root());
		assert(loaded && loaded->size == 11);
		assert(vfs_lookup_path("/iron/users/alice/rdir/f.txt",
				       ramfs_root()) == NULL);
		assert(vfs_create_file(ramfs_root(),
				       "/iron/users/alice/other.txt") != NULL);
		assert(vfs_rename(ramfs_root(),
				  "/iron/users/alice/rdir/g.txt",
				  "/iron/users/alice/other.txt") == -EEXIST);
		assert(vfs_rmdir(ramfs_root(),
				 "/iron/users/alice/rdir") == -ENOTEMPTY);
		assert(vfs_rename(ramfs_root(),
				  "/iron/users/alice/rdir",
				  "/iron/users/alice/rdir2") == 0);
		dir = vfs_lookup_path("/iron/users/alice/rdir2",
				      ramfs_root());
		assert(dir && S_ISDIR(dir->mode));
		loaded = vfs_lookup_path("/iron/users/alice/rdir2/g.txt",
					 ramfs_root());
		assert(loaded && loaded->size == 11 && loaded->parent &&
		       loaded->parent->ino == dir->ino);
		assert(vfs_rename(ramfs_root(),
				  "/iron/users/alice/rdir2",
				  "/iron/users/alice/rdir2/nested") == -EINVAL);
		assert(vfs_unlink(ramfs_root(),
				  "/iron/users/alice/rdir2/g.txt") == 0);
		assert(vfs_rmdir(ramfs_root(),
				 "/iron/users/alice/rdir2") == 0);
		assert(vfs_lookup_path("/iron/users/alice/rdir2",
				       ramfs_root()) == NULL);
		assert(vfs_unlink(ramfs_root(),
				  "/iron/users/alice/other.txt") == 0);
	}
	policy_inode = vfs_create_file(ramfs_root(), "/iron/cfg/ironos.policy");
	assert(policy_inode);
	assert(vfs_write(policy_inode, policy_text, sizeof(policy_text) - 1, 0) ==
	       sizeof(policy_text) - 1);
	assert(vfs_truncate(policy_inode, sizeof(policy_text) - 1) == 0);
	assert(vfs_chmod(policy_inode, 0600) == 0);
	assert(security_load_policy(policy_text, sizeof(policy_text) - 1) == 0);
	security_init();
	assert(security_policy_ready());
	assert(vfs_write(policy_inode, invalid_policy,
			 sizeof(invalid_policy) - 1, 0) ==
	       sizeof(invalid_policy) - 1);
	assert(vfs_truncate(policy_inode, sizeof(invalid_policy) - 1) == 0);
	security_init();
	assert(!security_policy_ready());
	assert(vfs_write(policy_inode, policy_text, sizeof(policy_text) - 1, 0) ==
	       sizeof(policy_text) - 1);
	assert(vfs_truncate(policy_inode, sizeof(policy_text) - 1) == 0);
	security_init();
	assert(security_policy_ready());
	assert(auth_delete_user("overlord") == -EPERM);
	assert(auth_delete_user("bob") == 0);
	assert(auth_login("bob", "bob-test-password", &credentials) == -EACCES);
	assert(auth_add_user("carol", "carol-test-password") == 0);
	assert(auth_login("carol", "carol-test-password", &credentials) == 0);
	assert(credentials.uid == 1002);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	*security_current_cred() = credentials;
	auth_file = vfs_lookup_path("/iron/cfg/ironauth.bin", ramfs_root());
	assert(auth_file);
	assert(vfs_read(auth_file, &current_database, sizeof(current_database),
			0) == sizeof(current_database));
	memcpy(legacy_database.magic, current_database.magic,
	       sizeof(legacy_database.magic));
	legacy_database.version = 1;
	legacy_database.count = current_database.count;
	memcpy(legacy_database.accounts, current_database.accounts,
	       sizeof(legacy_database.accounts));
	legacy_database.crc = crc32_buf(&legacy_database,
					offsetof(struct test_auth_database_v1,
						 crc));
	assert(vfs_write(auth_file, &legacy_database, sizeof(legacy_database),
			 0) == sizeof(legacy_database));
	assert(vfs_truncate(auth_file, sizeof(legacy_database)) == 0);
	assert(auth_database_load() == 0);
	assert(auth_login("carol", "carol-test-password", &credentials) == 0);
	assert(credentials.uid == 1002);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	*security_current_cred() = credentials;
	memset(&current_database, 0, sizeof(current_database));
	assert(vfs_read(auth_file, &current_database, sizeof(current_database), 0) ==
	       sizeof(current_database));
	strcpy(current_database.accounts[0].name, "root");
	current_database.crc = crc32_buf(&current_database,
					 offsetof(struct test_auth_database_v2, crc));
	assert(vfs_write(auth_file, &current_database, sizeof(current_database),
			 0) == sizeof(current_database));
	assert(auth_database_load() == 0);
	assert(auth_login("root", "root-test-password", &credentials) == -EACCES);
	assert(auth_login("overlord", "root-test-password", &credentials) == 0);
	memset(&current_database, 0, sizeof(current_database));
	assert(vfs_read(auth_file, &current_database, sizeof(current_database), 0) ==
	       sizeof(current_database));
	assert(!strcmp(current_database.accounts[0].name, "overlord"));
	*security_current_cred() = credentials;
	assert(auth_add_user("dave", "dave-test-password") == 0);
	assert(auth_login("dave", "dave-test-password", &credentials) == 0);
	assert(credentials.uid == 1003);
	{
		struct pkgdb db = { 0 };
		struct pkgdb_package package = { 0 };
		struct pkgdb_file file = { 0 };
		struct pkgdb loaded = { 0 };

		strcpy(package.name, "selftest");
		strcpy(package.version, "1.0");
		file.kind = 1;
		strcpy(file.name, "selftest.apc");
		package.files = &file;
		package.file_count = 1;
		assert(pkgdb_add(&db, &package) == 0);
		assert(pkgdb_save(&db) == 0);
		pkgdb_free(&db);
		assert(pkgdb_load(&loaded) == 0);
		assert(loaded.count == 1);
		assert(!strcmp(loaded.packages[0].name, "selftest"));
		assert(loaded.packages[0].file_count == 1);
		assert(!strcmp(loaded.packages[0].files[0].name, "selftest.apc"));
		pkgdb_free(&loaded);
	}
	{
		const char *fixture_path = getenv("IRONOS_QEMU_EXT2_FIXTURE");

		if (fixture_path) {
			add_qemu_elf_fixture();
			if (write_qemu_fixture(fixture_path) != 0) {
				fprintf(stderr, "ext2: cannot write fixture %s\n",
					fixture_path);
				return 1;
			}
		}
	}
	puts("ext2 tests: ok");
	return 0;
}
