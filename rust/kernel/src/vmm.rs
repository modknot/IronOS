// SPDX-License-Identifier: GPL-2.0

use crate::mm::{rust_alloc_pages, rust_free_pages, rust_mm_reserve_pages};
use crate::sync::SpinLock;

const PRESENT: u64 = 1;
const WRITE: u64 = 2;
const USER: u64 = 4;
const NX: u64 = 1 << 63;
const LARGE: u64 = 1 << 7;
const PAGE_MASK: u64 = 0x000f_ffff_ffff_f000;
const PAGE_2M_MASK: u64 = 0x000f_ffff_ffe0_0000;
const KERNEL_MAP_LIMIT: u64 = 0x10_0000_0000;
const MMIO_WINDOW_SIZE: u64 = 0x4000_0000;
const MMIO_WINDOWS: usize = 4;
const PAGE_PWT_PCD_PS: u64 = 0x9b;

#[repr(C, align(4096))]
#[derive(Clone, Copy)]
struct PageTable([u64; 512]);

static mut KERNEL_PML4: PageTable = PageTable([0; 512]);
static mut KERNEL_PDPT: PageTable = PageTable([0; 512]);
static mut KERNEL_PD: [PageTable; 64] = [PageTable([0; 512]); 64];
static mut MMIO_PDPT: [PageTable; MMIO_WINDOWS] = [PageTable([0; 512]); MMIO_WINDOWS];
static mut MMIO_PD: [PageTable; MMIO_WINDOWS] = [PageTable([0; 512]); MMIO_WINDOWS];
static mut MMIO_BASE: [u64; MMIO_WINDOWS] = [0; MMIO_WINDOWS];
static mut MMIO_PML4: [u16; MMIO_WINDOWS] = [u16::MAX; MMIO_WINDOWS];
static mut MMIO_COUNT: usize = 0;
static mut NX_ENABLED: bool = false;

static VMM_LOCK: SpinLock<()> = SpinLock::new(());

extern "C" {
    static mut kernel_cr3_save: u64;
}

#[inline]
unsafe fn entry(base: u64, index: u64) -> *mut u64 {
    (base as *mut u64).add(index as usize)
}

#[inline]
unsafe fn zero_page(page: u64) {
    core::ptr::write_bytes(page as *mut u8, 0, 4096);
}

#[inline]
unsafe fn load_cr3(root: u64) {
    core::arch::asm!("mov cr3, {}", in(reg) root, options(nostack, preserves_flags));
}

fn is_canonical(virt: u64) -> bool {
    let high = virt >> 47;
    high == 0 || high == 0x1ffff
}

fn valid_root(space: u64) -> bool {
    space != 0 && space & 0xfff == 0 && space & !PAGE_MASK == 0
}

unsafe fn ensure_table(base: u64, index: u64, user: bool) -> Option<u64> {
    let slot = entry(base, index);
    if *slot & PRESENT != 0 {
        if *slot & LARGE != 0 {
            return None;
        }
        if user {
            *slot |= USER;
        }
        return Some(*slot & PAGE_MASK);
    }

    let page = rust_alloc_pages(1);
    if page == 0 {
        return None;
    }
    zero_page(page);
    *slot = page | PRESENT | WRITE | if user { USER } else { 0 };
    Some(page)
}

unsafe fn walk(space: u64, virt: u64) -> Option<u64> {
    if !is_canonical(virt) {
        return None;
    }

    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let e4 = *entry(space, i4);
    if e4 & PRESENT == 0 || e4 & LARGE != 0 {
        return None;
    }
    let e3 = *entry(e4 & PAGE_MASK, i3);
    if e3 & PRESENT == 0 || e3 & LARGE != 0 {
        return None;
    }
    let e2 = *entry(e3 & PAGE_MASK, i2);
    if e2 & PRESENT == 0 {
        return None;
    }
    if e2 & LARGE != 0 {
        return Some((e2 & PAGE_2M_MASK) | (virt & 0x1f_ffff));
    }
    let e1 = *entry(e2 & PAGE_MASK, i1);
    if e1 & PRESENT == 0 {
        return None;
    }
    Some((e1 & PAGE_MASK) | (virt & 0xfff))
}

unsafe fn table_is_empty(base: u64) -> bool {
    let mut i = 0u64;
    while i < 512 {
        if *entry(base, i) & PRESENT != 0 {
            return false;
        }
        i += 1;
    }
    true
}

#[no_mangle]
pub unsafe extern "C" fn kernel_pagetable_init() {
    let _guard = VMM_LOCK.lock();
    let pml4 = core::ptr::addr_of_mut!(KERNEL_PML4.0) as *mut u64;
    let pdpt = core::ptr::addr_of_mut!(KERNEL_PDPT.0) as *mut u64;
    let pd = core::ptr::addr_of_mut!(KERNEL_PD) as *mut PageTable;
    let mmio_pdpt = core::ptr::addr_of_mut!(MMIO_PDPT) as *mut PageTable;
    let mmio_pd = core::ptr::addr_of_mut!(MMIO_PD) as *mut PageTable;

    let max_leaf = core::arch::x86_64::__cpuid(0x8000_0000).eax;
    if max_leaf >= 0x8000_0001 {
        let features = core::arch::x86_64::__cpuid(0x8000_0001).edx;
        if features & (1 << 20) != 0 {
            let mut low: u32;
            let mut high: u32;
            core::arch::asm!(
                "rdmsr",
                in("ecx") 0xc000_0080u32,
                out("eax") low,
                out("edx") high,
                options(nostack, preserves_flags)
            );
            let efer = ((high as u64) << 32) | low as u64 | (1 << 11);
            low = efer as u32;
            high = (efer >> 32) as u32;
            core::arch::asm!(
                "wrmsr",
                in("ecx") 0xc000_0080u32,
                in("eax") low,
                in("edx") high,
                options(nostack, preserves_flags)
            );
            NX_ENABLED = true;
        }
    }

    core::ptr::write_bytes(pml4, 0, 512);
    core::ptr::write_bytes(pdpt, 0, 512);
    core::ptr::write_bytes(pd as *mut u64, 0, 64 * 512);
    core::ptr::write_bytes(mmio_pdpt as *mut u64, 0, MMIO_WINDOWS * 512);
    core::ptr::write_bytes(mmio_pd as *mut u64, 0, MMIO_WINDOWS * 512);
    core::ptr::write_bytes(
        core::ptr::addr_of_mut!(MMIO_BASE) as *mut u64,
        0,
        MMIO_WINDOWS,
    );
    core::ptr::write_bytes(
        core::ptr::addr_of_mut!(MMIO_PML4) as *mut u8,
        0xff,
        MMIO_WINDOWS * core::mem::size_of::<u16>(),
    );
    core::ptr::addr_of_mut!(MMIO_COUNT).write(0);

    *pml4 = (pdpt as u64) | PRESENT | WRITE;
    let mut i = 0u64;
    while i < 64 {
        let directory = pd.add(i as usize) as *mut u64;
        *pdpt.add(i as usize) = directory as u64 | PRESENT | WRITE;
        let mut j = 0u64;
        while j < 512 {
            *directory.add(j as usize) = i * 0x4000_0000 + j * 0x20_0000 | PRESENT | WRITE | LARGE;
            j += 1;
        }
        i += 1;
    }

    let root = pml4 as u64;
    core::ptr::addr_of_mut!(kernel_cr3_save).write(root);
    load_cr3(root);
}

#[no_mangle]
pub unsafe extern "C" fn kernel_pagetable_cr3() -> u64 {
    core::ptr::addr_of!(KERNEL_PML4.0) as u64
}

#[no_mangle]
pub unsafe extern "C" fn kernel_pagetable_reserve() {
    rust_mm_reserve_pages(core::ptr::addr_of!(KERNEL_PML4.0) as u64, 1);
    rust_mm_reserve_pages(core::ptr::addr_of!(KERNEL_PDPT.0) as u64, 1);
    rust_mm_reserve_pages(core::ptr::addr_of!(KERNEL_PD) as u64, 64);
    rust_mm_reserve_pages(core::ptr::addr_of!(MMIO_PDPT) as u64, MMIO_WINDOWS as u32);
    rust_mm_reserve_pages(core::ptr::addr_of!(MMIO_PD) as u64, MMIO_WINDOWS as u32);
    rust_mm_reserve_pages(core::ptr::addr_of!(MMIO_BASE) as u64, 1);
    rust_mm_reserve_pages(core::ptr::addr_of!(MMIO_PML4) as u64, 1);
    rust_mm_reserve_pages(core::ptr::addr_of!(MMIO_COUNT) as u64, 1);
}

#[no_mangle]
pub unsafe extern "C" fn kernel_map_mmio(phys: u64, size: u64) -> i32 {
    if size == 0 {
        return 0;
    }
    let Some(end) = phys.checked_add(size) else {
        return -1;
    };
    let Some(top) = end.checked_add(0x1f_ffff) else {
        return -1;
    };
    let mut base = phys & !0x1f_ffff;
    let top = top & !0x1f_ffff;
    if top <= KERNEL_MAP_LIMIT {
        return 0;
    }
    if top > 0x0000_8000_0000_0000 {
        return -1;
    }
    base = base.max(KERNEL_MAP_LIMIT);

    let off = base & (MMIO_WINDOW_SIZE - 1);
    if off
        .checked_add(top - base)
        .map_or(true, |v| v > MMIO_WINDOW_SIZE)
    {
        return -1;
    }

    let _guard = VMM_LOCK.lock();
    let bases = core::ptr::addr_of_mut!(MMIO_BASE) as *mut u64;
    let count = core::ptr::addr_of_mut!(MMIO_COUNT).read();
    let window_base = base - off;
    let pml4_index = (window_base >> 39) & 0x1ff;
    let pdpt_index = (window_base >> 30) & 0x1ff;
    let pml4 = core::ptr::addr_of_mut!(KERNEL_PML4.0) as *mut u64;
    let kernel_pdpt = core::ptr::addr_of_mut!(KERNEL_PDPT.0) as *mut u64;
    let mmio_pdpt = core::ptr::addr_of_mut!(MMIO_PDPT) as *mut PageTable;
    let mmio_pd = core::ptr::addr_of_mut!(MMIO_PD) as *mut PageTable;
    let existing_window = (0..count).find(|&index| *bases.add(index) == window_base);
    let window = match existing_window {
        Some(index) => index,
        None if count < MMIO_WINDOWS => count,
        None => return -1,
    };
    let child_pd = (*mmio_pd.add(window)).0.as_mut_ptr();

    let table_indices = core::ptr::addr_of_mut!(MMIO_PML4) as *mut u16;
    let (child_pdpt, new_pdpt_slot) = if pml4_index == 0 {
        (kernel_pdpt, None)
    } else {
        let pml4_entry = pml4.add(pml4_index as usize);
        let mut slot = 0usize;
        while slot < MMIO_WINDOWS && *table_indices.add(slot) != pml4_index as u16 {
            slot += 1;
        }
        if slot < MMIO_WINDOWS {
            let existing = (*mmio_pdpt.add(slot)).0.as_ptr() as u64;
            if *pml4_entry & PAGE_MASK != existing {
                return -1;
            }
            ((*mmio_pdpt.add(slot)).0.as_mut_ptr(), None)
        } else {
            if *pml4_entry & PRESENT != 0 {
                return -1;
            }
            let slot = (0..MMIO_WINDOWS)
                .find(|&candidate| *table_indices.add(candidate) == u16::MAX)
                .unwrap_or(MMIO_WINDOWS);
            if slot == MMIO_WINDOWS {
                return -1;
            }
            ((*mmio_pdpt.add(slot)).0.as_mut_ptr(), Some(slot))
        }
    };

    let pdpt_entry = child_pdpt.add(pdpt_index as usize);
    let expected_pdpt = child_pd as u64 | PRESENT | WRITE;
    if *pdpt_entry & PRESENT != 0 && *pdpt_entry & PAGE_MASK != child_pd as u64 {
        return -1;
    }

    let mut addr = base;
    while addr < top {
        let leaf = child_pd.add(((addr >> 21) & 0x1ff) as usize);
        let value = addr | PAGE_PWT_PCD_PS;
        if *leaf & PRESENT != 0 && (*leaf & !(1 << 5 | 1 << 6)) != value {
            return -1;
        }
        addr += 0x20_0000;
    }

    if existing_window.is_none() {
        *bases.add(count) = window_base;
        core::ptr::addr_of_mut!(MMIO_COUNT).write(count + 1);
    }
    if let Some(slot) = new_pdpt_slot {
        let pml4_entry = pml4.add(pml4_index as usize);
        *table_indices.add(slot) = pml4_index as u16;
        *pml4_entry = child_pdpt as u64 | PRESENT | WRITE;
    }
    *pdpt_entry = expected_pdpt;
    addr = base;
    while addr < top {
        *child_pd.add(((addr >> 21) & 0x1ff) as usize) = addr | PAGE_PWT_PCD_PS;
        addr += 0x20_0000;
    }

    load_cr3(core::ptr::addr_of!(kernel_cr3_save).read());
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_create() -> u64 {
    let page = rust_alloc_pages(1);
    if page == 0 {
        return 0;
    }
    zero_page(page);
    // Share the supervisor-only kernel direct map (PML4[0]) and high MMIO
    // windows with every user address space.  User mappings live in PML4
    // slots 1..127, so the two ranges never overlap.
    let kernel = core::ptr::addr_of!(KERNEL_PML4.0) as *const u64;
    let root = entry(page, 0);
    let mut i = 0u64;
    while i < 512 {
        let slot = *kernel.add(i as usize);
        if slot & PRESENT != 0 && (i == 0 || (128..256).contains(&i)) {
            *root.add(i as usize) = slot;
        }
        i += 1;
    }
    page
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_map(space: u64, virt: u64, phys: u64, flags: u32) -> i32 {
    if !valid_root(space)
        || !is_canonical(virt)
        || virt & 0xfff != 0
        || phys & 0xfff != 0
        || phys & !PAGE_MASK != 0
        || flags & 16 != 0
    {
        return -1;
    }

    let _guard = VMM_LOCK.lock();
    let user = flags as u64 & USER != 0;
    let i4 = (virt >> 39) & 0x1ff;
    if i4 == 0 || (128..256).contains(&i4) {
        return -1;
    }
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let Some(pdpt) = ensure_table(space, i4, user) else {
        return -1;
    };
    let Some(pd) = ensure_table(pdpt, i3, user) else {
        return -1;
    };
    let Some(pt) = ensure_table(pd, i2, user) else {
        return -1;
    };

    let leaf = entry(pt, i1);
    if *leaf & PRESENT != 0 {
        return -1;
    }
    let mut extra = (flags as u64) & (WRITE | USER);
    if NX_ENABLED && flags & 8 == 0 {
        extra |= NX;
    }
    *leaf = phys | PRESENT | extra;
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_map_2m(space: u64, virt: u64, phys: u64, flags: u32) -> i32 {
    if !valid_root(space)
        || !is_canonical(virt)
        || virt & 0x1f_ffff != 0
        || phys & 0x1f_ffff != 0
        || phys & !PAGE_2M_MASK != 0
    {
        return -1;
    }

    let _guard = VMM_LOCK.lock();
    let user = flags as u64 & USER != 0;
    let i4 = (virt >> 39) & 0x1ff;
    if i4 == 0 || (128..256).contains(&i4) {
        return -1;
    }
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;

    let Some(pdpt) = ensure_table(space, i4, user) else {
        return -1;
    };
    let Some(pd) = ensure_table(pdpt, i3, user) else {
        return -1;
    };

    let leaf = entry(pd, i2);
    if *leaf & PRESENT != 0 {
        return -1;
    }
    let mut extra = (flags as u64) & (WRITE | USER);
    if NX_ENABLED && flags & 8 == 0 {
        extra |= NX;
    }
    *leaf = phys | PRESENT | LARGE | extra;
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_protect(space: u64, virt: u64, flags: u32) -> i32 {
    if !valid_root(space) || !is_canonical(virt) || virt & 0xfff != 0 {
        return -1;
    }

    let _guard = VMM_LOCK.lock();
    let i4 = (virt >> 39) & 0x1ff;
    if i4 == 0 || (128..256).contains(&i4) {
        return -1;
    }
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;
    let e4 = *entry(space, i4);
    if e4 & PRESENT == 0 {
        return -1;
    }
    let e3 = *entry(e4 & PAGE_MASK, i3);
    if e3 & PRESENT == 0 || e3 & LARGE != 0 {
        return -1;
    }
    let e2 = *entry(e3 & PAGE_MASK, i2);
    if e2 & PRESENT == 0 || e2 & LARGE != 0 {
        return -1;
    }
    let leaf = entry(e2 & PAGE_MASK, i1);
    let phys = *leaf & PAGE_MASK;
    if phys == 0 {
        return -1;
    }

    if flags & 16 != 0 {
        *leaf = phys | NX;
        core::arch::asm!("invlpg [{}]", in(reg) virt, options(nostack, preserves_flags));
        return 0;
    }
    *leaf = phys | PRESENT;
    *leaf |= (flags as u64) & (WRITE | USER);
    if NX_ENABLED && flags & 8 == 0 {
        *leaf |= NX;
    }
    core::arch::asm!("invlpg [{}]", in(reg) virt, options(nostack, preserves_flags));
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_unmap(space: u64, virt: u64) -> i32 {
    if !valid_root(space) || !is_canonical(virt) || virt & 0xfff != 0 {
        return -1;
    }

    let _guard = VMM_LOCK.lock();
    let i4 = (virt >> 39) & 0x1ff;
    if i4 == 0 || (128..256).contains(&i4) {
        return -1;
    }
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let root_entry = entry(space, i4);
    if *root_entry & PRESENT == 0 || *root_entry & LARGE != 0 {
        return -1;
    }
    let pdpt = *root_entry & PAGE_MASK;
    let pdpt_entry = entry(pdpt, i3);
    if *pdpt_entry & PRESENT == 0 || *pdpt_entry & LARGE != 0 {
        return -1;
    }
    let pd = *pdpt_entry & PAGE_MASK;
    let pd_entry = entry(pd, i2);
    if *pd_entry & PRESENT == 0 || *pd_entry & LARGE != 0 {
        return -1;
    }
    let pt = *pd_entry & PAGE_MASK;
    let leaf = entry(pt, i1);
    if *leaf & PAGE_MASK == 0 {
        return -1;
    }

    *leaf = 0;
    if table_is_empty(pt) {
        *pd_entry = 0;
        rust_free_pages(pt, 1);
        if table_is_empty(pd) {
            *pdpt_entry = 0;
            rust_free_pages(pd, 1);
            if table_is_empty(pdpt) {
                *root_entry = 0;
                rust_free_pages(pdpt, 1);
            }
        }
    }

    core::arch::asm!("invlpg [{}]", in(reg) virt, options(nostack, preserves_flags));
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_user_writable(space: u64, virt: u64) -> i32 {
    if !valid_root(space) || !is_canonical(virt) {
        return 0;
    }
    let _guard = VMM_LOCK.lock();
    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;
    let e4 = *entry(space, i4);
    if e4 & PRESENT == 0 || e4 & LARGE != 0 || e4 & USER == 0 {
        return 0;
    }
    let e3 = *entry(e4 & PAGE_MASK, i3);
    if e3 & PRESENT == 0 || e3 & LARGE != 0 || e3 & USER == 0 {
        return 0;
    }
    let e2 = *entry(e3 & PAGE_MASK, i2);
    if e2 & PRESENT == 0 || e2 & LARGE != 0 || e2 & USER == 0 {
        return 0;
    }
    let leaf = *entry(e2 & PAGE_MASK, i1);
    if leaf & PRESENT == 0 || leaf & USER == 0 || leaf & WRITE == 0 {
        return 0;
    }
    1
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_invlpg(virt: u64) {
    core::arch::asm!("invlpg [{}]", in(reg) virt, options(nostack, preserves_flags));
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_translate(space: u64, virt: u64) -> u64 {
    if !valid_root(space) {
        return 0;
    }
    let _guard = VMM_LOCK.lock();
    walk(space, virt).unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_destroy(space: u64) {
    if !valid_root(space) || space == kernel_pagetable_cr3() {
        return;
    }
    let _guard = VMM_LOCK.lock();
    let current_cr3: u64;
    core::arch::asm!(
        "mov {}, cr3",
        out(reg) current_cr3,
        options(nomem, nostack, preserves_flags)
    );
    if current_cr3 & PAGE_MASK == space {
        load_cr3(core::ptr::addr_of!(kernel_cr3_save).read());
    }

    let mut i4 = 0u64;
    while i4 < 512 {
        let root_entry = entry(space, i4);
        let root_value = *root_entry;
        if root_value & PRESENT == 0 || i4 == 0 || (128..256).contains(&i4) {
            i4 += 1;
            continue;
        }
        let pdpt = root_value & PAGE_MASK;

        let mut i3 = 0u64;
        while i3 < 512 {
            let pdpt_entry = entry(pdpt, i3);
            let pdpt_value = *pdpt_entry;
            if pdpt_value & PRESENT != 0 && pdpt_value & LARGE == 0 {
                let pd = pdpt_value & PAGE_MASK;
                let mut i2 = 0u64;
                while i2 < 512 {
                    let pd_entry = entry(pd, i2);
                    let pd_value = *pd_entry;
                    if pd_value & PRESENT != 0 && pd_value & LARGE == 0 {
                        rust_free_pages(pd_value & PAGE_MASK, 1);
                    }
                    i2 += 1;
                }
                rust_free_pages(pd, 1);
            }
            i3 += 1;
        }
        rust_free_pages(pdpt, 1);
        *root_entry = 0;
        i4 += 1;
    }
    rust_free_pages(space, 1);
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_selftest() -> i32 {
    let space = rust_vmm_create();
    if space == 0 {
        return -1;
    }
    let phys = rust_alloc_pages(1);
    let phys2 = rust_alloc_pages(1);
    if phys == 0 || phys2 == 0 {
        rust_vmm_destroy(space);
        if phys != 0 {
            rust_free_pages(phys, 1);
        }
        if phys2 != 0 {
            rust_free_pages(phys2, 1);
        }
        return -1;
    }

    let virt = 0x80_0000_0000u64;
    let virt2 = virt + 0x1000;
    let large_virt = 0x80_2000_0000u64;
    let result = if rust_vmm_map(space, virt, phys, 3) != 0
        || rust_vmm_map(space, virt2, phys2, 3) != 0
        || rust_vmm_map(space, virt, phys, 3) == 0
        || rust_vmm_map_2m(space, large_virt, 0x20_0000, 3) != 0
        || rust_vmm_map_2m(space, large_virt, 0x20_0000, 3) == 0
        || rust_vmm_map(space, 0x100000, phys, 3) == 0
        || rust_vmm_translate(space, 0x123450) != 0x123450
        || rust_vmm_translate(space, virt) != phys
        || rust_vmm_translate(space, virt + 0x345) != phys + 0x345
        || rust_vmm_translate(space, virt2) != phys2
        || rust_vmm_translate(space, large_virt + 0x1234) != 0x20_1234
        || rust_vmm_unmap(space, virt) != 0
        || rust_vmm_unmap(space, large_virt) == 0
        || rust_vmm_translate(space, virt) != 0
    {
        -1
    } else {
        0
    };

    rust_vmm_destroy(space);
    rust_free_pages(phys, 1);
    rust_free_pages(phys2, 1);
    result
}
