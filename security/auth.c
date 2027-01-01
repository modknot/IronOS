/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/auth.h>
#include <kernel/crc32.h>
#include <kernel/errno.h>
#include <kernel/fs.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/sha256.h>
#include <kernel/security.h>
#include <kernel/string.h>

#define AUTH_PATH "/iron/cfg/ironauth.bin"
#define AUTH_MAGIC "IRAUTH01"
#define AUTH_VERSION 2
#define AUTH_VERSION_LEGACY 1
#define AUTH_ACCOUNT_MAX 4
#define AUTH_PBKDF2_ROUNDS 100000

struct auth_account {
	char name[AUTH_NAME_MAX + 1];
	u32 uid;
	u32 gid;
	u32 rounds;
	u8 salt[16];
	u8 digest[32];
};

struct auth_database {
	char magic[8];
	u32 version;
	u32 count;
	u32 next_uid;
	struct auth_account accounts[AUTH_ACCOUNT_MAX];
	u32 crc;
};

struct auth_database_v1 {
	char magic[8];
	u32 version;
	u32 count;
	struct auth_account accounts[AUTH_ACCOUNT_MAX];
	u32 crc;
};

static const u32 sha256_k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
	0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
	0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
	0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
	0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
	0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
	0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
	0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static struct auth_database database;

static int valid_username(const char *name);
static int write_database(void);

static u32 rotate_right(u32 value, u32 count)
{
	return (value >> count) | (value << (32 - count));
}

static u32 load_be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) |
	       ((u32)p[2] << 8) | p[3];
}

static void store_be32(u8 *p, u32 value)
{
	p[0] = (u8)(value >> 24);
	p[1] = (u8)(value >> 16);
	p[2] = (u8)(value >> 8);
	p[3] = (u8)value;
}

static void sha256_transform(struct iron_sha256_ctx *ctx, const u8 *block)
{
	u32 w[64];
	u32 a, b, c, d, e, f, g, h;
	u32 i;

	for (i = 0; i < 16; i++)
		w[i] = load_be32(block + i * 4);
	for (; i < 64; i++) {
		u32 s0 = rotate_right(w[i - 15], 7) ^
			 rotate_right(w[i - 15], 18) ^ (w[i - 15] >> 3);
		u32 s1 = rotate_right(w[i - 2], 17) ^
			 rotate_right(w[i - 2], 19) ^ (w[i - 2] >> 10);

		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	a = ctx->state[0];
	b = ctx->state[1];
	c = ctx->state[2];
	d = ctx->state[3];
	e = ctx->state[4];
	f = ctx->state[5];
	g = ctx->state[6];
	h = ctx->state[7];
	for (i = 0; i < 64; i++) {
		u32 s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^
			 rotate_right(e, 25);
		u32 choice = (e & f) ^ (~e & g);
		u32 t1 = h + s1 + choice + sha256_k[i] + w[i];
		u32 s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^
			 rotate_right(a, 22);
		u32 majority = (a & b) ^ (a & c) ^ (b & c);
		u32 t2 = s0 + majority;

		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}
	ctx->state[0] += a;
	ctx->state[1] += b;
	ctx->state[2] += c;
	ctx->state[3] += d;
	ctx->state[4] += e;
	ctx->state[5] += f;
	ctx->state[6] += g;
	ctx->state[7] += h;
}

void iron_sha256_init(struct iron_sha256_ctx *ctx)
{
	static const u32 initial[8] = {
		0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
	};

	memcpy(ctx->state, initial, sizeof(initial));
	ctx->bit_count = 0;
	ctx->block_used = 0;
}

void iron_sha256_update(struct iron_sha256_ctx *ctx, const void *input,
			size_t length)
{
	const u8 *bytes = input;

	while (length) {
		u32 chunk = (u32)(sizeof(ctx->block) - ctx->block_used);

		if (chunk > length)
			chunk = (u32)length;
		memcpy(ctx->block + ctx->block_used, bytes, chunk);
		ctx->block_used += chunk;
		ctx->bit_count += (u64)chunk * 8;
		bytes += chunk;
		length -= chunk;
		if (ctx->block_used == sizeof(ctx->block)) {
			sha256_transform(ctx, ctx->block);
			ctx->block_used = 0;
		}
	}
}

void iron_sha256_final(struct iron_sha256_ctx *ctx, u8 digest[32])
{
	u64 bits = ctx->bit_count;
	u32 i;

	ctx->block[ctx->block_used++] = 0x80;
	if (ctx->block_used > 56) {
		memset(ctx->block + ctx->block_used, 0,
		       sizeof(ctx->block) - ctx->block_used);
		sha256_transform(ctx, ctx->block);
		ctx->block_used = 0;
	}
	memset(ctx->block + ctx->block_used, 0, 56 - ctx->block_used);
	for (i = 0; i < 8; i++)
		ctx->block[63 - i] = (u8)(bits >> (i * 8));
	sha256_transform(ctx, ctx->block);
	for (i = 0; i < 8; i++)
		store_be32(digest + i * 4, ctx->state[i]);
	memset(ctx, 0, sizeof(*ctx));
}

static void sha256(const void *data, size_t length, u8 digest[32])
{
	struct iron_sha256_ctx ctx;

	iron_sha256_init(&ctx);
	iron_sha256_update(&ctx, data, length);
	iron_sha256_final(&ctx, digest);
}

static void hmac_sha256(const u8 *key, size_t key_len,
			const void *message, size_t message_len,
			u8 digest[32])
{
	u8 key_block[64];
	u8 inner_hash[32];
	u8 pad[64];
	struct iron_sha256_ctx ctx;
	u32 i;

	memset(key_block, 0, sizeof(key_block));
	if (key_len > sizeof(key_block))
		sha256(key, key_len, key_block);
	else
		memcpy(key_block, key, key_len);
	for (i = 0; i < sizeof(pad); i++)
		pad[i] = key_block[i] ^ 0x36;
	iron_sha256_init(&ctx);
	iron_sha256_update(&ctx, pad, sizeof(pad));
	iron_sha256_update(&ctx, message, message_len);
	iron_sha256_final(&ctx, inner_hash);

	for (i = 0; i < sizeof(pad); i++)
		pad[i] = key_block[i] ^ 0x5c;
	iron_sha256_init(&ctx);
	iron_sha256_update(&ctx, pad, sizeof(pad));
	iron_sha256_update(&ctx, inner_hash, sizeof(inner_hash));
	iron_sha256_final(&ctx, digest);
	memset(key_block, 0, sizeof(key_block));
	memset(inner_hash, 0, sizeof(inner_hash));
	memset(pad, 0, sizeof(pad));
}

static void pbkdf2_sha256(const char *password, const u8 salt[16],
			  u32 rounds, u8 digest[32])
{
	u8 input[20];
	u8 u[32];
	u32 i;
	u32 round;

	memcpy(input, salt, 16);
	input[16] = 0;
	input[17] = 0;
	input[18] = 0;
	input[19] = 1;
	hmac_sha256((const u8 *)password, strlen(password),
		    input, sizeof(input), u);
	memcpy(digest, u, sizeof(u));
	for (round = 1; round < rounds; round++) {
		hmac_sha256((const u8 *)password, strlen(password),
			    u, sizeof(u), u);
		for (i = 0; i < sizeof(u); i++)
			digest[i] ^= u[i];
	}
	memset(input, 0, sizeof(input));
	memset(u, 0, sizeof(u));
}

static int random_bytes(u8 *output, size_t length)
{
	u32 eax = 0;
	u32 ebx;
	u32 ecx;
	u32 edx;

	__asm__ volatile("cpuid"
			 : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
	if (eax < 1)
		return -ENOSYS;
	eax = 1;
	__asm__ volatile("cpuid"
			 : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
	if (!(ecx & (1U << 30)))
		return -ENOSYS;

	while (length) {
		u64 value;
		u8 success;
		u32 attempts;
		size_t count;

		for (attempts = 0; attempts < 10; attempts++) {
			__asm__ volatile("rdrand %0; setc %1"
					 : "=&r"(value), "=&qm"(success));
			if (success)
				break;
		}
		if (attempts == 10)
			return -EIO;
		count = length < sizeof(value) ? length : sizeof(value);
		memcpy(output, &value, count);
		output += count;
		length -= count;
	}
	return 0;
}

static u32 database_crc(const struct auth_database *db)
{
	return crc32_buf(db, offsetof(struct auth_database, crc));
}

static int valid_username(const char *name)
{
	size_t length;
	size_t i;

	if (!name)
		return 0;
	length = strlen(name);
	if (!length || length > AUTH_NAME_MAX)
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '_' || c == '-'))
			return 0;
	}
	return 1;
}

static int valid_password(const char *password)
{
	size_t length = password ? strlen(password) : 0;

	return length >= 8 && length <= AUTH_PASSWORD_MAX;
}

static int locate_database(void)
{
	struct security_cred *cred = security_current_cred();
	struct security_cred original;
	struct inode *mount;
	struct inode *inode;
	ssize_t ret;
	int status;
	u32 i;
	int migrate_legacy = 0;

	if (!cred)
		return -EPERM;
	original = *cred;
	cred->uid = 0;
	cred->gid = 0;
	cred->caps |= SECURITY_ROOT_CAPS;
	mount = vfs_lookup_path("/iron", ramfs_root());
	if (!mount) {
		status = -ENODEV;
		goto out;
	}
	inode = vfs_lookup_path(AUTH_PATH, ramfs_root());
	if (!inode) {
		status = -ENOENT;
		goto out;
	}
	if (!S_ISREG(inode->mode)) {
		status = -EINVAL;
		goto out;
	}
	if (inode->size == sizeof(struct auth_database_v1)) {
		struct auth_database_v1 old;

		ret = vfs_read(inode, &old, sizeof(old), 0);
		if (ret != sizeof(old) ||
		    memcmp(old.magic, AUTH_MAGIC, sizeof(old.magic)) ||
		    old.version != AUTH_VERSION_LEGACY ||
		    !old.count || old.count > AUTH_ACCOUNT_MAX ||
		    old.crc != crc32_buf(&old,
					 offsetof(struct auth_database_v1, crc))) {
			status = ret < 0 ? (int)ret : -EINVAL;
			goto out;
		}
		memset(&database, 0, sizeof(database));
		memcpy(database.magic, old.magic, sizeof(database.magic));
		database.version = AUTH_VERSION;
		database.count = old.count;
		memcpy(database.accounts, old.accounts, sizeof(old.accounts));
		database.next_uid = 1000;
		for (i = 1; i < database.count; i++) {
			if (database.accounts[i].uid >= database.next_uid) {
				if (database.accounts[i].uid == 0xffffffffU) {
					status = -EINVAL;
					goto out;
				}
				database.next_uid = database.accounts[i].uid + 1;
			}
		}
		migrate_legacy = 1;
	} else if (inode->size == sizeof(database)) {
		ret = vfs_read(inode, &database, sizeof(database), 0);
		if (ret != sizeof(database)) {
			status = ret < 0 ? (int)ret : -EIO;
			goto out;
		}
	} else {
		status = -EINVAL;
		goto out;
	}
	if (memcmp(database.magic, AUTH_MAGIC, sizeof(database.magic)) ||
	    database.version != AUTH_VERSION ||
	    !database.count || database.count > AUTH_ACCOUNT_MAX ||
	    database.next_uid < 1000 ||
	    (!migrate_legacy &&
	     database.crc != database_crc(&database))) {
		status = -EINVAL;
		goto out;
	}
	if (database.accounts[0].uid == 0 &&
	    !strcmp(database.accounts[0].name, "root")) {
		memset(database.accounts[0].name, 0,
		       sizeof(database.accounts[0].name));
		strcpy(database.accounts[0].name, AUTH_ROOT_NAME);
		migrate_legacy = 1;
	}
	if (strcmp(database.accounts[0].name, AUTH_ROOT_NAME) ||
	    database.accounts[0].uid != 0) {
		status = -EINVAL;
		goto out;
	}
	for (i = 0; i < database.count; i++) {
		u32 j;

		if (!valid_username(database.accounts[i].name) ||
		    database.accounts[i].rounds < 10000 ||
		    database.accounts[i].rounds > 1000000) {
			status = -EINVAL;
			goto out;
		}
		for (j = 0; j < i; j++) {
			if (database.accounts[i].uid ==
			    database.accounts[j].uid ||
			    !strcmp(database.accounts[i].name,
				    database.accounts[j].name)) {
				status = -EINVAL;
				goto out;
			}
		}
		if (i && database.accounts[i].uid >= database.next_uid) {
			status = -EINVAL;
			goto out;
		}
	}
	status = 0;
out:
	*cred = original;
	if (status == 0 && migrate_legacy)
		status = write_database();
	return status;
}

static int write_database(void)
{
	struct security_cred *cred = security_current_cred();
	struct security_cred original;
	struct inode *inode;
	int ret;

	if (!cred)
		return -EPERM;
	original = *cred;
	cred->uid = 0;
	cred->gid = 0;
	cred->caps |= SECURITY_ROOT_CAPS;
	inode = vfs_lookup_path(AUTH_PATH, ramfs_root());
	if (!inode) {
		if (!vfs_lookup_path("/iron/cfg", ramfs_root())) {
			ret = vfs_mkdir(ramfs_root(), "/iron/cfg");
			if (ret < 0)
				goto out;
		}
		inode = vfs_create_file(ramfs_root(), AUTH_PATH);
		if (!inode) {
			ret = -EIO;
			goto out;
		}
	}

	database.crc = database_crc(&database);
	ret = (int)vfs_write(inode, &database, sizeof(database), 0);
	if (ret != sizeof(database)) {
		ret = ret < 0 ? ret : -EIO;
		goto out;
	}
	ret = vfs_chmod(inode, 0600);
	if (ret == 0)
		ret = vfs_set_label(inode, "system_conf_t");
out:
	*cred = original;
	return ret;
}

static int create_password_hash(const char *password,
				struct auth_account *account)
{
	int ret;

	if (!valid_password(password))
		return -EINVAL;
	ret = random_bytes(account->salt, sizeof(account->salt));
	if (ret < 0)
		return ret;
	account->rounds = AUTH_PBKDF2_ROUNDS;
	pbkdf2_sha256(password, account->salt, account->rounds,
		      account->digest);
	return 0;
}

static int prepare_user_home(const struct auth_account *account)
{
	static const char home_root_path[] = "/iron/users";
	char home_path[sizeof(home_root_path) + AUTH_NAME_MAX + 1];
	struct inode *home_root;
	struct inode *home;
	int ret;

	home_root = vfs_lookup_path(home_root_path, ramfs_root());
	if (!home_root) {
		ret = vfs_mkdir(ramfs_root(), home_root_path);
		if (ret < 0)
			return ret;
		home_root = vfs_lookup_path(home_root_path, ramfs_root());
	}
	if (!home_root || !S_ISDIR(home_root->mode))
		return -ENOTDIR;
	ret = vfs_set_label(home_root, "public_content_t");
	if (ret < 0)
		return ret;

	strcpy(home_path, home_root_path);
	strcat(home_path, "/");
	strcat(home_path, account->name);
	home = vfs_lookup_path(home_path, ramfs_root());
	if (!home) {
		ret = vfs_mkdir(ramfs_root(), home_path);
		if (ret < 0)
			return ret;
		home = vfs_lookup_path(home_path, ramfs_root());
	}
	if (!home || !S_ISDIR(home->mode))
		return -ENOTDIR;
	ret = vfs_chown(home, account->uid, account->gid);
	if (ret < 0)
		return ret;
	ret = vfs_chmod(home, 0700);
	if (ret < 0)
		return ret;
	return vfs_set_label(home, "user_home_t");
}

static int password_matches(const struct auth_account *account,
			    const char *password)
{
	u8 digest[32];
	u8 diff = 0;
	u32 i;

	if (!password || account->rounds < 10000 ||
	    account->rounds > 1000000)
		return 0;
	pbkdf2_sha256(password, account->salt, account->rounds, digest);
	for (i = 0; i < sizeof(digest); i++)
		diff |= digest[i] ^ account->digest[i];
	memset(digest, 0, sizeof(digest));
	return diff == 0;
}

int auth_database_load(void)
{
	return locate_database();
}

int auth_root_setup(const char *password)
{
	int status = locate_database();
	struct auth_account *root;

	if (status == 0)
		return -EEXIST;
	if (status != -ENOENT)
		return status;
	memset(&database, 0, sizeof(database));
	memcpy(database.magic, AUTH_MAGIC, sizeof(database.magic));
	database.version = AUTH_VERSION;
	database.count = 1;
	database.next_uid = 1000;
	root = &database.accounts[0];
	strcpy(root->name, AUTH_ROOT_NAME);
	root->uid = 0;
	root->gid = 0;
	status = create_password_hash(password, root);
	if (status < 0) {
		memset(&database, 0, sizeof(database));
		return status;
	}
	return write_database();
}

int auth_login(const char *name, const char *password,
	       struct security_cred *credentials)
{
	u32 i;
	int ret;

	if (!valid_username(name) || !password || !credentials)
		return -EINVAL;
	ret = locate_database();
	if (ret < 0)
		return ret;
	for (i = 0; i < database.count; i++) {
		struct auth_account *account = &database.accounts[i];

		if (strcmp(account->name, name))
			continue;
		if (!password_matches(account, password))
			return -EACCES;
		memset(credentials, 0, sizeof(*credentials));
		credentials->uid = account->uid;
		credentials->gid = account->gid;
		if (account->uid == 0) {
			credentials->caps = SECURITY_ROOT_CAPS;
			strncpy(credentials->domain, "sysadm_t",
				sizeof(credentials->domain) - 1);
		} else {
			strncpy(credentials->domain, "user_t",
				sizeof(credentials->domain) - 1);
		}
		return 0;
	}
	return -EACCES;
}

int auth_add_user(const char *name, const char *password)
{
	struct auth_account *account;
	u32 i;
	int ret;

	if (!security_has_cap(CAP_SETUID) || !valid_username(name) ||
	    !strcmp(name, AUTH_ROOT_NAME) || !valid_password(password))
		return -EPERM;
	ret = locate_database();
	if (ret < 0)
		return ret;
	if (database.count >= AUTH_ACCOUNT_MAX)
		return -ENOSPC;
	for (i = 0; i < database.count; i++) {
		if (!strcmp(database.accounts[i].name, name))
			return -EEXIST;
	}
	account = &database.accounts[database.count];
	memset(account, 0, sizeof(*account));
	strcpy(account->name, name);
	if (database.next_uid == 0xffffffffU)
		return -ENOSPC;
	account->uid = database.next_uid++;
	account->gid = account->uid;
	ret = create_password_hash(password, account);
	if (ret < 0)
		return ret;
	ret = prepare_user_home(account);
	if (ret < 0)
		return ret;
	database.count++;
	ret = write_database();
	if (ret < 0) {
		database.count--;
		database.next_uid--;
	}
	return ret;
}

int auth_delete_user(const char *name)
{
	struct auth_database old;
	u32 i;
	int ret;

	if (!security_has_cap(CAP_SETUID) || !valid_username(name))
		return -EPERM;
	if (!strcmp(name, AUTH_ROOT_NAME))
		return -EPERM;
	ret = locate_database();
	if (ret < 0)
		return ret;
	for (i = 1; i < database.count; i++) {
		if (!strcmp(database.accounts[i].name, name))
			break;
	}
	if (i == database.count)
		return -ENOENT;

	old = database;
	if (i + 1 < database.count)
		memmove(&database.accounts[i], &database.accounts[i + 1],
			(database.count - i - 1) * sizeof(database.accounts[0]));
	database.count--;
	memset(&database.accounts[database.count], 0,
	       sizeof(database.accounts[0]));
	ret = write_database();
	if (ret < 0)
		database = old;
	return ret;
}

int auth_change_password(const char *name, const char *old_password,
			 const char *new_password)
{
	struct security_cred *cred = security_current_cred();
	struct auth_account *account = NULL;
	u32 i;
	int ret;

	if (!cred || !valid_username(name) || !valid_password(new_password))
		return -EINVAL;
	ret = locate_database();
	if (ret < 0)
		return ret;
	for (i = 0; i < database.count; i++) {
		if (!strcmp(database.accounts[i].name, name)) {
			account = &database.accounts[i];
			break;
		}
	}
	if (!account)
		return -ENOENT;
	if (cred->uid != 0 && cred->uid != account->uid)
		return -EACCES;
	if (cred->uid == account->uid &&
	    !password_matches(account, old_password))
		return -EACCES;
	ret = create_password_hash(new_password, account);
	if (ret < 0)
		return ret;
	return write_database();
}
