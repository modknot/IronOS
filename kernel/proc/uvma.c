/* SPDX-License-Identifier: GPL-2.0 */
#include <kernel/errno.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/string.h>

struct user_vma {
	u64 start;
	u64 end;
	u32 flags;
};

struct user_vma_table {
	struct user_vma *items;
	u32 count;
	u32 cap;
};

#define USER_VMA_MAX 65536

static int vma_reserve(struct user_vma_table *table, u32 need)
{
	struct user_vma *items;
	u32 cap;

	if (need <= table->cap)
		return 0;
	cap = table->cap ? table->cap : 16;
	while (cap < need) {
		if (cap > USER_VMA_MAX / 2)
			return -ENOMEM;
		cap *= 2;
	}
	if (cap > USER_VMA_MAX)
		return -ENOMEM;
	items = krealloc(table->items, sizeof(*items) * cap);
	if (!items)
		return -ENOMEM;
	table->items = items;
	table->cap = cap;
	return 0;
}

static void vma_insert_at(struct user_vma_table *table, u32 index, u64 start,
			  u64 end, u32 flags)
{
	struct user_vma *items = table->items;

	if (index < table->count)
		memmove(&items[index + 1], &items[index],
			(table->count - index) * sizeof(*items));
	items[index].start = start;
	items[index].end = end;
	items[index].flags = flags;
	table->count++;
}

struct user_vma_table *user_vma_create(void)
{
	return kzalloc(sizeof(struct user_vma_table));
}

void user_vma_destroy(struct user_vma_table *table)
{
	if (!table)
		return;
	kfree(table->items);
	kfree(table);
}

u64 user_vma_alloc(struct user_vma_table *table, u64 base, u64 limit,
		   u64 length, u32 flags)
{
	u64 size;
	u64 candidate = base;
	u32 i;

	if (!table || !length || base >= limit)
		return 0;
	size = (length + PAGE_SIZE - 1) & PAGE_MASK;
	if (size < length)
		return 0;
	for (i = 0; i < table->count; i++) {
		struct user_vma *vma = &table->items[i];

		if (candidate + size < candidate)
			return 0;
		if (candidate + size <= vma->start)
			break;
		if (candidate < vma->end)
			candidate = vma->end;
	}
	if (candidate + size < candidate || candidate + size > limit)
		return 0;
	if (vma_reserve(table, table->count + 1) < 0)
		return 0;
	for (i = 0; i < table->count; i++) {
		if (table->items[i].start > candidate)
			break;
	}
	vma_insert_at(table, i, candidate, candidate + size, flags);
	return candidate;
}

int user_vma_place(struct user_vma_table *table, u64 start, u64 end,
		   u32 flags)
{
	u32 i;

	if (!table || start >= end || (start & (PAGE_SIZE - 1)) ||
	    (end & (PAGE_SIZE - 1)))
		return -EINVAL;
	user_vma_remove(table, start, end);
	if (vma_reserve(table, table->count + 1) < 0)
		return -ENOMEM;
	for (i = 0; i < table->count; i++) {
		if (table->items[i].start > start)
			break;
	}
	vma_insert_at(table, i, start, end, flags);
	return 0;
}

int user_vma_lookup(struct user_vma_table *table, u64 page, u32 *flags)
{
	u32 i;

	if (!table)
		return 0;
	for (i = 0; i < table->count; i++) {
		struct user_vma *vma = &table->items[i];

		if (page >= vma->start && page < vma->end) {
			if (flags)
				*flags = vma->flags;
			return 1;
		}
		if (page < vma->start)
			break;
	}
	return 0;
}

u32 user_vma_count(struct user_vma_table *table)
{
	return table ? table->count : 0;
}

int user_vma_get(struct user_vma_table *table, u32 index, u64 *start, u64 *end,
		 u32 *flags)
{
	if (!table || index >= table->count)
		return -EINVAL;
	if (start)
		*start = table->items[index].start;
	if (end)
		*end = table->items[index].end;
	if (flags)
		*flags = table->items[index].flags;
	return 0;
}

void user_vma_remove(struct user_vma_table *table, u64 start, u64 end)
{
	u32 i;

	if (!table || start >= end)
		return;
	for (i = 0; i < table->count;) {
		struct user_vma *vma = &table->items[i];
		u64 old_end;
		u32 old_flags;

		if (vma->end <= start || vma->start >= end) {
			i++;
			continue;
		}
		if (vma->start < start) {
			old_end = vma->end;
			old_flags = vma->flags;
			vma->end = start;
			if (old_end > end) {
				if (vma_reserve(table, table->count + 1) < 0)
					return;
				vma_insert_at(table, i + 1, end, old_end,
					      old_flags);
				return;
			}
			i++;
			continue;
		}
		if (vma->end > end) {
			vma->start = end;
			i++;
			continue;
		}
		memmove(&table->items[i], &table->items[i + 1],
			(table->count - i - 1) * sizeof(*table->items));
		table->count--;
	}
}

int user_vma_covered(struct user_vma_table *table, u64 start, u64 end)
{
	u64 cursor;

	if (!table || start >= end)
		return 0;
	cursor = start;
	while (cursor < end) {
		u32 i;
		int found = 0;

		for (i = 0; i < table->count; i++) {
			if (table->items[i].start <= cursor &&
			    table->items[i].end > cursor) {
				found = 1;
				cursor = table->items[i].end < end ?
					 table->items[i].end : end;
				break;
			}
		}
		if (!found)
			return 0;
	}
	return 1;
}

int user_vma_protect(struct user_vma_table *table, u64 start, u64 end,
		     u32 flags)
{
	u64 cursor;

	if (!table || start >= end || (start & (PAGE_SIZE - 1)) ||
	    (end & (PAGE_SIZE - 1)))
		return -EINVAL;
	cursor = start;
	while (cursor < end) {
		u32 i;
		int found = 0;

		for (i = 0; i < table->count; i++) {
			if (table->items[i].start <= cursor &&
			    table->items[i].end > cursor) {
				found = 1;
				cursor = table->items[i].end < end ?
					 table->items[i].end : end;
				break;
			}
		}
		if (!found)
			return -ENOMEM;
	}
	cursor = start;
	while (cursor < end) {
		struct user_vma *vma;
		u64 piece_end;
		u32 i;
		int found = 0;

		if (vma_reserve(table, table->count + 2) < 0)
			return -ENOMEM;
		for (i = 0; i < table->count; i++) {
			if (table->items[i].start <= cursor &&
			    table->items[i].end > cursor) {
				found = 1;
				break;
			}
		}
		if (!found)
			return -ENOMEM;
		vma = &table->items[i];
		if (vma->start < cursor) {
			u64 old_end = vma->end;
			u32 old_flags = vma->flags;

			vma->end = cursor;
			vma_insert_at(table, i + 1, cursor, old_end,
				      old_flags);
			i++;
			vma = &table->items[i];
		}
		piece_end = vma->end < end ? vma->end : end;
		if (vma->end > piece_end) {
			u64 old_end = vma->end;
			u32 old_flags = vma->flags;

			vma->end = piece_end;
			vma_insert_at(table, i + 1, piece_end, old_end,
				      old_flags);
		}
		table->items[i].flags = flags;
		cursor = piece_end;
	}
	return 0;
}