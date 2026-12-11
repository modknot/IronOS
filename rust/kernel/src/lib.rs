// SPDX-License-Identifier: GPL-2.0
// The crate is built for x86_64-unknown-none and linked in as a static
// library.

#![no_std]
#![allow(dead_code)]

mod allocator;
mod bootmem;
mod mm;
mod string;
mod sync;
mod vmm;

use core::panic::PanicInfo;

extern "C" {
    fn panic_rust(msg: *const u8) -> !;
}

static PANIC_MESSAGE: &[u8] = b"rust kernel panic\0";

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    unsafe { panic_rust(PANIC_MESSAGE.as_ptr()) }
}

/// Fill `buf` with a short description of the Rust subsystem.
/// Returns the number of bytes written, excluding the terminating NUL.
#[no_mangle]
pub extern "C" fn rust_sysinfo(buf: *mut u8, buflen: usize) -> usize {
    use core::fmt::Write;

    if buf.is_null() || buflen == 0 {
        return 0;
    }

    let mut text = string::KString::new();
    let _ = write!(
        &mut text,
        "rust: no_std crate, global allocator on kmalloc/kfree, {} bytes buffer",
        buflen
    );

    let n = core::cmp::min(text.len(), buflen - 1);
    unsafe {
        core::ptr::copy_nonoverlapping(text.as_bytes().as_ptr(), buf, n);
        *buf.add(n) = 0;
    }

    n
}

/// Allocate and free memory through the Rust global allocator.
/// Returns 0 on success and -1 on failure.
#[no_mangle]
pub extern "C" fn rust_alloc_selftest() -> i32 {
    use core::fmt::Write;

    let mut text = string::KString::new();

    for i in 0..128u32 {
        if write!(&mut text, "{} ", i).is_err() {
            return -1;
        }
    }

    if text.len() == 0 {
        return -1;
    }

    unsafe {
        let zeroed = mm::rust_kzalloc(257);
        if zeroed.is_null() {
            return -1;
        }
        for i in 0..257 {
            if *zeroed.add(i) != 0 {
                mm::rust_kfree(zeroed);
                return -1;
            }
        }
        mm::rust_kfree(zeroed);

        let original = mm::rust_kmalloc(100);
        if original.is_null() {
            return -1;
        }
        for i in 0..100 {
            *original.add(i) = i as u8;
        }
        let grown = mm::rust_krealloc(original, 8192);
        if grown.is_null() {
            mm::rust_kfree(original);
            return -1;
        }
        for i in 0..100 {
            if *grown.add(i) != i as u8 {
                mm::rust_kfree(grown);
                return -1;
            }
        }
        mm::rust_kfree(grown);

        let aligned = mm::rust_alloc_aligned(64, 4096);
        if aligned.is_null() || aligned as usize & 4095 != 0 {
            mm::rust_kfree(aligned);
            return -1;
        }
        mm::rust_kfree(aligned);

        let free_before = mm::rust_free_pages_count();
        let pages = mm::rust_alloc_pages(2);
        if pages == 0 {
            return -1;
        }
        mm::rust_free_pages(pages, 2);
        if mm::rust_free_pages_count() != free_before {
            return -1;
        }
    }

    0
}
