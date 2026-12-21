/* SPDX-License-Identifier: GPL-2.0 */
#include "exfat-priv.h"

struct exfat_info exfat_info;
int exfat_mounted;
u8 exfat_io_sector[BLOCK_SECTOR_SIZE];

static u8 *bitmap_buf;
static u32 bitmap_bytes;
static u32 bitmap_first_cluster;
static u64 bitmap_length;
static u16 *upcase_table;
static u32 upcase_count;
static u32 alloc_hint = 2;

int exfat_ready(void)
{
	return exfat_mounted;
}

const struct exfat_info *exfat_get_info(void)
{
	return &exfat_info;
}

u32 exfat_cluster_size(void)
{
	return 1u << (exfat_info.sector_shift + exfat_info.spc_shift);
}

int exfat_read_sector(u64 lba, u8 *buf)
{
	return block_read(exfat_info.part_lba + lba, 1, buf) < 0 ? -EIO : 0;
}

int exfat_write_sector(u64 lba, const u8 *buf)
{
	return block_write(exfat_info.part_lba + lba, 1, buf) < 0 ? -EIO : 0;
}

u64 exfat_cluster_lba(u32 cluster)
{
	u64 spc = 1u << exfat_info.spc_shift;

	return exfat_info.heap_offset + (u64)(cluster - 2) * spc;
}

int exfat_fat_get(u32 cluster, u32 *next)
{
	u64 byte = (u64)cluster * 4;
	u64 lba = exfat_info.fat_offset + (byte >> exfat_info.sector_shift);
	u32 off = (u32)(byte & ((1u << exfat_info.sector_shift) - 1));

	if (exfat_read_sector(lba, exfat_io_sector) < 0)
		return -EIO;
	memcpy(next, exfat_io_sector + off, 4);
	return 0;
}

int exfat_fat_set(u32 cluster, u32 value)
{
	u64 byte = (u64)cluster * 4;
	u64 rel = byte >> exfat_info.sector_shift;
	u32 off = (u32)(byte & ((1u << exfat_info.sector_shift) - 1));
	u32 i;

	for (i = 0; i < exfat_info.num_fats; i++) {
		u64 lba = exfat_info.fat_offset +
			  i * exfat_info.fat_length + rel;

		if (exfat_read_sector(lba, exfat_io_sector) < 0)
			return -EIO;
		memcpy(exfat_io_sector + off, &value, 4);
		if (exfat_write_sector(lba, exfat_io_sector) < 0)
			return -EIO;
	}
	return 0;
}

int exfat_get_cluster(u32 first, int contiguous, u32 index, u32 *out)
{
	u32 c = first;
	u32 i;

	if (!first || first < 2 ||
	    first >= exfat_info.cluster_count + 2)
		return -EINVAL;
	if (contiguous) {
		c = first + index;
		if (c >= exfat_info.cluster_count + 2)
			return -ENOENT;
		*out = c;
		return 0;
	}
	for (i = 0; i < index; i++) {
		u32 next;

		if (exfat_fat_get(c, &next) < 0)
			return -EIO;
		if (next >= EXFAT_EOC || next < 2 ||
		    next >= exfat_info.cluster_count + 2)
			return -ENOENT;
		c = next;
	}
	*out = c;
	return 0;
}

int exfat_dir_read_raw(u32 dir_cluster, int dir_flags, u32 slot, u8 out[32])
{
	u32 cs = exfat_cluster_size();
	u64 off = (u64)slot * 32;
	u32 index = (u32)(off / cs);
	u32 in = (u32)(off % cs);
	u32 cluster;
	u64 lba;
	u32 sec_shift = exfat_info.sector_shift;
	u32 sec_size = 1u << sec_shift;

	if (exfat_get_cluster(dir_cluster, dir_flags & 2, index, &cluster) < 0)
		return -ENOENT;
	lba = exfat_cluster_lba(cluster) + (in >> sec_shift);
	if (exfat_read_sector(lba, exfat_io_sector) < 0)
		return -EIO;
	memcpy(out, exfat_io_sector + (in & (sec_size - 1)), 32);
	return 0;
}

int exfat_dir_write_raw(u32 dir_cluster, int dir_flags, u32 slot,
			const u8 in[32])
{
	u32 cs = exfat_cluster_size();
	u64 off = (u64)slot * 32;
	u32 index = (u32)(off / cs);
	u32 inoff = (u32)(off % cs);
	u32 cluster;
	u64 lba;
	u32 sec_size = 1u << exfat_info.sector_shift;

	if (exfat_get_cluster(dir_cluster, dir_flags & 2, index, &cluster) < 0)
		return -ENOENT;
	lba = exfat_cluster_lba(cluster) + (inoff >> exfat_info.sector_shift);
	if (exfat_read_sector(lba, exfat_io_sector) < 0)
		return -EIO;
	memcpy(exfat_io_sector + (inoff & (sec_size - 1)), in, 32);
	return exfat_write_sector(lba, exfat_io_sector);
}

int exfat_dir_slot_count(u32 dir_cluster, int dir_flags, u32 *slots)
{
	u32 cs = exfat_cluster_size();
	u32 count = 1;
	u32 cur = dir_cluster;
	u32 next;

	if (dir_flags & 2) {
		*slots = 0;
		return 0;
	}
	for (;;) {
		if (exfat_fat_get(cur, &next) < 0)
			return -EIO;
		if (next >= EXFAT_EOC)
			break;
		if (next < 2 || next >= exfat_info.cluster_count + 2)
			return -EIO;
		cur = next;
		count++;
		if (count > exfat_info.cluster_count)
			return -EIO;
	}
	*slots = count * (cs / 32);
	return 0;
}

u16 exfat_upcase_char(u16 c)
{
	if (!upcase_table || upcase_count == 0)
		return (c >= 'a' && c <= 'z') ? (u16)(c - 32) : c;
	if (c < upcase_count)
		return upcase_table[c];
	return c;
}

u16 exfat_hash_name(const u16 *name, u16 len)
{
	u16 hash = 0;
	u16 i;

	for (i = 0; i < len; i++) {
		u16 c = exfat_upcase_char(name[i]);

		hash = (u16)(((hash << 15) | (hash >> 1)) + c);
	}
	return hash;
}

int exfat_name_eq_utf8(const u16 *u16name, u16 len, const char *utf8)
{
	u16 tmp[256];
	u16 n;
	u16 i;

	if (exfat_encode_name(utf8, tmp, &n) < 0 || n != len)
		return 0;
	for (i = 0; i < len; i++) {
		if (exfat_upcase_char(u16name[i]) != exfat_upcase_char(tmp[i]))
			return 0;
	}
	return 1;
}

u32 exfat_timestamp(u16 *time_out, u8 *tz_out)
{
	struct rtc_time t;
	u16 date;
	u16 time;

	if (time_out)
		*time_out = 0;
	if (tz_out)
		*tz_out = 0;
	if (rtc_read(&t) < 0) {
		date = (u16)(((2026 - 1980) << 9) | (1 << 5) | 1);
		time = 0;
	} else {
		u16 year = t.year < 1980 ? 1980 : t.year;
		u8 sec = (u8)(t.sec / 2);

		date = (u16)(((year - 1980) << 9) |
			     ((u16)t.month << 5) | t.day);
		time = (u16)(((u16)t.hour << 11) |
			     ((u16)t.min << 5) | sec);
	}
	if (time_out)
		*time_out = time;
	return date;
}

static int bitmap_write_bit(u32 cluster, int set)
{
	u32 bit = cluster - 2;
	u32 byte = bit / 8;
	u32 mask = 1u << (bit % 8);
	u32 count = (exfat_info.cluster_count + 7) / 8;
	u32 cs = exfat_cluster_size();
	u32 index;
	u32 in;
	u32 bc;
	u64 lba;
	u32 sec_size = 1u << exfat_info.sector_shift;

	if (byte >= count || !bitmap_first_cluster)
		return -EINVAL;
	index = byte / cs;
	in = byte % cs;
	if (exfat_get_cluster(bitmap_first_cluster, 0, index, &bc) < 0)
		return -EIO;
	lba = exfat_cluster_lba(bc) + (in >> exfat_info.sector_shift);
	if (exfat_read_sector(lba, exfat_io_sector) < 0)
		return -EIO;
	if (set)
		exfat_io_sector[in & (sec_size - 1)] |= (u8)mask;
	else
		exfat_io_sector[in & (sec_size - 1)] &= (u8)~mask;
	if (exfat_write_sector(lba, exfat_io_sector) < 0)
		return -EIO;
	if (bitmap_buf && byte < bitmap_bytes) {
		if (set)
			bitmap_buf[byte] |= (u8)mask;
		else
			bitmap_buf[byte] &= (u8)~mask;
	}
	return 0;
}

u32 exfat_alloc_cluster(void)
{
	u32 total = exfat_info.cluster_count;
	u32 start = alloc_hint;
	u32 i;

	if (total < 1 || !bitmap_buf)
		return 0;
	if (start < 2 || start >= total + 2)
		start = 2;
	for (i = 0; i < total; i++) {
		u32 c = start + i;
		u32 bit;
		u32 byte;

		if (c >= total + 2)
			c -= total;
		bit = c - 2;
		byte = bit / 8;
		if (bitmap_buf[byte] & (1u << (bit % 8)))
			continue;
		if (bitmap_write_bit(c, 1) < 0)
			return 0;
		if (exfat_fat_set(c, EXFAT_EOC) < 0) {
			(void)bitmap_write_bit(c, 0);
			return 0;
		}
		alloc_hint = c + 1 < total + 2 ? c + 1 : 2;
		return c;
	}
	return 0;
}

int exfat_zero_cluster(u32 cluster)
{
	u8 zero[BLOCK_SECTOR_SIZE];
	u64 lba = exfat_cluster_lba(cluster);
	u32 sectors = 1u << exfat_info.spc_shift;
	u32 i;

	memset(zero, 0, sizeof(zero));
	for (i = 0; i < sectors; i++) {
		if (exfat_write_sector(lba + i, zero) < 0)
			return -EIO;
	}
	return 0;
}

static void free_cluster(u32 c)
{
	(void)exfat_fat_set(c, 0);
	(void)bitmap_write_bit(c, 0);
	if (c < alloc_hint)
		alloc_hint = c;
}

void exfat_free_chain(u32 first, int contiguous, u64 size)
{
	u32 cs = exfat_cluster_size();
	u32 count;
	u32 i;

	if (!first || first < 2)
		return;
	if (contiguous) {
		count = (u32)((size + cs - 1) / cs);
		if (!count)
			count = 1;
		for (i = 0; i < count; i++) {
			u32 c = first + i;

			if (c < exfat_info.cluster_count + 2)
				free_cluster(c);
		}
		return;
	}
	while (first >= 2 && first < exfat_info.cluster_count + 2) {
		u32 next;

		if (exfat_fat_get(first, &next) < 0)
			break;
		free_cluster(first);
		if (next >= EXFAT_EOC || next == first)
			break;
		first = next;
	}
}

int exfat_chain_append(u32 first, int *contiguous, u32 *new_cluster)
{
	u32 cur = first;
	u32 next;
	u32 c;

	if (*contiguous)
		return -EINVAL;
	if (!first)
		return -EINVAL;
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
		free_cluster(c);
		return -EIO;
	}
	*new_cluster = c;
	return exfat_zero_cluster(c);
}

int exfat_read_chain(u32 first, int contiguous, u64 offset, void *buf,
		     u32 len)
{
	u32 cs = exfat_cluster_size();
	u8 *out = buf;
	u32 sec_size = 1u << exfat_info.sector_shift;

	while (len) {
		u32 index = (u32)(offset / cs);
		u32 in = (u32)(offset % cs);
		u32 cluster;
		u32 chunk = cs - in;
		u64 lba;
		u32 sec_off;
		u32 sec_len;

		if (chunk > len)
			chunk = len;
		if (exfat_get_cluster(first, contiguous, index, &cluster) < 0)
			return -EIO;
		lba = exfat_cluster_lba(cluster) + (in >> exfat_info.sector_shift);
		sec_off = in & (sec_size - 1);
		while (chunk) {
			u32 take = sec_size - sec_off;

			if (take > chunk)
				take = chunk;
			if (exfat_read_sector(lba, exfat_io_sector) < 0)
				return -EIO;
			memcpy(out, exfat_io_sector + sec_off, take);
			out += take;
			offset += take;
			len -= take;
			chunk -= take;
			lba++;
			sec_off = 0;
		}
	}
	return 0;
}

int exfat_write_chain(u32 first, u64 offset, const void *buf, u32 len)
{
	u32 cs = exfat_cluster_size();
	const u8 *in = buf;
	u32 sec_size = 1u << exfat_info.sector_shift;

	while (len) {
		u32 index = (u32)(offset / cs);
		u32 inoff = (u32)(offset % cs);
		u32 cluster;
		u32 chunk = cs - inoff;
		u64 lba;
		u32 sec_off;
		u32 i;

		if (chunk > len)
			chunk = len;
		if (exfat_get_cluster(first, 0, index, &cluster) < 0)
			return -EIO;
		lba = exfat_cluster_lba(cluster) + (inoff >> exfat_info.sector_shift);
		sec_off = inoff & (sec_size - 1);
		/* FAT-chained data is always accessed through FAT entries. */
		(void)i;
		while (chunk) {
			u32 take = sec_size - sec_off;

			if (take > chunk)
				take = chunk;
			if (exfat_read_sector(lba, exfat_io_sector) < 0)
				return -EIO;
			memcpy(exfat_io_sector + sec_off, in, take);
			if (exfat_write_sector(lba, exfat_io_sector) < 0)
				return -EIO;
			in += take;
			offset += take;
			len -= take;
			chunk -= take;
			lba++;
			sec_off = 0;
		}
	}
	return 0;
}

void exfat_vfs_init(void);

static int load_chain_data(u32 first, u64 length, u8 *buf)
{
	u32 cs = exfat_cluster_size();
	u64 off = 0;
	u32 cur = first;
	u32 next;

	while (off < length) {
		u32 take = cs;
		u32 i;
		u64 lba;

		if (take > length - off)
			take = (u32)(length - off);
		lba = exfat_cluster_lba(cur);
		for (i = 0; i < take; i += (1u << exfat_info.sector_shift)) {
			u32 chunk = (1u << exfat_info.sector_shift);

			if (chunk > take - i)
				chunk = take - i;
			if (exfat_read_sector(lba + (i >> exfat_info.sector_shift),
					      exfat_io_sector) < 0)
				return -EIO;
			memcpy(buf + off + i, exfat_io_sector, chunk);
		}
		off += take;
		if (exfat_fat_get(cur, &next) < 0)
			return -EIO;
		if (next >= EXFAT_EOC || next < 2)
			break;
		cur = next;
	}
	return off == length ? 0 : -EIO;
}

int exfat_mount(void)
{
	u8 boot[BLOCK_SECTOR_SIZE];
	u8 entry[32];
	u32 slots;
	u32 i;
	u64 part_lba = 0;
	int found = 0;
	u32 bitmap_cluster = 0;
	u64 bitmap_len = 0;
	u32 upcase_cluster = 0;
	u64 upcase_len = 0;
	u32 sectors;

	if (!block_ready())
		return -ENODEV;
	for (i = 0; i < (u32)part_count(); i++) {
		const struct partition_info *p = part_get((int)i);

		if (p && p->fs == PART_FS_EXFAT) {
			part_lba = p->start_lba;
			found = 1;
			break;
		}
	}
	if (!found)
		return -ENOENT;
	if (block_read(part_lba, 1, boot) < 0)
		return -EIO;
	if (memcmp(boot + 3, "EXFAT   ", 8) || boot[510] != 0x55 ||
	    boot[511] != 0xaa)
		return -EINVAL;
	memset(&exfat_info, 0, sizeof(exfat_info));
	exfat_info.part_lba = part_lba;
	exfat_info.sector_shift = boot[108];
	exfat_info.spc_shift = boot[109];
	exfat_info.num_fats = boot[110];
	exfat_info.volume_sectors = *(u64 *)(boot + 72);
	exfat_info.fat_offset = *(u32 *)(boot + 80);
	exfat_info.fat_length = *(u32 *)(boot + 84);
	exfat_info.heap_offset = *(u32 *)(boot + 88);
	exfat_info.cluster_count = *(u32 *)(boot + 92);
	exfat_info.root_cluster = *(u32 *)(boot + 96);
	if (exfat_info.sector_shift != 9 || exfat_info.spc_shift > 7 ||
	    !exfat_info.num_fats || !exfat_info.cluster_count ||
	    exfat_info.root_cluster < 2 ||
	    exfat_info.root_cluster >= exfat_info.cluster_count + 2) {
		printk("exfat: unsupported boot parameters (shift %u/%u)\n",
		       exfat_info.sector_shift, exfat_info.spc_shift);
		return -EINVAL;
	}
	sectors = 1u << exfat_info.spc_shift;
	if (exfat_info.root_cluster < 2)
		return -EINVAL;

	exfat_mounted = 1;
	if (exfat_dir_slot_count(exfat_info.root_cluster, 0, &slots) < 0) {
		exfat_mounted = 0;
		return -EIO;
	}
	for (i = 0; i < slots; i++) {
		u8 type;

		if (exfat_dir_read_raw(exfat_info.root_cluster, 0, i,
				       entry) < 0)
			break;
		type = entry[0];
		if (type == EXFAT_ENTRY_END)
			break;
		if (type == EXFAT_ENTRY_BITMAP && (entry[1] & 1)) {
			bitmap_cluster = *(u32 *)(entry + 20);
			bitmap_len = *(u64 *)(entry + 24);
		} else if (type == EXFAT_ENTRY_UPCASE) {
			upcase_cluster = *(u32 *)(entry + 20);
			upcase_len = *(u64 *)(entry + 24);
		}
	}
	if (!bitmap_cluster || bitmap_len < (exfat_info.cluster_count + 7) / 8 ||
	    bitmap_len > 16ULL * 1024 * 1024) {
		exfat_mounted = 0;
		printk("exfat: allocation bitmap missing\n");
		return -EINVAL;
	}
	bitmap_bytes = (u32)bitmap_len;
	bitmap_first_cluster = bitmap_cluster;
	bitmap_length = bitmap_len;
	if (bitmap_buf)
		kfree(bitmap_buf);
	bitmap_buf = kzalloc(bitmap_bytes);
	if (!bitmap_buf || load_chain_data(bitmap_cluster, bitmap_len,
					   bitmap_buf) < 0) {
		exfat_mounted = 0;
		printk("exfat: cannot load allocation bitmap\n");
		return -EIO;
	}
	if (upcase_cluster && upcase_len >= 2 && upcase_len <= 262144) {
		if (upcase_table)
			kfree(upcase_table);
		upcase_table = kzalloc((u32)upcase_len);
		if (!upcase_table ||
		    load_chain_data(upcase_cluster, upcase_len,
				    (u8 *)upcase_table) < 0) {
			if (upcase_table)
				kfree(upcase_table);
			upcase_table = NULL;
			upcase_count = 0;
		} else {
			upcase_count = (u32)(upcase_len / 2);
		}
	}
	alloc_hint = 2;
	printk("exfat: volume %llu MiB, cluster %u sectors, root %u, bitmap %llu bytes\n",
	       (unsigned long long)(exfat_info.volume_sectors >> 11),
	       sectors, exfat_info.root_cluster,
	       (unsigned long long)bitmap_length);
	(void)bitmap_cluster;
	exfat_vfs_init();
	return 0;
}

u32 exfat_free_clusters(void)
{
	u32 used = 0;
	u32 i;

	if (!bitmap_buf)
		return 0;
	for (i = 0; i < exfat_info.cluster_count; i++) {
		if (bitmap_buf[i / 8] & (1u << (i % 8)))
			used++;
	}
	return exfat_info.cluster_count - used;
}
