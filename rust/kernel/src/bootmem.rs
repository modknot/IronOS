// SPDX-License-Identifier: GPL-2.0

use crate::mm::Region;

const MAX_BOOTMEM_REGIONS: usize = 32;
const MULTIBOOT_INFO_MEMORY: u32 = 0x0000_0001;
const MULTIBOOT_INFO_MMAP: u32 = 0x0000_0040;
const MULTIBOOT_MEMORY_AVAILABLE: u32 = 1;
const EFI_CONVENTIONAL_MEMORY: u32 = 7;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct BootmemInfo {
    pub total_usable: u64,
    pub max_addr: u64,
    pub usable_start: u64,
    pub usable_end: u64,
    pub nr_regions: u32,
    pub regions: [Region; MAX_BOOTMEM_REGIONS],
}

impl BootmemInfo {
    const EMPTY_REGION: Region = Region { start: 0, end: 0 };

    const fn new() -> Self {
        Self {
            total_usable: 0,
            max_addr: 0,
            usable_start: 0,
            usable_end: 0,
            nr_regions: 0,
            regions: [Self::EMPTY_REGION; MAX_BOOTMEM_REGIONS],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
struct MultibootInfo {
    flags: u32,
    mem_lower: u32,
    mem_upper: u32,
    boot_device: u32,
    cmdline: u32,
    mods_count: u32,
    mods_addr: u32,
    syms: [u32; 4],
    mmap_length: u32,
    mmap_addr: u32,
}

#[repr(C, packed)]
#[derive(Clone, Copy)]
struct MultibootMmapEntry {
    size: u32,
    addr: u64,
    len: u64,
    kind: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
struct EfiMemoryDescriptor {
    kind: u32,
    _padding: u32,
    physical_start: u64,
    _virtual_start: u64,
    number_of_pages: u64,
    _attribute: u64,
}

#[no_mangle]
pub static mut bootmem: BootmemInfo = BootmemInfo::new();

#[no_mangle]
pub static mut kernel_image_start: u64 = 0x10_0000;

#[no_mangle]
pub static mut kernel_image_end: u64 = 0;

extern "C" {
    fn printk(fmt: *const u8, ...);
}

unsafe fn state() -> *mut BootmemInfo {
    core::ptr::addr_of_mut!(bootmem)
}

fn add_region(info: &mut BootmemInfo, start: u64, len: u64) -> bool {
    let Some(end) = start.checked_add(len) else {
        return false;
    };
    if len == 0 {
        return true;
    }
    let index = info.nr_regions as usize;
    if index >= MAX_BOOTMEM_REGIONS {
        return false;
    }

    let Some(total) = info.total_usable.checked_add(len) else {
        return false;
    };
    info.total_usable = total;
    info.max_addr = info.max_addr.max(end);
    if info.usable_start == 0 || start < info.usable_start {
        info.usable_start = start;
    }
    info.usable_end = info.usable_end.max(end);

    info.regions[index] = Region { start, end };
    info.nr_regions += 1;
    true
}

#[no_mangle]
pub unsafe extern "C" fn bootmem_reset() {
    core::ptr::write(state(), BootmemInfo::new());
}

#[no_mangle]
pub unsafe extern "C" fn bootmem_add_region(start: u64, len: u64) {
    let _ = add_region(&mut *state(), start, len);
}

#[no_mangle]
pub unsafe extern "C" fn bootmem_parse(mbi_addr: u64) {
    if mbi_addr == 0 {
        return;
    }

    bootmem_reset();
    let mbi = (mbi_addr as *const MultibootInfo).read_unaligned();
    printk(
        b"mb: flags=0x%x mem_upper=%u mmap_len=%u mmap_addr=0x%x\n\0".as_ptr(),
        mbi.flags,
        mbi.mem_upper,
        mbi.mmap_length,
        mbi.mmap_addr,
    );

    let mut region_overflow = false;
    if mbi.flags & MULTIBOOT_INFO_MMAP != 0 {
        let Some(end) = (mbi.mmap_addr as u64).checked_add(mbi.mmap_length as u64) else {
            return;
        };
        let mut addr = mbi.mmap_addr as u64;
        while end.saturating_sub(addr) >= core::mem::size_of::<MultibootMmapEntry>() as u64 {
            let entry = (addr as *const MultibootMmapEntry).read_unaligned();
            let record_size = (entry.size as u64).checked_add(4);
            let Some(record_size) = record_size else {
                break;
            };
            if entry.size < 20 || record_size > end - addr {
                break;
            }
            if entry.kind == MULTIBOOT_MEMORY_AVAILABLE {
                if !add_region(&mut *state(), entry.addr, entry.len) {
                    region_overflow = true;
                }
            }
            addr += record_size;
        }
    } else if mbi.flags & MULTIBOOT_INFO_MEMORY != 0 {
        if !add_region(&mut *state(), 0x10_0000, (mbi.mem_upper as u64) * 1024) {
            region_overflow = true;
        }
    }

    let info = &*state();
    printk(
        b"memory: usable %llu KiB, highest 0x%llx, %u regions\n\0".as_ptr(),
        (info.total_usable / 1024) as u64,
        info.max_addr,
        info.nr_regions,
    );
    if region_overflow {
        printk(b"memory: region list full or invalid range\n\0".as_ptr());
    }
}

#[no_mangle]
pub unsafe extern "C" fn rust_bootmem_parse_uefi(
    map: *const u8,
    map_size: u64,
    desc_size: u64,
) -> i32 {
    let descriptor_size = core::mem::size_of::<EfiMemoryDescriptor>() as u64;
    if map.is_null() || desc_size < descriptor_size || desc_size == 0 || map_size % desc_size != 0 {
        return -1;
    }

    bootmem_reset();
    let count = map_size / desc_size;
    let mut index = 0u64;
    while index < count {
        let offset = index * desc_size;
        let desc = (map.add(offset as usize) as *const EfiMemoryDescriptor).read_unaligned();
        if desc.kind == EFI_CONVENTIONAL_MEMORY {
            let Some(len) = desc.number_of_pages.checked_mul(4096) else {
                return -1;
            };
            if !add_region(&mut *state(), desc.physical_start, len) {
                return -1;
            }
        }
        index += 1;
    }
    count.min(i32::MAX as u64) as i32
}
