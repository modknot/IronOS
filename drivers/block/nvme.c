/* SPDX-License-Identifier: GPL-2.0 */
#include <asm/io.h>
#include <kernel/mm.h>
#include <kernel/nvme.h>
#include <kernel/printk.h>
#include <kernel/string.h>
#include <kernel/types.h>

#define NVME_PCI_CLASS 0x010802
#define NVME_ADMIN_QUEUE 16
#define NVME_IO_QUEUE 16
#define NVME_BOUNCE_SECTORS 8
#define PCI_CONFIG_ADDR 0xcf8
#define PCI_CONFIG_DATA 0xcfc

struct nvme_cmd {
	u8 opc;
	u8 flags;
	u16 cid;
	u32 nsid;
	u64 rsvd2;
	u64 mptr;
	u64 prp1;
	u64 prp2;
	u32 cdw10;
	u32 cdw11;
	u32 cdw12;
	u32 cdw13;
	u32 cdw14;
	u32 cdw15;
} __attribute__((packed));

struct nvme_cqe {
	u32 result;
	u32 rsvd;
	u16 sq_head;
	u16 sq_id;
	u16 cid;
	u16 status;
} __attribute__((packed));

static volatile u32 *nvme_regs;
static struct nvme_cmd *admin_sq;
static struct nvme_cqe *admin_cq;
static struct nvme_cmd *io_sq;
static struct nvme_cqe *io_cq;
static u8 *identify_buf;
static u8 *bounce_buf;
static u64 admin_sq_phys;
static u64 admin_cq_phys;
static u64 io_sq_phys;
static u64 io_cq_phys;
static u64 identify_phys;
static u64 bounce_phys;
static u32 sq_tail[2];
static u32 cq_head[2];
static u8 cq_phase[2] = { 1, 1 };
static u16 next_cid = 1;
static int nvme_ready_flag;
static u64 nvme_sector_count;

static u32 nvme_read32(u32 off)
{
	return nvme_regs[off / 4];
}

static void nvme_write32(u32 off, u32 value)
{
	nvme_regs[off / 4] = value;
}

static u64 nvme_read64(u32 off)
{
	u64 lo = nvme_read32(off);
	u64 hi = nvme_read32(off + 4);

	return lo | (hi << 32);
}

static void nvme_write64(u32 off, u64 value)
{
	nvme_write32(off, (u32)value);
	nvme_write32(off + 4, (u32)(value >> 32));
}

static u32 pci_read32(u8 bus, u8 dev, u8 func, u8 off)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	return inl(PCI_CONFIG_DATA);
}

static void pci_write32(u8 bus, u8 dev, u8 func, u8 off, u32 val)
{
	u32 addr = 0x80000000UL | ((u32)bus << 16) | ((u32)dev << 11) |
		   ((u32)func << 8) | (off & 0xfc);

	outl(addr, PCI_CONFIG_ADDR);
	outl(val, PCI_CONFIG_DATA);
}

static u64 find_nvme(u8 *bus_out, u8 *dev_out, u8 *func_out)
{
	unsigned int bus, dev, func;

	for (bus = 0; bus < 256; bus++) {
		for (dev = 0; dev < 32; dev++) {
			for (func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)dev,
						    (u8)func, 0);
				u32 cls;
				u64 bar;

				if (id == 0 || id == 0xffffffff)
					continue;
				cls = pci_read32((u8)bus, (u8)dev, (u8)func,
						 0x08) >> 8;
				if (cls != NVME_PCI_CLASS)
					continue;
				{
					u32 b0 = pci_read32((u8)bus, (u8)dev,
							    (u8)func, 0x10);
					u32 type = (b0 >> 1) & 3;

					if (!b0 || (b0 & 1))
						continue;
					if (type == 0) {
						bar = b0 & ~0xfULL;
					} else if (type == 2) {
						u32 hi = pci_read32((u8)bus, (u8)dev,
								    (u8)func, 0x14);

						bar = (b0 & ~0xfULL) |
						      ((u64)hi << 32);
					} else {
						continue;
					}
				}
				*bus_out = (u8)bus;
				*dev_out = (u8)dev;
				*func_out = (u8)func;
				return bar;
			}
		}
	}
	return 0;
}

static int nvme_wait_ready(int enable)
{
	u32 i;

	for (i = 0; i < 2000000; i++) {
		u32 csts = nvme_read32(0x1c);

		if (enable ? (csts & 1) : !(csts & 1))
			return 0;
	}
	return -1;
}

static int nvme_submit(u32 qid, struct nvme_cmd *cmd)
{
	struct nvme_cmd *sq = qid ? io_sq : admin_sq;
	volatile struct nvme_cqe *cq =
		(volatile struct nvme_cqe *)(qid ? io_cq : admin_cq);
	u32 tail = sq_tail[qid];
	u32 head = cq_head[qid];
	u32 phase = cq_phase[qid];
	u32 dstrd = (u32)((nvme_read64(0) >> 32) & 0xf);
	u32 stride = 4u << dstrd;
	u32 i;

	memset(&sq[tail], 0, sizeof(sq[tail]));
	sq[tail] = *cmd;
	sq[tail].cid = next_cid++;
	tail = (tail + 1) % (qid ? NVME_IO_QUEUE : NVME_ADMIN_QUEUE);
	sq_tail[qid] = tail;
	__asm__ volatile("mfence" ::: "memory");
	nvme_write32(0x1000 + (2 * qid) * stride, tail);
	for (i = 0; i < 4000000; i++) {
		u16 status = cq[head].status;
		volatile u32 spin = 0;

		(void)spin;

		if ((status & 1) == phase) {
			u16 code = (u16)((status >> 1) & 0x7ff);

			cq_head[qid] = (head + 1) %
				      (qid ? NVME_IO_QUEUE : NVME_ADMIN_QUEUE);
			if (cq_head[qid] == 0)
				cq_phase[qid] ^= 1;
			nvme_write32(0x1000 + (2 * qid + 1) * stride,
				     cq_head[qid]);
			if (code)
				printk("nvme: command %u failed status %u\n",
				       (unsigned int)cmd->opc,
				       (unsigned int)code);
			return code ? -1 : 0;
		}
	}
	printk("nvme: command %u timed out\n", (unsigned int)cmd->opc);
	return -1;
}

static int nvme_admin_identify(u32 nsid, u32 cns, u8 *buf)
{
	struct nvme_cmd cmd;

	memset(&cmd, 0, sizeof(cmd));
	cmd.opc = 0x06;
	cmd.nsid = nsid;
	cmd.prp1 = identify_phys;
	cmd.cdw10 = cns;
	return nvme_submit(0, &cmd);
}

static int nvme_create_io_queues(void)
{
	struct nvme_cmd cmd;

	memset(&cmd, 0, sizeof(cmd));
	cmd.opc = 0x05;
	cmd.prp1 = io_cq_phys;
	cmd.cdw10 = ((NVME_IO_QUEUE - 1) << 16) | 1;
	cmd.cdw11 = 1;
	if (nvme_submit(0, &cmd) < 0)
		return -1;
	memset(&cmd, 0, sizeof(cmd));
	cmd.opc = 0x01;
	cmd.prp1 = io_sq_phys;
	cmd.cdw10 = ((NVME_IO_QUEUE - 1) << 16) | 1;
	cmd.cdw11 = 1 | (1u << 16);
	return nvme_submit(0, &cmd);
}

int nvme_init(void)
{
	u8 bus = 0, dev = 0, func = 0;
	u64 bar;
	u64 caps;
	u32 cmd;
	u32 cc;
	int i;

	nvme_ready_flag = 0;
	bar = find_nvme(&bus, &dev, &func);
	if (!bar)
		return -1;
	if (kernel_map_mmio(bar, 0x2000) != 0) {
		printk("nvme: cannot map BAR %llx\n", (unsigned long long)bar);
		return -1;
	}
	nvme_regs = (volatile u32 *)(uintptr_t)bar;
	cmd = pci_read32(bus, dev, func, 0x04);
	pci_write32(bus, dev, func, 0x04, cmd | 0x6);
	caps = nvme_read64(0);
	if ((u32)(caps & 0xffff) + 1 < NVME_ADMIN_QUEUE ||
	    (u32)(caps & 0xffff) + 1 < NVME_IO_QUEUE)
		return -1;

	admin_sq_phys = alloc_pages(1);
	admin_cq_phys = alloc_pages(1);
	io_sq_phys = alloc_pages(1);
	io_cq_phys = alloc_pages(1);
	identify_phys = alloc_pages(1);
	bounce_phys = alloc_pages(1);
	if (!admin_sq_phys || !admin_cq_phys || !io_sq_phys ||
	    !io_cq_phys || !identify_phys || !bounce_phys)
		return -1;
	admin_sq = (struct nvme_cmd *)(uintptr_t)admin_sq_phys;
	admin_cq = (struct nvme_cqe *)(uintptr_t)admin_cq_phys;
	io_sq = (struct nvme_cmd *)(uintptr_t)io_sq_phys;
	io_cq = (struct nvme_cqe *)(uintptr_t)io_cq_phys;
	identify_buf = (u8 *)(uintptr_t)identify_phys;
	bounce_buf = (u8 *)(uintptr_t)bounce_phys;
	memset(admin_sq, 0, 4096);
	memset(admin_cq, 0, 4096);
	memset(io_sq, 0, 4096);
	memset(io_cq, 0, 4096);
	memset(identify_buf, 0, 4096);
	memset(bounce_buf, 0, 4096);

	cc = nvme_read32(0x14);
	if (cc & 1) {
		nvme_write32(0x14, cc & ~1u);
		(void)nvme_wait_ready(0);
	}
	nvme_write32(0x24, ((NVME_ADMIN_QUEUE - 1) << 16) |
				(NVME_ADMIN_QUEUE - 1));
	nvme_write64(0x28, admin_sq_phys);
	nvme_write64(0x30, admin_cq_phys);
	nvme_write32(0x14, (6u << 16) | (4u << 20) | 1u);
	if (nvme_wait_ready(1) < 0) {
		printk("nvme: controller did not become ready\n");
		return -1;
	}
	if (nvme_admin_identify(0, 1, identify_buf) < 0)
		return -1;
	memset(identify_buf, 0, 4096);
	if (nvme_admin_identify(1, 0, identify_buf) < 0)
		return -1;
	memcpy(&nvme_sector_count, identify_buf, sizeof(nvme_sector_count));
	if (!nvme_sector_count)
		return -1;
	if (nvme_create_io_queues() < 0)
		return -1;
	{
		u32 lbads = (identify_buf[128 + 2] | ((u32)identify_buf[128 + 3] << 8));

		if (lbads != 9)
			printk("nvme: warning LBA format %u bytes, assuming 512\n",
			       1u << (lbads & 0xff));
	}
	nvme_ready_flag = 1;
	printk("nvme: disk %llu sectors (%llu MiB)\n",
	       (unsigned long long)nvme_sector_count,
	       (unsigned long long)(nvme_sector_count >> 11));
	return 0;
}

int nvme_flush(void)
{
	struct nvme_cmd cmd;

	if (!nvme_ready_flag)
		return -1;
	memset(&cmd, 0, sizeof(cmd));
	cmd.opc = 0x00;
	cmd.nsid = 1;
	return nvme_submit(1, &cmd);
}

void nvme_print_info(void)
{
	if (!nvme_ready_flag)
		printk("nvme: not present\n");
	else
		printk("nvme: %llu sectors\n",
		       (unsigned long long)nvme_sector_count);
}

int nvme_ready(void)
{
	return nvme_ready_flag;
}

u64 nvme_sectors(void)
{
	return nvme_ready_flag ? nvme_sector_count : 0;
}

int nvme_read(u64 lba, u32 count, void *buf)
{
	u8 *out = buf;

	if (!nvme_ready_flag || !count || !buf || lba + count > nvme_sector_count)
		return -1;
	while (count) {
		u32 chunk = count > NVME_BOUNCE_SECTORS ?
			    NVME_BOUNCE_SECTORS : count;
		struct nvme_cmd cmd;

		memset(&cmd, 0, sizeof(cmd));
		cmd.opc = 0x02;
		cmd.nsid = 1;
		cmd.prp1 = bounce_phys;
		cmd.cdw10 = (u32)lba;
		cmd.cdw11 = (u32)(lba >> 32);
		cmd.cdw12 = chunk - 1;
		if (nvme_submit(1, &cmd) < 0)
			return -1;
		memcpy(out, bounce_buf, (size_t)chunk * 512);
		out += (size_t)chunk * 512;
		lba += chunk;
		count -= chunk;
	}
	return 0;
}

int nvme_write(u64 lba, u32 count, const void *buf)
{
	const u8 *in = buf;

	if (!nvme_ready_flag || !count || !buf || lba + count > nvme_sector_count)
		return -1;
	while (count) {
		u32 chunk = count > NVME_BOUNCE_SECTORS ?
			    NVME_BOUNCE_SECTORS : count;
		struct nvme_cmd cmd;

		memcpy(bounce_buf, in, (size_t)chunk * 512);
		__asm__ volatile("mfence" ::: "memory");
		memset(&cmd, 0, sizeof(cmd));
		cmd.opc = 0x01;
		cmd.nsid = 1;
		cmd.prp1 = bounce_phys;
		cmd.cdw10 = (u32)lba;
		cmd.cdw11 = (u32)(lba >> 32);
		cmd.cdw12 = chunk - 1;
		if (nvme_submit(1, &cmd) < 0)
			return -1;
		in += (size_t)chunk * 512;
		lba += chunk;
		count -= chunk;
	}
	return 0;
}
