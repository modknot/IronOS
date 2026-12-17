/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _IRONOS_UEFI_SETUP_H
#define _IRONOS_UEFI_SETUP_H

#include "uefi-boot.h"

#define SETUP_SECTOR_SIZE	512U
#define SETUP_ESP_LBA		2048ULL
#define SETUP_ESP_SECTORS	131072ULL
#define SETUP_EXT2_MIN_SECTORS	131072ULL
#define SETUP_MIN_DISK_SECTORS	(SETUP_ESP_LBA + SETUP_ESP_SECTORS + \
				 SETUP_EXT2_MIN_SECTORS)

int setup_block_read(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, void *buf,
		     u64 bytes);
int setup_block_write(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, const void *buf,
		      u64 bytes);
int setup_write_zeros(EFI_BLOCK_IO_PROTOCOL *disk, u64 lba, u64 bytes);
int setup_disk_flush(EFI_BLOCK_IO_PROTOCOL *disk);
int setup_write_mbr(EFI_BLOCK_IO_PROTOCOL *disk, u64 esp_lba,
		    u64 esp_sectors, u64 ext2_lba, u64 ext2_sectors);
int setup_format_fat32(EFI_BLOCK_IO_PROTOCOL *disk, u64 esp_lba,
		       u64 esp_sectors, const u8 *bootmgr, u64 bootmgr_size,
		       const u8 *kernel, u64 kernel_size);
int setup_format_ext2(EFI_BLOCK_IO_PROTOCOL *disk, u64 part_lba,
		      u64 part_sectors);

#endif /* _IRONOS_UEFI_SETUP_H */