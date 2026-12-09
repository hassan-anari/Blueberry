//! ShenavaSanj-v1.0 provider plugin on sonos/tract (Blueberry PH06-J01, optional, provisional runtime per F07).
//! Adapted from PR #8 spikes/subtitle_intelligence/engines/shenavasanj_tract/src/lib.rs @ 62cd866 (ABI 1, unchanged
//! graph loading and input facts) with ABI 2 additions: per-node interrupt for cancellation and a NULL-safe API.
//!
//! Component-private C ABI ("bbss"):
//!   int   bbss_abi_version(void)                                  -> 2
//!   const char* bbss_info(void)
//!   void* bbss_open(const char* onnx, int threads, char* err, int errlen)
//!   int   bbss_run(void* h, const int64_t* ids, int n, float* scores, char* err, int errlen)
//!         0 ok, 1 bad arguments, 2 runtime error, 3 interrupted; scores = sigmoid(head(BERT)) per token
//!   void  bbss_interrupt(void* h)        any thread; checked before every graph node
//!   void  bbss_clear_interrupt(void* h)
//!   void  bbss_close(void* h)
//! Tokenisation happens in the C host (engines/semantic bbsem_wordpiece); the plugin only runs the graph.
use std::ffi::{c_char, c_int, c_void, CStr};
use std::sync::atomic::{AtomicBool, Ordering};
use tract_onnx::prelude::*;
// `bail!` lives in tract_data::internal (anyhow re-export), not in the public prelude (Windows CI run 48350987070).
use tract_onnx::prelude::tract_data::internal::bail;

type Plan = std::sync::Arc<TypedSimplePlan>;
struct H {
    plan: Plan,
    stop: AtomicBool,
}

fn set_err(err: *mut c_char, len: c_int, msg: &str) {
    if err.is_null() || len <= 0 {
        return;
    }
    let b = msg.as_bytes();
    let n = b.len().min(len as usize - 1);
    unsafe {
        std::ptr::copy_nonoverlapping(b.as_ptr(), err as *mut u8, n);
        *err.add(n) = 0;
    }
}

fn load(path: &str, threads: usize) -> TractResult<H> {
    let ex = if threads > 1 {
        tract_linalg::multithread::Executor::multithread(threads)
    } else {
        tract_linalg::multithread::Executor::SingleThread
    };
    tract_linalg::multithread::set_default_executor(ex);
    let onnx = tract_onnx::onnx();
    let model = onnx.model_for_path(path)?;
    let s = model.symbols.sym("seq");
    let fact = i64::fact(&[1.to_dim(), s.to_dim()]);
    let model = model
        .with_input_fact(0, fact.clone().into())?
        .with_input_fact(1, fact.clone().into())?
        .with_input_fact(2, fact.into())?
        .into_optimized()?
        .into_runnable()?;
    Ok(H { plan: model, stop: AtomicBool::new(false) })
}

#[no_mangle]
pub extern "C" fn bbss_abi_version() -> c_int {
    2
}

#[no_mangle]
pub extern "C" fn bbss_info() -> *const c_char {
    c"bb_sem_shenavasanj 0.2.0 (tract-onnx 0.23.11)".as_ptr()
}

/// # Safety
/// `path` must be a NUL-terminated string; `err` must point to `errlen` writable bytes or be NULL.
#[no_mangle]
pub unsafe extern "C" fn bbss_open(path: *const c_char, threads: c_int, err: *mut c_char, errlen: c_int) -> *mut c_void {
    if path.is_null() {
        set_err(err, errlen, "null path");
        return std::ptr::null_mut();
    }
    let p = match CStr::from_ptr(path).to_str() {
        Ok(s) => s,
        Err(_) => {
            set_err(err, errlen, "path not utf-8");
            return std::ptr::null_mut();
        }
    };
    match load(p, threads.max(1) as usize) {
        Ok(h) => Box::into_raw(Box::new(h)) as *mut c_void,
        Err(e) => {
            set_err(err, errlen, &format!("tract: {e:#}"));
            std::ptr::null_mut()
        }
    }
}

/// # Safety
/// `h` from bbss_open; `ids` has `n` elements; `out` has room for `n` floats.
#[no_mangle]
pub unsafe extern "C" fn bbss_run(h: *mut c_void, ids: *const i64, n: c_int, out: *mut f32, err: *mut c_char, errlen: c_int) -> c_int {
    if h.is_null() || ids.is_null() || out.is_null() || n <= 0 || n > 512 {
        set_err(err, errlen, "bad arguments");
        return 1;
    }
    let h = &*(h as *mut H);
    let n = n as usize;
    let v: Vec<i64> = std::slice::from_raw_parts(ids, n).to_vec();
    if h.stop.load(Ordering::SeqCst) {
        set_err(err, errlen, "interrupted");
        return 3;
    }
    let r = (|| -> TractResult<Vec<f32>> {
        let a = tract_ndarray::Array2::from_shape_vec((1, n), v)?;
        let m = tract_ndarray::Array2::<i64>::ones((1, n));
        let t = tract_ndarray::Array2::<i64>::zeros((1, n));
        let mut st = TypedSimpleState::new(&h.plan)?;
        let stop = &h.stop;
        let res = st.run_plan_with_eval(
            tvec!(a.into_tensor().into(), m.into_tensor().into(), t.into_tensor().into()),
            |ctx, state, node, input| -> TractResult<TVec<TValue>> {
                if stop.load(Ordering::Relaxed) {
                    bail!("interrupted");
                }
                tract_onnx::tract_core::plan::eval(ctx, state, node, input)
            },
        )?;
        let o = res[0].to_plain_array_view::<f32>()?;
        Ok(o.iter().cloned().collect())
    })();
    match r {
        Ok(s) => {
            let k = s.len().min(n);
            std::ptr::copy_nonoverlapping(s.as_ptr(), out, k);
            if k < n {
                set_err(err, errlen, "model returned fewer scores than tokens");
                return 2;
            }
            0
        }
        Err(e) => {
            if h.stop.load(Ordering::SeqCst) {
                set_err(err, errlen, "interrupted");
                3
            } else {
                set_err(err, errlen, &format!("tract run: {e:#}"));
                2
            }
        }
    }
}

/// # Safety
/// `h` from bbss_open or NULL.
#[no_mangle]
pub unsafe extern "C" fn bbss_interrupt(h: *mut c_void) {
    if !h.is_null() {
        (*(h as *mut H)).stop.store(true, Ordering::SeqCst);
    }
}

/// # Safety
/// `h` from bbss_open or NULL.
#[no_mangle]
pub unsafe extern "C" fn bbss_clear_interrupt(h: *mut c_void) {
    if !h.is_null() {
        (*(h as *mut H)).stop.store(false, Ordering::SeqCst);
    }
}

/// # Safety
/// `h` from bbss_open or NULL; not used afterwards.
#[no_mangle]
pub unsafe extern "C" fn bbss_close(h: *mut c_void) {
    if !h.is_null() {
        drop(Box::from_raw(h as *mut H))
    }
}
