// SPDX-License-Identifier: GPL-2.0

use core::ffi::c_void;
use core::fmt;

use crate::mm::{rust_kfree, rust_kmalloc};

extern "C" {
    fn memcpy(dest: *mut c_void, src: *const c_void, count: usize) -> *mut c_void;
}

pub struct KString {
    ptr: *mut u8,
    len: usize,
    cap: usize,
}

impl KString {
    pub const fn new() -> Self {
        Self {
            ptr: core::ptr::null_mut(),
            len: 0,
            cap: 0,
        }
    }

    pub fn len(&self) -> usize {
        self.len
    }

    pub fn as_bytes(&self) -> &[u8] {
        if self.ptr.is_null() {
            &[]
        } else {
            unsafe { core::slice::from_raw_parts(self.ptr, self.len) }
        }
    }

    fn reserve(&mut self, additional: usize) -> bool {
        let needed = self.len + additional;
        if needed <= self.cap {
            return true;
        }

        let mut new_cap = if self.cap == 0 { 32 } else { self.cap * 2 };
        while new_cap < needed {
            new_cap *= 2;
        }

        let new_ptr = unsafe { rust_kmalloc(new_cap) };
        if new_ptr.is_null() {
            return false;
        }

        if !self.ptr.is_null() && self.len != 0 {
            unsafe {
                memcpy(
                    new_ptr as *mut c_void,
                    self.ptr as *const c_void,
                    self.len,
                );
            }
        }

        if !self.ptr.is_null() {
            unsafe { rust_kfree(self.ptr) };
        }

        self.ptr = new_ptr;
        self.cap = new_cap;
        true
    }

    pub fn push_bytes(&mut self, bytes: &[u8]) -> bool {
        if !self.reserve(bytes.len()) {
            return false;
        }

        unsafe {
            core::ptr::copy_nonoverlapping(bytes.as_ptr(), self.ptr.add(self.len), bytes.len());
        }
        self.len += bytes.len();
        true
    }
}

impl fmt::Write for KString {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        if self.push_bytes(s.as_bytes()) {
            Ok(())
        } else {
            Err(fmt::Error)
        }
    }
}

impl Drop for KString {
    fn drop(&mut self) {
        if !self.ptr.is_null() {
            unsafe { rust_kfree(self.ptr) };
            self.ptr = core::ptr::null_mut();
        }
    }
}
