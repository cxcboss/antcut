//! Minimal, versioned, host-only C ABI. No Qt layout, allocator, CString or
//! Rust-owned structure crosses this boundary. The caller receives an opaque
//! reply and reads bytes until releasing it exactly once.
use crate::protocol::{request_bytes, MAX_INPUT};
use std::{
    panic::{catch_unwind, AssertUnwindSafe},
    ptr, slice,
};
pub struct AntCutIntentReplyV1 {
    pub(crate) bytes: Box<[u8]>,
}

/// Copy request processing output into an owned opaque reply.
/// # Safety
/// input must point to len initialized readable bytes, valid for this call.
/// A null pointer is allowed ONLY when len=0. Caller must not concurrently
/// modify the input. Returns null for invalid ABI arguments or a caught panic;
/// logical validation failures are JSON responses, not null handles.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_intent_request_v1(
    input: *const u8,
    len: usize,
    fingerprint_only: bool,
) -> *mut AntCutIntentReplyV1 {
    if len > MAX_INPUT || len > isize::MAX as usize || (len != 0 && input.is_null()) {
        return ptr::null_mut();
    }
    catch_unwind(AssertUnwindSafe(|| {
        let bytes = if len == 0 {
            &[]
        } else {
            unsafe { slice::from_raw_parts(input, len) }
        };
        let value = request_bytes(bytes, fingerprint_only).into_boxed_slice();
        Box::into_raw(Box::new(AntCutIntentReplyV1 { bytes: value }))
    }))
    .unwrap_or(ptr::null_mut())
}

/// Independent internal geometry proof; never dispatched by the planner protocol.
/// Safety and ownership are identical to antcut_intent_request_v1.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_bin_geometry_prove_v1(input:*const u8,len:usize)->*mut AntCutIntentReplyV1 {
    if len>MAX_INPUT || len>isize::MAX as usize || (len!=0 && input.is_null()){return ptr::null_mut();}
    catch_unwind(AssertUnwindSafe(|| {
        let bytes=if len==0 {&[]} else {unsafe{slice::from_raw_parts(input,len)}};
        Box::into_raw(Box::new(AntCutIntentReplyV1{bytes:crate::bin_geometry::request_bytes(bytes).into_boxed_slice()}))
    })).unwrap_or(ptr::null_mut())
}

/// Borrow the reply bytes. They remain valid until free; bytes are not NUL-terminated.
/// # Safety
/// reply must be a live handle returned from antcut_intent_request_v1 (or null).
/// len must point to writable usize memory; it may not alias the reply or
/// another mutable borrow. No concurrent free.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_intent_reply_bytes_v1(
    reply: *const AntCutIntentReplyV1,
    len: *mut usize,
) -> *const u8 {
    if reply.is_null() || len.is_null() {
        return ptr::null();
    }
    let r = unsafe { &*reply };
    unsafe { *len = r.bytes.len() };
    r.bytes.as_ptr()
}

/// Release a returned handle. Null is accepted.
/// # Safety
/// A non-null reply must be a live handle returned by this library instance.
/// Release each handle exactly once after all readers stop, never host-free.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn antcut_intent_reply_free_v1(reply: *mut AntCutIntentReplyV1) {
    if !reply.is_null() {
        unsafe { drop(Box::from_raw(reply)) }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn abi_lifecycle_and_bad_wire() {
        let input = b"{\"id\":\"owned-test\"}";
        for _ in 0..128 {
            unsafe {
                let p = antcut_intent_request_v1(input.as_ptr(), input.len(), true);
                assert!(!p.is_null());
                let mut n = 0;
                let d = antcut_intent_reply_bytes_v1(p, &mut n);
                assert_eq!(slice::from_raw_parts(d, n), request_bytes(input, true));
                antcut_intent_reply_free_v1(p);
            }
        }
        unsafe {
            assert!(antcut_intent_request_v1(ptr::null(), 1, false).is_null());
            assert!(antcut_intent_request_v1(input.as_ptr(), MAX_INPUT + 1, false).is_null());
            assert!(antcut_intent_reply_bytes_v1(ptr::null(), ptr::null_mut()).is_null());
            antcut_intent_reply_free_v1(ptr::null_mut());
            let p = antcut_intent_request_v1(ptr::null(), 0, false);
            let mut n = 0;
            let b = antcut_intent_reply_bytes_v1(p, &mut n);
            assert_eq!(
                slice::from_raw_parts(b, n),
                br#"{"failure":"schema","ok":false}"#
            );
            antcut_intent_reply_free_v1(p);
        }
    }
}
