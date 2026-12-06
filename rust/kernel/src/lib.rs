// SPDX-License-Identifier: GPL-2.0
// The crate is built for x86_64-unknown-none and linked in as a static
// library.

#![no_std]
#![allow(dead_code)]

mod allocator;
mod mm;
mod string;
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

    0
}
