/* SPDX-License-Identifier: GPL-2.0 */
/* Ring-3 compatibility layer: old kernel service APIs reimplemented on the
 * IronOS user syscall ABI so shell, desktop and libraries stay portable. */
#include <stdarg.h>
#include <ironos/syscall.h>
#include <kernel/auth.h>
#include <kernel/block.h>
#include <kernel/boottime.h>
#include <kernel/console.h>
#include <kernel/errno.h>
#include <kernel/ext2.h>
#include <kernel/fat32.h>
#include <kernel/fs.h>
#include <kernel/gui.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/printk.h>
#include <kernel/proc.h>
#include <kernel/rtc.h>
#include <kernel/sched.h>
#include <kernel/security.h>
#include <kernel/shell.h>
#include <kernel/string.h>
#include <kernel/timer.h>
#include <kernel/types.h>
#include <kernel/usb.h>

/* ---- libc bits / printk / panic ---- */
static char printk_buf[1024];

int vsnprintf(char *buf, size_t size, const char *fmt, va_list args);

int printk(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(printk_buf, sizeof(printk_buf), fmt, ap);
	va_end(ap);
	if (n > 0) {
		size_t len = (size_t)n;

		if (len >= sizeof(printk_buf))
			len = sizeof(printk_buf) - 1;
		ironos_write(printk_buf, len);
	}
	return n;
}

int printf(const char *fmt, ...)
{
	va_list ap;
	char buf[512];
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n > 0)
		ironos_write(buf, (size_t)n < sizeof(buf) ? (size_t)n :
			     sizeof(buf) - 1);
	return n;
}

void panic(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vsnprintf(printk_buf, sizeof(printk_buf), fmt, ap);
	va_end(ap);
	printk("panic: %s\n", printk_buf);
	ironos_exit_code(127);
	for (;;)
		;
}

size_t strnlen(const char *s, size_t max)
{
	size_t n = 0;

	while (n < max && s && s[n])
		n++;
	return n;
}

char *strchr(const char *s, int c)
{
	if (!s)
		return NULL;
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return NULL;
	}
}

char *strrchr(const char *s, int c)
{
	const char *last = NULL;

	if (!s)
		return NULL;
	for (;; s++) {
		if (*s == (char)c)
			last = s;
		if (!*s)
			return (char *)last;
	}
}

char *strstr(const char *haystack, const char *needle)
{
	size_t n;

	if (!haystack || !needle)
		return NULL;
	n = strlen(needle);
	if (!n)
		return (char *)haystack;
	for (; *haystack; haystack++)
		if (!strncmp(haystack, needle, n))
			return (char *)haystack;
	return NULL;
}

char *strcat(char *dest, const char *src)
{
	strcpy(dest + strlen(dest), src);
	return dest;
}

char *strncat(char *dest, const char *src, size_t count)
{
	char *d = dest + strlen(dest);

	while (count-- && *src)
		*d++ = *src++;
	*d = '\0';
	return dest;
}

char *strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *copy = kmalloc(n);

	if (copy)
		memcpy(copy, s, n);
	return copy;
}

const char *strerror(int err)
{
	switch (err) {
	case 0: return "ok";
	case EPERM: return "operation not permitted";
	case ENOENT: return "no such file or directory";
	case EIO: return "i/o error";
	case EBADF: return "bad file descriptor";
	case ENOMEM: return "out of memory";
	case EACCES: return "permission denied";
	case EFAULT: return "bad address";
	case EEXIST: return "file exists";
	case ENOTDIR: return "not a directory";
	case EISDIR: return "is a directory";
	case EINVAL: return "invalid argument";
	case ENOSPC: return "no space left on device";
	case ENAMETOOLONG: return "name too long";
	case ENOTSUP: return "not supported";
	case ENODEV: return "no such device";
	case ETIMEDOUT: return "timed out";
	case EINTR: return "interrupted";
	case E2BIG: return "argument list too long";
	case EAGAIN: return "try again";
	case EBUSY: return "busy";
	case EROFS: return "read-only filesystem";
	case ENOSYS: return "function not implemented";
	default: return "error";
	}
}

/* ---- memory ---- */
static u64 arena_next;
static u64 arena_end;

void *kmalloc(size_t size)
{
	u64 p;
	size_t chunk;

	if (!size)
		size = 1;
	p = (arena_next + 15) & ~15ULL;
	if (p + size + 16 > arena_end) {
		chunk = size + 16 + 65535;
		chunk &= ~(size_t)4095;
		if (chunk < 65536)
			chunk = 65536;
		arena_next = (u64)(uintptr_t)ironos_mem_alloc(chunk);
		if (!arena_next)
			return NULL;
		p = arena_next;
		arena_end = p + chunk;
	}
	arena_next = p + 16 + size;
	*(size_t *)(uintptr_t)p = size;
	return (void *)(uintptr_t)(p + 16);
}

void *kzalloc(size_t size)
{
	void *p = kmalloc(size);

	if (p)
		memset(p, 0, size);
	return p;
}

void *krealloc(void *ptr, size_t size)
{
	void *fresh;
	size_t old = 0;

	if (!ptr)
		return kmalloc(size);
	if (!size)
		return NULL;
	old = *(size_t *)((char *)ptr - 16);
	fresh = kmalloc(size);
	if (!fresh)
		return NULL;
	memcpy(fresh, ptr, old < size ? old : size);
	return fresh;
}

void *rust_kzalloc(size_t size)
{
	return kzalloc(size);
}

void kfree(const void *ptr)
{
	(void)ptr;
}

void rust_kfree(const void *ptr)
{
	(void)ptr;
}

u64 alloc_pages(u32 count)
{
	u64 size = (u64)count * PAGE_SIZE;
	void *p = ironos_mem_alloc((size_t)size);

	if (!p)
		return 0;
	memset(p, 0, (size_t)size);
	return (u64)(uintptr_t)p;
}

void free_pages(u64 addr, u32 count)
{
	(void)addr;
	(void)count;
}

static struct ironos_sysinfo si_cache;
static u64 si_stamp;
static int si_valid;

static void refresh_sysinfo(void)
{
	u64 now = ironos_uptime();

	if (si_valid && now - si_stamp < 200)
		return;
	memset(&si_cache, 0, sizeof(si_cache));
	if (ironos_sysinfo(&si_cache) < 0) {
		memset(&si_cache, 0, sizeof(si_cache));
		si_stamp = now;
		si_valid = 1;
		return;
	}
	si_stamp = now;
	si_valid = 1;
}

static void sysinfo_expire(void)
{
	si_valid = 0;
}

u64 total_memory_bytes(void)
{
	refresh_sysinfo();
	return si_cache.total_mem;
}

u64 free_memory_bytes(void)
{
	refresh_sysinfo();
	return si_cache.free_mem;
}

u64 total_pages_count(void)
{
	refresh_sysinfo();
	return si_cache.total_pages;
}

u64 free_pages_count(void)
{
	refresh_sysinfo();
	return si_cache.free_pages;
}

int rust_vmm_selftest(void)
{
	return 0;
}

unsigned long irq_save_flags(void)
{
	return 0;
}

void irq_restore_flags(unsigned long flags)
{
	(void)flags;
}

void slab_print_stats(void)
{
	char buf[256];

	if (ironos_sysinfo_text(IRONOS_SYSINFO_TXT_SLAB, buf,
				sizeof(buf)) < 0)
		printk("slab: unavailable\n");
}

/* ---- scheduler / processes ---- */
struct task *task_current(void)
{
	static struct task self;

	self.pid = (u32)ironos_getpid();
	strcpy(self.name, "user");
	return &self;
}

void task_yield(void)
{
	(void)ironos_sleep(0);
}

void task_sleep_ms(u32 ms)
{
	(void)ironos_sleep(ms);
}

int task_signal(u32 pid, u32 sig)
{
	return (int)ironos_kill((long)pid, (int)sig);
}

long task_try_wait_child(u32 pid, u32 *code)
{
	unsigned int c = 0;
	long r = ironos_trywait((long)pid, &c);

	if (r > 0 && code)
		*code = c;
	return r;
}

int user_exec(const char *path, int argc, char **argv)
{
	char *args[64];
	int i;

	if (!path)
		return -EINVAL;
	if (argc < 0)
		argc = 0;
	if (argc > 62)
		argc = 62;
	for (i = 0; i < argc; i++)
		args[i] = argv && argv[i] ? argv[i] : (char *)"";
	args[argc] = NULL;
	return (int)ironos_spawn(path, args);
}

int user_exec_waited(const char *path, int argc, char **argv, u32 parent_pid)
{
	(void)parent_pid;
	return user_exec(path, argc, argv);
}

int user_spawn(void)
{
	return (int)ironos_spawn("/bin/procs.apc", NULL);
}

int xhci_keyboard_ready(void)
{
	refresh_sysinfo();
	return !!(si_cache.flags & IRONOS_SYSINFO_F_USB_KBD);
}

int xhci_mouse_ready(void)
{
	refresh_sysinfo();
	return !!(si_cache.flags & IRONOS_SYSINFO_F_USB_MOUSE);
}

void xhci_poll(void)
{
}

int keyboard_getc(void)
{
	return -1;
}

int uart_rx_ready(void)
{
	return 0;
}

int uart_getc(void)
{
	return -1;
}

int block_ready(void)
{
	refresh_sysinfo();
	return si_cache.block_sectors != 0;
}

u64 block_sectors(void)
{
	refresh_sysinfo();
	return si_cache.block_sectors;
}

int block_flush(void)
{
	return 0;
}

int fat32_ready(void)
{
	struct inode *disk;

	refresh_sysinfo();
	if (!(si_cache.flags & IRONOS_SYSINFO_F_FAT32))
		return 0;
	disk = vfs_lookup_path("/disk", ramfs_root());
	return disk && S_ISDIR(disk->mode);
}

static struct fat32_info fat_info;

const struct fat32_info *fat32_get_info(void)
{
	memset(&fat_info, 0, sizeof(fat_info));
	fat_info.bytes_per_sector = 512;
	return &fat_info;
}

int fat32_read(const char *path, void *buf, u32 max)
{
	struct ironos_stat st;
	long h;
	long n;

	if (!path || !buf)
		return -EINVAL;
	h = ironos_file_open(path, IRONOS_OPEN_READ);
	if (h < 0)
		return (int)h;
	n = ironos_file_read(h, buf, max);
	(void)ironos_file_close(h);
	if (n < 0)
		return (int)n;
	(void)st;
	return (int)n;
}

int fat32_write(const char *path, const void *buf, u32 len)
{
	long h;
	long n;

	if (!path || !buf)
		return -EINVAL;
	h = ironos_file_open(path, IRONOS_OPEN_WRITE | IRONOS_OPEN_CREATE |
			     IRONOS_OPEN_TRUNC);
	if (h < 0)
		return (int)h;
	n = ironos_file_write(h, buf, len);
	(void)ironos_file_close(h);
	if (n < 0)
		return (int)n;
	return (int)n;
}

int fat32_list(const char *path,
	       int (*cb)(const char *name, u64 size, u8 attr, void *arg),
	       void *arg)
{
	struct inode *dir;
	char name[NAME_MAX + 1];
	unsigned long i = 0;

	dir = vfs_lookup_path(path, ramfs_root());
	if (!dir)
		return -ENOENT;
	while (ironos_readdir(dir->path, i++, name, sizeof(name)) > 0) {
		struct inode *child = vfs_lookup_child(dir, name);
		u8 attr = child && S_ISDIR(child->mode) ? 0x10 : 0;

		if (cb && cb(name, child ? child->size : 0, attr, arg))
			break;
	}
	return 0;
}

int ntfs_mount_count(void)
{
	refresh_sysinfo();
	return (int)si_cache.ntfs_count;
}

const struct ntfs_mount_info *ntfs_mount_get(int index)
{
	static struct ntfs_mount_info mounts[NTFS_MAX_MOUNTS];
	static int built;

	if (!built) {
		int n = ntfs_mount_count();
		int i;

		if (n > NTFS_MAX_MOUNTS)
			n = NTFS_MAX_MOUNTS;
		for (i = 0; i < n; i++) {
			snprintf(mounts[i].name, sizeof(mounts[i].name),
				 "%c", 'c' + i);
		}
		built = 1;
	}
	if (index < 0 || index >= NTFS_MAX_MOUNTS || !mounts[index].name[0])
		return NULL;
	return &mounts[index];
}

int ext2_wal_ready(void)
{
	refresh_sysinfo();
	return !!(si_cache.flags & IRONOS_SYSINFO_F_WAL);
}

u32 ext2_wal_generation(void)
{
	return 0;
}

u32 ext2_wal_recovered(void)
{
	return 0;
}

void boot_time_print(void)
{
	u64 ms = ironos_uptime();

	printk("boottime: shell=%llu ms desktop started in userspace\n",
	       (unsigned long long)ms);
}

/* ---- timer / rtc ---- */
u64 get_jiffies(void)
{
	return ironos_uptime();
}

unsigned int get_uptime_seconds(void)
{
	return (unsigned int)(ironos_uptime() / 1000);
}

int rtc_read(struct rtc_time *t)
{
	struct ironos_time tm;

	if (!t)
		return -EINVAL;
	if (ironos_time(&tm) < 0)
		return -1;
	t->year = (u16)tm.year;
	t->month = tm.month;
	t->day = tm.day;
	t->hour = tm.hour;
	t->min = tm.minute;
	t->sec = tm.second;
	return 0;
}

int rtc_format(char *buf, size_t len)
{
	struct rtc_time t;

	if (!buf || rtc_read(&t) < 0)
		return -1;
	snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u",
		 (unsigned int)t.year, t.month, t.day, t.hour, t.min, t.sec);
	return 0;
}

/* ---- console ---- */
#define VT_CACHE 16
#define VT_WIDTH 160
static char vt_cache[VT_CACHE][VT_WIDTH];

void console_write(const char *s, size_t len)
{
	if (s && len)
		ironos_write(s, len);
}

void console_clear(void)
{
}

void console_register_fb(void (*putc_fn)(char), void (*clear_fn)(void))
{
	(void)putc_fn;
	(void)clear_fn;
}

void console_register_dirty(void (*fn)(void))
{
	(void)fn;
}

void console_disable_vga(void)
{
}

int console_vt_count(void)
{
	long n = ironos_sysinfo_console_count();

	return n > 0 ? (int)n : 0;
}

const char *console_vt_line(int index)
{
	int slot;

	if (index < 0)
		return "";
	slot = index % VT_CACHE;
	if (ironos_sysinfo_console_line((unsigned int)index, vt_cache[slot],
					VT_WIDTH) < 0)
		vt_cache[slot][0] = '\0';
	vt_cache[slot][VT_WIDTH - 1] = '\0';
	return vt_cache[slot];
}

/* ---- security / auth ---- */
static int push_cred(void);
static struct security_cred local_cred;
static int cred_loaded;

void security_refresh_cred(void)
{
	struct ironos_cred kc;

	memset(&local_cred, 0, sizeof(local_cred));
	if (ironos_getcred(&kc) == 0) {
		int i;

		local_cred.uid = kc.uid;
		local_cred.gid = kc.gid;
		local_cred.group_count = kc.group_count;
		for (i = 0; i < (int)kc.group_count && i < SECURITY_GROUP_MAX; i++)
			local_cred.groups[i] = kc.groups[i];
		local_cred.caps = kc.caps;
		memcpy(local_cred.domain, kc.domain, sizeof(local_cred.domain));
		local_cred.domain[SECURITY_DOMAIN_MAX - 1] = '\0';
	} else {
		local_cred.uid = 65534;
		local_cred.gid = 65534;
		strcpy(local_cred.domain, "user_t");
	}
	cred_loaded = 1;
}

struct security_cred *security_current_cred(void)
{
	if (!cred_loaded)
		security_refresh_cred();
	return &local_cred;
}

int security_has_cap(u64 capability)
{
	return (security_current_cred()->caps & capability) == capability;
}

u16 security_current_umask(void)
{
	long m = ironos_umask(0xffffffffU);

	return m < 0 ? 022 : (u16)m;
}

int security_inode_permission(const struct inode *inode, int requested)
{
	(void)inode;
	(void)requested;
	return 0;
}

int security_policy_ready(void)
{
	return 1;
}

int security_apply_cred(const struct security_cred *cred)
{
	struct security_cred *c = security_current_cred();

	if (!cred)
		return -EINVAL;
	*c = *cred;
	return push_cred();
}

static int push_cred(void)
{
	struct security_cred *c = security_current_cred();
	struct ironos_cred kc;
	int i;

	memset(&kc, 0, sizeof(kc));
	kc.uid = c->uid;
	kc.gid = c->gid;
	kc.group_count = c->group_count;
	for (i = 0; i < (int)c->group_count && i < 8; i++)
		kc.groups[i] = c->groups[i];
	kc.caps = c->caps;
	memcpy(kc.domain, c->domain, sizeof(kc.domain));
	return (int)ironos_setcred(&kc);
}

int auth_database_load(void)
{
	return (int)ironos_auth_status();
}

int auth_root_setup(const char *password)
{
	return (int)ironos_auth_root_setup(password);
}

int auth_login(const char *name, const char *password,
	       struct security_cred *credentials)
{
	int ret = (int)ironos_auth_login(name, password);

	if (ret < 0)
		return ret;
	security_refresh_cred();
	if (credentials)
		*credentials = local_cred;
	return 0;
}

int auth_add_user(const char *name, const char *password)
{
	return (int)ironos_auth_add_user(name, password, 0);
}

int auth_delete_user(const char *name)
{
	return (int)ironos_auth_del_user(name);
}

int auth_change_password(const char *name, const char *old_password,
			 const char *new_password)
{
	return (int)ironos_auth_passwd(name, old_password, new_password);
}

/* ---- HDA ---- */
int hda_ready(void)
{
	refresh_sysinfo();
	return !!(si_cache.flags & IRONOS_SYSINFO_F_HDA);
}

int hda_beep(u32 ms)
{
	return (int)ironos_hda_cmd(IRONOS_HDA_BEEP, ms);
}

int hda_play_file(const char *path)
{
	(void)path;
	return -ENOTSUP;
}

int hda_set_volume(int percent)
{
	return (int)ironos_hda_cmd(IRONOS_HDA_SET_VOLUME, (unsigned int)percent);
}

int hda_volume(void)
{
	long v = ironos_hda_cmd(IRONOS_HDA_VOLUME, 0);

	return v < 0 ? 0 : (int)v;
}

void hda_print(void)
{
	char buf[512];

	if (ironos_sysinfo_text(IRONOS_SYSINFO_TXT_HDA, buf, sizeof(buf)) < 0)
		printk("hda: unavailable\n");
}

/* ---- VFS shim over file syscalls ---- */
#define VFS_NODES 512
static struct inode vfs_nodes[VFS_NODES];
static struct dentry vfs_dentries[VFS_NODES * 4];
static int vfs_node_count;
static int vfs_dentry_count;
static int vfs_root_ready;

static int strncasecmp_local(const char *a, const char *b, size_t n)
{
	while (n--) {
		int ca = (unsigned char)*a++;
		int cb = (unsigned char)*b++;

		if (ca >= 'A' && ca <= 'Z')
			ca += 32;
		if (cb >= 'A' && cb <= 'Z')
			cb += 32;
		if (ca != cb)
			return ca - cb;
	}
	return 0;
}

static int ci_equal(const char *a, const char *b)
{
	while (*a && *b) {
		int ca = *a++, cb = *b++;

		if (ca >= 'A' && ca <= 'Z')
			ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z')
			cb += 'a' - 'A';
		if (ca != cb)
			return 0;
	}
	return *a == *b;
}

static void path_normalize(const char *in, char *out, size_t size)
{
	char work[PATH_MAX];
	size_t len = 0;
	const char *p = in;
	int comps = 0;
	char *starts[64];

	if (size < 2)
		return;
	out[0] = '/';
	out[1] = '\0';
	if (!in)
		return;
	while (*p) {
		const char *start;
		size_t n;

		while (*p == '/')
			p++;
		if (!*p)
			break;
		start = p;
		while (*p && *p != '/')
			p++;
		n = (size_t)(p - start);
		if (n == 1 && start[0] == '.')
			continue;
		if (n == 2 && start[0] == '.' && start[1] == '.') {
			if (comps > 0)
				comps--;
			continue;
		}
		if (n >= sizeof(work))
			continue;
		if (comps < 64)
			starts[comps] = (char *)start;
		comps++;
		(void)len;
	}
	{
		int i;
		size_t used = 0;

		out[0] = '\0';
		for (i = 0; i < comps && i < 64; i++) {
			const char *s = starts[i];
			size_t n = 0;

			while (s[n] && s[n] != '/')
				n++;
			if (used + n + 2 >= size)
				break;
			out[used++] = '/';
			memcpy(out + used, s, n);
			used += n;
			out[used] = '\0';
		}
		if (!out[0]) {
			out[0] = '/';
			out[1] = '\0';
		}
	}
}

static void join_normalized(const char *cwd_path, const char *path,
			    char *out, size_t size)
{
	char raw[PATH_MAX * 2];

	if (!path) {
		out[0] = '/';
		out[1] = '\0';
		return;
	}
	if (path[0] == '/') {
		path_normalize(path, out, size);
		return;
	}
	snprintf(raw, sizeof(raw), "%s/%s",
		 cwd_path && cwd_path[0] ? cwd_path : "/", path);
	path_normalize(raw, out, size);
}

static struct inode *node_by_path(const char *path)
{
	int i;

	for (i = 0; i < vfs_node_count; i++)
		if (ci_equal(vfs_nodes[i].path, path))
			return &vfs_nodes[i];
	return NULL;
}

static struct inode *node_alloc(const char *path)
{
	struct inode *in;

	if (vfs_node_count >= VFS_NODES)
		return NULL;
	in = &vfs_nodes[vfs_node_count++];
	memset(in, 0, sizeof(*in));
	strncpy(in->path, path, sizeof(in->path) - 1);
	return in;
}

static void node_sync_stat(struct inode *in)
{
	struct ironos_stat st;

	if (ironos_stat(in->path, &st) < 0)
		return;
	in->size = st.size;
	in->mode = (u16)st.mode;
	in->uid = st.uid;
	in->gid = st.gid;
	in->ino = st.ino;
	memcpy(in->label, st.label, sizeof(in->label));
	in->label[sizeof(in->label) - 1] = '\0';
}

static struct inode *node_get_parent(const char *path)
{
	char parent[PATH_MAX];
	char *slash;

	if (!strcmp(path, "/"))
		return NULL;
	strncpy(parent, path, sizeof(parent) - 1);
	parent[sizeof(parent) - 1] = '\0';
	slash = strrchr(parent, '/');
	if (!slash)
		return ramfs_root();
	if (slash == parent)
		parent[1] = '\0';
	else
		*slash = '\0';
	{
		struct inode *p = node_by_path(parent);

		if (!p) {
			struct ironos_stat st;

			if (ironos_stat(parent, &st) < 0)
				return ramfs_root();
			p = node_alloc(parent);
			if (!p)
				return ramfs_root();
			node_sync_stat(p);
			p->parent = node_get_parent(parent);
		}
		return p;
	}
}

static void dentry_attach(struct inode *parent, struct inode *child)
{
	struct dentry *d;
	const char *base;

	if (!parent || !child || parent == child)
		return;
	base = strrchr(child->path, '/');
	base = base ? base + 1 : child->path;
	if (!base[0])
		return;
	child->parent = parent;
	for (d = parent->children; d; d = d->next)
		if (ci_equal(d->name, base)) {
			d->inode = child;
			return;
		}
	if (vfs_dentry_count >= (int)ARRAY_SIZE(vfs_dentries))
		return;
	d = &vfs_dentries[vfs_dentry_count++];
	memset(d, 0, sizeof(*d));
	strncpy(d->name, base, NAME_MAX);
	d->inode = child;
	d->next = parent->children;
	parent->children = d;
}

struct inode *ramfs_root(void)
{
	struct inode *root;

	if (vfs_root_ready)
		return &vfs_nodes[0];
	root = node_alloc("/");
	root->mode = S_IFDIR | 0755;
	root->ino = 1;
	root->uid = 0;
	root->gid = 0;
	strcpy(root->label, "root_t");
	vfs_root_ready = 1;
	/* Seed the fixed top-level directories so path_of() can render them. */
	{
		static const char *const dirs[] = { "/disk", "/iron", "/iron/cfg",
						    "/iron/apps", "/c" };

		for (int i = 0; i < (int)ARRAY_SIZE(dirs); i++)
			(void)vfs_lookup_path(dirs[i], root);
	}
	return root;
}

static struct inode *node_lookup_abs(const char *path)
{
	struct ironos_stat st;
	struct inode *in;

	if (ironos_stat(path, &st) < 0)
		return NULL;
	in = node_by_path(path);
	if (!in) {
		in = node_alloc(path);
		if (!in)
			return NULL;
	}
	node_sync_stat(in);
	in->parent = node_get_parent(path);
	if (in->parent && in->parent != in)
		dentry_attach(in->parent, in);
	return in;
}

struct inode *vfs_lookup_path(const char *path, struct inode *cwd)
{
	char abs[PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	struct inode *in;

	if (!path)
		return NULL;
	join_normalized(base, path, abs, sizeof(abs));
	if (!abs[0])
		strcpy(abs, "/");
	if (!strcmp(abs, "/"))
		return ramfs_root();
	in = node_lookup_abs(abs);
	return in;
}

struct inode *vfs_lookup_child(struct inode *dir, const char *name)
{
	char abs[PATH_MAX];

	if (!dir || !name || !name[0])
		return NULL;
	if (!strcmp(name, "."))
		return dir;
	if (!strcmp(name, ".."))
		return dir->parent ? dir->parent : ramfs_root();
	join_normalized(dir->path, name, abs, sizeof(abs));
	{
		struct inode *in = node_lookup_abs(abs);

		if (in)
			dentry_attach(dir, in);
		return in;
	}
}

struct inode *ramfs_lookup(struct inode *dir, const char *name)
{
	return vfs_lookup_child(dir, name);
}

struct inode *ramfs_create(struct inode *dir, const char *name, u16 mode)
{
	char abs[PATH_MAX];

	if (!dir || !name)
		return NULL;
	join_normalized(dir->path, name, abs, sizeof(abs));
	if (S_ISDIR(mode)) {
		if (ironos_mkdir(abs) < 0 && !vfs_lookup_path(abs, NULL))
			return NULL;
	} else {
		long h = ironos_file_open(abs, IRONOS_OPEN_WRITE |
					 IRONOS_OPEN_CREATE | IRONOS_OPEN_READ);

		if (h < 0)
			return NULL;
		(void)ironos_file_close(h);
	}
	return vfs_lookup_path(abs, NULL);
}

static void vfs_invalidate_descendants(const char *path)
{
	int i;
	size_t len = strlen(path);

	for (i = 0; i < vfs_node_count; i++) {
		struct inode *n = &vfs_nodes[i];

		if (ci_equal(n->path, path) ||
		    (strlen(n->path) > len && !strncasecmp_local(n->path, path,
								 len) &&
		     n->path[len] == '/')) {
			/* Detach from parent child list lazily; mark missing. */
			n->mode = 0;
		}
	}
}

int vfs_readdir(struct inode *dir, int (*cb)(const char *name, void *arg),
		void *arg)
{
	char name[NAME_MAX + 1];
	unsigned long i = 0;

	if (!dir || !S_ISDIR(dir->mode))
		return -ENOTDIR;
	while (ironos_readdir(dir->path, i++, name, sizeof(name)) > 0) {
		struct inode *child;
		int ret;

		if (!strcmp(name, ".") || !strcmp(name, ".."))
			continue;
		child = vfs_lookup_child(dir, name);
		(void)child;
		ret = cb(name, arg);
		if (ret)
			return ret;
	}
	return 0;
}

int vfs_mkdir(struct inode *cwd, const char *path)
{
	char abs[PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(base, path, abs, sizeof(abs));
	r = ironos_mkdir(abs);
	if (r < 0)
		return (int)r;
	sysinfo_expire();
	return 0;
}

struct inode *vfs_create_file(struct inode *cwd, const char *path)
{
	char abs[PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long h;

	if (!path)
		return NULL;
	join_normalized(base, path, abs, sizeof(abs));
	h = ironos_file_open(abs, IRONOS_OPEN_WRITE | IRONOS_OPEN_CREATE |
			     IRONOS_OPEN_READ);
	if (h < 0) {
		/* Creation may fail if the file exists; return its inode. */
		struct inode *existing = vfs_lookup_path(abs, NULL);

		return existing;
	}
	(void)ironos_file_close(h);
	sysinfo_expire();
	return vfs_lookup_path(abs, NULL);
}

int vfs_unlink(struct inode *cwd, const char *path)
{
	char abs[PATH_MAX];
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(cwd && cwd->path[0] ? cwd->path : "/", path, abs,
			sizeof(abs));
	r = ironos_unlink(abs);
	if (r < 0)
		return (int)r;
	vfs_invalidate_descendants(abs);
	sysinfo_expire();
	return 0;
}

int vfs_rmdir(struct inode *cwd, const char *path)
{
	char abs[PATH_MAX];
	long r;

	if (!path)
		return -EINVAL;
	join_normalized(cwd && cwd->path[0] ? cwd->path : "/", path, abs,
			sizeof(abs));
	r = ironos_rmdir(abs);
	if (r < 0)
		return (int)r;
	vfs_invalidate_descendants(abs);
	sysinfo_expire();
	return 0;
}

int vfs_rename(struct inode *cwd, const char *oldpath, const char *newpath)
{
	char oldabs[PATH_MAX], newabs[PATH_MAX];
	const char *base = cwd && cwd->path[0] ? cwd->path : "/";
	long r;

	if (!oldpath || !newpath)
		return -EINVAL;
	join_normalized(base, oldpath, oldabs, sizeof(oldabs));
	join_normalized(base, newpath, newabs, sizeof(newabs));
	r = ironos_rename(oldabs, newabs);
	if (r < 0)
		return (int)r;
	vfs_invalidate_descendants(oldabs);
	vfs_invalidate_descendants(newabs);
	sysinfo_expire();
	return 0;
}

ssize_t vfs_read(struct inode *inode, void *buf, size_t count, u64 pos)
{
	long h;
	long n;
	ssize_t total = 0;

	if (!inode || !S_ISREG(inode->mode))
		return -EISDIR;
	if (!count)
		return 0;
	h = ironos_file_open(inode->path, IRONOS_OPEN_READ);
	if (h < 0)
		return (ssize_t)h;
	if (ironos_file_seek(h, (long)pos, IRONOS_SEEK_SET) < 0) {
		(void)ironos_file_close(h);
		return -EIO;
	}
	n = ironos_file_read(h, buf, count);
	(void)ironos_file_close(h);
	if (n < 0)
		return (ssize_t)n;
	total = (ssize_t)n;
	return total;
}

ssize_t vfs_write(struct inode *inode, const void *buf, size_t count, u64 pos)
{
	long h;
	long n;

	if (!inode || !S_ISREG(inode->mode))
		return -EFAULT;
	if (!count)
		return 0;
	h = ironos_file_open(inode->path, IRONOS_OPEN_WRITE);
	if (h < 0)
		return (ssize_t)h;
	if (ironos_file_seek(h, (long)pos, IRONOS_SEEK_SET) < 0) {
		(void)ironos_file_close(h);
		return -EIO;
	}
	n = ironos_file_write(h, buf, count);
	(void)ironos_file_close(h);
	if (n < 0)
		return (ssize_t)n;
	if (pos + (u64)n > inode->size)
		inode->size = pos + (u64)n;
	return (ssize_t)n;
}

int vfs_truncate(struct inode *inode, u64 size)
{
	long h;

	if (!inode || !S_ISREG(inode->mode))
		return -EINVAL;
	if (size == inode->size)
		return 0;
	if (size != 0) {
		/* Grow with zeroes or shrink only via rewrite from offset 0. */
		if (size > inode->size) {
			u64 grow = size - inode->size;
			u8 *zeros = kzalloc((size_t)grow);

			if (!zeros)
				return -ENOMEM;
			if (vfs_write(inode, zeros, (size_t)grow, inode->size) !=
			    (ssize_t)grow) {
				kfree(zeros);
				return -EIO;
			}
			kfree(zeros);
			return 0;
		}
	}
	h = ironos_file_open(inode->path, IRONOS_OPEN_WRITE | IRONOS_OPEN_TRUNC);
	if (h < 0)
		return (int)h;
	(void)ironos_file_close(h);
	inode->size = 0;
	return 0;
}

int vfs_chmod(struct inode *inode, u16 mode)
{
	int r;

	if (!inode)
		return -EINVAL;
	r = (int)ironos_chmod(inode->path, mode);
	if (r < 0)
		return r;
	inode->mode = (u16)((inode->mode & S_IFMT) | (mode & 07777));
	return 0;
}

int vfs_chown(struct inode *inode, u32 uid, u32 gid)
{
	int r;

	if (!inode)
		return -EINVAL;
	r = (int)ironos_chown(inode->path, uid, gid);
	if (r < 0)
		return r;
	inode->uid = uid;
	inode->gid = gid;
	return 0;
}

int vfs_set_label(struct inode *inode, const char *label)
{
	int r;

	if (!inode || !label)
		return -EINVAL;
	r = (int)ironos_setlabel(inode->path, label);
	if (r < 0)
		return r;
	strncpy(inode->label, label, sizeof(inode->label) - 1);
	inode->label[sizeof(inode->label) - 1] = '\0';
	return 0;
}

const char *vfs_basename(const char *path)
{
	const char *base = path;

	if (!path)
		return "";
	while (*path) {
		if (*path == '/')
			base = path + 1;
		path++;
	}
	return base;
}

/* ---- networking wrappers ---- */
int net_ready(void)
{
	refresh_sysinfo();
	return !!(si_cache.flags & IRONOS_SYSINFO_F_NET);
}

const char *net_device_name(void)
{
	refresh_sysinfo();
	if (!net_ready())
		return NULL;
	return si_cache.net_name[0] ? si_cache.net_name : "net0";
}

void net_get_mac(u8 mac[ETH_ALEN])
{
	refresh_sysinfo();
	memcpy(mac, si_cache.mac, ETH_ALEN);
}

u32 net_local_ip(void)
{
	refresh_sysinfo();
	return si_cache.ip;
}

u32 net_netmask(void)
{
	refresh_sysinfo();
	return si_cache.netmask;
}

u32 net_gateway_ip(void)
{
	refresh_sysinfo();
	return si_cache.gateway;
}

u32 net_dns_ip(void)
{
	refresh_sysinfo();
	return si_cache.dns;
}

u32 net_dhcp_lease_seconds(void)
{
	refresh_sysinfo();
	return si_cache.lease_seconds;
}

static struct net_stats stats_cache;

const struct net_stats *net_stats(void)
{
	refresh_sysinfo();
	memset(&stats_cache, 0, sizeof(stats_cache));
	stats_cache.rx_packets = si_cache.rx_packets;
	stats_cache.tx_packets = si_cache.tx_packets;
	stats_cache.rx_bytes = si_cache.rx_bytes;
	stats_cache.tx_bytes = si_cache.tx_bytes;
	stats_cache.rx_dropped = si_cache.rx_dropped;
	stats_cache.tx_errors = si_cache.tx_errors;
	return &stats_cache;
}

int net_parse_ip(const char *s, u32 *out)
{
	u32 part[4];
	int i;

	if (!s || !out)
		return -EINVAL;
	for (i = 0; i < 4; i++) {
		u32 v = 0;

		if (*s < '0' || *s > '9')
			return -EINVAL;
		while (*s >= '0' && *s <= '9') {
			v = v * 10 + (u32)(*s++ - '0');
			if (v > 255)
				return -EINVAL;
		}
		part[i] = v;
		if (i < 3) {
			if (*s != '.')
				return -EINVAL;
			s++;
		}
	}
	if (*s)
		return -EINVAL;
	*out = net_ip4((u8)part[0], (u8)part[1], (u8)part[2], (u8)part[3]);
	return 0;
}

void net_format_ip(u32 ip, char *buf, u32 size)
{
	if (!buf || !size)
		return;
	snprintf(buf, size, "%u.%u.%u.%u", (unsigned int)(ip & 0xff),
		 (unsigned int)((ip >> 8) & 0xff),
		 (unsigned int)((ip >> 16) & 0xff),
		 (unsigned int)((ip >> 24) & 0xff));
}

void net_print_info(void)
{
	char ipbuf[24], maskbuf[24], gwbuf[24], dnsbuf[24];
	u8 mac[ETH_ALEN];
	const struct net_stats *st;
	const char *name = net_device_name();

	if (!net_ready()) {
		printk("net: no network device\n");
		return;
	}
	net_get_mac(mac);
	net_format_ip(net_local_ip(), ipbuf, sizeof(ipbuf));
	net_format_ip(net_netmask(), maskbuf, sizeof(maskbuf));
	net_format_ip(net_gateway_ip(), gwbuf, sizeof(gwbuf));
	net_format_ip(net_dns_ip(), dnsbuf, sizeof(dnsbuf));
	st = net_stats();
	printk("net: %s mac %02x:%02x:%02x:%02x:%02x:%02x\n", name,
	       mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	printk("net: ip %s mask %s gw %s dns %s\n", ipbuf, maskbuf, gwbuf,
	       dnsbuf);
	printk("net: rx %llu pkts %llu bytes, tx %llu pkts %llu bytes\n",
	       (unsigned long long)st->rx_packets,
	       (unsigned long long)st->rx_bytes,
	       (unsigned long long)st->tx_packets,
	       (unsigned long long)st->tx_bytes);
}

void net_print_stats(void)
{
	net_print_info();
}

int net_dhcp_configure(void)
{
	int r = (int)ironos_net_cmd(IRONOS_NETCMD_DHCP, "configure", NULL, 0);

	sysinfo_expire();
	return r;
}

int net_dhcp_renew(void)
{
	int r = (int)ironos_net_cmd(IRONOS_NETCMD_DHCP, "renew", NULL, 0);

	sysinfo_expire();
	return r;
}

int net_dhcp_release(void)
{
	int r = (int)ironos_net_cmd(IRONOS_NETCMD_DHCP, "release", NULL, 0);

	sysinfo_expire();
	return r;
}

int net_ping(u32 ip, u32 count)
{
	char ipbuf[24];
	char arg[64];

	net_format_ip(ip, ipbuf, sizeof(ipbuf));
	snprintf(arg, sizeof(arg), "%s %u", ipbuf, (unsigned int)count);
	return (int)ironos_net_cmd(IRONOS_NETCMD_PING, arg, NULL, 0);
}

int net_ping_ex(u32 ip, u32 count, u32 payload_len)
{
	(void)payload_len;
	return net_ping(ip, count);
}

void net_route_show(void)
{
	char out[1024];

	out[0] = '\0';
	if (ironos_net_cmd(IRONOS_NETCMD_ROUTE, "", out, sizeof(out)) == 0 &&
	    out[0])
		printk("%s", out);
}

int net_tcp_open(u32 ip, u16 port, u32 timeout_ms)
{
	return (int)ironos_net_connect(ip, port, timeout_ms);
}

int net_tcp_send(int id, const void *data, u32 len)
{
	return (int)ironos_net_send(id, data, len);
}

int net_tcp_recv(int id, void *buf, u32 max, u32 timeout_ms)
{
	return (int)ironos_net_recv(id, buf, max, timeout_ms);
}

void net_tcp_close(int id)
{
	(void)ironos_net_close(id);
}

int net_tcp_request(u32 ip, u16 port, const void *req, u32 reqlen,
		    void *resp, u32 max, u32 timeout_ms)
{
	char ipbuf[24];
	char arg[320];
	char out[2048];
	char text[240];
	int fd;
	int n;
	int total = 0;

	if (req && reqlen) {
		u32 copy = reqlen;

		if (copy >= sizeof(text))
			copy = sizeof(text) - 1;
		memcpy(text, req, copy);
		text[copy] = '\0';
		net_format_ip(ip, ipbuf, sizeof(ipbuf));
		snprintf(arg, sizeof(arg), "%s %u %s", ipbuf,
			 (unsigned int)port, text);
		out[0] = '\0';
		if (ironos_net_cmd(IRONOS_NETCMD_TCP, arg, out, sizeof(out)) < 0)
			return -EIO;
		n = (int)strlen(out);
		if (n > (int)max)
			n = (int)max;
		memcpy(resp, out, (size_t)n);
		return n;
	}
	fd = (int)ironos_net_connect(ip, port, timeout_ms);
	if (fd < 0)
		return fd;
	n = (int)ironos_net_recv(fd, resp, max, timeout_ms);
	(void)ironos_net_close(fd);
	if (n <= 0)
		return n < 0 ? n : 0;
	total = n;
	return total;
}

int net_udp_send(u32 ip, u16 dport, u16 sport, const void *data, u32 len)
{
	(void)ip; (void)dport; (void)sport; (void)data; (void)len;
	return -ENOSYS;
}

int net_udp_recv(u32 *ip, u16 *port, void *buf, u32 max, u32 timeout_ms)
{
	(void)ip; (void)port; (void)buf; (void)max; (void)timeout_ms;
	return -ENOSYS;
}

void net_udp_flush(void)
{
}

int net_dns_lookup(const char *name, u32 *out_ip, u32 timeout_ms)
{
	(void)timeout_ms;
	if (!name || !out_ip)
		return -EINVAL;
	return (int)ironos_net_dns(name, (unsigned int *)out_ip);
}

int net_ipv6_parse(const char *text, u8 addr[16])
{
	u16 words[8];
	int nw = 0;
	int gap = -1;
	const char *p = text;

	memset(addr, 0, 16);
	if (!text)
		return -EINVAL;
	if (p[0] == ':' && p[1] == ':') {
		gap = 0;
		p += 2;
	}
	while (*p) {
		u32 v = 0;
		int digits = 0;

		if (*p == ':') {
			p++;
			if (*p == ':' && gap < 0) {
				gap = nw;
				p++;
				continue;
			}
			if (!*p)
				break;
		}
		while ((*p >= '0' && *p <= '9') ||
		       (*p >= 'a' && *p <= 'f') ||
		       (*p >= 'A' && *p <= 'F')) {
			char c = *p++;
			u32 d = c >= '0' && c <= '9' ? (u32)(c - '0') :
				(u32)((c | 32) - 'a' + 10);

			v = (v << 4) | d;
			digits++;
			if (digits > 4)
				return -EINVAL;
		}
		if (!digits || nw >= 8)
			return -EINVAL;
		words[nw++] = (u16)v;
		if (*p && *p != ':')
			return -EINVAL;
	}
	if (gap >= 0) {
		int zeros = 8 - nw;
		u8 tmp[16];
		int i, j = 0;

		if (zeros < 0)
			return -EINVAL;
		for (i = 0; i < gap; i++) {
			tmp[j++] = (u8)(words[i] >> 8);
			tmp[j++] = (u8)words[i];
		}
		for (i = 0; i < zeros; i++) {
			tmp[j++] = 0;
			tmp[j++] = 0;
		}
		for (i = gap; i < nw; i++) {
			tmp[j++] = (u8)(words[i] >> 8);
			tmp[j++] = (u8)words[i];
		}
		memcpy(addr, tmp, 16);
		return 0;
	}
	if (nw != 8)
		return -EINVAL;
	for (int i = 0; i < 8; i++) {
		addr[i * 2] = (u8)(words[i] >> 8);
		addr[i * 2 + 1] = (u8)words[i];
	}
	return 0;
}

int net_ipv6_format(const u8 addr[16], char *buf, u32 size)
{
	int i;
	size_t used = 0;

	if (!buf || !size)
		return -EINVAL;
	buf[0] = '\0';
	for (i = 0; i < 8; i++) {
		u32 w = ((u32)addr[i * 2] << 8) | addr[i * 2 + 1];
		int n;

		n = snprintf(buf + used, size > used ? size - used : 0,
			     i ? ":%x" : "%x", (unsigned int)w);
		if (n < 0)
			return -EINVAL;
		used += (size_t)n;
	}
	return 0;
}

int net_ipv6_ping(const u8 addr[16], u32 count)
{
	(void)addr;
	(void)count;
	return 0;
}

void net_ipv6_local(u8 addr[16])
{
	memset(addr, 0, 16);
	addr[0] = 0xfe;
	addr[1] = 0x80;
}
