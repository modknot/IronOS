/* SPDX-License-Identifier: GPL-2.0 */
/*
 * NTFS namespace mutations: create, mkdir, unlink, rename.  Files and
 * directories are created inside the resident INDEX_ROOT; a full root
 * returns -ENOSPC instead of splitting the B+ tree.  Every mutation runs
 * inside the volume WAL when one is mounted.
 */

#include <kernel/block.h>
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "ntfs-priv.h"

#define NTFS_ATTR_STDINFO	0x10
#define NTFS_ATTR_NAME		0x30
#define NTFS_ATTR_VOLNAME	0x60
#define NTFS_ATTR_VOLINFO	0x70

static void put_le16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

static void put_le32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

static void put_le64(u8 *p, u64 v)
{
	int i;

	for (i = 0; i < 8; i++)
		p[i] = (u8)(v >> (8 * i));
}

int ntfs_tx_begin(struct ntfs_volume *vol)
{
	if (!wal_ready(&vol->wal))
		return 0;
	return wal_begin(&vol->wal);
}

int ntfs_tx_end(struct ntfs_volume *vol, int tx, int status)
{
	if (tx <= 0)
		return status;
	if (status < 0) {
		(void)wal_abort(&vol->wal);
		return status;
	}
	if (wal_commit(&vol->wal) < 0)
		return -EIO;
	return status;
}

static u32 utf8_to_utf16(const char *name, u16 *out, u32 max)
{
	const u8 *s = (const u8 *)name;
	u32 n = 0;

	while (*s) {
		u32 cp;
		u32 need;

		if (*s < 0x80) {
			cp = *s++;
		} else if ((*s & 0xe0) == 0xc0) {
			cp = *s++ & 0x1f;
			need = 1;
			goto multi;
		} else if ((*s & 0xf0) == 0xe0) {
			cp = *s++ & 0x0f;
			need = 2;
			goto multi;
		} else if ((*s & 0xf8) == 0xf0) {
			cp = *s++ & 0x07;
			need = 3;
			goto multi;
		} else {
			return 0;
		}
		if (n < max)
			out[n++] = (u16)cp;
		continue;
multi:
		while (need--) {
			if ((*s & 0xc0) != 0x80)
				return 0;
			cp = (cp << 6) | (*s++ & 0x3f);
		}
		if (cp >= 0x10000) {
			if (n + 1 >= max)
				return 0;
			cp -= 0x10000;
			out[n++] = (u16)(0xd800 | (cp >> 10));
			out[n++] = (u16)(0xdc00 | (cp & 0x3ff));
		} else if (n < max) {
			out[n++] = (u16)cp;
		}
	}
	return n;
}

static int read_record_copy(struct ntfs_volume *vol, u64 record, u8 *copy)
{
	u8 *rec;

	if (read_record(vol, record, &rec) < 0)
		return -EIO;
	memcpy(copy, rec, vol->record_size);
	return 0;
}

static int write_new_record(struct ntfs_volume *vol, u64 record, u8 *rec)
{
	u16 usa_off = get_le16(rec + 4);
	u16 usa_count = get_le16(rec + 6);
	u16 usn = 0x1234;
	int i;

	memcpy(rec + usa_off, &usn, 2);
	for (i = 1; i < usa_count; i++) {
		memcpy(rec + usa_off + i * 2, rec + i * 512 - 2, 2);
		memcpy(rec + i * 512 - 2, &usn, 2);
	}
	return ntfs_write_record(vol, record, rec);
}

int ntfs_alloc_record(struct ntfs_volume *vol, u64 *out_record)
{
	u8 *rec0;
	u32 attr;
	u8 *value;
	u32 vlen;
	u32 bit;
	int rc;

	rec0 = kzalloc(vol->record_size);
	if (!rec0)
		return -ENOMEM;
	if (read_record_copy(vol, 0, rec0) < 0) {
		kfree(rec0);
		return -EIO;
	}
	attr = find_attr(rec0, vol->record_size, NTFS_ATTR_BITMAP, 1);
	if (!attr) {
		kfree(rec0);
		return -ENOSYS;
	}
	if (rec0[attr + 8]) {
		struct ntfs_run runs[NTFS_RUN_MAX];
		u32 alen = get_le32(rec0 + attr + 4);
		int nruns = parse_runs(rec0 + attr, alen, runs, NTFS_RUN_MAX);
		u64 limit = get_le64(rec0 + attr + 0x30) * 8;
		u8 byte;

		if (!nruns) {
			kfree(rec0);
			return -EIO;
		}
		for (bit = 16; bit < limit; bit++) {
			if (run_read(vol, runs, nruns, (bit / 8) / 512,
				     (bit / 8) % 512, &byte, 1) < 0) {
				kfree(rec0);
				return -EIO;
			}
			if (!(byte & (1 << (bit % 8)))) {
				byte |= (u8)(1 << (bit % 8));
				if (run_write(vol, runs, nruns, (bit / 8) / 512,
					      (bit / 8) % 512, &byte, 1) < 0) {
					kfree(rec0);
					return -EIO;
				}
				*out_record = bit;
				kfree(rec0);
				return 0;
			}
		}
		kfree(rec0);
		return -ENOSPC;
	}
	vlen = get_le32(rec0 + attr + 0x10);
	value = rec0 + get_le16(rec0 + attr + 0x14);
	for (bit = 16; bit < vlen * 8; bit++) {
		if (!(value[bit / 8] & (1 << (bit % 8)))) {
			value[bit / 8] |= (u8)(1 << (bit % 8));
			rc = ntfs_write_record(vol, 0, rec0);
			if (rc < 0) {
				kfree(rec0);
				return -EIO;
			}
			*out_record = bit;
			kfree(rec0);
			return 0;
		}
	}
	kfree(rec0);
	return -ENOSPC;
}

int ntfs_free_record(struct ntfs_volume *vol, u64 record)
{
	u8 *rec0;
	u32 attr;
	u8 *value;
	u32 vlen;
	int rc;

	if (record < 16)
		return -EINVAL;
	rec0 = kzalloc(vol->record_size);
	if (!rec0)
		return -ENOMEM;
	if (read_record_copy(vol, 0, rec0) < 0) {
		kfree(rec0);
		return -EIO;
	}
	attr = find_attr(rec0, vol->record_size, NTFS_ATTR_BITMAP, 1);
	if (!attr) {
		kfree(rec0);
		return -ENOSYS;
	}
	if (rec0[attr + 8]) {
		struct ntfs_run runs[NTFS_RUN_MAX];
		u32 alen = get_le32(rec0 + attr + 4);
		int nruns = parse_runs(rec0 + attr, alen, runs, NTFS_RUN_MAX);
		u8 byte;

		if (!nruns) {
			kfree(rec0);
			return -EIO;
		}
		if (run_read(vol, runs, nruns, (record / 8) / 512,
			     (record / 8) % 512, &byte, 1) < 0) {
			kfree(rec0);
			return -EIO;
		}
		byte &= (u8)~(1 << (record % 8));
		rc = run_write(vol, runs, nruns, (record / 8) / 512,
			       (record / 8) % 512, &byte, 1);
		kfree(rec0);
		return rc < 0 ? -EIO : 0;
	}
	vlen = get_le32(rec0 + attr + 0x10);
	value = rec0 + get_le16(rec0 + attr + 0x14);
	if (record / 8 >= vlen) {
		kfree(rec0);
		return -EINVAL;
	}
	value[record / 8] &= (u8)~(1 << (record % 8));
	rc = ntfs_write_record(vol, 0, rec0);
	kfree(rec0);
	return rc < 0 ? -EIO : 0;
}

struct index_view {
	u32 attr;
	u8 *value;
	u32 value_len;
	u8 *node;		/* INDEX_HEADER header + node header */
	u32 entries_off;
	u32 index_len;
};

static int index_view_open(struct ntfs_volume *vol, u8 *rec,
			   struct index_view *iv)
{
	u32 root = find_attr(rec, vol->record_size, NTFS_ATTR_INDEX_ROOT, 1);
	u32 voff;
	u32 vlen;

	if (!root || rec[root + 8])
		return -ENOSYS;
	voff = get_le16(rec + root + 0x14);
	vlen = get_le32(rec + root + 0x10);
	if (voff + vlen > get_le32(rec + root + 4) || vlen < 0x20)
		return -EIO;
	iv->attr = root;
	iv->value = rec + root + voff;
	iv->value_len = vlen;
	iv->node = iv->value + 0x10;
	iv->entries_off = get_le32(iv->node + 0);
	iv->index_len = get_le32(iv->node + 4);
	if (iv->entries_off < 0x10 || iv->entries_off > iv->index_len ||
	    iv->index_len > iv->value_len - 0x10)
		return -EIO;
	return 0;
}

static int index_name_cmp(const u8 *key, const char *name)
{
	char existing[NTFS_NAME_UTF8_MAX + 1];
	int chars = key[0x40];
	int n;

	if (chars <= 0 || chars > NTFS_NAME_MAX)
		return -1;
	utf16_name(key + 0x42, chars, existing, sizeof(existing));
	n = 0;
	while (existing[n] && name[n]) {
		unsigned char a = (unsigned char)existing[n];
		unsigned char b = (unsigned char)name[n];

		if (a >= 'A' && a <= 'Z')
			a = (unsigned char)(a + 32);
		if (b >= 'A' && b <= 'Z')
			b = (unsigned char)(b + 32);
		if (a != b)
			return a < b ? -1 : 1;
		n++;
	}
	if (existing[n] == name[n])
		return 0;
	return existing[n] ? 1 : -1;
}

int ntfs_index_insert(struct ntfs_volume *vol, u64 dir_record, u64 record,
		      u16 seq, const char *name, u64 size, int is_dir)
{
	u8 *rec;
	struct index_view iv;
	u16 utf16[NTFS_NAME_MAX + 1];
	u32 chars;
	u32 key_len;
	u32 entry_len;
	u32 off;
	u32 insert_at;
	u32 base_off;
	int rc;

	chars = utf8_to_utf16(name, utf16, NTFS_NAME_MAX + 1);
	if (!chars && name[0])
		return -EINVAL;
	if (!chars)
		return -EINVAL;
	key_len = 0x42 + chars * 2;
	entry_len = (16 + key_len + 7) & ~7u;
	rec = kzalloc(vol->record_size);
	if (!rec)
		return -ENOMEM;
	if (read_record_copy(vol, dir_record, rec) < 0) {
		kfree(rec);
		return -EIO;
	}
	rc = index_view_open(vol, rec, &iv);
	if (rc < 0)
		goto out;
	if (iv.index_len + entry_len > iv.value_len - 0x10) {
		rc = -ENOSPC;
		goto out;
	}
	base_off = iv.entries_off;
	off = base_off;
	insert_at = 0;
	while (off + 16 <= iv.index_len) {
		u16 elen = get_le16(iv.node + off + 8);
		u16 klen = get_le16(iv.node + off + 10);
		u16 eflags = get_le16(iv.node + off + 12);

		if (elen < 16 || off + elen > iv.index_len)
			break;
		if (eflags & 0x0002) {
			insert_at = off;
			break;
		}
		if (klen >= 0x42 && index_name_cmp(iv.node + off + 16, name) > 0) {
			insert_at = off;
			break;
		}
		off += elen;
	}
	if (!insert_at)
		insert_at = off;
	memmove(iv.node + insert_at + entry_len, iv.node + insert_at,
		iv.index_len - insert_at);
	off = insert_at;
	memset(iv.node + off, 0, entry_len);
	put_le64(iv.node + off, (record & 0xffffffffffffULL) |
		 ((u64)seq << 48));
	put_le16(iv.node + off + 8, (u16)entry_len);
	put_le16(iv.node + off + 10, (u16)key_len);
	put_le16(iv.node + off + 12, 0);
	put_le16(iv.node + off + 14, 0);
	{
		u8 *key = iv.node + off + 16;

		put_le64(key + 0x30, size);
		put_le32(key + 0x38, is_dir ? NTFS_NAME_DIR : 0);
		key[0x40] = (u8)chars;
		key[0x41] = 1;
		for (off = 0; off < chars; off++)
			put_le16(key + 0x42 + off * 2, utf16[off]);
	}
	iv.index_len += entry_len;
	put_le32(iv.node + 4, iv.index_len);
	rc = ntfs_write_record(vol, dir_record, rec);
	if (rc < 0)
		rc = -EIO;
out:
	kfree(rec);
	return rc;
}

static int index_locate(struct ntfs_volume *vol, u8 *rec, const char *name,
			struct index_view *iv, u32 *out_off, u64 *out_record,
			u32 *out_elen)
{
	u32 off = iv->entries_off;

	while (off + 16 <= iv->index_len) {
		u16 elen = get_le16(iv->node + off + 8);
		u16 klen = get_le16(iv->node + off + 10);
		u16 eflags = get_le16(iv->node + off + 12);
		char ename[NTFS_NAME_UTF8_MAX + 1];

		if (elen < 16 || off + elen > iv->index_len)
			return -EIO;
		if (eflags & 0x0002)
			return -ENOENT;
		if (klen >= 0x42) {
			u8 *key = iv->node + off + 16;
			int chars = key[0x40];

			if (chars > 0 && chars <= NTFS_NAME_MAX) {
				utf16_name(key + 0x42, chars, ename,
					   sizeof(ename));
				if (name_equal(ename, name)) {
					*out_off = off;
					*out_record = get_le64(iv->node + off) &
						      0xffffffffffffULL;
					*out_elen = elen;
					return 0;
				}
			}
		}
		off += elen;
	}
	return -ENOENT;
}

static int dir_is_empty(struct ntfs_volume *vol, u8 *rec)
{
	struct index_view iv;
	u32 off;
	int rc = index_view_open(vol, rec, &iv);

	if (rc < 0)
		return rc;
	off = iv.entries_off;
	while (off + 16 <= iv.index_len) {
		u16 elen = get_le16(iv.node + off + 8);
		u16 klen = get_le16(iv.node + off + 10);
		u16 eflags = get_le16(iv.node + off + 12);

		if (elen < 16 || off + elen > iv.index_len)
			return -EIO;
		if (eflags & 0x0002)
			return 1;
		if (klen >= 0x42) {
			u8 *key = iv.node + off + 16;
			char ename[NTFS_NAME_UTF8_MAX + 1];
			int chars = key[0x40];

			if (chars > 0 && chars <= NTFS_NAME_MAX) {
				utf16_name(key + 0x42, chars, ename,
					   sizeof(ename));
				if (strcmp(ename, ".") && strcmp(ename, ".."))
					return 0;
			}
		}
		off += elen;
	}
	return 1;
}

int ntfs_index_remove(struct ntfs_volume *vol, u64 dir_record,
		      const char *name, int *found_record)
{
	u8 *rec;
	u8 *child;
	struct index_view iv;
	u32 off;
	u64 record;
	u32 elen;
	int rc;

	rec = kzalloc(vol->record_size);
	child = kzalloc(vol->record_size);
	if (!rec || !child) {
		kfree(rec);
		kfree(child);
		return -ENOMEM;
	}
	if (read_record_copy(vol, dir_record, rec) < 0) {
		rc = -EIO;
		goto out;
	}
	rc = index_view_open(vol, rec, &iv);
	if (rc < 0)
		goto out;
	rc = index_locate(vol, rec, name, &iv, &off, &record, &elen);
	if (rc < 0)
		goto out;
	if (read_record_copy(vol, record, child) < 0) {
		rc = -EIO;
		goto out;
	}
	if (get_le16(child + 0x16) & NTFS_FILE_DIR) {
		rc = dir_is_empty(vol, child);
		if (rc == 0) {
			rc = -ENOTEMPTY;
			goto out;
		}
		if (rc < 0)
			goto out;
	}
	memmove(iv.node + off, iv.node + off + elen,
		iv.index_len - (off + elen));
	memset(iv.node + iv.index_len - elen, 0, elen);
	iv.index_len -= elen;
	put_le32(iv.node + 4, iv.index_len);
	rc = ntfs_write_record(vol, dir_record, rec);
	if (rc < 0) {
		rc = -EIO;
		goto out;
	}
	if (found_record)
		*found_record = (int)record;
	rc = 0;
out:
	kfree(rec);
	kfree(child);
	return rc;
}

static u32 add_resident_attr(u8 *rec, u32 pos, u32 type, u16 attr_id,
			     const u8 *value, u32 value_len)
{
	u32 len = (0x18 + value_len + 7) & ~7u;

	memset(rec + pos, 0, len);
	put_le32(rec + pos, type);
	put_le32(rec + pos + 4, len);
	rec[pos + 8] = 0;
	rec[pos + 9] = 0;
	put_le16(rec + pos + 10, 0);
	put_le16(rec + pos + 12, 0);
	put_le16(rec + pos + 14, attr_id);
	put_le32(rec + pos + 0x10, value_len);
	put_le16(rec + pos + 0x14, 0x18);
	rec[pos + 0x16] = 0;
	if (value && value_len)
		memcpy(rec + pos + 0x18, value, value_len);
	return pos + len;
}

static void build_stdinfo(u8 *val)
{
	memset(val, 0, 72);
	put_le32(val + 32, 0);
}

static void build_filename(u8 *val, u64 parent_ref, const u16 *utf16,
			   u32 chars, int is_dir)
{
	memset(val, 0, 66 + chars * 2);
	put_le64(val + 0, parent_ref);
	put_le64(val + 0x28, 0);
	put_le64(val + 0x30, 0);
	put_le32(val + 0x38, is_dir ? NTFS_NAME_DIR : 0);
	val[0x40] = (u8)chars;
	val[0x41] = 1;
	for (u32 i = 0; i < chars; i++)
		put_le16(val + 0x42 + i * 2, utf16[i]);
}

static void build_index_root_attr(u8 *rec, u32 *pos, u16 attr_id,
				  struct ntfs_volume *vol)
{
	u32 p = *pos;
	u32 value_len = 0x30;
	u32 attr_len = (0x20 + value_len + 7) & ~7u;
	u8 *v;
	const char *iname = "$I30";

	memset(rec + p, 0, attr_len);
	put_le32(rec + p, NTFS_ATTR_INDEX_ROOT);
	put_le32(rec + p + 4, attr_len);
	rec[p + 8] = 0;
	rec[p + 9] = 4;
	put_le16(rec + p + 10, 0x18);
	put_le16(rec + p + 12, 0);
	put_le16(rec + p + 14, attr_id);
	put_le32(rec + p + 0x10, value_len);
	put_le16(rec + p + 0x14, 0x20);
	rec[p + 0x16] = 1;
	for (u32 i = 0; i < 4; i++)
		put_le16(rec + p + 0x18 + i * 2, (u16)iname[i]);
	v = rec + p + 0x20;
	put_le32(v + 0, NTFS_ATTR_NAME);
	put_le32(v + 4, 1);
	put_le32(v + 8, vol->index_size);
	v[12] = (u8)(vol->index_size / vol->cluster_size);
	put_le32(v + 0x10, 0x10);
	put_le32(v + 0x14, 0x20);
	put_le32(v + 0x18, value_len - 0x10);
	put_le32(v + 0x1c, 0);
	put_le64(v + 0x20, 0);
	put_le16(v + 0x28, 16);
	put_le16(v + 0x2a, 0);
	put_le16(v + 0x2c, 2);
	put_le16(v + 0x2e, 0);
	*pos = p + attr_len;
}

static int build_new_record(struct ntfs_volume *vol, u64 record, u64 parent,
			    u16 parent_seq, const char *name, int is_dir,
			    u8 *rec)
{
	u16 utf16[NTFS_NAME_MAX + 1];
	u32 chars = utf8_to_utf16(name, utf16, NTFS_NAME_MAX + 1);
	u16 usa_count = (u16)(vol->record_size / 512 + 1);
	u16 usa_off = 0x30;
	u32 hdr;
	u32 pos;
	u16 attr_id = 0;
	u8 val[72 + 66 + NTFS_NAME_MAX * 2];

	if (!chars && name[0])
		return -EINVAL;
	memset(rec, 0, vol->record_size);
	hdr = (usa_off + usa_count * 2 + 7) & ~7u;
	memcpy(rec, "FILE", 4);
	put_le16(rec + 4, usa_off);
	put_le16(rec + 6, usa_count);
	put_le64(rec + 8, 0);
	put_le16(rec + 0x10, 1);
	put_le16(rec + 0x12, 1);
	put_le16(rec + 0x14, (u16)hdr);
	put_le16(rec + 0x16, (u16)(1 | (is_dir ? NTFS_FILE_DIR : 0)));
	put_le32(rec + 0x1c, vol->record_size);
	put_le64(rec + 0x20, 0);
	put_le16(rec + 0x28, 1);
	put_le32(rec + 0x2c, (u32)record);
	pos = hdr;

	build_stdinfo(val);
	pos = add_resident_attr(rec, pos, NTFS_ATTR_STDINFO, attr_id++, val, 72);

	build_filename(val, (parent & 0xffffffffffffULL) |
		       ((u64)parent_seq << 48), utf16, chars, is_dir);
	pos = add_resident_attr(rec, pos, NTFS_ATTR_NAME, attr_id++, val,
				66 + chars * 2);

	if (is_dir) {
		build_index_root_attr(rec, &pos, attr_id++, vol);
	} else {
		pos = add_resident_attr(rec, pos, NTFS_ATTR_DATA, attr_id++,
					NULL, 0);
	}
	put_le32(rec + pos, 0xffffffff);
	pos += 4;
	put_le32(rec + 0x18, (pos + 7) & ~7u);
	put_le16(rec + 0x28, attr_id);
	return 0;
}

int ntfs_create(struct ntfs_volume *vol, u64 dir_record, const char *name,
		int is_dir, u64 *out_record)
{
	u8 *dir;
	u8 *rec;
	u64 record;
	u16 parent_seq;
	int tx;
	int rc;

	if (!name || !name[0] || strlen(name) > NTFS_NAME_MAX)
		return -EINVAL;
	if (ntfs_lookup(vol, dir_record, name, &record, &(u64){0},
			&(int){0}) == 0)
		return -EEXIST;
	tx = ntfs_tx_begin(vol);
	if (tx < 0)
		return -EIO;
	dir = kzalloc(vol->record_size);
	rec = kzalloc(vol->record_size);
	if (!dir || !rec) {
		rc = -ENOMEM;
		goto out;
	}
	if (read_record_copy(vol, dir_record, dir) < 0) {
		rc = -EIO;
		goto out;
	}
	if (!(get_le16(dir + 0x16) & NTFS_FILE_DIR)) {
		rc = -ENOTDIR;
		goto out;
	}
	parent_seq = get_le16(dir + 0x10);
	rc = ntfs_alloc_record(vol, &record);
	if (rc < 0)
		goto out;
	rc = build_new_record(vol, record, dir_record, parent_seq, name,
			      is_dir, rec);
	if (rc < 0)
		goto out;
	if (write_new_record(vol, record, rec) < 0) {
		rc = -EIO;
		goto out;
	}
	rc = ntfs_index_insert(vol, dir_record, record, 1, name, 0, is_dir);
	if (rc < 0)
		goto out;
	if (out_record)
		*out_record = record;
out:
	kfree(dir);
	kfree(rec);
	return ntfs_tx_end(vol, tx, rc);
}

int ntfs_unlink(struct ntfs_volume *vol, u64 dir_record, const char *name)
{
	u8 *dir;
	u8 *child;
	u8 *tmp;
	int record = 0;
	u16 flags;
	int tx;
	int rc;

	tx = ntfs_tx_begin(vol);
	if (tx < 0)
		return -EIO;
	dir = kzalloc(vol->record_size);
	child = kzalloc(vol->record_size);
	if (!dir || !child) {
		rc = -ENOMEM;
		goto out;
	}
	rc = ntfs_index_remove(vol, dir_record, name, &record);
	if (rc < 0)
		goto out;
	if (read_record_copy(vol, (u64)record, child) < 0) {
		rc = -EIO;
		goto out;
	}
	flags = get_le16(child + 0x16);
	flags &= (u16)~1u;
	put_le16(child + 0x16, flags);
	if (ntfs_write_record(vol, (u64)record, child) < 0) {
		rc = -EIO;
		goto out;
	}
	(void)tmp;
	rc = ntfs_free_record(vol, (u64)record);
out:
	kfree(dir);
	kfree(child);
	return ntfs_tx_end(vol, tx, rc);
}

static int update_record_name(struct ntfs_volume *vol, u64 record, u64 new_dir,
			      const char *name)
{
	u8 *rec;
	u16 utf16[NTFS_NAME_MAX + 1];
	u32 chars = utf8_to_utf16(name, utf16, NTFS_NAME_MAX + 1);
	u32 pos;
	u32 end;

	if (!chars && name[0])
		return -EINVAL;
	rec = kzalloc(vol->record_size);
	if (!rec)
		return -ENOMEM;
	if (read_record_copy(vol, record, rec) < 0) {
		kfree(rec);
		return -EIO;
	}
	pos = get_le16(rec + 0x14);
	end = vol->record_size;
	while (pos + 8 <= end) {
		u32 atype = get_le32(rec + pos);
		u32 alen = get_le32(rec + pos + 4);

		if (atype == NTFS_ATTR_END || alen < 16 || pos + alen > end)
			break;
		if (atype == NTFS_ATTR_NAME && rec[pos + 9] == 0) {
			u32 voff = get_le16(rec + pos + 0x14);
			u32 cap = alen - voff;
			u32 need = 66 + chars * 2;

			if (need <= cap) {
				u8 *v = rec + pos + voff;

				put_le64(v, new_dir & 0xffffffffffffULL);
				v[0x40] = (u8)chars;
				v[0x41] = 1;
				for (u32 i = 0; i < chars; i++)
					put_le16(v + 0x42 + i * 2, utf16[i]);
				put_le32(rec + pos + 0x10, need);
				ntfs_write_record(vol, record, rec);
			}
			break;
		}
		pos += alen;
	}
	kfree(rec);
	return 0;
}

int ntfs_rename(struct ntfs_volume *vol, u64 old_dir, const char *old_name,
		u64 new_dir, const char *new_name)
{
	u8 *rec;
	u8 *child;
	int record = 0;
	u64 dummy;
	u64 size = 0;
	u16 seq;
	int is_dir = 0;
	int tx;
	int rc;

	if (!new_name || !new_name[0] || strlen(new_name) > NTFS_NAME_MAX)
		return -EINVAL;
	if (ntfs_lookup(vol, new_dir, new_name, &dummy, &(u64){0},
			&(int){0}) == 0)
		return -EEXIST;
	tx = ntfs_tx_begin(vol);
	if (tx < 0)
		return -EIO;
	rec = kzalloc(vol->record_size);
	child = kzalloc(vol->record_size);
	if (!rec || !child) {
		rc = -ENOMEM;
		goto out;
	}
	rc = ntfs_index_remove(vol, old_dir, old_name, &record);
	if (rc < 0)
		goto out;
	if (read_record_copy(vol, (u64)record, child) < 0) {
		rc = -EIO;
		goto out;
	}
	seq = get_le16(child + 0x10);
	is_dir = !!(get_le16(child + 0x16) & NTFS_FILE_DIR);
	record_info(vol, child, &is_dir, &size);
	rc = ntfs_index_insert(vol, new_dir, (u64)record, seq, new_name, size,
			       is_dir);
	if (rc < 0)
		goto out;
	rc = update_record_name(vol, (u64)record, new_dir, new_name);
out:
	kfree(rec);
	kfree(child);
	return ntfs_tx_end(vol, tx, rc);
}