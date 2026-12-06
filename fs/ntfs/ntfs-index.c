/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ntfs-priv.h"

void utf16_name(const u8 *src, int chars, char *out, int max)
{
	int i = 0;
	int o = 0;

	while (i < chars && o + 1 < max) {
		u16 c = get_le16(src + i * 2);
		u32 cp;
		int n;

		i++;
		if (!c)
			break;
		cp = c;
		if (c >= 0xd800 && c <= 0xdbff) {
			u16 lo = 0;

			if (i < chars)
				lo = get_le16(src + i * 2);
			if (lo >= 0xdc00 && lo <= 0xdfff) {
				cp = 0x10000u + ((u32)(c - 0xd800) << 10) +
				     (u32)(lo - 0xdc00);
				i++;
			} else {
				cp = 0xfffd;
			}
		} else if (c >= 0xdc00 && c <= 0xdfff) {
			cp = 0xfffd;
		}

		if (cp < 0x80) {
			n = 1;
		} else if (cp < 0x800) {
			n = 2;
		} else if (cp < 0x10000) {
			n = 3;
		} else {
			n = 4;
		}
		if (o + n >= max)
			break;
		if (n == 1) {
			out[o++] = (char)cp;
		} else if (n == 2) {
			out[o++] = (char)(0xc0 | (cp >> 6));
			out[o++] = (char)(0x80 | (cp & 0x3f));
		} else if (n == 3) {
			out[o++] = (char)(0xe0 | (cp >> 12));
			out[o++] = (char)(0x80 | ((cp >> 6) & 0x3f));
			out[o++] = (char)(0x80 | (cp & 0x3f));
		} else {
			out[o++] = (char)(0xf0 | (cp >> 18));
			out[o++] = (char)(0x80 | ((cp >> 12) & 0x3f));
			out[o++] = (char)(0x80 | ((cp >> 6) & 0x3f));
			out[o++] = (char)(0x80 | (cp & 0x3f));
		}
	}
	out[o] = '\0';
}

int name_equal(const char *a, const char *b)
{
	while (*a && *b) {
		char ca = *a;
		char cb = *b;

		if (ca >= 'A' && ca <= 'Z')
			ca = (char)(ca + 32);
		if (cb >= 'A' && cb <= 'Z')
			cb = (char)(cb + 32);
		if (ca != cb)
			return 0;
		a++;
		b++;
	}

	return !*a && !*b;
}

struct index_cb {
	int (*fn)(u64 record, const char *name, u64 size, int is_dir, void *arg);
	void *arg;
};

static int walk_entries(u8 *base, u32 entries_off, u32 index_len,
			struct index_cb *cb)
{
	u32 pos = entries_off;
	u32 end = index_len;

	while (pos + 16 <= end) {
		u64 ref = get_le64(base + pos);
		u16 elen = get_le16(base + pos + 8);
		u16 klen = get_le16(base + pos + 10);
		u16 eflags = get_le16(base + pos + 12);

		if (elen < 16 || pos + elen > end)
			break;
		if (eflags & 0x0002)
			break;

		if (ref && klen >= 0x42 && pos + 16 + klen <= end) {
			u8 *key = base + pos + 16;
			int name_chars = key[0x40];
			int namespace = key[0x41];
			char name[NTFS_NAME_UTF8_MAX + 1];
			u64 size = get_le64(key + 0x30);
			u32 flags = get_le32(key + 0x38);

			if (namespace != 2 && name_chars > 0 &&
			    name_chars <= NTFS_NAME_MAX) {
				utf16_name(key + 0x42, name_chars, name,
					   sizeof(name));
				if (name[0] &&
				    cb->fn(ref & 0xffffffffffffULL, name, size,
					   !!(flags & NTFS_NAME_DIR), cb->arg))
					return 1;
			}
		}

		pos += elen;
	}

	return 0;
}

static int walk_allocation(struct ntfs_volume *vol, const u8 *rec,
			   u32 index_size, struct index_cb *cb)
{
	u32 alloc = find_attr(rec, vol->record_size, NTFS_ATTR_INDEX_ALLOC, 1);
	struct ntfs_run runs[NTFS_RUN_MAX];
	int nruns;
	u64 total = 0;
	u64 vcn;
	u8 *block;
	int i;

	if (!alloc || !rec[alloc + 8])
		return 0;

	nruns = parse_runs(rec + alloc, get_le32(rec + alloc + 4), runs,
			   NTFS_RUN_MAX);
	for (i = 0; i < nruns; i++)
		total += runs[i].len;

	block = ntfs_index_buf;
	if (index_size > sizeof(ntfs_index_buf))
		return -EINVAL;

	for (vcn = 0; vcn < total; vcn++) {
		u32 eo;
		u32 ilen;

		if (run_read(vol, runs, nruns, vcn, 0, block, index_size) < 0)
			continue;
		if (memcmp(block, "INDX", 4) || fixup_record(block, index_size))
			continue;

		eo = get_le32(block + 0x18);
		ilen = get_le32(block + 0x1c);
		if (eo < 0x18 || eo + 0x10 > ilen || ilen > index_size)
			continue;

		if (walk_entries(block + 0x18, eo, ilen, cb))
			break;
	}

	return 0;
}

static int walk_record_index(struct ntfs_volume *vol, const u8 *rec,
			     struct index_cb *cb)
{
	u32 root = find_attr(rec, vol->record_size, NTFS_ATTR_INDEX_ROOT, 1);
	u8 *value;
	u32 value_len;
	u32 value_off;
	u32 eo;
	u32 ilen;
	u32 flags;

	if (!root || rec[root + 8])
		return -EIO;

	value_off = get_le16(rec + root + 0x14);
	value_len = get_le32(rec + root + 0x10);
	if (value_off + value_len > get_le32(rec + root + 4) ||
	    value_len < 0x20)
		return -EIO;

	value = (u8 *)rec + root + value_off;
	eo = get_le32(value + 0x10);
	ilen = get_le32(value + 0x14);
	flags = get_le32(value + 0x1c);

	if (eo < 0x10 || eo + 0x10 > ilen || ilen > value_len)
		return -EIO;

	if (walk_entries(value + 0x10, eo, ilen, cb))
		return 1;

	if (flags & 0x0001) {
		u32 index_size = get_le32(value + 0x08);

		if (index_size < 512 || index_size > 65536)
			index_size = vol->index_size;
		return walk_allocation(vol, rec, index_size, cb);
	}

	return 0;
}

static int walk_dir(struct ntfs_volume *vol, u64 dir_record,
		    struct index_cb *cb)
{
	u8 *rec;
	int ret;

	if (read_record(vol, dir_record, &rec) < 0) {
		printk("ntfs: read record %llu failed\n",
		       (unsigned long long)dir_record);
		return -EIO;
	}

	{
		int is_dir;
		u64 size;

		if (record_info(vol, rec, &is_dir, &size) < 0 || !is_dir) {
			printk("ntfs: record %llu is not a directory (%d)\n",
			       (unsigned long long)dir_record, is_dir);
			return -ENOTDIR;
		}
	}

	ret = walk_record_index(vol, rec, cb);
	return ret;
}

struct dir_ctx {
	int (*fn)(const char *, u64, int, void *);
	void *arg;
};

static int dir_entry_cb(u64 record, const char *name, u64 size, int is_dir,
			void *arg)
{
	struct dir_ctx *ctx = arg;

	(void)record;

	/* Hide NTFS metadata files such as $MFT and $Bitmap. */
	if (name[0] == '$')
		return 0;

	return ctx->fn(name, size, is_dir, ctx->arg);
}

int ntfs_readdir(struct ntfs_volume *vol, u64 dir_record,
		 int (*cb)(const char *, u64, int, void *), void *arg)
{
	struct dir_ctx ctx;
	struct index_cb icb;

	ctx.fn = cb;
	ctx.arg = arg;
	icb.fn = dir_entry_cb;
	icb.arg = &ctx;

	return walk_dir(vol, dir_record, &icb);
}

struct lookup_ctx {
	const char *name;
	u64 record;
	u64 size;
	int is_dir;
	int found;
};

static int lookup_entry_cb(u64 record, const char *name, u64 size, int is_dir,
			   void *arg)
{
	struct lookup_ctx *ctx = arg;

	if (!name_equal(name, ctx->name))
		return 0;

	ctx->record = record;
	ctx->size = size;
	ctx->is_dir = is_dir;
	ctx->found = 1;
	return 1;
}

int ntfs_lookup(struct ntfs_volume *vol, u64 dir_record, const char *name,
		u64 *out_record, u64 *out_size, int *out_dir)
{
	struct lookup_ctx ctx;
	struct index_cb icb;

	memset(&ctx, 0, sizeof(ctx));
	ctx.name = name;
	icb.fn = lookup_entry_cb;
	icb.arg = &ctx;

	walk_dir(vol, dir_record, &icb);
	if (!ctx.found)
		return -ENOENT;

	*out_record = ctx.record;
	*out_size = ctx.size;
	*out_dir = ctx.is_dir;
	return 0;
}
