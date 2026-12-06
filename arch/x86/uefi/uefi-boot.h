/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_UEFI_BOOT_H
#define _IRONOS_UEFI_BOOT_H

#include <kernel/types.h>

typedef u64 EFI_STATUS;
typedef void *EFI_HANDLE;
typedef u16 CHAR16;

typedef struct {
	u32 a;
	u16 b;
	u16 c;
	u8 d[8];
} GUID;

typedef struct {
	u64 Signature;
	u32 Revision;
	u32 HeaderSize;
	u32 CRC32;
	u32 Reserved;
} EFI_TABLE_HEADER;

typedef struct {
	u16 ScanCode;
	u16 UnicodeChar;
} EFI_INPUT_KEY;

typedef struct {
	u8 Type;
	u8 SubType;
	u8 Length[2];
} EFI_DEVICE_PATH;

struct EFI_FILE_PROTOCOL;
typedef struct EFI_FILE_PROTOCOL {
	u64 Revision;
	EFI_STATUS (__attribute__((ms_abi)) *Open)(struct EFI_FILE_PROTOCOL *,
						   struct EFI_FILE_PROTOCOL **,
						   CHAR16 *, u64, u64);
	EFI_STATUS (__attribute__((ms_abi)) *Close)(struct EFI_FILE_PROTOCOL *);
	EFI_STATUS (__attribute__((ms_abi)) *Delete)(struct EFI_FILE_PROTOCOL *);
	EFI_STATUS (__attribute__((ms_abi)) *Read)(struct EFI_FILE_PROTOCOL *,
						   u64 *, void *);
	EFI_STATUS (__attribute__((ms_abi)) *Write)(struct EFI_FILE_PROTOCOL *,
						    u64 *, const void *);
	EFI_STATUS (__attribute__((ms_abi)) *GetPosition)(struct EFI_FILE_PROTOCOL *,
							  u64 *);
	EFI_STATUS (__attribute__((ms_abi)) *SetPosition)(struct EFI_FILE_PROTOCOL *,
							  u64);
	EFI_STATUS (__attribute__((ms_abi)) *GetInfo)(struct EFI_FILE_PROTOCOL *,
						      GUID *, void *, u64 *);
	EFI_STATUS (__attribute__((ms_abi)) *SetInfo)(struct EFI_FILE_PROTOCOL *,
						      GUID *, const void *, u64);
	EFI_STATUS (__attribute__((ms_abi)) *Flush)(struct EFI_FILE_PROTOCOL *);
} EFI_FILE_PROTOCOL;

typedef struct {
	u64 Revision;
	EFI_STATUS (__attribute__((ms_abi)) *OpenVolume)(void *,
							 EFI_FILE_PROTOCOL **);
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

typedef struct {
	u32 MediaId;
	u8 Removable;
	u8 MediaPresent;
	u8 LogicalPartition;
	u8 ReadOnly;
	u8 WriteCaching;
	u8 Pad[3];
	u32 BlockSize;
	u32 IoAlign;
	u64 LastBlock;
	u64 LowestAlignedLba;
	u32 LogicalBlocksPerPhysicalBlock;
	u32 OptimalTransferLengthGranularity;
	u64 OptimalTransferLength;
	u64 OptimalTransferLengthInBytes;
} EFI_BLOCK_IO_MEDIA;

typedef struct {
	u64 Revision;
	EFI_BLOCK_IO_MEDIA *Media;
	EFI_STATUS (__attribute__((ms_abi)) *Reset)(void *, int);
	EFI_STATUS (__attribute__((ms_abi)) *ReadBlocks)(void *, u32, u64, u64,
							 void *);
	EFI_STATUS (__attribute__((ms_abi)) *WriteBlocks)(void *, u32, u64, u64,
							  const void *);
	EFI_STATUS (__attribute__((ms_abi)) *FlushBlocks)(void *);
} EFI_BLOCK_IO_PROTOCOL;

typedef struct {
	void *Reset;
	EFI_STATUS (__attribute__((ms_abi)) *OutputString)(void *, CHAR16 *);
	void *TestString;
	void *QueryMode;
	void *SetMode;
	void *SetAttribute;
	void *ClearScreen;
	void *SetCursorPosition;
	void *EnableCursor;
	void *Mode;
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

typedef struct {
	void *Reset;
	EFI_STATUS (__attribute__((ms_abi)) *ReadKeyStroke)(void *,
							    EFI_INPUT_KEY *);
	void *WaitForKey;
} EFI_SIMPLE_TEXT_INPUT_PROTOCOL;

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
} EFI_LOADED_IMAGE;

struct EFI_BOOT_SERVICES;
typedef struct EFI_BOOT_SERVICES {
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
	EFI_STATUS (__attribute__((ms_abi)) *LoadImage)(u8, EFI_HANDLE, void *,
						       void *, u64, EFI_HANDLE *);
	EFI_STATUS (__attribute__((ms_abi)) *StartImage)(EFI_HANDLE, u64 *,
							 void **);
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
	void *LocateProtocol;
} EFI_BOOT_SERVICES;

typedef struct {
	EFI_TABLE_HEADER Hdr;
	u16 *FirmwareVendor;
	u32 FirmwareRevision;
	u32 pad0;
	void *ConsoleInHandle;
	EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
	void *ConsoleOutHandle;
	EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
	void *StandardErrorHandle;
	EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
	void *RuntimeServices;
	EFI_BOOT_SERVICES *BootServices;
} EFI_SYSTEM_TABLE;

typedef EFI_STATUS (__attribute__((ms_abi)) *FN_HANDLE_PROTOCOL)(EFI_HANDLE,
								 GUID *,
								 void **);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_ALLOCATE_POOL)(u32, u64,
							       void **);
typedef void (__attribute__((ms_abi)) *FN_FREE_POOL)(void *);
typedef void (__attribute__((ms_abi)) *FN_STALL)(u64);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_LOCATE_HANDLE_BUFFER)(
	u32, GUID *, void *, u64 *, EFI_HANDLE **);
typedef EFI_STATUS (__attribute__((ms_abi)) *FN_LOCATE_PROTOCOL)(GUID *,
								void *,
								void **);

#endif /* _IRONOS_UEFI_BOOT_H */
