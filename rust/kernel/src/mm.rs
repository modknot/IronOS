// SPDX-License-Identifier: GPL-2.0

use crate::sync::SpinLock;
use core::cmp::min;

const PAGE_SHIFT: u32 = 12;
const PAGE_SIZE: u64 = 1 << PAGE_SHIFT;
const PAGES_PER_WORD: u64 = 64;
const LOW_RESERVED: u64 = 0x10_0000;
const DIRECT_MAP_LIMIT: u64 = 0x10_0000_0000;

const NR_CACHES: usize = 7;
const CACHE_SIZES: [u32; NR_CACHES] = [64, 128, 256, 512, 1024, 2048, 4096];
const HEADER_SIZE: usize = 32;
const KMALLOC_MAGIC: u32 = 0x4b4d_414c;
const LARGE_ALLOCATION: u32 = u32::MAX;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Region {
    pub start: u64,
    pub end: u64,
}

#[repr(C)]
#[derive(Clone, Copy)]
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
    base: u64,
    pages: u64,
}

struct PageAllocator {
    bitmap: *mut u64,
    reserved: *mut u64,
    words: u64,
    max_pfn: u64,
    free_pfn: u64,
    total_bytes: u64,
}

unsafe impl Send for PageAllocator {}

impl PageAllocator {
    const fn new() -> Self {
        Self {
            bitmap: core::ptr::null_mut(),
            reserved: core::ptr::null_mut(),
            words: 0,
            max_pfn: 0,
            free_pfn: 0,
            total_bytes: 0,
        }
    }

    unsafe fn used(&self, pfn: u64) -> bool {
        let word = pfn / PAGES_PER_WORD;
        let bit = pfn % PAGES_PER_WORD;
        (*self.bitmap.add(word as usize) >> bit) & 1 != 0
    }

    unsafe fn is_reserved(&self, pfn: u64) -> bool {
        let word = pfn / PAGES_PER_WORD;
        let bit = pfn % PAGES_PER_WORD;
        (*self.reserved.add(word as usize) >> bit) & 1 != 0
    }

    unsafe fn set_used(&mut self, pfn: u64, used: bool) {
        let word = pfn / PAGES_PER_WORD;
        let bit = pfn % PAGES_PER_WORD;
        let mask = 1u64 << bit;
        let entry = self.bitmap.add(word as usize);
        if used {
            *entry |= mask;
        } else {
            *entry &= !mask;
        }
    }

    unsafe fn set_reserved(&mut self, pfn: u64, reserved: bool) {
        let word = pfn / PAGES_PER_WORD;
        let bit = pfn % PAGES_PER_WORD;
        let mask = 1u64 << bit;
        let entry = self.reserved.add(word as usize);
        if reserved {
            *entry |= mask;
        } else {
            *entry &= !mask;
        }
    }

    unsafe fn free_region(&mut self, start: u64, end: u64) {
        if end <= start {
            return;
        }
        let first = start / PAGE_SIZE + u64::from(start % PAGE_SIZE != 0);
        let last = min(end / PAGE_SIZE, self.max_pfn);
        let mut pfn = first;
        while pfn < last {
            self.set_used(pfn, false);
            self.set_reserved(pfn, false);
            pfn += 1;
        }
    }

    unsafe fn reserve_range(&mut self, start: u64, end: u64) {
        if end <= start {
            return;
        }
        let first = start / PAGE_SIZE;
        let last = min(
            end / PAGE_SIZE + u64::from(end % PAGE_SIZE != 0),
            self.max_pfn,
        );
        let mut pfn = first;
        while pfn < last {
            if !self.used(pfn) {
                self.free_pfn = self.free_pfn.saturating_sub(1);
            }
            self.set_used(pfn, true);
            self.set_reserved(pfn, true);
            pfn += 1;
        }
    }

    unsafe fn free_count(&self) -> u64 {
        let mut count = 0u64;
        let mut pfn = 0u64;
        while pfn < self.max_pfn {
            if !self.used(pfn) {
                count += 1;
            }
            pfn += 1;
        }
        count
    }
}

struct Cache {
    size: u32,
    per_slab: u32,
    free_list: *mut u8,
    allocated: u64,
    slabs: u64,
}

unsafe impl Send for Cache {}

impl Cache {
    const EMPTY: Self = Self {
        size: 0,
        per_slab: 0,
        free_list: core::ptr::null_mut(),
        allocated: 0,
        slabs: 0,
    };
}

struct MemoryState {
    pages: PageAllocator,
    caches: [Cache; NR_CACHES],
}

impl MemoryState {
    const fn new() -> Self {
        Self {
            pages: PageAllocator::new(),
            caches: [Cache::EMPTY; NR_CACHES],
        }
    }
}

static MEMORY: SpinLock<MemoryState> = SpinLock::new(MemoryState::new());

extern "C" {
    fn printk(fmt: *const u8, ...);
}

unsafe fn alloc_pages_locked(state: &mut MemoryState, count: u32) -> u64 {
    let pages = &mut state.pages;
    let need = count as u64;
    if need == 0 || pages.bitmap.is_null() || need > pages.max_pfn {
        return 0;
    }

    let mut pfn = 1u64;
    while pfn <= pages.max_pfn - need {
        let mut run = 0u64;
        while run < need && !pages.used(pfn + run) {
            run += 1;
        }
        if run == need {
            let mut index = 0u64;
            while index < need {
                pages.set_used(pfn + index, true);
                index += 1;
            }
            pages.free_pfn -= need;
            return pfn * PAGE_SIZE;
        }
        pfn += if run == 0 { 1 } else { run };
    }
    0
}

unsafe fn free_pages_locked(state: &mut MemoryState, addr: u64, count: u32) -> bool {
    let pages = &mut state.pages;
    if pages.bitmap.is_null() || count == 0 || addr % PAGE_SIZE != 0 {
        return false;
    }
    let first = addr / PAGE_SIZE;
    let Some(end) = first.checked_add(count as u64) else {
        return false;
    };
    if end > pages.max_pfn {
        return false;
    }

    let mut pfn = first;
    while pfn < end {
        if !pages.used(pfn) || pages.is_reserved(pfn) {
            return false;
        }
        pfn += 1;
    }

    pfn = first;
    while pfn < end {
        pages.set_used(pfn, false);
        pfn += 1;
    }
    pages.free_pfn += count as u64;
    true
}

unsafe fn reserve_pages_locked(state: &mut MemoryState, addr: u64, count: u32) {
    let start = addr & !(PAGE_SIZE - 1);
    let Some(end) = start.checked_add(count as u64 * PAGE_SIZE) else {
        return;
    };
    state.pages.reserve_range(start, end);
}

unsafe fn initialize_pages(
    pages: &mut PageAllocator,
    regions: *const Region,
    nr_regions: u32,
    kernel_start: u64,
    kernel_end: u64,
    max_addr: u64,
) -> u64 {
    if regions.is_null() || nr_regions == 0 {
        return 0;
    }

    let mut highest = 0u64;
    let mut usable_bytes = 0u64;
    let mut i = 0usize;
    while i < nr_regions as usize {
        let region = &*regions.add(i);
        if region.end > region.start {
            highest = highest.max(region.end);
            let start = region.start.min(DIRECT_MAP_LIMIT);
            let end = region.end.min(DIRECT_MAP_LIMIT);
            if end > start {
                let Some(total) = usable_bytes.checked_add(end - start) else {
                    return 0;
                };
                usable_bytes = total;
            }
        }
        i += 1;
    }

    let cap = min(min(max_addr, highest), DIRECT_MAP_LIMIT);
    if cap < PAGE_SIZE {
        return 0;
    }

    let max_pfn = cap / PAGE_SIZE;
    let words = max_pfn.div_ceil(PAGES_PER_WORD);
    let bitmap_data_bytes = match words.checked_mul(16) {
        Some(bytes) => bytes,
        None => return 0,
    };
    let bitmap_bytes = match bitmap_data_bytes.checked_add(PAGE_SIZE - 1) {
        Some(bytes) => bytes / PAGE_SIZE * PAGE_SIZE,
        None => return 0,
    };

    let mut bitmap_addr = 0u64;
    i = 0;
    while i < nr_regions as usize {
        let region = &*regions.add(i);
        let region_end = min(region.end, cap);
        if region_end > region.start && region_end - region.start >= bitmap_bytes {
            let candidate = (region_end - bitmap_bytes) & !(PAGE_SIZE - 1);
            let Some(candidate_end) = candidate.checked_add(bitmap_bytes) else {
                i += 1;
                continue;
            };
            let overlaps_kernel = candidate < kernel_end && candidate_end > kernel_start;
            if candidate >= region.start && candidate != 0 && !overlaps_kernel {
                bitmap_addr = candidate;
                break;
            }
        }
        i += 1;
    }
    if bitmap_addr == 0 {
        return 0;
    }

    pages.bitmap = bitmap_addr as *mut u64;
    pages.reserved = pages.bitmap.add(words as usize);
    pages.words = words;
    pages.max_pfn = max_pfn;
    pages.free_pfn = 0;
    pages.total_bytes = usable_bytes;

    let mut word = 0u64;
    while word < words {
        *pages.bitmap.add(word as usize) = !0u64;
        *pages.reserved.add(word as usize) = !0u64;
        word += 1;
    }

    i = 0;
    while i < nr_regions as usize {
        let region = &*regions.add(i);
        pages.free_region(region.start, min(region.end, cap));
        i += 1;
    }

    pages.reserve_range(0, LOW_RESERVED);
    pages.reserve_range(bitmap_addr, bitmap_addr + bitmap_bytes);
    pages.reserve_range(kernel_start, kernel_end);
    pages.free_pfn = pages.free_count();
    usable_bytes
}

fn align_up(value: usize, align: usize) -> Option<usize> {
    value.checked_add(align - 1).map(|v| v & !(align - 1))
}

fn cache_index_for(size: usize) -> Option<usize> {
    let need = size.checked_add(HEADER_SIZE)?;
    CACHE_SIZES.iter().position(|&class| need <= class as usize)
}

unsafe fn grow_cache(state: &mut MemoryState, index: usize) -> bool {
    let page = alloc_pages_locked(state, 1);
    if page == 0 {
        return false;
    }

    let cache = &mut state.caches[index];
    cache.slabs += 1;
    let mut object = 0u32;
    while object < cache.per_slab {
        let ptr = (page as *mut u8).add((object * cache.size) as usize);
        *(ptr as *mut *mut u8) = cache.free_list;
        cache.free_list = ptr;
        object += 1;
    }
    true
}

unsafe fn alloc_large(state: &mut MemoryState, size: usize, align: usize) -> *mut u8 {
    let Some(total) = size
        .checked_add(HEADER_SIZE)
        .and_then(|n| n.checked_add(align - 1))
    else {
        return core::ptr::null_mut();
    };
    let pages = total.div_ceil(PAGE_SIZE as usize);
    if pages == 0 || pages > u32::MAX as usize {
        return core::ptr::null_mut();
    }
    let base = alloc_pages_locked(state, pages as u32);
    if base == 0 {
        return core::ptr::null_mut();
    }

    let Some(user_addr) = (base as usize)
        .checked_add(HEADER_SIZE)
        .and_then(|addr| align_up(addr, align))
    else {
        let _ = free_pages_locked(state, base, pages as u32);
        return core::ptr::null_mut();
    };
    let Some(end) = base.checked_add((pages as u64) * PAGE_SIZE) else {
        let _ = free_pages_locked(state, base, pages as u32);
        return core::ptr::null_mut();
    };
    if user_addr
        .checked_add(size)
        .map_or(true, |user_end| user_end as u64 > end)
    {
        let _ = free_pages_locked(state, base, pages as u32);
        return core::ptr::null_mut();
    }

    let user = user_addr as *mut u8;
    let header = user.sub(HEADER_SIZE) as *mut BlockHeader;
    header.write(BlockHeader {
        magic: KMALLOC_MAGIC,
        cache: LARGE_ALLOCATION,
        requested: size as u64,
        base,
        pages: pages as u64,
    });
    user
}

unsafe fn alloc_locked(state: &mut MemoryState, size: usize, align: usize) -> *mut u8 {
    if size == 0 || align == 0 || !align.is_power_of_two() {
        return core::ptr::null_mut();
    }

    if align <= 16 {
        if let Some(index) = cache_index_for(size) {
            if state.caches[index].free_list.is_null() && !grow_cache(state, index) {
                return core::ptr::null_mut();
            }

            let cache = &mut state.caches[index];
            let object = cache.free_list;
            if object.is_null() {
                return core::ptr::null_mut();
            }
            cache.free_list = *(object as *mut *mut u8);
            cache.allocated += 1;

            let header = object as *mut BlockHeader;
            header.write(BlockHeader {
                magic: KMALLOC_MAGIC,
                cache: index as u32,
                requested: size as u64,
                base: 0,
                pages: 0,
            });
            return object.add(HEADER_SIZE);
        }
    }

    alloc_large(state, size, align)
}

unsafe fn free_locked(state: &mut MemoryState, ptr: *mut u8) {
    if ptr.is_null() || (ptr as usize) < HEADER_SIZE {
        return;
    }
    let header = ptr.sub(HEADER_SIZE) as *mut BlockHeader;
    if (*header).magic != KMALLOC_MAGIC {
        return;
    }

    if (*header).cache == LARGE_ALLOCATION {
        let base = (*header).base;
        let pages = (*header).pages;
        if pages > 0 && pages <= u32::MAX as u64 {
            (*header).magic = 0;
            let _ = free_pages_locked(state, base, pages as u32);
        }
        return;
    }

    let index = (*header).cache as usize;
    if index >= NR_CACHES {
        return;
    }
    (*header).magic = 0;
    *(header as *mut *mut u8) = state.caches[index].free_list;
    state.caches[index].free_list = header as *mut u8;
    state.caches[index].allocated = state.caches[index].allocated.saturating_sub(1);
}

#[no_mangle]
pub unsafe extern "C" fn rust_mm_init(
    regions: *const Region,
    nr_regions: u32,
    kernel_start: u64,
    kernel_end: u64,
    max_addr: u64,
) -> u64 {
    let mut state = MEMORY.lock();
    initialize_pages(
        &mut state.pages,
        regions,
        nr_regions,
        kernel_start,
        kernel_end,
        max_addr,
    )
}

#[no_mangle]
pub unsafe extern "C" fn rust_alloc_pages(count: u32) -> u64 {
    alloc_pages_locked(&mut MEMORY.lock(), count)
}

#[no_mangle]
pub unsafe extern "C" fn rust_mm_reserve_pages(addr: u64, count: u32) {
    reserve_pages_locked(&mut MEMORY.lock(), addr, count);
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_pages(addr: u64, count: u32) {
    let _ = free_pages_locked(&mut MEMORY.lock(), addr, count);
}

#[no_mangle]
pub unsafe extern "C" fn rust_total_pages() -> u64 {
    MEMORY.lock().pages.max_pfn
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_pages_count() -> u64 {
    MEMORY.lock().pages.free_pfn
}

#[no_mangle]
pub unsafe extern "C" fn rust_total_memory_bytes() -> u64 {
    MEMORY.lock().pages.total_bytes
}

#[no_mangle]
pub unsafe extern "C" fn rust_free_memory_bytes() -> u64 {
    MEMORY.lock().pages.free_pfn * PAGE_SIZE
}

#[no_mangle]
pub unsafe extern "C" fn rust_slab_init() {
    let mut state = MEMORY.lock();
    let mut i = 0usize;
    while i < NR_CACHES {
        state.caches[i].size = CACHE_SIZES[i];
        state.caches[i].per_slab = (PAGE_SIZE as u32) / CACHE_SIZES[i];
        state.caches[i].free_list = core::ptr::null_mut();
        state.caches[i].allocated = 0;
        state.caches[i].slabs = 0;
        i += 1;
    }
}

pub unsafe fn rust_alloc_aligned(size: usize, align: usize) -> *mut u8 {
    alloc_locked(&mut MEMORY.lock(), size, align)
}

#[no_mangle]
pub unsafe extern "C" fn rust_kmalloc(size: usize) -> *mut u8 {
    alloc_locked(&mut MEMORY.lock(), size, 16)
}

#[no_mangle]
pub unsafe extern "C" fn rust_kzalloc(size: usize) -> *mut u8 {
    let ptr = rust_kmalloc(size);
    if !ptr.is_null() {
        core::ptr::write_bytes(ptr, 0, size);
    }
    ptr
}

#[no_mangle]
pub unsafe extern "C" fn rust_kfree(ptr: *mut u8) {
    free_locked(&mut MEMORY.lock(), ptr);
}

#[no_mangle]
pub unsafe extern "C" fn rust_krealloc(ptr: *mut u8, size: usize) -> *mut u8 {
    if ptr.is_null() {
        return rust_kmalloc(size);
    }
    if size == 0 {
        rust_kfree(ptr);
        return core::ptr::null_mut();
    }

    let old_size = {
        let _state = MEMORY.lock();
        if (ptr as usize) < HEADER_SIZE {
            return core::ptr::null_mut();
        }
        let header = ptr.sub(HEADER_SIZE) as *const BlockHeader;
        if (*header).magic != KMALLOC_MAGIC {
            return core::ptr::null_mut();
        }
        (*header).requested as usize
    };

    let new_ptr = rust_kmalloc(size);
    if new_ptr.is_null() {
        return core::ptr::null_mut();
    }
    core::ptr::copy_nonoverlapping(ptr, new_ptr, min(old_size, size));
    rust_kfree(ptr);
    new_ptr
}

#[no_mangle]
pub unsafe extern "C" fn rust_slab_stats(out: *mut SlabStat, max: u32) -> u32 {
    if out.is_null() {
        return 0;
    }
    let state = MEMORY.lock();
    let n = min(NR_CACHES as u32, max);
    let mut i = 0u32;
    while i < n {
        let cache = &state.caches[i as usize];
        out.add(i as usize).write(SlabStat {
            size: cache.size,
            objects: cache.per_slab,
            allocated: cache.allocated,
            slabs: cache.slabs,
        });
        i += 1;
    }
    n
}

#[no_mangle]
pub unsafe extern "C" fn slab_print_stats() {
    let mut stats = [SlabStat {
        size: 0,
        objects: 0,
        allocated: 0,
        slabs: 0,
    }; NR_CACHES];
    let count = rust_slab_stats(stats.as_mut_ptr(), NR_CACHES as u32);
    let mut total = 0u64;
    for stat in stats.iter().take(count as usize) {
        if stat.allocated == 0 {
            continue;
        }
        printk(
            b"slab: size %4u: %llu allocated in %llu slabs\n\0".as_ptr(),
            stat.size,
            stat.allocated,
            stat.slabs,
        );
        total += stat.allocated;
    }
    printk(b"slab: %llu objects allocated in total\n\0".as_ptr(), total);
}
