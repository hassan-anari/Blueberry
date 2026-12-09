//! Shared helpers for Blueberry Rust ASR plugins: the C callback struct of bb_asr_plugin.h, error copying, JSON.
use std::ffi::{c_char, c_int, c_void, CStr, CString};
pub use serde_json;
use serde_json::{json, Value};

#[repr(C)]
pub struct Callbacks {
    pub user: *mut c_void,
    pub should_abort: Option<extern "C" fn(*mut c_void) -> c_int>,
    pub on_progress: Option<extern "C" fn(*mut c_void, f64, f64)>,
    pub on_segment: Option<extern "C" fn(*mut c_void, *const c_char)>,
}

impl Callbacks {
    pub fn aborted(&self) -> bool {
        self.should_abort.map(|f| f(self.user) != 0).unwrap_or(false)
    }
    pub fn progress(&self, done: f64, total: f64) {
        if let Some(f) = self.on_progress { f(self.user, done, total) }
    }
    pub fn segment(&self, seg: &Value) {
        if let Some(f) = self.on_segment {
            let s = CString::new(seg.to_string()).unwrap_or_default();
            f(self.user, s.as_ptr())
        }
    }
}

/// # Safety: cb is null or valid.
pub unsafe fn cbs<'a>(cb: *const Callbacks) -> &'a Callbacks {
    static NONE: Callbacks = Callbacks { user: std::ptr::null_mut(), should_abort: None, on_progress: None, on_segment: None };
    if cb.is_null() { &NONE } else { &*cb }
}
unsafe impl Sync for Callbacks {}

/// # Safety: p null or NUL-terminated.
pub unsafe fn cstr<'a>(p: *const c_char) -> &'a str {
    if p.is_null() { "" } else { CStr::from_ptr(p).to_str().unwrap_or("") }
}

/// # Safety: p null or JSON text.
pub unsafe fn json_arg(p: *const c_char) -> Value {
    serde_json::from_str(cstr(p)).unwrap_or(json!({}))
}

/// copy msg into err[0..len) NUL-terminated
/// # Safety: err null or len bytes writable.
pub unsafe fn set_err(err: *mut c_char, len: usize, msg: &str) {
    if err.is_null() || len == 0 { return; }
    let b = msg.as_bytes();
    let n = b.len().min(len - 1);
    std::ptr::copy_nonoverlapping(b.as_ptr(), err as *mut u8, n);
    *err.add(n) = 0;
}

/// A JSON string kept alive in a static slot for the info functions.
pub fn leak_cstr(s: String) -> *const c_char {
    Box::leak(CString::new(s).unwrap_or_default().into_boxed_c_str()).as_ptr()
}

pub fn read_maybe_gz(path: &std::path::Path) -> std::io::Result<Vec<u8>> {
    std::fs::read(path)
}

pub fn opt_u64(v: &Value, k: &str, d: u64) -> u64 { v.get(k).and_then(|x| x.as_u64()).unwrap_or(d) }
pub fn opt_str<'a>(v: &'a Value, k: &str, d: &'a str) -> &'a str { v.get(k).and_then(|x| x.as_str()).unwrap_or(d) }
