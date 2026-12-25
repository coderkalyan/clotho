// SPDX-License-Identifier: MIT

//! The C interface of `crv`. Its functions convert their arguments and call `crv`.
//!
//! No panic crosses into C and none is printed: every function that calls Rust code
//! catches it.

mod builder;
mod solver;

use std::any::Any;
use std::panic::{self, AssertUnwindSafe};
use std::ptr;
use std::slice;
use std::sync::Once;

/// Bytes owned by the caller, to be freed with crv_bytes_free. They are not
/// terminated by a 0.
#[repr(C)]
pub struct CrvBytes {
    /// The first byte.
    pub data: *mut u8,
    /// The number of bytes.
    pub length: usize,
}

impl CrvBytes {
    fn new(bytes: Vec<u8>) -> CrvBytes {
        let length = bytes.len();
        let data = Box::into_raw(bytes.into_boxed_slice()).cast();
        CrvBytes { data, length }
    }
}

/// Frees bytes that the library returned. Null data is allowed.
///
/// # Safety
///
/// `bytes` is as the library returned it and has not been freed.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_bytes_free(bytes: CrvBytes) {
    if !bytes.data.is_null() {
        let slice = ptr::slice_from_raw_parts_mut(bytes.data, bytes.length);
        // SAFETY: `CrvBytes::new` made the pointer and length from a box, and the
        // caller frees it once.
        let owned = unsafe { Box::from_raw(slice) };
        // Freeing bytes does not panic.
        drop(owned);
    }
}

/// Calls `call`, and returns the message of a panic instead of unwinding.
fn guard<T>(call: impl FnOnce() -> T) -> Result<T, String> {
    static SILENT: Once = Once::new();
    // The default hook prints. The hook belongs to this library's copy of the
    // standard library, so no other code sees the change.
    SILENT.call_once(|| panic::set_hook(Box::new(|_| {})));
    // A handle whose call panicked is not used again, so a broken invariant is not
    // observed.
    panic::catch_unwind(AssertUnwindSafe(call)).map_err(message)
}

/// The text of a panic.
fn message(payload: Box<dyn Any + Send>) -> String {
    let text = payload.downcast_ref::<String>().map(String::as_str);
    let text = text.or_else(|| payload.downcast_ref::<&str>().copied());
    text.unwrap_or("panic without a message").to_owned()
}

/// The `length` values at `data`, which may be null if there are none. Panics if it is
/// null otherwise.
///
/// # Safety
///
/// If `length` is not 0 and `data` is not null, `data` points to `length` values that
/// do not change during `'a`.
unsafe fn array<'a, T>(data: *const T, length: usize) -> &'a [T] {
    if length == 0 {
        return &[];
    }
    assert!(!data.is_null(), "a null array of {length} elements");
    // SAFETY: the caller gives `length` values at the pointer, which is not null.
    unsafe { slice::from_raw_parts(data, length) }
}
