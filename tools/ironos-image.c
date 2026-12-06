/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Host-side image builder.  This is intentionally a C-only replacement
 * for the old Python helper: it emits the same MBR/FAT32/WAL layout
 * without invoking mkfs, fsutil or a scripting runtime.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#define SEC 512
#define RESERVED 32
#define FATS 2
#define SPC 1
#define WAL_RESERVE 2048
#define WAL_MAGIC "IRONWAL1"
#define MAN_MAGIC "IRONMAN1"

struct node {
	char name[13];
	u8 *data;
	u32 size;
	u32 cluster;
	int dir;
	struct node *child;
	struct node *next;
};

struct volume {
	u32 total;
	u32 hidden;
	u32 fat_sectors;
	u32 data_start;
	u32 total_clusters;
	u32 next_cluster;
	u8 *image;
	u32 *fat;
};

static void put16(u8 *p, u16 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
}

static void put32(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}

static u32 crc32(const u8 *p, u32 n)
{
	u32 c = 0xffffffff;
	int k;

	while (n--) {
		c ^= *p++;
		for (k = 0; k < 8; k++)
			c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
	}
	return ~c;
}

static void name11(const char *name, u8 out[11])
{
	int i = 0, j;
	const char *dot = strchr(name, '.');

	memset(out, ' ', 11);
	if (!strcmp(name, ".")) {
		out[0] = '.';
		return;
	}
	if (!strcmp(name, "..")) {
		out[0] = out[1] = '.';
		return;
	}
	for (; name[i] && name + i != dot && i < 8; i++) {
		char c = name[i];

		if (c >= 'a' && c <= 'z')
			c = c - 'a' + 'A';
		out[i] = (u8)c;
	}
	if (dot && dot[1]) {
		name = dot + 1;
		for (j = 8; name[j - 8] && j < 11; j++) {
			char c = name[j - 8];

			if (c >= 'a' && c <= 'z')
				c = c - 'a' + 'A';
			out[j] = (u8)c;
		}
	}
}

static void volume_init(struct volume *v, u32 total, u32 hidden)
{
	u32 need;

	memset(v, 0, sizeof(*v));
	v->total = total;
	v->hidden = hidden;
	v->fat_sectors = 1;
	while (1) {
		u32 clusters = (total - (RESERVED + FATS * v->fat_sectors)) / SPC;

		need = ((clusters + 2) * 4 + SEC - 1) / SEC;
		if (need <= v->fat_sectors)
			break;
		v->fat_sectors = need;
	}
	v->data_start = RESERVED + FATS * v->fat_sectors;
	v->total_clusters = (total - v->data_start) / SPC;
	v->next_cluster = 2;
	v->image = calloc(1, (size_t)total * SEC);
	v->fat = calloc(v->fat_sectors, SEC);
	if (!v->image || !v->fat) {
		fprintf(stderr, "out of memory\n");
		exit(1);
	}
	v->fat[0] = 0x0ffffff8;
	v->fat[1] = 0x0fffffff;
	v->fat[2] = 0x0fffffff;
}

static u32 v_alloc(struct volume *v)
{
	u32 c = v->next_cluster++;

	v->fat[c] = 0x0fffffff;
	return c;
}

static u32 v_off(struct volume *v, u32 c)
{
	return (v->data_start + (c - 2) * SPC) * SEC;
}

static void v_file(struct volume *v, u8 *data, u32 size, u32 *first)
{
	u32 count = (size + SPC * SEC - 1) / (SPC * SEC);
	u32 c, i;

	if (!size) {
		*first = 0;
		return;
	}
	*first = v_alloc(v);
	c = *first;
	for (i = 0; i < count; i++) {
		if (i + 1 < count)
			v->fat[c] = c + 1;
		else
			v->fat[c] = 0x0fffffff;
		c++;
	}
	v->next_cluster += count - 1;
	memcpy(v->image + v_off(v, *first), data, size);
}

static void v_dirent(u8 *e, const char *name, u8 attr, u32 cluster, u32 size)
{
	u8 n[11];

	name11(name, n);
	memset(e, 0, 32);
	memcpy(e, n, 11);
	e[11] = attr;
	put16(e + 20, (u16)(cluster >> 16));
	put16(e + 26, (u16)cluster);
	put32(e + 28, size);
}

static void v_build_dir(struct volume *v, struct node *n, u32 parent, int slot)
{
	u8 *base;
	struct node *c = n->child;

	n->cluster = v_alloc(v);
	base = v->image + v_off(v, n->cluster);
	v_dirent(base, ".", 0x10, n->cluster, 0);
	v_dirent(base + 32, "..", 0x10, parent, 0);
	while (c) {
		if (c->dir) {
			v_build_dir(v, c, n->cluster, 2);
			v_dirent(base + slot * 32, c->name, 0x10, c->cluster, 0);
		} else {
			u32 first;

			v_file(v, c->data, c->size, &first);
			v_dirent(base + slot * 32, c->name, 0x20, first, c->size);
		}
		slot++;
		c = c->next;
	}
}

static void v_write_bpb(struct volume *v)
{
	u8 *b = v->image;

	b[0] = 0xeb;
	b[1] = 0x3c;
	b[2] = 0x90;
	memcpy(b + 3, "IRONOS  ", 8);
	put16(b + 11, SEC);
	b[13] = SPC;
	put16(b + 14, RESERVED);
	b[16] = FATS;
	put16(b + 17, 0);
	b[21] = 0xf8;
	put16(b + 24, 32);
	put16(b + 26, 64);
	put32(b + 28, v->hidden);
	put32(b + 32, v->total);
	put32(b + 36, v->fat_sectors);
	put32(b + 44, 2);
	put16(b + 48, 1);
	put16(b + 50, 6);
	b[64] = 0x80;
	b[66] = 0x29;
	put32(b + 67, 0x12345678);
	memcpy(b + 71, "IRONOS     ", 11);
	memcpy(b + 82, "FAT32   ", 8);
	b[510] = 0x55;
	b[511] = 0xaa;

	memcpy(v->image + RESERVED * SEC, v->fat, v->fat_sectors * SEC);
	memcpy(v->image + (RESERVED + v->fat_sectors) * SEC, v->fat,
	       v->fat_sectors * SEC);

	/* FSInfo: free count is not critical for the firmware. */
	memcpy(v->image + 1 * SEC, "RRAA", 4);
	put32(v->image + 1 * SEC + 0x1e4, 0xffffffff);
	put32(v->image + 1 * SEC + 0x1e8, 0xffffffff);
	put32(v->image + 1 * SEC + 0x1fc, 0xaa550000);
}

static void v_emit(struct volume *v)
{
	v_write_bpb(v);
}

static void node_add(struct node *parent, struct node *n)
{
	struct node **p = &parent->child;

	while (*p)
		p = &(*p)->next;
	*p = n;
}

static struct node *mknode(const char *name, int dir, const u8 *data, u32 size)
{
	struct node *n = calloc(1, sizeof(*n));

	strncpy(n->name, name, 12);
	n->dir = dir;
	if (!dir && data) {
		n->data = malloc(size);
		memcpy(n->data, data, size);
		n->size = size;
	}
	return n;
}

static u8 *readfile(const char *path, u32 *size)
{
	FILE *f = fopen(path, "rb");
	u8 *p;
	long n;

	if (!f) {
		fprintf(stderr, "open %s: %s\n", path, strerror(errno));
		exit(1);
	}
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	rewind(f);
	p = malloc((size_t)n);
	if (fread(p, 1, (size_t)n, f) != (size_t)n) {
		fprintf(stderr, "read %s\n", path);
		exit(1);
	}
	fclose(f);
	*size = (u32)n;
	return p;
}

static void manifest_bytes(u8 *h, u32 seq, char active, char target,
			   char previous, int confirmed, u32 boot_id,
			   u32 a_size, u32 b_size)
{
	memset(h, 0, 512);
	memcpy(h, MAN_MAGIC, 8);
	put32(h + 8, 1);
	put32(h + 12, seq);
	h[16] = (u8)active;
	h[17] = (u8)target;
	h[18] = (u8)previous;
	h[19] = confirmed ? 1 : 0;
	h[20] = 0;
	h[21] = 2;
	put32(h + 24, boot_id);
	put32(h + 28, crc32(h, 28));
	put32(h + 32, a_size);
	put32(h + 36, b_size);
}

static void wal_header(u8 *h, u64 journal_lba)
{
	memset(h, 0, 512);
	memcpy(h, WAL_MAGIC, 8);
	put32(h + 8, 1);
	put32(h + 12, 512);
	memcpy(h + 16, &journal_lba, 8);
	put32(h + 24, (WAL_RESERVE - 1) / 2 * 2);
	put32(h + 32, 0);
	put32(h + 36, 0);
	put32(h + 44, crc32(h, 44));
}

static void build_esp(const char *path, const char *bootmgr,
		      const char *kernel)
{
	u32 bsz, ksz, seq = 1;
	u8 *bm = readfile(bootmgr, &bsz);
	u8 *k = readfile(kernel, &ksz);
	struct volume v;
	struct node root, efi, boot, ironos, a, b;
	u8 man[512];
	u8 *img;
	FILE *f;

	memset(&root, 0, sizeof(root));
	memset(&efi, 0, sizeof(efi));
	memset(&boot, 0, sizeof(boot));
	memset(&ironos, 0, sizeof(ironos));
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	strcpy(root.name, "");
	strcpy(efi.name, "EFI");
	strcpy(boot.name, "BOOT");
	strcpy(ironos.name, "IRONOS");
	strcpy(a.name, "A");
	strcpy(b.name, "B");
	efi.dir = boot.dir = ironos.dir = a.dir = b.dir = 1;
	node_add(&root, &efi);
	node_add(&efi, &boot);
	node_add(&efi, &ironos);
	node_add(&ironos, &a);
	node_add(&ironos, &b);
	node_add(&boot, mknode("BOOTX64.EFI", 0, bm, bsz));
	node_add(&a, mknode("BOOTX64.EFI", 0, k, ksz));
	node_add(&b, mknode("BOOTX64.EFI", 0, k, ksz));
	manifest_bytes(man, seq, 'A', 'A', 'A', 1, 2, ksz, ksz);
	node_add(&root, mknode("IRONMAN.BIN", 0, man, 512));
	node_add(&root, mknode("IRONMAN.BAK", 0, man, 512));

	volume_init(&v, 131072 - 2048 - 2, 2048);
	v_build_dir(&v, &root, 0, 2);
	v_emit(&v);
	img = calloc(1, 131072 * SEC);
	memcpy(img + 2048 * SEC, v.image, v.total * SEC);
	memcpy(img + (2048 + v.total) * SEC, man, 512);
	memcpy(img + (2048 + v.total + 1) * SEC, man, 512);
	img[0x1be] = 0x80;
	img[0x1bf] = 0xfe;
	img[0x1c0] = 0xff;
	img[0x1c1] = 0xff;
	img[0x1c2] = 0xef;
	img[0x1c3] = 0xfe;
	img[0x1c4] = 0xff;
	img[0x1c5] = 0xff;
	put32(img + 0x1c6, 2048);
	put32(img + 0x1ca, 131072 - 2048);
	img[510] = 0x55;
	img[511] = 0xaa;

	f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "open %s: %s\n", path, strerror(errno));
		exit(1);
	}
	fwrite(img, 1, 131072 * SEC, f);
	fclose(f);
	free(img);
	free(v.image);
	free(v.fat);
	free(bm);
	free(k);
}

static void build_data(const char *path)
{
	struct volume v;
	struct node root;
	u8 req[512], wh[512];
	u8 *img;
	FILE *f;

	memset(&root, 0, sizeof(root));
	node_add(&root, mknode("BOOTREQ.CFG", 0,
			       (const u8 *)"slot=A\nboot_id=2\nattempt=0\n", 30));
	volume_init(&v, 131072 - WAL_RESERVE - 2, 0);
	v_build_dir(&v, &root, 0, 0);
	v_emit(&v);
	img = calloc(1, 131072 * SEC);
	memcpy(img, v.image, v.total * SEC);
	memset(req, 0, 512);
	memcpy(req, "slot=A\nboot_id=2\nattempt=0\n", 30);
	wal_header(wh, (u64)(v.total + 3));
	memcpy(img + v.total * SEC, req, 512);
	memcpy(img + (v.total + 1) * SEC, "", 0);
	memcpy(img + (v.total + 2) * SEC, wh, 512);
	f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "open %s: %s\n", path, strerror(errno));
		exit(1);
	}
	fwrite(img, 1, 131072 * SEC, f);
	fclose(f);
	free(img);
	free(v.image);
	free(v.fat);
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s install --esp ESP --data DATA --bootmgr BOOTMGR --kernel KERNEL\n",
			argv[0]);
		return 1;
	}
	if (!strcmp(argv[1], "install")) {
		const char *esp = NULL, *data = NULL, *bm = NULL, *k = NULL;
		int i;

		for (i = 2; i + 1 < argc; i += 2) {
			if (!strcmp(argv[i], "--esp"))
				esp = argv[i + 1];
			else if (!strcmp(argv[i], "--data"))
				data = argv[i + 1];
			else if (!strcmp(argv[i], "--bootmgr"))
				bm = argv[i + 1];
			else if (!strcmp(argv[i], "--kernel"))
				k = argv[i + 1];
		}
		if (!esp || !data || !bm || !k) {
			fprintf(stderr, "missing argument\n");
			return 1;
		}
		build_esp(esp, bm, k);
		build_data(data);
		printf("installed %s %s\n", esp, data);
		return 0;
	}
	fprintf(stderr, "unknown command\n");
	return 1;
}
