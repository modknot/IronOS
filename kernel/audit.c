/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Fixed-size audit ring.  Entries are sequence numbered and overwritten
 * oldest-first; readers format a bounded snapshot without blocking writers.
 */

#include <kernel/audit.h>
#include <kernel/spinlock.h>
#include <kernel/string.h>
#include <kernel/types.h>

struct audit_entry {
	u32 seq;
	u32 uid;
	u32 pid;
	u32 result;
	u8 type;
	u8 used;
	char detail[AUDIT_DETAIL_MAX];
};

static struct audit_entry events[AUDIT_EVENTS_MAX];
static u32 next_seq = 1;
static u32 head;
static u32 count;
static spinlock_t audit_lock = SPINLOCK_INIT;

void audit_log(u8 type, u32 uid, u32 pid, int result, const char *detail)
{
	struct audit_entry *entry;

	spin_lock(&audit_lock);
	entry = &events[head];
	entry->seq = next_seq++;
	entry->uid = uid;
	entry->pid = pid;
	entry->result = (u32)result;
	entry->type = type;
	entry->used = 1;
	if (detail) {
		strncpy(entry->detail, detail, AUDIT_DETAIL_MAX - 1);
		entry->detail[AUDIT_DETAIL_MAX - 1] = '\0';
	} else {
		entry->detail[0] = '\0';
	}
	head = (head + 1) % AUDIT_EVENTS_MAX;
	if (count < AUDIT_EVENTS_MAX)
		count++;
	spin_unlock(&audit_lock);
}

void audit_clear(void)
{
	spin_lock(&audit_lock);
	memset(events, 0, sizeof(events));
	head = 0;
	count = 0;
	spin_unlock(&audit_lock);
}

u32 audit_event_count(void)
{
	return count;
}

static size_t put_str(char *out, size_t outlen, size_t pos, const char *s)
{
	while (*s && pos + 1 < outlen)
		out[pos++] = *s++;
	out[pos] = '\0';
	return pos;
}

static size_t put_dec(char *out, size_t outlen, size_t pos, u32 value)
{
	char tmp[12];
	int n = 0;

	if (!value)
		tmp[n++] = '0';
	while (value && n < (int)sizeof(tmp)) {
		tmp[n++] = (char)('0' + value % 10);
		value /= 10;
	}
	while (n > 0 && pos + 1 < outlen)
		out[pos++] = tmp[--n];
	out[pos] = '\0';
	return pos;
}

static const char *audit_type_name(u8 type)
{
	switch (type) {
	case AUDIT_AUTH:
		return "auth";
	case AUDIT_PERM:
		return "perm";
	case AUDIT_POWER:
		return "power";
	case AUDIT_NET:
		return "net";
	default:
		return "event";
	}
}

int audit_format(char *out, size_t outlen)
{
	u32 i;
	u32 items;
	size_t pos = 0;
	u32 start;

	if (!out || !outlen)
		return 0;
	out[0] = '\0';
	spin_lock(&audit_lock);
	items = count;
	start = (head + AUDIT_EVENTS_MAX - items) % AUDIT_EVENTS_MAX;
	for (i = 0; i < items; i++) {
		struct audit_entry *entry = &events[(start + i) % AUDIT_EVENTS_MAX];

		if (!entry->used)
			continue;
		pos = put_str(out, outlen, pos, "audit #");
		pos = put_dec(out, outlen, pos, entry->seq);
		pos = put_str(out, outlen, pos, " type=");
		pos = put_str(out, outlen, pos, audit_type_name(entry->type));
		pos = put_str(out, outlen, pos, " uid=");
		pos = put_dec(out, outlen, pos, entry->uid);
		pos = put_str(out, outlen, pos, " pid=");
		pos = put_dec(out, outlen, pos, entry->pid);
		pos = put_str(out, outlen, pos, " result=");
		pos = put_dec(out, outlen, pos, entry->result);
		if (entry->detail[0]) {
			pos = put_str(out, outlen, pos, " ");
			pos = put_str(out, outlen, pos, entry->detail);
		}
		pos = put_str(out, outlen, pos, "\n");
	}
	spin_unlock(&audit_lock);
	return (int)pos;
}
