//! ShenavaSanj-v1.0 native scorer (Blueberry Phase 01R-D, optional plugin). C ABI:
//!   int   bbss_abi_version(void)                          -> 1
//!   void* bbss_open(const char* onnx, int threads, char* err, int errlen)
//!   int   bbss_run(void* h, const int64_t* ids, int n, float* scores, char* err, int errlen)   scores = sigmoid(head(BERT)) per token
//!   void  bbss_close(void* h)
//!   const char* bbss_info(void)
//! Tokenisation happens in the C host (native WordPiece, libbbsi semantic.c); this plugin only runs the graph.
use std::ffi::{c_char, c_int, c_void, CStr};
use tract_onnx::prelude::*;

type Plan = std::sync::Arc<TypedSimplePlan>;
struct H { plan: Plan }

fn set_err(err: *mut c_char, len: c_int, msg: &str) {
    if err.is_null() || len <= 0 { return }
    let b = msg.as_bytes(); let n = b.len().min(len as usize - 1);
    unsafe { std::ptr::copy_nonoverlapping(b.as_ptr(), err as *mut u8, n); *err.add(n) = 0; }
}

fn load(path: &str, threads: usize) -> TractResult<H> {
    let ex = if threads > 1 { tract_linalg::multithread::Executor::multithread(threads) } else { tract_linalg::multithread::Executor::SingleThread };
    tract_linalg::multithread::set_default_executor(ex);
    let mut onnx = tract_onnx::onnx();
    let model = onnx.model_for_path(path)?;
    let s = model.symbols.sym("seq");
    let fact = i64::fact(&[1.to_dim(), s.to_dim()]);
    let model = model
        .with_input_fact(0, fact.clone().into())?
        .with_input_fact(1, fact.clone().into())?
        .with_input_fact(2, fact.into())?
        .into_optimized()?
        .into_runnable()?;
    let _ = &mut onnx;
    Ok(H { plan: model })
}

#[no_mangle]
pub extern "C" fn bbss_abi_version() -> c_int { 1 }

#[no_mangle]
pub extern "C" fn bbss_info() -> *const c_char {
    c"bb_sem_shenavasanj 0.1.0 (tract-onnx 0.23.11)".as_ptr()
}

#[no_mangle]
pub unsafe extern "C" fn bbss_open(path: *const c_char, threads: c_int, err: *mut c_char, errlen: c_int) -> *mut c_void {
    let p = match CStr::from_ptr(path).to_str() { Ok(s) => s, Err(_) => { set_err(err, errlen, "path not utf-8"); return std::ptr::null_mut() } };
    match load(p, threads.max(1) as usize) {
        Ok(h) => Box::into_raw(Box::new(h)) as *mut c_void,
        Err(e) => { set_err(err, errlen, &format!("tract: {e:#}")); std::ptr::null_mut() }
    }
}

#[no_mangle]
pub unsafe extern "C" fn bbss_run(h: *mut c_void, ids: *const i64, n: c_int, out: *mut f32, err: *mut c_char, errlen: c_int) -> c_int {
    if h.is_null() || ids.is_null() || out.is_null() || n <= 0 || n > 512 { set_err(err, errlen, "bad arguments"); return 1 }
    let h = &*(h as *mut H);
    let n = n as usize;
    let v: Vec<i64> = std::slice::from_raw_parts(ids, n).to_vec();
    let r = (|| -> TractResult<Vec<f32>> {
        let a = tract_ndarray::Array2::from_shape_vec((1, n), v)?;
        let m = tract_ndarray::Array2::<i64>::ones((1, n));
        let t = tract_ndarray::Array2::<i64>::zeros((1, n));
        let res = h.plan.run(tvec!(a.into_tensor().into(), m.into_tensor().into(), t.into_tensor().into()))?;
        let o = res[0].to_plain_array_view::<f32>()?;
        Ok(o.iter().cloned().collect())
    })();
    match r {
        Ok(s) => { let k = s.len().min(n); std::ptr::copy_nonoverlapping(s.as_ptr(), out, k); 0 }
        Err(e) => { set_err(err, errlen, &format!("tract run: {e:#}")); 2 }
    }
}

#[no_mangle]
pub unsafe extern "C" fn bbss_close(h: *mut c_void) { if !h.is_null() { drop(Box::from_raw(h as *mut H)) } }
