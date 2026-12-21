/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ACPI table discovery and shutdown/reset.  The kernel keeps the firmware
 * identity map, so physical table addresses can be read directly.
 */
#include <asm/io.h>
#include <kernel/acpi.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

struct acpi_rsdp {
	u8 signature[8];
	u8 checksum;
	u8 oem_id[6];
	u8 revision;
	u32 rsdt_address;
	u32 length;
	u64 xsdt_address;
	u8 extended_checksum;
	u8 reserved[3];
} __attribute__((packed));

#define ACPI_PM1_EN 1u

static u32 pm1a_cnt;
static u32 pm1b_cnt;
static u8 pm1_cnt_len;
static int s5_typ_a = -1;
static int s5_typ_b = -1;
static int s3_typ_a = -1;
static int s3_typ_b = -1;
static u32 pm1a_evt;
static u8 pm1_evt_len;
static u8 reset_space;
static u64 reset_addr;
static u8 reset_value;
static u8 reset_width;
static int reset_supported;
static int acpi_ok;

extern u64 acpi_rsdp_hint;

static int checksum_ok(const u8 *data, size_t length)
{
	u8 sum = 0;
	size_t i;

	for (i = 0; i < length; i++)
		sum = (u8)(sum + data[i]);
	return sum == 0;
}

static const struct acpi_rsdp *find_rsdp(void)
{
	static const struct acpi_rsdp *found;
	static int searched;
	u64 ebda = 0;
	u64 start;
	u64 end;

	if (searched)
		return found;
	searched = 1;
	if (acpi_rsdp_hint) {
		const struct acpi_rsdp *hint =
			(const struct acpi_rsdp *)(uintptr_t)acpi_rsdp_hint;

		if (!memcmp(hint->signature, "RSD PTR ", 8) &&
		    checksum_ok((const u8 *)hint, 20)) {
			found = hint;
			return found;
		}
	}
	ebda = (u64)(*(const u16 *)(uintptr_t)0x40e) << 4;
	for (u64 base = 0; base < 2; base++) {
		start = base ? 0xe0000 : ebda;
		end = base ? 0x100000 : ebda + 1024;
		if (!start || end > 0x100000)
			continue;
		for (u64 addr = start; addr + 20 <= end; addr += 16) {
			const struct acpi_rsdp *rsdp =
				(const struct acpi_rsdp *)(uintptr_t)addr;

			if (memcmp(rsdp->signature, "RSD PTR ", 8) ||
			    !checksum_ok((const u8 *)rsdp, 20))
				continue;
			if (rsdp->revision >= 2 && rsdp->length >= 36 &&
			    !checksum_ok((const u8 *)rsdp, 36))
				continue;
			found = rsdp;
			return found;
		}
	}
	return NULL;
}

static const u8 *find_table(const char *signature)
{
	const struct acpi_rsdp *rsdp = find_rsdp();
	u64 root_addr;
	int xsdt;
	const u8 *root;
	u32 length;
	size_t entry_size;
	u32 count;

	if (!rsdp)
		return NULL;
	xsdt = rsdp->revision >= 2 && rsdp->xsdt_address;
	root_addr = xsdt ? rsdp->xsdt_address : rsdp->rsdt_address;
	if (!root_addr)
		return NULL;
	root = (const u8 *)(uintptr_t)root_addr;
	if (memcmp(root, xsdt ? "XSDT" : "RSDT", 4))
		return NULL;
	length = *(const u32 *)(root + 4);
	if (length < 36)
		return NULL;
	entry_size = xsdt ? 8 : 4;
	count = (length - 36) / (u32)entry_size;
	for (u32 i = 0; i < count; i++) {
		u64 addr = xsdt ?
			*(const u64 *)(root + 36 + i * 8) :
			*(const u32 *)(root + 36 + i * 4);
		const u8 *table = (const u8 *)(uintptr_t)addr;

		if (addr && !memcmp(table, signature, 4))
			return table;
	}
	return NULL;
}

static int aml_integer(const u8 *p, const u8 *end, u64 *value,
		       const u8 **next)
{
	if (p >= end)
		return -1;
	switch (*p) {
	case 0x00:
		*value = 0;
		*next = p + 1;
		return 0;
	case 0x01:
		*value = 1;
		*next = p + 1;
		return 0;
	case 0x0a:
		if (p + 2 > end)
			return -1;
		*value = p[1];
		*next = p + 2;
		return 0;
	case 0x0b:
		if (p + 3 > end)
			return -1;
		*value = (u64)p[1] | ((u64)p[2] << 8);
		*next = p + 3;
		return 0;
	case 0x0c:
		if (p + 5 > end)
			return -1;
		*value = (u64)p[1] | ((u64)p[2] << 8) |
			 ((u64)p[3] << 16) | ((u64)p[4] << 24);
		*next = p + 5;
		return 0;
	case 0x0e:
		if (p + 9 > end)
			return -1;
		*value = 0;
		for (int i = 0; i < 8; i++)
			*value |= (u64)p[1 + i] << (8 * i);
		*next = p + 9;
		return 0;
	default:
		return -1;
	}
}

static const u8 *skip_pkg_length(const u8 *p, const u8 *end, u32 *length)
{
	u8 lead;
	u32 value;
	int bytes;

	if (p >= end)
		return NULL;
	lead = *p++;
	bytes = lead >> 6;
	if (bytes == 0) {
		*length = lead & 0x3f;
		return p;
	}
	if (p + bytes > end)
		return NULL;
	value = lead & 0x0f;
	for (int i = 0; i < bytes; i++)
		value |= (u32)p[i] << (4 + 8 * i);
	*length = value;
	return p + bytes;
}

static void parse_s5(const u8 *dsdt, u32 length)
{
	const u8 *end = dsdt + length;

	for (const u8 *p = dsdt; p + 6 < end; p++) {
		const u8 *q;
		const u8 *pkg_end;
		u32 pkg_len;
		u64 a, b;
		const u8 *next;

		if (p[0] != 0x08 || memcmp(p + 1, "_S5_", 4))
			continue;
		q = p + 5;
		if (q >= end || *q != 0x12)
			continue;
		q = skip_pkg_length(q + 1, end, &pkg_len);
		if (!q || q >= end)
			continue;
		pkg_end = q + pkg_len;
		if (pkg_end > end)
			pkg_end = end;
		q++; /* NumElements */
		if (aml_integer(q, pkg_end, &a, &next) < 0)
			continue;
		q = next;
		if (aml_integer(q, pkg_end, &b, &next) < 0)
			continue;
		s5_typ_a = (int)(a & 7);
		s5_typ_b = (int)(b & 7);
		printk("acpi: _S5 SLP_TYP %d/%d\n", s5_typ_a, s5_typ_b);
		return;
	}
}

static void parse_s3(const u8 *dsdt, u32 length)
{
	const u8 *end = dsdt + length;

	for (const u8 *p = dsdt; p + 6 < end; p++) {
		const u8 *q;
		const u8 *pkg_end;
		u32 pkg_len;
		u64 a, b;
		const u8 *next;

		if (p[0] != 0x08 || memcmp(p + 1, "_S3_", 4))
			continue;
		q = p + 5;
		if (q >= end || *q != 0x12)
			continue;
		q = skip_pkg_length(q + 1, end, &pkg_len);
		if (!q || q >= end)
			continue;
		pkg_end = q + pkg_len;
		if (pkg_end > end)
			pkg_end = end;
		q++;
		if (aml_integer(q, pkg_end, &a, &next) < 0)
			continue;
		q = next;
		if (aml_integer(q, pkg_end, &b, &next) < 0)
			continue;
		s3_typ_a = (int)(a & 7);
		s3_typ_b = (int)(b & 7);
		printk("acpi: _S3 SLP_TYP %d/%d\n", s3_typ_a, s3_typ_b);
		return;
	}
}

static int generic_read(const u8 *reg, u64 *addr)
{
	u8 space = reg[0];
	u8 width = reg[1];
	u8 offset = reg[2];
	u8 access = reg[3];

	*addr = *(const u64 *)(reg + 4);
	if (!width || offset)
		return -1;
	(void)access;
	if (space != 0 && space != 1)
		return -1;
	return 0;
}

static void write_generic(u8 space, u64 addr, u32 value, u8 width)
{
	if (!addr)
		return;
	if (space == 0) {
		if (width <= 8)
			*(volatile u8 *)(uintptr_t)addr = (u8)value;
		else if (width <= 16)
			*(volatile u16 *)(uintptr_t)addr = (u16)value;
		else if (width <= 32)
			*(volatile u32 *)(uintptr_t)addr = (u32)value;
		else
			*(volatile u64 *)(uintptr_t)addr = value;
		return;
	}
	if (addr > 0xffff)
		return;
	if (width <= 8)
		outb((u8)value, (u16)addr);
	else if (width <= 16)
		outw((u16)value, (u16)addr);
	else
		outl(value, (u16)addr);
}

int acpi_init(void)
{
	const u8 *fadt = find_table("FACP");
	u64 dsdt_addr = 0;
	const u8 *dsdt;
	u32 dsdt_len;
	u32 fadt_len;

	memset(&pm1a_cnt, 0, sizeof(pm1a_cnt));
	if (!fadt) {
		printk("acpi: FADT not found\n");
		return -1;
	}
	fadt_len = *(const u32 *)(fadt + 4);
	if (fadt_len < 116) {
		printk("acpi: FADT too short (%u)\n", fadt_len);
		return -1;
	}
	pm1a_cnt = *(const u32 *)(fadt + 64);
	pm1b_cnt = *(const u32 *)(fadt + 68);
	pm1_cnt_len = fadt[89];
	pm1a_evt = *(const u32 *)(fadt + 56);
	pm1_evt_len = fadt[88];
	if (fadt_len >= 148)
		dsdt_addr = *(const u64 *)(fadt + 140);
	if (!dsdt_addr)
		dsdt_addr = *(const u32 *)(fadt + 40);
	if (fadt_len >= 129) {
		const u8 *reset_reg = fadt + 116;
		u32 flags = *(const u32 *)(fadt + 112);

		reset_value = fadt[128];
		reset_width = reset_reg[1];
		reset_space = reset_reg[0];
		reset_supported = !!(flags & (1u << 10));
		if (generic_read(reset_reg, &reset_addr) < 0)
			reset_supported = 0;
	}
	if (dsdt_addr) {
		dsdt = (const u8 *)(uintptr_t)dsdt_addr;
		dsdt_len = *(const u32 *)(dsdt + 4);
		if (dsdt_len >= 36 && !memcmp(dsdt, "DSDT", 4) &&
		    checksum_ok(dsdt, dsdt_len)) {
			parse_s5(dsdt, dsdt_len);
			parse_s3(dsdt, dsdt_len);
		}
	}
	if (pm1a_evt && pm1_evt_len >= 2) {
		u16 en_addr = (u16)(pm1a_evt + pm1_evt_len / 2);

		outw(1u << 8, (u16)pm1a_evt);
		outw((u16)(inw(en_addr) | (1u << 8)), en_addr);
		printk("acpi: power button enabled\n");
	}
	acpi_ok = pm1a_cnt && s5_typ_a >= 0;
	printk("acpi: pm1a 0x%x len %u, s5 %d/%d, reset %s\n",
	       pm1a_cnt, pm1_cnt_len, s5_typ_a, s5_typ_b,
	       reset_supported ? "supported" : "unavailable");
	return acpi_ok ? 0 : -1;
}

int acpi_available(void)
{
	return acpi_ok;
}

int acpi_poweroff(void)
{
	u16 value;

	if (!acpi_ok)
		return -1;
	/* PM1_CNT is a 16-bit register even when FADT reports a wider block. */
	value = (u16)((s5_typ_a << 10) | (1u << 13) | ACPI_PM1_EN);
	if (pm1_cnt_len < 2)
		return -1;
	outw(value, (u16)pm1a_cnt);
	if (pm1b_cnt) {
		value = (u16)((s5_typ_b << 10) | (1u << 13) | ACPI_PM1_EN);
		outw(value, (u16)pm1b_cnt);
	}
	return 0;
}

int acpi_reboot(void)
{
	if (reset_supported && reset_addr) {
		write_generic(reset_space, reset_addr, reset_value, reset_width);
		return 0;
	}
	return -1;
}

int acpi_poll_power_button(void)
{
	u16 sts;

	if (!pm1a_evt || pm1_evt_len < 2)
		return 0;
	sts = inw((u16)pm1a_evt);
	if (!(sts & (1u << 8)))
		return 0;
	outw(1u << 8, (u16)pm1a_evt);
	return 1;
}

int acpi_s3_sleep(void)
{
	u16 value;

	if (s3_typ_a < 0 || !pm1a_cnt || pm1_cnt_len < 2)
		return -1;
	if (pm1a_evt && pm1_evt_len >= 2)
		outw((u16)(inw((u16)pm1a_evt) | (1u << 15)), (u16)pm1a_evt);
	value = (u16)((s3_typ_a << 10) | (1u << 13) | ACPI_PM1_EN);
	outw(value, (u16)pm1a_cnt);
	if (pm1b_cnt) {
		value = (u16)((s3_typ_b << 10) | (1u << 13) | ACPI_PM1_EN);
		outw(value, (u16)pm1b_cnt);
	}
	for (;;)
		__asm__ volatile("hlt");
	return 0;
}
