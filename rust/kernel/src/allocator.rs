// SPDX-License-Identifier: GPL-2.0

use core::alloc::{GlobalAlloc, Layout};

use crate::mm::{rust_kfree, rust_kmalloc};

pub struct KernelAllocator;

unsafe impl GlobalAlloc for KernelAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        rust_kmalloc(layout.size())
    }

    unsafe fn dealloc(&self, ptr: *mut u8, _layout: Layout) {
        rust_kfree(ptr);
    }
}

#[global_allocator]
static ALLOCATOR: KernelAllocator = KernelAllocator;
