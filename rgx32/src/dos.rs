// SPDX-License-Identifier: Apache-2.0

//! Thin wrappers over Watcom 32-bit DOS CauseWay libc shim (`c/dos_shim.c`).

use alloc::vec;
use alloc::vec::Vec;
use core::alloc::{GlobalAlloc, Layout};
use core::ffi::c_void;
use core::panic::PanicInfo;

pub const ATTR_NORMAL: u32 = 0x00;
pub const ATTR_RDONLY: u32 = 0x01;
pub const ATTR_HIDDEN: u32 = 0x02;
pub const ATTR_SYSTEM: u32 = 0x04;
pub const ATTR_SUBDIR: u32 = 0x10;
pub const ATTR_ARCH: u32 = 0x20;

extern "C" {
    fn dos_malloc(size: usize) -> *mut c_void;
    fn dos_free(ptr: *mut c_void);
    fn dos_realloc(ptr: *mut c_void, size: usize) -> *mut c_void;
    fn dos_write_stdout(buf: *const u8, len: usize);
    fn dos_write_stderr(buf: *const u8, len: usize);
    fn dos_flush_stdout();
    fn dos_exit(code: i32) -> !;
    fn dos_fopen_rb(path: *const u8) -> *mut c_void;
    fn dos_fopen_wb(path: *const u8) -> *mut c_void;
    fn dos_fread(buf: *mut u8, len: usize, fp: *mut c_void) -> usize;
    fn dos_fwrite(buf: *const u8, len: usize, fp: *mut c_void) -> usize;
    fn dos_fseek(fp: *mut c_void, offset: i32, whence: i32) -> i32;
    fn dos_ftell(fp: *mut c_void) -> i32;
    fn dos_fclose(fp: *mut c_void);
    fn dos_mkdir(path: *const u8) -> i32;
    fn dos_find_struct_size() -> usize;
    fn dos_findfirst(pattern: *const u8, attr: u32, out_find_t: *mut u8) -> i32;
    fn dos_findnext(find_t: *mut u8) -> i32;
    fn dos_find_info(
        find_t: *const u8,
        out_attrib: *mut u32,
        out_name: *mut u8,
        cap: usize,
    ) -> i32;
}

pub struct DosAlloc;

// Watcom malloc returns 4-byte aligned pointers; alignments > 4 store the raw
// base pointer right before the aligned user pointer.
unsafe impl GlobalAlloc for DosAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let size = layout.size().max(1);
        let align = layout.align().max(4);
        if align <= 4 {
            dos_malloc(size).cast::<u8>()
        } else {
            let total = match size.checked_add(align + core::mem::size_of::<usize>()) {
                Some(n) => n,
                None => return core::ptr::null_mut(),
            };
            let raw = dos_malloc(total) as usize;
            if raw == 0 {
                return core::ptr::null_mut();
            }
            let hdr_end = raw + core::mem::size_of::<usize>();
            let aligned = (hdr_end + align - 1) & !(align - 1);
            let slot = (aligned - core::mem::size_of::<usize>()) as *mut usize;
            *slot = raw;
            aligned as *mut u8
        }
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        if ptr.is_null() {
            return;
        }
        let align = layout.align().max(4);
        if align <= 4 {
            dos_free(ptr.cast::<c_void>());
        } else {
            let slot = (ptr as usize - core::mem::size_of::<usize>()) as *const usize;
            let raw = *slot as *mut c_void;
            dos_free(raw);
        }
    }

    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        if layout.align() <= 4 {
            return dos_realloc(ptr.cast::<c_void>(), new_size.max(1)).cast::<u8>();
        }
        let new_layout = match Layout::from_size_align(new_size, layout.align()) {
            Ok(l) => l,
            Err(_) => return core::ptr::null_mut(),
        };
        let new_ptr = self.alloc(new_layout);
        if !new_ptr.is_null() {
            let copy_len = layout.size().min(new_size);
            core::ptr::copy_nonoverlapping(ptr, new_ptr, copy_len);
            self.dealloc(ptr, layout);
        }
        new_ptr
    }
}

#[global_allocator]
static ALLOCATOR: DosAlloc = DosAlloc;

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    stderr_write(b"rgx32: fatal panic\n");
    unsafe { dos_exit(2) }
}

// Single-threaded DOS 64-bit atomic shims for i486 targets lacking `cmpxchg8b`.
#[no_mangle]
pub unsafe extern "C" fn __atomic_load_8(ptr: *const u64, _order: i32) -> u64 {
    core::ptr::read_volatile(ptr)
}

#[no_mangle]
pub unsafe extern "C" fn __atomic_store_8(ptr: *mut u64, val: u64, _order: i32) {
    core::ptr::write_volatile(ptr, val);
}

#[no_mangle]
pub unsafe extern "C" fn __atomic_fetch_add_8(ptr: *mut u64, val: u64, _order: i32) -> u64 {
    let old = core::ptr::read_volatile(ptr);
    core::ptr::write_volatile(ptr, old.wrapping_add(val));
    old
}

#[no_mangle]
pub unsafe extern "C" fn __atomic_fetch_sub_8(ptr: *mut u64, val: u64, _order: i32) -> u64 {
    let old = core::ptr::read_volatile(ptr);
    core::ptr::write_volatile(ptr, old.wrapping_sub(val));
    old
}

#[no_mangle]
pub unsafe extern "C" fn __atomic_exchange_8(ptr: *mut u64, val: u64, _order: i32) -> u64 {
    let old = core::ptr::read_volatile(ptr);
    core::ptr::write_volatile(ptr, val);
    old
}

#[no_mangle]
pub unsafe extern "C" fn __atomic_compare_exchange_8(
    ptr: *mut u64,
    expected: *mut u64,
    desired: u64,
    _weak: bool,
    _success: i32,
    _failure: i32,
) -> bool {
    let cur = core::ptr::read_volatile(ptr);
    let exp = core::ptr::read_volatile(expected);
    if cur == exp {
        core::ptr::write_volatile(ptr, desired);
        true
    } else {
        core::ptr::write_volatile(expected, cur);
        false
    }
}

pub fn stdout_write(bytes: &[u8]) {
    if !bytes.is_empty() {
        unsafe { dos_write_stdout(bytes.as_ptr(), bytes.len()) }
    }
}

pub fn stderr_write(bytes: &[u8]) {
    if !bytes.is_empty() {
        unsafe { dos_write_stderr(bytes.as_ptr(), bytes.len()) }
    }
}

pub fn stdout_flush() {
    unsafe { dos_flush_stdout() }
}

pub fn mkdir(path: &str) -> bool {
    with_cstr(path, |cpath| unsafe { dos_mkdir(cpath) == 0 })
}

fn with_cstr<T>(s: &str, f: impl FnOnce(*const u8) -> T) -> T {
    let mut buf = Vec::with_capacity(s.len() + 1);
    buf.extend_from_slice(s.as_bytes());
    buf.push(0);
    f(buf.as_ptr())
}

pub struct DosFile {
    fp: *mut c_void,
}

impl DosFile {
    pub fn open_rb(path: &str) -> Option<Self> {
        let fp = with_cstr(path, |cpath| unsafe { dos_fopen_rb(cpath) });
        if fp.is_null() {
            None
        } else {
            Some(Self { fp })
        }
    }

    pub fn read(&mut self, buf: &mut [u8]) -> usize {
        unsafe { dos_fread(buf.as_mut_ptr(), buf.len(), self.fp) }
    }

    pub fn seek_set(&mut self, off: i32) -> bool {
        unsafe { dos_fseek(self.fp, off, 0) == 0 }
    }

    pub fn seek_end(&mut self) -> Option<u32> {
        unsafe {
            if dos_fseek(self.fp, 0, 2) != 0 {
                return None;
            }
            let pos = dos_ftell(self.fp);
            if pos < 0 {
                None
            } else {
                Some(pos as u32)
            }
        }
    }

    pub fn read_all_capped(&mut self, max_bytes: usize) -> Option<Vec<u8>> {
        let size = self.seek_end()? as usize;
        if size > max_bytes || !self.seek_set(0) {
            return None;
        }
        let mut out = vec![0u8; size];
        let mut off = 0;
        while off < size {
            let n = self.read(&mut out[off..]);
            if n == 0 {
                break;
            }
            off += n;
        }
        out.truncate(off);
        Some(out)
    }
}

impl Drop for DosFile {
    fn drop(&mut self) {
        unsafe { dos_fclose(self.fp) }
    }
}

pub struct DosOutFile {
    fp: *mut c_void,
}

impl DosOutFile {
    pub fn create_wb(path: &str) -> Option<Self> {
        let fp = with_cstr(path, |cpath| unsafe { dos_fopen_wb(cpath) });
        if fp.is_null() {
            None
        } else {
            Some(Self { fp })
        }
    }

    pub fn write_all(&mut self, data: &[u8]) -> bool {
        let mut off = 0usize;
        while off < data.len() {
            let n = unsafe { dos_fwrite(data[off..].as_ptr(), data.len() - off, self.fp) };
            if n == 0 {
                return false;
            }
            off += n;
        }
        true
    }
}

impl Drop for DosOutFile {
    fn drop(&mut self) {
        unsafe { dos_fclose(self.fp) }
    }
}

pub struct FindIter {
    raw: Vec<u8>,
}

impl FindIter {
    pub fn new() -> Self {
        let sz = unsafe { dos_find_struct_size() };
        Self { raw: vec![0u8; sz] }
    }

    pub fn first(&mut self, pattern: &str, attr: u32) -> Option<(u32, Vec<u8>)> {
        let rc = with_cstr(pattern, |cpat| unsafe {
            dos_findfirst(cpat, attr, self.raw.as_mut_ptr())
        });
        if rc != 0 {
            return None;
        }
        self.extract()
    }

    pub fn next(&mut self) -> Option<(u32, Vec<u8>)> {
        let rc = unsafe { dos_findnext(self.raw.as_mut_ptr()) };
        if rc != 0 {
            return None;
        }
        self.extract()
    }

    fn extract(&self) -> Option<(u32, Vec<u8>)> {
        let mut attrib: u32 = 0;
        let mut name = vec![0u8; 64];
        let n = unsafe { dos_find_info(self.raw.as_ptr(), &mut attrib, name.as_mut_ptr(), name.len()) };
        if n < 0 {
            return None;
        }
        name.truncate(n as usize);
        Some((attrib, name))
    }
}
