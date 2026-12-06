/*
 * IronOS UEFI entry.
 *
 * The firmware loads this PE image and calls EfiMain.  We paint the
 * framebuffer with our own 8x16 font, take the memory map, exit boot
 * services, hand the usable ranges to bootmem and jump into the kernel
 * proper on a kernel stack.
 */

#include <asm/io.h>
#include <kernel/block.h>
#include <kernel/console.h>
#include <kernel/fat32.h>
#include <kernel/gfx.h>
#include <kernel/gui.h>
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/shell.h>
#include <kernel/types.h>
#include <kernel/vmm.h>

#include "uefi-console.h"

void setup_arch(void);
void timer_init(void);
void keyboard_init(void);
void ps2_mouse_init(void);
void usb_probe(void);
int xhci_init(void);
void xhci_irq_setup(void);
void shell_init(void);
void shell_run(void);

extern int rust_alloc_selftest(void);
extern size_t rust_sysinfo(char *buf, size_t len);

typedef u64 EFI_STATUS;
typedef void *EFI_HANDLE;

typedef struct {
	u64 Signature;
	u32 Revision;
	u32 HeaderSize;
	u32 CRC32;
	u32 Reserved;
} EFI_TABLE_HEADER;

typedef struct {
	u32 a;
	u16 b;
	u16 c;
	u8 d[8];
} GUID;

struct boot_services;

typedef struct {
	EFI_TABLE_HEADER Hdr;
	u16 *FirmwareVendor;
	u32 FirmwareRevision;
	u32 pad0;
	void *ConsoleInHandle;
	void *ConIn;
	void *ConsoleOutHandle;
	void *ConOut;
	void *StandardErrorHandle;
	void *StdErr;
	void *RuntimeServices;
	struct boot_services *BootServices;
} SYSTEM_TABLE;

typedef struct {
	u32 Version;
	u32 HorizontalResolution;
	u32 VerticalResolution;
	u32 PixelFormat;
	u32 PixelInfo[4];
	u32 PixelsPerScanLine;
} GOP_MODE_INFO;

typedef struct {
	u32 MaxMode;
	u32 Mode;
	GOP_MODE_INFO *Info;
	u64 SizeOfInfo;
	u64 FrameBufferBase;
	u64 FrameBufferSize;
} GOP_MODE;

typedef struct {
	void *QueryMode;
	void *SetMode;
	void *Blt;
	GOP_MODE *Mode;
} GOP;

typedef struct {
	u32 Type;
	u32 Pad;
	u64 PhysicalStart;
	u64 VirtualStart;
	u64 NumberOfPages;
	u64 Attribute;
} MEM_DESC;

typedef struct {
	u32 Revision;
	u32 pad0;
	EFI_HANDLE ParentHandle;
	void *SystemTable;
	EFI_HANDLE DeviceHandle;
	void *FilePath;
	void *Reserved;
	u32 LoadOptionsSize;
	u32 pad1;
	void *LoadOptions;
	void *ImageBase;
	u64 ImageSize;
} LOADED_IMAGE;

typedef EFI_STATUS (__attribute__((ms_abi)) *FN_GET_MEMORY_MAP)(u64 *size,
								void *map,
								u64 *key,
								u64 *desc_size,
								u32 *desc_ver);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_EXIT_BOOT_SERVICES)(EFI_HANDLE image,
								    u64 key);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_HANDLE_PROTOCOL)(EFI_HANDLE handle,
								GUID *guid,
								void **iface);

typedef struct boot_services {
	EFI_TABLE_HEADER Hdr;
	void *RaiseTPL;
	void *RestoreTPL;
	void *AllocatePages;
	void *FreePages;
	void *GetMemoryMap;
	void *AllocatePool;
	void *FreePool;
	void *CreateEvent;
	void *SetTimer;
	void *WaitForEvent;
	void *SignalEvent;
	void *CloseEvent;
	void *CheckEvent;
	void *InstallProtocolInterface;
	void *ReinstallProtocolInterface;
	void *UninstallProtocolInterface;
	void *HandleProtocol;
	void *Reserved;
	void *RegisterProtocolNotify;
	void *LocateHandle;
	void *LocateDevicePath;
	void *InstallConfigurationTable;
	void *LoadImage;
	void *StartImage;
	void *Exit;
	void *UnloadImage;
	void *ExitBootServices;
	void *GetNextMonotonicCount;
	void *Stall;
	void *SetWatchdogTimer;
	void *ConnectController;
	void *DisconnectController;
	void *OpenProtocol;
	void *CloseProtocol;
	void *OpenProtocolInformation;
	void *ProtocolsPerHandle;
	void *LocateHandleBuffer;
	EFI_STATUS (__attribute__((ms_abi)) *LocateProtocol)(GUID *guid, void *reg, void **iface);
} BOOT_SERVICES;

/* GUI redraw plus font rasterisation nests deeper than 16 KiB. */
static u8 kernel_stack[262144] __attribute__((aligned(16)));

void uefi_kernel_main(void);

__attribute__((noreturn)) static void enter_kernel(void)
{
	asm volatile(
		"movq %0, %%rsp\n\t"
		"xorq %%rbp, %%rbp\n\t"
		"call uefi_kernel_main\n"
		"1:\n\t"
		"cli\n\t"
		"hlt\n\t"
		"jmp 1b\n"
		:
		: "r"((u64)(uintptr_t)kernel_stack + sizeof(kernel_stack))
		: "memory");
	__builtin_unreachable();
}

EFI_STATUS __attribute__((ms_abi)) EfiMain(EFI_HANDLE image, SYSTEM_TABLE *st)
{
	GUID gop_guid = { 0x9042a9de, 0x23dc, 0x4a38,
			  { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
	GUID li_guid = { 0x5b1b31a1, 0x9562, 0x11d2,
			 { 0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
	BOOT_SERVICES *bs;
	GOP *gop = 0;
	FN_HANDLE_PROTOCOL handle_protocol;
	LOADED_IMAGE *li = 0;
	EFI_STATUS r;

	serial_init();
	serial_puts("IronOS UEFI: entry\r\n");

	if (!st || !st->BootServices) {
		serial_puts("no boot services\r\n");
		for (;;)
			;
	}

	bs = st->BootServices;
	serial_puts("bs=");
	serial_hex((u64)bs);
	serial_puts(" sig=");
	serial_hex(bs->Hdr.Signature);
	serial_puts("\r\n");

	r = bs->LocateProtocol(&gop_guid, 0, (void **)&gop);
	if (r != 0 || !gop || !gop->Mode || !gop->Mode->Info) {
		serial_puts("GOP unavailable\r\n");
		for (;;)
			;
	}

	{
		GOP_MODE_INFO *mi = gop->Mode->Info;

		fb_ptr = (u32 *)gop->Mode->FrameBufferBase;
		fb_width = mi->HorizontalResolution;
		fb_height = mi->VerticalResolution;
		fb_stride = mi->PixelsPerScanLine;
		fb_fmt = mi->PixelFormat;
		cols = fb_width / FONT_W;
		rows = fb_height / FONT_H;

		serial_puts("gop res=");
		serial_hex(fb_width);
		serial_puts("x");
		serial_hex(fb_height);
		serial_puts(" fmt=");
		serial_hex(fb_fmt);
		serial_puts(" fb=");
		serial_hex((u64)fb_ptr);
		serial_puts("\r\n");

		fb_clear(bg_rgb);
		fb_puts("IronOS 0.2.0\n");
		fb_puts("UEFI boot, taking over the machine\n");
	}

	handle_protocol = (FN_HANDLE_PROTOCOL)bs->HandleProtocol;
	if (handle_protocol && handle_protocol(image, &li_guid, (void **)&li) == 0 &&
	    li && li->ImageBase) {
		kernel_image_start = (u64)(uintptr_t)li->ImageBase;
		/*
		 * PE ImageSize covers initialized sections only.  Reserve an
		 * 8 MiB tail for BSS (task stacks, scheduler state, page tables)
		 * so the frame allocator cannot hand out live kernel pages.
		 */
		kernel_image_end = kernel_image_start + li->ImageSize + (8ULL << 20);
		serial_puts("image base=");
		serial_hex(kernel_image_start);
		serial_puts(" size=");
		serial_hex(li->ImageSize);
		serial_puts("\r\n");
	} else {
		kernel_image_start = 0x100000;
		kernel_image_end = kernel_image_start + (16ULL << 20);
		serial_puts("loaded image protocol unavailable\r\n");
	}

	{
		static u8 map_buf[16384];
		u64 map_size = sizeof(map_buf);
		u64 map_key = 0;
		u64 desc_size = 0;
		u32 desc_ver = 0;
		FN_GET_MEMORY_MAP get_map = (FN_GET_MEMORY_MAP)bs->GetMemoryMap;
		FN_EXIT_BOOT_SERVICES exit_bs = (FN_EXIT_BOOT_SERVICES)bs->ExitBootServices;
		EFI_STATUS er = 1;
		u32 tries;

		get_map(&map_size, map_buf, &map_key, &desc_size, &desc_ver);

		for (tries = 0; tries < 4; tries++) {
			er = exit_bs(image, map_key);
			if (er == 0)
				break;
			map_size = sizeof(map_buf);
			get_map(&map_size, map_buf, &map_key, &desc_size, &desc_ver);
		}

		serial_puts("exitbs r=");
		serial_hex(er);
		serial_puts(" desc=");
		serial_hex(desc_size);
		serial_puts("\r\n");

		if (er != 0) {
			fb_puts("ExitBootServices failed\n");
			for (;;)
				;
		}

		cli();

		{
			u8 *p;
			u32 entries = 0;

			bootmem_reset();
			for (p = map_buf; p < map_buf + map_size; p += desc_size) {
				MEM_DESC *d = (MEM_DESC *)p;

				entries++;
				if (d->Type == 7)
					bootmem_add_region(d->PhysicalStart,
							   d->NumberOfPages << 12);
			}
			serial_puts("memmap entries=");
			serial_hex(entries);
			serial_puts(" regions=");
			serial_hex(bootmem.nr_regions);
			serial_puts(" usable=");
			serial_hex(bootmem.total_usable >> 20);
			serial_puts(" MiB max=");
			serial_hex(bootmem.max_addr);
			serial_puts("\r\n");
		}
	}

	console_register_fb(fb_putc, fb_console_clear);
	enter_kernel();
}
