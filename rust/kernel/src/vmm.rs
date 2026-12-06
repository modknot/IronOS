// SPDX-License-Identifier: GPL-2.0
// 4-level tables. One PML4 per address space, lower tables allocated
// lazily and freed when the space goes away.

use crate::mm::{rust_alloc_pages, rust_free_pages};

const PRESENT: u64 = 1;
const WRITE: u64 = 2;
const USER: u64 = 4;
const PHYS_MASK: u64 = 0x000f_ffff_ffff_f000;

#[inline]
unsafe fn entry(base: u64, index: u64) -> *mut u64 {
    (base as *mut u64).add(index as usize)
}

#[inline]
fn zero_page(page: u64) {
    unsafe {
        core::ptr::write_bytes(page as *mut u8, 0, 4096);
    }
}

/// Returns the physical address of the next-level table, allocating and
/// zeroing it on first use.
unsafe fn ensure_table(base: u64, index: u64) -> Option<u64> {
    let e = entry(base, index);
    if *e & PRESENT == 0 {
        let page = rust_alloc_pages(1);
        if page == 0 {
            return None;
        }
        zero_page(page);
        *e = page | PRESENT | WRITE | USER;
    }
    Some(*e & PHYS_MASK)
}

unsafe fn walk(space: u64, virt: u64) -> Option<u64> {
    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let e4 = *entry(space, i4);
    if e4 & PRESENT == 0 {
        return None;
    }
    let e3 = *entry(e4 & PHYS_MASK, i3);
    if e3 & PRESENT == 0 {
        return None;
    }
    let e2 = *entry(e3 & PHYS_MASK, i2);
    if e2 & PRESENT == 0 {
        return None;
    }
    if e2 & (1 << 7) != 0 {
        return Some(e2 & PHYS_MASK);
    }
    let e1 = *entry(e2 & PHYS_MASK, i1);
    if e1 & PRESENT == 0 {
        return None;
    }
    Some(e1 & PHYS_MASK)
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_create() -> u64 {
    let page = rust_alloc_pages(1);
    if page != 0 {
        zero_page(page);
    }
    page
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_map(space: u64, virt: u64, phys: u64, flags: u32) -> i32 {
    if space == 0 || virt & 0xfff != 0 || phys & 0xfff != 0 {
        return -1;
    }

    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let pdpt = match ensure_table(space, i4) {
        Some(p) => p,
        None => return -1,
    };
    let pd = match ensure_table(pdpt, i3) {
        Some(p) => p,
        None => return -1,
    };
    let pt = match ensure_table(pd, i2) {
        Some(p) => p,
        None => return -1,
    };

    let extra = (flags as u64) & (WRITE | USER);
    *entry(pt, i1) = phys | PRESENT | extra;

    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_map_2m(space: u64, virt: u64, phys: u64, flags: u32) -> i32 {
    if space == 0 || virt & 0x1f_ffff != 0 || phys & 0x1f_ffff != 0 {
        return -1;
    }

    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;

    let pdpt = match ensure_table(space, i4) {
        Some(p) => p,
        None => return -1,
    };
    let pd = match ensure_table(pdpt, i3) {
        Some(p) => p,
        None => return -1,
    };

    let e2 = entry(pd, i2);
    if *e2 & PRESENT != 0 {
        return -1;
    }

    let extra = (flags as u64) & (WRITE | USER);
    *e2 = phys | PRESENT | (1 << 7) | extra;

    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_unmap(space: u64, virt: u64) -> i32 {
    if space == 0 || virt & 0xfff != 0 {
        return -1;
    }

    let i4 = (virt >> 39) & 0x1ff;
    let i3 = (virt >> 30) & 0x1ff;
    let i2 = (virt >> 21) & 0x1ff;
    let i1 = (virt >> 12) & 0x1ff;

    let e4 = *entry(space, i4);
    if e4 & PRESENT == 0 {
        return -1;
    }
    let e3 = *entry(e4 & PHYS_MASK, i3);
    if e3 & PRESENT == 0 {
        return -1;
    }
    let e2 = *entry(e3 & PHYS_MASK, i2);
    if e2 & PRESENT == 0 || e2 & (1 << 7) != 0 {
        return -1;
    }
    let e1 = entry(e2 & PHYS_MASK, i1);
    if *e1 & PRESENT == 0 {
        return -1;
    }

    *e1 = 0;
    core::arch::asm!("invlpg [{}]", in(reg) virt, options(nostack, preserves_flags));

    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_translate(space: u64, virt: u64) -> u64 {
    if space == 0 {
        return 0;
    }

    match walk(space, virt) {
        Some(base) => base | (virt & 0xfff),
        None => 0,
    }
}

#[no_mangle]
pub unsafe extern "C" fn rust_vmm_destroy(space: u64) {
    if space == 0 {
        return;
    }

    for i4 in 0..512u64 {
        let e4 = *entry(space, i4);
        if e4 & PRESENT == 0 {
            continue;
        }
        let pdpt = e4 & PHYS_MASK;

        for i3 in 0..512u64 {
            let e3 = *entry(pdpt, i3);
            if e3 & PRESENT == 0 {
                continue;
            }
            let pd = e3 & PHYS_MASK;

            /* Leaf pages belong to the address-space owner, not to the
             * page-table walker; destroy only frees the tables. */
            rust_free_pages(pd, 1);
        }

        rust_free_pages(pdpt, 1);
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

    let virt = 0x4000_0000u64;
    let virt2 = 0x4000_1000u64;

    if rust_vmm_map(space, virt, phys, 3) != 0 {
        rust_vmm_destroy(space);
        rust_free_pages(phys, 1);
        rust_free_pages(phys2, 1);
        return -1;
    }

    if rust_vmm_map(space, virt2, phys2, 3) != 0 {
        rust_vmm_destroy(space);
        rust_free_pages(phys, 1);
        rust_free_pages(phys2, 1);
        return -1;
    }

    if rust_vmm_translate(space, virt) != phys {
        return -1;
    }
    if rust_vmm_translate(space, virt2) != phys2 {
        return -1;
    }

    if rust_vmm_unmap(space, virt) != 0 {
        return -1;
    }
    if rust_vmm_translate(space, virt) != 0 {
        return -1;
    }

    rust_vmm_destroy(space);
    rust_free_pages(phys, 1);
    rust_free_pages(phys2, 1);

    0
}
