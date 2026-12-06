// SPDX-License-Identifier: GPL-2.0
// Page bitmap sized from the firmware memory map and carved out of usable
// RAM. Frame numbers are u64, so no 4 GiB ceiling and no reliance on the
// 32-bit unsigned long of the UEFI target. The slab serves
// kmalloc/kzalloc/krealloc/kfree with a 16-byte header per object.

use core::cmp::min;

const PAGE_SHIFT: u32 = 12;
const PAGE_SIZE: u64 = 1 << PAGE_SHIFT;
const PAGES_PER_WORD: u64 = 64;
const LOW_RESERVED: u64 = 0x100000;

const NR_CACHES: usize = 9;
const CACHE_SIZES: [u32; NR_CACHES] = [16, 32, 64, 128, 256, 512, 1024, 2048, 4096];
const HEADER_SIZE: u64 = 16;
const KMALLOC_MAGIC: u32 = 0x4b4d414c; /* "KMAL" */

#[repr(C)]
pub struct Region {
    pub start: u64,
    pub end: u64,
}

#[repr(C)]
pub struct SlabStat {
    pub size: u32,
    pub objects: u32,
    pub allocated: u64,
    pub slabs: u64,
}

#[repr(C)]
struct BlockHeader {
    magic: u32,
    cache: u32,
    requested: u64,
}

struct PageAllocator {
    bitmap: *mut u64,
    words: u64,
    max_pfn: u64,
    free_pfn: u64,
    total_bytes: u64,
}

struct Cache {
    size: u32,
    per_slab: u32,
    free_list: *mut u8,
    allocated: u64,
    slabs: u64,
}

const EMPTY_CACHE: Cache = Cache {
    size: 0,
    per_slab: 0,
    free_list: core::ptr::null_mut(),
    allocated: 0,
    slabs: 0,
};

static mut PAGE_ALLOC: PageAllocator = PageAllocator {
    bitmap: core::ptr::null_mut(),
    words: 0,
    max_pfn: 0,
    free_pfn: 0,
    total_bytes: 0,
};

static mut CACHES: [Cache; NR_CACHES] = [EMPTY_CACHE; NR_CACHES];

#[inline]
unsafe fn pa() -> &'static mut PageAllocator {
    &mut *core::ptr::addr_of_mut!(PAGE_ALLOC)
}

#[inline]
unsafe fn caches() -> &'static mut [Cache; NR_CACHES] {
    &mut *core::ptr::addr_of_mut!(CACHES)
}

unsafe fn page_used(pfn: u64) -> bool {
    let p = pa();
    let word = pfn / PAGES_PER_WORD;
    let bit = pfn % PAGES_PER_WORD;
    (*p.bitmap.add(word as usize) >> bit) & 1 != 0
}

unsafe fn page_mark_used(pfn: u64) {
    let p = pa();
    let word = pfn / PAGES_PER_WORD;
    let bit = pfn % PAGES_PER_WORD;
    let w = p.bitmap.add(word as usize);
    *w |= 1u64 << bit;
}

unsafe fn page_mark_free(pfn: u64) {
    let p = pa();
    let word = pfn / PAGES_PER_WORD;
    let bit = pfn % PAGES_PER_WORD;
    let w = p.bitmap.add(word as usize);
    *w &= !(1u64 << bit);
}

unsafe fn mark_range_used(start: u64, end: u64) {
    let p = pa();
    if end <= start {
        return;
    }
    let first = start / PAGE_SIZE;
    let last = min((end + PAGE_SIZE - 1) / PAGE_SIZE, p.max_pfn);
    let mut pfn = first;
    while pfn < last {
        page_mark_used(pfn);
        pfn += 1;
    }
}

unsafe fn free_region(start: u64, end: u64) {
    let p = pa();
    if end <= start {
        return;
    }
    let first = (start + PAGE_SIZE - 1) / PAGE_SIZE;
    let last = min(end / PAGE_SIZE, p.max_pfn);
    let mut pfn = first;
    while pfn < last {
        page_mark_free(pfn);
        pfn += 1;
    }
}

unsafe fn count_free() -> u64 {
    let p = pa();
    let mut n = 0u64;
    let mut pfn = 0u64;
    while pfn < p.max_pfn {
        if !page_used(pfn) {
            n += 1;
        }
        pfn += 1;
    }
    n
}

/// Initialise the page allocator from the firmware memory map.
///
/// `regions` points at an array of usable ranges, `kernel_start`/`kernel_end`
/// describe the loaded image and `max_addr` is the highest usable physical
/// address.  Returns the number of usable bytes accounted for, or 0 when the
/// bitmap cannot be placed.
#[no_mangle]
pub unsafe extern "C" fn rust_mm_init(
    regions: *const Region,
    nr_regions: u32,
    kernel_start: u64,
    kernel_end: u64,
    max_addr: u64,
) -> u64 {
    if regions.is_null() || nr_regions == 0 {
        return 0;
    }

    let mut total = 0u64;
    let mut highest = 0u64;
    let mut i = 0usize;
    while i < nr_regions as usize {
        let r = &*regions.add(i);
        if r.end > r.start {
            total += r.end - r.start;
            if r.end > highest {
                highest = r.end;
            }
        }
        i += 1;
    }

    let cap = min(max_addr, highest);
    if cap < PAGE_SIZE {
        return 0;
    }

    let max_pfn = cap / PAGE_SIZE;
    let words = (max_pfn + PAGES_PER_WORD - 1) / PAGES_PER_WORD;
    let bmp_bytes = ((words * 8 + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;

    /*
     * Place the bitmap at the top of a usable region, preferring one that
     * does not overlap the kernel image.  Every region is considered so a
     * fragmented memory map still gets a chance.
     */
    let mut bmp_addr = 0u64;
    i = 0;
    while i < nr_regions as usize {
        let r = &*regions.add(i);
        if r.end > r.start + bmp_bytes {
            let cand = (r.end - bmp_bytes) & !(PAGE_SIZE - 1);
            if cand >= r.start
                && !(cand < kernel_end && cand + bmp_bytes > kernel_start)
            {
                bmp_addr = cand;
                break;
            }
        }
        i += 1;
    }
    if bmp_addr == 0 {
        return 0;
    }

    let p = pa();
    p.bitmap = bmp_addr as *mut u64;
    p.words = words;
    p.max_pfn = max_pfn;
    p.free_pfn = 0;
    p.total_bytes = total;

    let mut w = 0usize;
    while w < words as usize {
        *p.bitmap.add(w) = !0u64;
        w += 1;
    }

    i = 0;
    while i < nr_regions as usize {
        let r = &*regions.add(i);
        free_region(r.start, r.end);
        i += 1;
    }

    mark_range_used(0, LOW_RESERVED);
    mark_range_used(bmp_addr, bmp_addr + bmp_bytes);
    mark_range_used(kernel_start, kernel_end);

    p.free_pfn = count_free();
    total
}

/// Allocate `count` contiguous 4 KiB pages and return their physical
/// (identity-mapped virtual) address, or 0 when no run is available.
#[no_mangle]
pub unsafe extern "C" fn rust_alloc_pages(count: u32) -> u64 {
    let p = pa();
    let need = count as u64;
    if need == 0 || p.bitmap.is_null() || need > p.max_pfn {
        return 0;
    }

    let mut pfn = 1u64;
    while pfn + need <= p.max_pfn {
        let mut run = 0u64;
        while run < need && !page_used(pfn + run) {
            run += 1;
        }
        if run == need {
            let mut j = 0u64;
            while j < need {
                page_mark_used(pfn + j);
                j += 1;
            }
            p.free_pfn = p.free_pfn.saturating_sub(need);
            return pfn * PAGE_SIZE;
        }
        pfn += if run == 0 { 1 } else { run };
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn rust_mm_reserve_pages(addr: u64, count: u32) {
    let p = pa();
    if p.bitmap.is_null() {
        return;
    }
    let first = addr / PAGE_SIZE;
    let mut j = 0u64;
    while j < count as u64 {
        let cur = first + j;
        if cur < p.max_pfn && !page_used(cur) {
            page_mark_used(cur);
            p.free_pfn = p.free_pfn.saturating_sub(1);
        }
        j += 1;
    }
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_pages(addr: u64, count: u32) {
    let p = pa();
    if p.bitmap.is_null() {
        return;
    }
    let pfn = addr / PAGE_SIZE;
    let mut j = 0u64;
    while j < count as u64 {
        let cur = pfn + j;
        if cur < p.max_pfn && page_used(cur) {
            page_mark_free(cur);
            p.free_pfn += 1;
        }
        j += 1;
    }
}

#[no_mangle]
pub unsafe extern "C" fn rust_total_pages() -> u64 {
    pa().max_pfn
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_pages_count() -> u64 {
    pa().free_pfn
}

#[no_mangle]
pub unsafe extern "C" fn rust_total_memory_bytes() -> u64 {
    pa().total_bytes
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_memory_bytes() -> u64 {
    pa().free_pfn * PAGE_SIZE
}

#[no_mangle]
pub unsafe extern "C" fn rust_slab_init() {
    let c = caches();
    let mut i = 0usize;
    while i < NR_CACHES {
        c[i].size = CACHE_SIZES[i];
        c[i].per_slab = (PAGE_SIZE / CACHE_SIZES[i] as u64) as u32;
        c[i].free_list = core::ptr::null_mut();
        c[i].allocated = 0;
        c[i].slabs = 0;
        i += 1;
    }
}

unsafe fn cache_index_for(size: u64) -> usize {
    let need = size + HEADER_SIZE;
    let mut i = 0usize;
    while i < NR_CACHES {
        if need <= CACHE_SIZES[i] as u64 {
            return i;
        }
        i += 1;
    }
    NR_CACHES
}

unsafe fn grow_cache(index: usize) {
    let c = caches();
    let page = rust_alloc_pages(1);
    if page == 0 {
        return;
    }
    let base = page as *mut u8;
    c[index].slabs += 1;

    let size = c[index].size as u64;
    let per_slab = c[index].per_slab as u64;
    let mut obj = 0u64;
    while obj < per_slab {
        let ptr = base.add((obj * size) as usize);
        (*(ptr as *mut *mut u8)) = c[index].free_list;
        c[index].free_list = ptr;
        obj += 1;
    }
}

#[no_mangle]
pub unsafe extern "C" fn rust_kmalloc(size: usize) -> *mut u8 {
    if size == 0 {
        return core::ptr::null_mut();
    }
    let index = cache_index_for(size as u64);
    if index >= NR_CACHES {
        return core::ptr::null_mut();
    }

    let c = caches();
    if c[index].free_list.is_null() {
        grow_cache(index);
    }
    if c[index].free_list.is_null() {
        return core::ptr::null_mut();
    }

    let object = c[index].free_list;
    c[index].free_list = *(object as *mut *mut u8);
    c[index].allocated += 1;

    let header = object as *mut BlockHeader;
    (*header).magic = KMALLOC_MAGIC;
    (*header).cache = index as u32;
    (*header).requested = size as u64;

    object.add(HEADER_SIZE as usize)
}

#[no_mangle]
pub unsafe extern "C" fn rust_kzalloc(size: usize) -> *mut u8 {
    let ptr = rust_kmalloc(size);
    if !ptr.is_null() {
        let mut i = 0usize;
        while i < size {
            *ptr.add(i) = 0;
            i += 1;
        }
    }
    ptr
}

#[no_mangle]
pub unsafe extern "C" fn rust_kfree(ptr: *mut u8) {
    if ptr.is_null() {
        return;
    }
    let header = ptr.sub(HEADER_SIZE as usize) as *mut BlockHeader;
    if (*header).magic != KMALLOC_MAGIC {
        return;
    }
    let index = (*header).cache as usize;
    if index >= NR_CACHES {
        return;
    }

    let c = caches();
    (*header).magic = 0;
    (*(header as *mut *mut u8)) = c[index].free_list;
    c[index].free_list = header as *mut u8;
    c[index].allocated = c[index].allocated.saturating_sub(1);
}

#[no_mangle]
pub unsafe extern "C" fn rust_krealloc(ptr: *mut u8, size: usize) -> *mut u8 {
    if ptr.is_null() {
        return rust_kmalloc(size);
    }
    let header = ptr.sub(HEADER_SIZE as usize) as *mut BlockHeader;
    if (*header).magic != KMALLOC_MAGIC {
        return core::ptr::null_mut();
    }
    let old_size = (*header).requested as usize;
    let new_ptr = rust_kmalloc(size);
    if new_ptr.is_null() {
        return core::ptr::null_mut();
    }
    let copy = min(old_size, size);
    let mut i = 0usize;
    while i < copy {
        *new_ptr.add(i) = *ptr.add(i);
        i += 1;
    }
    rust_kfree(ptr);
    new_ptr
}

/// Fill up to `max` cache statistics records and return the number written.
#[no_mangle]
pub unsafe extern "C" fn rust_slab_stats(out: *mut SlabStat, max: u32) -> u32 {
    if out.is_null() {
        return 0;
    }
    let c = caches();
    let mut n = 0u32;
    let mut i = 0usize;
    while i < NR_CACHES && n < max {
        let stat = &mut *out.add(n as usize);
        stat.size = c[i].size;
        stat.objects = c[i].per_slab;
        stat.allocated = c[i].allocated;
        stat.slabs = c[i].slabs;
        n += 1;
        i += 1;
    }
    n
}
