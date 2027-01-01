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
#include <kernel/hda.h>
#include <kernel/mm.h>
#include <kernel/net.h>
#include <kernel/ntfs.h>
#include <kernel/partition.h>
#include <kernel/printk.h>
#include <kernel/sched.h>
#include <kernel/string.h>
#include <kernel/types.h>
#include <kernel/vmm.h>
#include <ironos/version.h>

#include "uefi-console.h"

void setup_arch(void);
void timer_init(void);
void keyboard_init(void);
void ps2_mouse_init(void);
void usb_probe(void);
int xhci_init(void);
void xhci_irq_setup(void);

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
	u64 NumberOfTableEntries;
	struct {
		GUID VendorGuid;
		void *VendorTable;
	} *ConfigurationTable;
} SYSTEM_TABLE;

u64 acpi_rsdp_hint;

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
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_LOCATE_HANDLE_BUFFER)(u32 type,
								      GUID *guid,
								      void *key,
								      u64 *count,
								      EFI_HANDLE **buf);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_FREE_POOL)(void *buf);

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

	{
		GUID acpi20_guid = { 0x8868e871, 0xe4f1, 0x11d3,
				     { 0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81 } };
		GUID acpi10_guid = { 0xeb9d2d30, 0x2d88, 0x11d3,
				     { 0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } };

		for (u64 i = 0; st->ConfigurationTable &&
				 i < st->NumberOfTableEntries; i++) {
			GUID *g = &st->ConfigurationTable[i].VendorGuid;
			void *table = st->ConfigurationTable[i].VendorTable;

			if (!table)
				continue;
			if (!memcmp(g, &acpi20_guid, sizeof(GUID))) {
				acpi_rsdp_hint = (u64)(uintptr_t)table;
				break;
			}
			if (!acpi_rsdp_hint &&
			    !memcmp(g, &acpi10_guid, sizeof(GUID)))
				acpi_rsdp_hint = (u64)(uintptr_t)table;
		}
		serial_puts("acpi rsdp=");
		serial_hex(acpi_rsdp_hint);
		serial_puts("\r\n");
	}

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

		fb2_ptr = 0;
		fb2_width = 0;
		fb2_height = 0;
		fb2_stride = 0;
		fb2_fmt = 0;
		if (bs->LocateHandleBuffer) {
			FN_LOCATE_HANDLE_BUFFER lhb =
				(FN_LOCATE_HANDLE_BUFFER)bs->LocateHandleBuffer;
			FN_FREE_POOL free_pool =
				(FN_FREE_POOL)bs->FreePool;
			EFI_HANDLE *handles = 0;
			u64 hcount = 0;

			if (lhb(2, &gop_guid, 0, &hcount, &handles) == 0 &&
			    handles && hcount > 0) {
				u64 hi;

				for (hi = 0; hi < hcount && hi < 16; hi++) {
					GOP *g2 = 0;

					if (handle_protocol(handles[hi], &gop_guid,
							    (void **)&g2) != 0)
						continue;
					if (!g2 || !g2->Mode || !g2->Mode->Info)
						continue;
					if (g2 == gop)
						continue;
					{
						GOP_MODE_INFO *m2 = g2->Mode->Info;

						if (!g2->Mode->FrameBufferBase ||
						    !m2->HorizontalResolution ||
						    !m2->VerticalResolution)
							continue;
						if ((u64)g2->Mode->FrameBufferBase ==
						    (u64)(uintptr_t)fb_ptr)
							continue;
						fb2_ptr = (u32 *)g2->Mode->FrameBufferBase;
						fb2_width = m2->HorizontalResolution;
						fb2_height = m2->VerticalResolution;
						fb2_stride = m2->PixelsPerScanLine;
						fb2_fmt = m2->PixelFormat;
						serial_puts("gop2 res=");
						serial_hex(fb2_width);
						serial_puts("x");
						serial_hex(fb2_height);
						serial_puts(" fb=");
						serial_hex((u64)fb2_ptr);
						serial_puts("\r\n");
						break;
					}
				}
				if (free_pool)
					free_pool(handles);
			}
		}

		fb_splash_show(4, "Starting UEFI loader");
		console_register_panic(fb_splash_error);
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
			serial_puts("ExitBootServices failed\r\n");
			fb_splash_error("Firmware handoff failed (ExitBootServices)");
			for (;;)
				;
		}

		cli();

		{
			int entries = rust_bootmem_parse_uefi(map_buf, map_size,
							 desc_size);

			if (entries < 0) {
				serial_puts("memory map parse failed\r\n");
				for (;;)
					;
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
