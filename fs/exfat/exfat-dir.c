/* SPDX-License-Identifier: GPL-2.0 */
#include "exfat-priv.h"

int exfat_encode_name(const char *utf8, u16 *out, u16 *len)
{
	u16 n = 0;
	const u8 *p = (const u8 *)utf8;

	if (!utf8 || !*utf8)
		return -EINVAL;
	while (*p) {
		u32 cp;
		u8 c = *p++;

		if (c < 0x80) {
			cp = c;
		} else if ((c & 0xe0) == 0xc0 && (p[0] & 0xc0) == 0x80) {
			cp = ((u32)(c & 0x1f) << 6) | (u32)(p[0] & 0x3f);
			p += 1;
		} else if ((c & 0xf0) == 0xe0 && (p[0] & 0xc0) == 0x80 &&
			   (p[1] & 0xc0) == 0x80) {
			cp = ((u32)(c & 0x0f) << 12) |
			     ((u32)(p[0] & 0x3f) << 6) | (u32)(p[1] & 0x3f);
			p += 2;
		} else if ((c & 0xf8) == 0xf0 && (p[0] & 0xc0) == 0x80 &&
			   (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) {
			cp = ((u32)(c & 0x07) << 18) |
			     ((u32)(p[0] & 0x3f) << 12) |
			     ((u32)(p[1] & 0x3f) << 6) | (u32)(p[2] & 0x3f);
			p += 3;
		} else {
			return -EINVAL;
		}
		if (cp == 0 || cp > 0x10ffff)
			return -EINVAL;
		if (cp <= 0xffff) {
			if (n >= 255)
				return -ENAMETOOLONG;
			out[n++] = (u16)cp;
		} else {
			if (n + 2 > 255)
				return -ENAMETOOLONG;
			cp -= 0x10000;
			out[n++] = (u16)(0xd800 | (cp >> 10));
			out[n++] = (u16)(0xdc00 | (cp & 0x3ff));
		}
	}
	*len = n;
	return 0;
}

void exfat_decode_name(const u16 *utf16, u16 len, char *out, u32 outlen)
{
	u32 pos = 0;
	u16 i = 0;

	if (!outlen)
		return;
	while (i < len && pos + 1 < outlen) {
		u32 cp = utf16[i++];

		if (cp >= 0xd800 && cp <= 0xdbff && i < len &&
		    utf16[i] >= 0xdc00 && utf16[i] <= 0xdfff) {
			cp = 0x10000 + ((cp - 0xd800) << 10) +
			     (utf16[i++] - 0xdc00);
		}
		if (cp < 0x80) {
			if (pos + 1 < outlen)
				out[pos++] = (char)cp;
		} else if (cp < 0x800) {
			if (pos + 2 >= outlen)
				break;
			out[pos++] = (char)(0xc0 | (cp >> 6));
			out[pos++] = (char)(0x80 | (cp & 0x3f));
		} else if (cp < 0x10000) {
			if (pos + 3 >= outlen)
				break;
			out[pos++] = (char)(0xe0 | (cp >> 12));
			out[pos++] = (char)(0x80 | ((cp >> 6) & 0x3f));
			out[pos++] = (char)(0x80 | (cp & 0x3f));
		} else {
			if (pos + 4 >= outlen)
				break;
			out[pos++] = (char)(0xf0 | (cp >> 18));
			out[pos++] = (char)(0x80 | ((cp >> 12) & 0x3f));
			out[pos++] = (char)(0x80 | ((cp >> 6) & 0x3f));
			out[pos++] = (char)(0x80 | (cp & 0x3f));
		}
	}
	out[pos] = '\0';
}

u16 exfat_entry_set_checksum(const u8 *set, int entries)
{
	u16 sum = 0;
	int i;
	int j;

	for (i = 0; i < entries; i++) {
		for (j = 0; j < 32; j++) {
			if (i == 0 && (j == 2 || j == 3))
				continue;
			sum = (u16)(((sum & 1) ? 0x8000 : 0) + (sum >> 1));
			sum = (u16)(sum + set[i * 32 + j]);
		}
	}
	return sum;
}

static int parse_entry(u32 slot, const u8 *file, const u8 *stream,
		       const u8 *names, int name_entries,
		       struct exfat_dirent *out)
{
	u16 i;
	u16 len;
	u32 copy;

	if (!(file[0] & 0x80) || (file[0] & 0x7f) != 0x05)
		return -ENOENT;
	if ((stream[0] & 0x7f) != 0x40)
		return -ENOENT;
	len = stream[3];
	if (!len || len > 255)
		return -EINVAL;
	out->entry_slot = slot;
	out->attr = file[4];
	out->first_cluster = *(const u32 *)(stream + 20);
	out->flags = stream[1];
	out->size = *(const u64 *)(stream + 24);
	out->name_len = len;
	memset(out->name_utf16, 0, sizeof(out->name_utf16));
	for (i = 0; i < len; i++) {
		u32 idx = (u32)i / 15;
		u32 c = (u32)i % 15;

		if ((int)idx >= name_entries)
			return -EINVAL;
		out->name_utf16[i] =
			(u16)(names[idx * 32 + 2 + c * 2] |
			      (names[idx * 32 + 3 + c * 2] << 8));
	}
	out->name[0] = '\0';
	exfat_decode_name(out->name_utf16, len, out->name, sizeof(out->name));
	(void)copy;
	return 0;
}

static int read_entry_set(u32 dir_cluster, int dir_flags, u32 slot,
			  struct exfat_dirent *out, u32 *total_slots)
{
	u8 file[32];
	u8 stream[32];
	u8 names[16 * 32];
	u8 count;
	u8 name_entries;
	u32 j;
	u8 entry[32];

	if (exfat_dir_read_raw(dir_cluster, dir_flags, slot, file) < 0)
		return -ENOENT;
	if ((file[0] & 0x7f) != 0x05)
		return -ENOENT;
	count = file[1];
	name_entries = count > 1 ? (u8)(count - 1) : 0;
	if (name_entries > 16)
		return -EINVAL;
	if (exfat_dir_read_raw(dir_cluster, dir_flags, slot + 1, stream) < 0)
		return -EIO;
	for (j = 0; j < name_entries; j++) {
		if (exfat_dir_read_raw(dir_cluster, dir_flags, slot + 2 + j,
				       entry) < 0)
			return -EIO;
		memcpy(names + j * 32, entry, 32);
	}
	if (total_slots)
		*total_slots = (u32)count + 1;
	return parse_entry(slot, file, stream, names, name_entries, out) < 0 ?
	       -EINVAL : 0;
}

int exfat_dir_lookup(u32 dir_cluster, u32 dir_flags, const char *name,
		     struct exfat_dirent *out)
{
	u32 slots;
	u32 i;

	if (exfat_dir_slot_count(dir_cluster, dir_flags, &slots) < 0)
		return -EIO;
	for (i = 0; i < slots; i++) {
		u8 entry[32];
		u8 type;
		struct exfat_dirent de;

		if (exfat_dir_read_raw(dir_cluster, dir_flags, i, entry) < 0)
			return -EIO;
		type = entry[0];
		if (type == EXFAT_ENTRY_END)
			break;
		if ((type & 0x7f) != 0x05 || !(type & 0x80))
			continue;
		if (read_entry_set(dir_cluster, (int)dir_flags, i, &de,
				   NULL) < 0)
			continue;
		if (exfat_name_eq_utf8(de.name_utf16, de.name_len, name)) {
			if (out)
				*out = de;
			return 0;
		}
	}
	return -ENOENT;
}

int exfat_dir_iterate(u32 dir_cluster, u32 dir_flags,
		      int (*cb)(const char *name, u64 size, u8 attr, void *arg),
		      void *arg)
{
	u32 slots;
	u32 i;

	if (exfat_dir_slot_count(dir_cluster, dir_flags, &slots) < 0)
		return -EIO;
	for (i = 0; i < slots; i++) {
		u8 entry[32];
		u8 type;
		struct exfat_dirent de;

		if (exfat_dir_read_raw(dir_cluster, dir_flags, i, entry) < 0)
			return -EIO;
		type = entry[0];
		if (type == EXFAT_ENTRY_END)
			break;
		if ((type & 0x7f) != 0x05 || !(type & 0x80))
			continue;
		if (read_entry_set(dir_cluster, (int)dir_flags, i, &de,
				   NULL) < 0)
			continue;
		if (cb(de.name, de.size, de.attr, arg) < 0)
			return -1;
	}
	return 0;
}

static int dir_append_cluster(u32 dir_cluster, u32 dir_flags, u32 *new_slot)
{
	u32 cur = dir_cluster;
	u32 next;
	u32 c;
	u32 slots;

	if (dir_flags & 2)
		return -ENOSPC;
	if (exfat_dir_slot_count(dir_cluster, (int)dir_flags, &slots) < 0)
		return -EIO;
	for (;;) {
		if (exfat_fat_get(cur, &next) < 0)
			return -EIO;
		if (next >= EXFAT_EOC)
			break;
		if (next < 2 || next >= exfat_info.cluster_count + 2)
			return -EIO;
		cur = next;
	}
	c = exfat_alloc_cluster();
	if (!c)
		return -ENOSPC;
	if (exfat_fat_set(cur, c) < 0) {
		exfat_free_chain(c, 0, exfat_cluster_size());
		return -EIO;
	}
	if (exfat_zero_cluster(c) < 0)
		return -EIO;
	*new_slot = slots;
	return 0;
}

static int find_free_slots(u32 dir_cluster, u32 dir_flags, int need,
			   u32 *slot_out)
{
	u32 slots;
	u32 i;
	int run = 0;
	u32 start = 0;

	for (;;) {
		if (exfat_dir_slot_count(dir_cluster, (int)dir_flags, &slots) < 0)
			return -EIO;
		run = 0;
		for (i = 0; i < slots; i++) {
			u8 e[32];
			int free;

			if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, i,
					       e) < 0)
				return -EIO;
			free = !(e[0] & 0x80);
			if (free) {
				if (!run)
					start = i;
				run++;
				if (run >= need && i + 1 < slots) {
					*slot_out = start;
					return 0;
				}
			} else {
				run = 0;
			}
		}
		{
			u32 newslot;

			if (dir_append_cluster(dir_cluster, dir_flags,
					       &newslot) < 0)
				return -ENOSPC;
		}
	}
}

static void fill_timestamp(u8 *entry)
{
	u16 tm = 0;
	u8 tz = 0;
	u32 date = exfat_timestamp(&tm, &tz);
	u32 stamp = (date & 0xffff) | ((u32)tm << 16);

	*(u32 *)(entry + 8) = stamp;
	*(u32 *)(entry + 12) = stamp;
	*(u32 *)(entry + 16) = stamp;
}

static int write_entry_set(u32 dir_cluster, u32 dir_flags, u32 slot,
			   const u16 *name, u16 name_len, u8 attr,
			   u32 first_cluster, u64 size, u8 flags)
{
	u8 set[18 * 32];
	u8 name_entries = (u8)((name_len + 14) / 15);
	u8 total = (u8)(2 + name_entries);
	u16 i;
	u16 checksum;

	memset(set, 0, (size_t)total * 32);
	fill_timestamp(set);
	set[0] = EXFAT_ENTRY_FILE;
	set[1] = (u8)(total - 1);
	set[4] = attr;
	/* stream extension */
	set[32] = EXFAT_ENTRY_STREAM;
	set[32 + 1] = flags;
	set[32 + 3] = (u8)name_len;
	{
		u16 hash = exfat_hash_name(name, name_len);

		memcpy(set + 32 + 4, &hash, 2);
	}
	memcpy(set + 32 + 8, &size, 8);
	memcpy(set + 32 + 20, &first_cluster, 4);
	memcpy(set + 32 + 24, &size, 8);
	for (i = 0; i < name_len; i++) {
		u32 idx = (u32)i / 15;
		u32 c = (u32)i % 15;

		set[(2 + idx) * 32] = EXFAT_ENTRY_NAME;
		memcpy(set + (2 + idx) * 32 + 2 + c * 2, &name[i], 2);
	}
	for (i = 0; i < name_entries; i++)
		set[(2 + i) * 32] = EXFAT_ENTRY_NAME;
	checksum = exfat_entry_set_checksum(set, total);
	memcpy(set + 2, &checksum, 2);
	for (i = 0; i < total; i++) {
		if (exfat_dir_write_raw(dir_cluster, (int)dir_flags,
					slot + i, set + i * 32) < 0)
			return -EIO;
	}
	{
		u8 zero[32];
		u8 next[32];
		u32 next_slot = slot + total;
		int need_end = 1;

		/*
		 * Reusing a deleted run inside a directory must not drop an
		 * END marker over the live entries that follow it.
		 */
		if (exfat_dir_read_raw(dir_cluster, (int)dir_flags,
				       next_slot, next) == 0 &&
		    (next[0] & 0x7f) != 0)
			need_end = 0;
		if (need_end) {
			memset(zero, 0, sizeof(zero));
			(void)exfat_dir_write_raw(dir_cluster, (int)dir_flags,
						  next_slot, zero);
		}
	}
	return 0;
}

int exfat_dir_create(u32 dir_cluster, u32 dir_flags, const char *name,
		     u8 attr, struct exfat_dirent *out)
{
	u16 uname[256];
	u16 nlen;
	u32 first = 0;
	u64 size = 0;
	u8 flags = 1;
	u32 slot;
	u32 cs = exfat_cluster_size();
	int need;
	int ret;

	ret = exfat_encode_name(name, uname, &nlen);
	if (ret < 0)
		return ret;
	if (exfat_dir_lookup(dir_cluster, dir_flags, name, NULL) == 0)
		return -EEXIST;
	if (attr & EXFAT_ATTR_DIR) {
		first = exfat_alloc_cluster();
		if (!first)
			return -ENOSPC;
		if (exfat_zero_cluster(first) < 0) {
			exfat_free_chain(first, 0, cs);
			return -EIO;
		}
		size = cs;
	}
	need = 2 + (nlen + 14) / 15;
	ret = find_free_slots(dir_cluster, dir_flags, need, &slot);
	if (ret < 0) {
		if (first)
			exfat_free_chain(first, 0, cs);
		return ret;
	}
	ret = write_entry_set(dir_cluster, dir_flags, slot, uname, nlen, attr,
			      first, size, flags);
	if (ret < 0) {
		if (first)
			exfat_free_chain(first, 0, cs);
		return ret;
	}
	if (out)
		return exfat_dir_lookup(dir_cluster, dir_flags, name, out);
	return 0;
}

int exfat_dir_unlink(u32 dir_cluster, u32 dir_flags, const char *name,
		     int remove_dir)
{
	struct exfat_dirent de;
	u8 entry[32];
	u8 count;
	u32 i;
	u64 size;
	int flags;
	int ret;

	ret = exfat_dir_lookup(dir_cluster, dir_flags, name, &de);
	if (ret < 0)
		return ret;
	if (!!(de.attr & EXFAT_ATTR_DIR) != !!remove_dir)
		return remove_dir ? -ENOTDIR : -EISDIR;
	if (remove_dir) {
		u32 slots;

		if (exfat_dir_slot_count(de.first_cluster, (int)de.flags,
					 &slots) < 0)
			return -EIO;
		for (i = 0; i < slots; i++) {
			u8 e[32];
			u8 t;

			if (exfat_dir_read_raw(de.first_cluster, (int)de.flags,
					       i, e) < 0)
				return -EIO;
			t = e[0];
			if (t == EXFAT_ENTRY_END)
				break;
			if ((t & 0x80) && (t & 0x7f) == 0x05)
				return -ENOTEMPTY;
		}
	}
	if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, de.entry_slot,
			       entry) < 0)
		return -EIO;
	count = entry[1];
	if (count > 17)
		return -EIO;
	size = de.size;
	flags = de.flags & 2;
	if (de.first_cluster)
		exfat_free_chain(de.first_cluster, flags,
				 (de.attr & EXFAT_ATTR_DIR) || !size ?
				 0 : size);
	for (i = 0; i <= count; i++) {
		if (exfat_dir_read_raw(dir_cluster, (int)dir_flags,
				       de.entry_slot + i, entry) < 0)
			return -EIO;
		entry[0] &= 0x7f;
		if (exfat_dir_write_raw(dir_cluster, (int)dir_flags,
					de.entry_slot + i, entry) < 0)
			return -EIO;
	}
	return 0;
}

int exfat_dir_rename(u32 old_cluster, u32 old_flags, const char *old_name,
		     u32 new_cluster, u32 new_flags, const char *new_name)
{
	struct exfat_dirent de;
	u16 uname[256];
	u16 nlen;
	u32 slot;
	u8 entry[32];
	int ret;

	ret = exfat_dir_lookup(old_cluster, old_flags, old_name, &de);
	if (ret < 0)
		return ret;
	if (exfat_dir_lookup(new_cluster, new_flags, new_name, NULL) == 0)
		return -EEXIST;
	ret = exfat_encode_name(new_name, uname, &nlen);
	if (ret < 0)
		return ret;
	ret = find_free_slots(new_cluster, new_flags,
			      2 + (nlen + 14) / 15, &slot);
	if (ret < 0)
		return ret;
	ret = write_entry_set(new_cluster, new_flags, slot, uname, nlen,
			      de.attr, de.first_cluster, de.size, de.flags);
	if (ret < 0)
		return ret;
	if (exfat_dir_read_raw(old_cluster, (int)old_flags, de.entry_slot,
			       entry) < 0)
		return -EIO;
	{
		u8 count = entry[1];
		u32 i;

		for (i = 0; i <= count; i++) {
			if (exfat_dir_read_raw(old_cluster, (int)old_flags,
					       de.entry_slot + i, entry) < 0)
				return -EIO;
			entry[0] &= 0x7f;
			if (exfat_dir_write_raw(old_cluster, (int)old_flags,
						de.entry_slot + i, entry) < 0)
				return -EIO;
		}
	}
	return 0;
}

static int rewrite_set_checksum(u32 dir_cluster, u32 dir_flags, u32 slot)
{
	u8 set[18 * 32];
	u8 file[32];
	u32 count;
	u32 i;
	u16 sum;

	if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, slot, file) < 0)
		return -EIO;
	count = file[1];
	if (count > 17)
		return -EIO;
	for (i = 0; i <= count; i++) {
		if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, slot + i,
				       set + i * 32) < 0)
			return -EIO;
	}
	sum = exfat_entry_set_checksum(set, (int)count + 1);
	memcpy(set + 2, &sum, 2);
	if (exfat_dir_write_raw(dir_cluster, (int)dir_flags, slot, set) < 0)
		return -EIO;
	return 0;
}

int exfat_update_entry(u32 dir_cluster, u32 dir_flags, u32 slot,
		       u32 first_cluster, u64 size, u8 flags)
{
	u8 stream[32];
	u64 valid = size;

	if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, slot + 1,
			       stream) < 0)
		return -EIO;
	stream[1] = flags;
	memcpy(stream + 8, &valid, 8);
	memcpy(stream + 20, &first_cluster, 4);
	memcpy(stream + 24, &size, 8);
	if (exfat_dir_write_raw(dir_cluster, (int)dir_flags, slot + 1,
				stream) < 0)
		return -EIO;
	return rewrite_set_checksum(dir_cluster, dir_flags, slot);
}

int exfat_update_first(u32 dir_cluster, u32 dir_flags, u32 slot,
		       u32 first_cluster, u8 flags)
{
	u8 stream[32];
	u64 size;

	if (exfat_dir_read_raw(dir_cluster, (int)dir_flags, slot + 1,
			       stream) < 0)
		return -EIO;
	memcpy(&size, stream + 24, 8);
	return exfat_update_entry(dir_cluster, dir_flags, slot, first_cluster,
				  size, flags);
}

int exfat_ensure_chain(struct exfat_node *node)
{
	u32 cs = exfat_cluster_size();
	u32 count;
	u32 i;
	u32 first = node->first_cluster;

	if (!(node->flags & 2))
		return 0;
	if (!first)
		return -EINVAL;
	count = (u32)((node->size + cs - 1) / cs);
	if (!count)
		count = 1;
	for (i = 0; i < count; i++) {
		u32 c = first + i;
		u32 val = (i + 1 < count) ? c + 1 : EXFAT_EOC;

		if (exfat_fat_set(c, val) < 0)
			return -EIO;
	}
	node->flags &= (u8)~2;
	return exfat_update_entry(node->dir_cluster, node->dir_flags,
				  node->entry_slot, node->first_cluster,
				  node->size, node->flags);
}
