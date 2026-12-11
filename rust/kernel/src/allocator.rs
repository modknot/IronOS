// SPDX-License-Identifier: GPL-2.0

use core::alloc::{GlobalAlloc, Layout};

use crate::mm::{rust_alloc_aligned, rust_kfree};

pub struct KernelAllocator;

unsafe impl GlobalAlloc for KernelAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        rust_alloc_aligned(layout.size(), layout.align())
    }

    unsafe fn dealloc(&self, ptr: *mut u8, _layout: Layout) {
        rust_kfree(ptr);
    }
}

#[global_allocator]
static ALLOCATOR: KernelAllocator = KernelAllocator;
