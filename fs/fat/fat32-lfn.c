/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/string.h>
#include <kernel/types.h>

#include "fat32-lfn.h"

static const u8 lfn_offsets[FAT_LFN_CHARS_PER_ENTRY] = {
	1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30
};

static void put16(u8 *p, u16 value)
{
	p[0] = (u8)value;
	p[1] = (u8)(value >> 8);
}

static char fold_ascii(char c)
{
	if (c >= 'a' && c <= 'z')
		return (char)(c - 32);
	return c;
}

static int short_upper_char(char c)
{
	if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
		return 1;
	return c == '$' || c == '%' || c == '\'' || c == '-' || c == '_' ||
	       c == '@' || c == '~' || c == '`' || c == '!' || c == '(' ||
	       c == ')' || c == '{' || c == '}' || c == '^' || c == '#' ||
	       c == '&';
}

int fat32_name_equal(const char *left, const char *right)
{
	while (*left && *right) {
		if (fold_ascii(*left) != fold_ascii(*right))
			return 0;
		left++;
		right++;
	}
	return *left == *right;
}

int fat32_lfn_valid_name(const char *name)
{
	size_t length;
	size_t i;

	if (!name)
		return 0;
	length = strlen(name);
	if (!length || length > 255)
		return 0;
	if ((length == 1 && name[0] == '.') ||
	    (length == 2 && name[0] == '.' && name[1] == '.'))
		return 0;
	if (name[0] == ' ' || name[length - 1] == ' ' ||
	    name[length - 1] == '.')
		return 0;
	for (i = 0; i < length; i++) {
		u8 c = (u8)name[i];

		if (c < 0x20 || c > 0x7e)
			return 0;
		if (c == '"' || c == '*' || c == '/' || c == ':' ||
		    c == '<' || c == '>' || c == '?' || c == '\\' || c == '|')
			return 0;
	}
	return 1;
}

u8 fat32_short_checksum(const u8 short_name[11])
{
	u8 sum = 0;
	int i;

	for (i = 0; i < 11; i++)
		sum = (u8)(((sum & 1) ? 0x80 : 0) + (sum >> 1) + short_name[i]);
	return sum;
}

void fat32_lfn_begin(struct fat32_lfn_state *state)
{
	memset(state, 0, sizeof(*state));
}

int fat32_lfn_add(struct fat32_lfn_state *state, const u8 *entry,
		  u32 lba, u32 off)
{
	u8 raw = entry[0];
	u8 ordinal = raw & 0x3f;
	int is_last = (raw & 0x40) != 0;
	int k;

	if (is_last) {
		fat32_lfn_begin(state);
		if (ordinal < 1 || ordinal > FAT_LFN_MAX_ENTRIES)
			return 1;
		state->active = 1;
		state->max_ordinal = ordinal;
		state->expected = ordinal;
		state->checksum = entry[13];
	}
	if (!state->active || ordinal != state->expected || !ordinal)
		return 1;
	if (entry[13] != state->checksum)
		return 1;
	state->slots[ordinal - 1].lba = lba;
	state->slots[ordinal - 1].off = off;
	for (k = 0; k < FAT_LFN_CHARS_PER_ENTRY; k++) {
		u8 lo = entry[lfn_offsets[k]];
		u8 hi = entry[lfn_offsets[k] + 1];
		u16 value = (u16)lo | ((u16)hi << 8);

		if (!value)
			state->chunks[ordinal - 1][k] = 0;
		else if ((value & 0xff00) || lo > 0x7e || lo < 0x20)
			state->chunks[ordinal - 1][k] = 0xff;
		else
			state->chunks[ordinal - 1][k] = lo;
	}
	state->count++;
	state->expected = (u8)(ordinal - 1);
	return 1;
}

int fat32_lfn_resolve(const struct fat32_lfn_state *state,
		      const u8 short_name[11], char *name, size_t size)
{
	size_t out = 0;
	u32 ordinal;
	int k;
	int done = 0;

	if (!state->active || !state->count || state->expected ||
	    state->count != state->max_ordinal ||
	    state->checksum != fat32_short_checksum(short_name))
		return 0;
	for (ordinal = 0; ordinal < state->max_ordinal && !done; ordinal++) {
		for (k = 0; k < FAT_LFN_CHARS_PER_ENTRY; k++) {
			u8 c = state->chunks[ordinal][k];

			if (!c) {
				done = 1;
				break;
			}
			if (c == 0xff || out + 1 >= size)
				return 0;
			name[out++] = (char)c;
		}
	}
	if (!out)
		return 0;
	name[out] = '\0';
	return 1;
}

static int strict_short_name(const char *name, u8 out[11])
{
	const char *dot = NULL;
	size_t length = strlen(name);
	size_t i;
	size_t base_len;
	size_t ext_len;

	if (!length)
		return 0;
	for (i = 0; i < length; i++) {
		char c = name[i];

		if (c == '.') {
			if (dot)
				return 0;
			dot = name + i;
			continue;
		}
		if (!short_upper_char(c))
			return 0;
	}
	base_len = dot ? (size_t)(dot - name) : length;
	ext_len = dot ? length - base_len - 1 : 0;
	if (!base_len || base_len > 8 || (dot && (!ext_len || ext_len > 3)))
		return 0;
	memset(out, ' ', 11);
	memcpy(out, name, base_len);
	if (dot)
		memcpy(out + 8, dot + 1, ext_len);
	return 1;
}

static int short_alias_used(u32 dir_cluster, const u8 short_name[11])
{
	u32 cluster = dir_cluster;
	u32 lba;
	int i;

	while (cluster >= 2 && cluster < FAT_EOC) {
		for (i = 0; i < (int)fat32_info.sectors_per_cluster; i++) {
			u32 j;

			lba = fat32_cluster_to_lba(cluster) + (u32)i;
			if (fat32_read_sector(lba) < 0)
				return 1;
			for (j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE;
			     j++) {
				u8 *e = fat32_sector + j * DIR_ENTRY_SIZE;

				if (e[0] == 0)
					return 0;
				if (e[0] == 0xe5 ||
				    (e[11] & 0x3f) == FAT_ATTR_LFN ||
				    (e[11] & 0x08))
					continue;
				if (!memcmp(e, short_name, 11))
					return 1;
			}
		}
		cluster = fat32_fat_get(cluster);
	}
	return 0;
}

static int make_short_alias(u32 dir_cluster, const char *name,
			    u8 out[11], int *needs_lfn)
{
	char base[8];
	char ext[3];
	const char *last_dot = NULL;
	size_t length = strlen(name);
	size_t base_len;
	int base_chars = 0;
	int ext_chars = 0;
	u32 number;
	size_t i;

	if (strict_short_name(name, out)) {
		*needs_lfn = 0;
		return 0;
	}
	*needs_lfn = 1;

	for (i = 0; i < length; i++) {
		if (name[i] == '.')
			last_dot = name + i;
	}
	base_len = last_dot ? (size_t)(last_dot - name) : length;
	for (i = 0; i < base_len && base_chars < 8; i++) {
		char c = fold_ascii(name[i]);

		if (c == ' ' || c == '.')
			continue;
		if (!short_upper_char(c))
			c = '_';
		base[base_chars++] = c;
	}
	if (!base_chars)
		base[base_chars++] = '_';
	if (last_dot) {
		for (i = base_len + 1; i < length && ext_chars < 3; i++) {
			char c = fold_ascii(name[i]);

			if (c == ' ' || c == '.')
				continue;
			if (!short_upper_char(c))
				c = '_';
			ext[ext_chars++] = c;
		}
	}

	for (number = 1; number < 1000000; number++) {
		char suffix[8];
		int suffix_len = 0;
		u32 temp = number;
		int keep;
		char digits[8];
		int digit_count = 0;

		while (temp) {
			digits[digit_count++] = (char)('0' + temp % 10);
			temp /= 10;
		}
		suffix[suffix_len++] = '~';
		while (digit_count)
			suffix[suffix_len++] = digits[--digit_count];
		keep = 8 - suffix_len;
		if (keep < 1)
			continue;

		memset(out, ' ', 11);
		{
			int copy = base_chars < keep ? base_chars : keep;

			memcpy(out, base, (size_t)copy);
			memcpy(out + copy, suffix, (size_t)suffix_len);
		}
		if (ext_chars)
			memcpy(out + 8, ext, (size_t)ext_chars);
		if (!short_alias_used(dir_cluster, out))
			return 0;
	}
	return -ENOSPC;
}

static void fill_lfn_entry(u8 *entry, u8 ordinal, u8 checksum,
			   const char *name, int chunk_index)
{
	size_t length = strlen(name);
	int k;

	memset(entry, 0, DIR_ENTRY_SIZE);
	entry[0] = ordinal;
	entry[11] = FAT_ATTR_LFN;
	entry[12] = 0;
	entry[13] = checksum;
	for (k = 0; k < FAT_LFN_CHARS_PER_ENTRY; k++) {
		int index = chunk_index * FAT_LFN_CHARS_PER_ENTRY + k;
		u16 value = 0;

		if (index < (int)length)
			value = (u8)name[index];
		put16(entry + lfn_offsets[k], value);
	}
}

static int zero_cluster(u32 cluster)
{
	u32 s;

	for (s = 0; s < fat32_info.sectors_per_cluster; s++) {
		memset(fat32_sector, 0, BLOCK_SECTOR_SIZE);
		if (fat32_write_sector(fat32_cluster_to_lba(cluster) + s) < 0)
			return -EIO;
	}
	return 0;
}

static int write_slot(u32 lba, u32 off, const u8 entry[DIR_ENTRY_SIZE])
{
	if (fat32_read_sector(lba) < 0)
		return -EIO;
	memcpy(fat32_sector + off * DIR_ENTRY_SIZE, entry, DIR_ENTRY_SIZE);
	if (fat32_write_sector(lba) < 0)
		return -EIO;
	return 0;
}

static int clear_slot(u32 lba, u32 off)
{
	u8 zero[DIR_ENTRY_SIZE];

	memset(zero, 0, sizeof(zero));
	return write_slot(lba, off, zero);
}

static int find_free_run(u32 dir_cluster, int need,
			 struct fat32_dir_slot *slots, int *used_end_out)
{
	u32 cluster = dir_cluster;
	int run = 0;
	int in_end = 0;
	int used_end = 0;

	while (cluster >= 2 && cluster < FAT_EOC) {
		u32 s;

		for (s = 0; s < fat32_info.sectors_per_cluster; s++) {
			u32 lba = fat32_cluster_to_lba(cluster) + s;
			u32 j;

			if (fat32_read_sector(lba) < 0)
				return -EIO;
			for (j = 0; j < BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE;
			     j++) {
				u8 *e = fat32_sector + j * DIR_ENTRY_SIZE;

				if (!in_end && e[0] == 0)
					in_end = 1;
				if (in_end || e[0] == 0xe5) {
					used_end = in_end;
					slots[run].lba = lba;
					slots[run].off = j;
					run++;
					if (run == need) {
						*used_end_out = used_end;
						return 0;
					}
				} else {
					run = 0;
					used_end = 0;
				}
			}
		}
		{
			u32 next = fat32_fat_get(cluster);
			u32 fresh;

			if (next >= 2 && next < FAT_EOC) {
				cluster = next;
				continue;
			}
			fresh = fat32_alloc_cluster();
			if (!fresh)
				return -ENOSPC;
			if (zero_cluster(fresh) < 0)
				return -EIO;
			if (fat32_fat_set(cluster, fresh) < 0)
				return -EIO;
			cluster = fresh;
		}
	}
	return -ENOSPC;
}

static int zero_next_slot(u32 dir_cluster, const struct fat32_dir_slot *last)
{
	u32 cluster = dir_cluster;

	while (cluster >= 2 && cluster < FAT_EOC) {
		u32 s;

		for (s = 0; s < fat32_info.sectors_per_cluster; s++) {
			u32 lba = fat32_cluster_to_lba(cluster) + s;

			if (lba != last->lba)
				continue;
			if (last->off + 1 <
			    BLOCK_SECTOR_SIZE / DIR_ENTRY_SIZE)
				return clear_slot(lba, last->off + 1);
			if (s + 1 < fat32_info.sectors_per_cluster)
				return clear_slot(lba + 1, 0);
			{
				u32 next = fat32_fat_get(cluster);

				if (next >= 2 && next < FAT_EOC)
					return clear_slot(
						fat32_cluster_to_lba(next), 0);
			}
			return 0;
		}
		cluster = fat32_fat_get(cluster);
	}
	return 0;
}

int fat32_write_dir_entries(u32 dir_cluster, const char *name, u8 attr,
			    u32 first_cluster, u32 size)
{
	struct fat32_dir_slot slots[FAT_LFN_MAX_ENTRIES + 1];
	u8 short_name[11];
	u8 checksum;
	int needs_lfn = 0;
	int lfn_entries;
	int total;
	int used_end = 0;
	int ret;
	int i;

	if (dir_cluster < 2 || !fat32_lfn_valid_name(name))
		return -EINVAL;
	ret = make_short_alias(dir_cluster, name, short_name, &needs_lfn);
	if (ret < 0)
		return ret;
	lfn_entries = needs_lfn ?
		      (int)((strlen(name) + FAT_LFN_CHARS_PER_ENTRY - 1) /
			    FAT_LFN_CHARS_PER_ENTRY) : 0;
	total = lfn_entries + 1;
	ret = find_free_run(dir_cluster, total, slots, &used_end);
	if (ret < 0)
		return ret;

	checksum = fat32_short_checksum(short_name);
	for (i = 0; i < lfn_entries; i++) {
		u8 entry[DIR_ENTRY_SIZE];
		u8 ordinal = (u8)(lfn_entries - i);

		if (i == 0)
			ordinal |= 0x40;
		fill_lfn_entry(entry, ordinal, checksum, name,
			       lfn_entries - i - 1);
		ret = write_slot(slots[i].lba, slots[i].off, entry);
		if (ret < 0)
			return ret;
	}
	{
		u8 entry[DIR_ENTRY_SIZE];
		struct fat32_dir_slot *slot = &slots[lfn_entries];

		memset(entry, 0, sizeof(entry));
		memcpy(entry, short_name, 11);
		entry[11] = attr;
		fat32_set_dir_entry_cluster(entry, first_cluster);
		*(u32 *)(entry + 28) = size;
		ret = write_slot(slot->lba, slot->off, entry);
		if (ret < 0)
			return ret;
		if (used_end)
			ret = zero_next_slot(dir_cluster, slot);
	}
	return ret;
}