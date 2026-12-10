//! Blueberry asr@1 native engine (PH06-H01): one tinyasr (70dc778) Rust plugin behind module ABI 1
//! (include/bbf/bbf_module.h) and the frozen bbf_asr_v1 table (contracts/v1/native/bbf_interop_v1.h). F05.
//!
//! Exports exactly one symbol, `bbf_module_entry`. Everything else is reached through the descriptor and the asr@1
//! table:  describe -> blueberry.engine_manifest.v1;  run(list_models) -> engine_result.v1 / asr_models.v1;
//! transcribe(request, host PCM pull source, progress) -> engine_result.v1 / transcript.v1;  free_mem releases every
//! string this module returned (and nothing else).
//!
//! Lifecycle accounting (active_work): running table calls + result strings not yet released by free_mem + decode
//! workers that have not exited. destroy() refuses to free under live work (contract violation by the host), joins
//! finished workers and drops the loaded model (joins tinyasr's pool threads) so no module thread outlives destroy().
#![allow(clippy::missing_safety_doc)]

pub mod abi;
pub mod assets;
pub mod catalog;
pub mod engine;
pub mod request;
pub mod transcript;

use abi::*;
use catalog::Err;
use serde_json::{json, Value};
use std::collections::HashSet;
use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::PathBuf;
use std::sync::atomic::{AtomicI32, AtomicPtr, Ordering};
use std::sync::{Arc, Mutex};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

pub const MODULE_ID: &str = "module.asr"; // = package id = signed engine manifest module_id (native 1.5.0 pm)
pub const MODULE_VERSION: &str = "1.1.0";
const MODULE_ID_C: &CStr = c"module.asr";
const MODULE_VERSION_C: &CStr = c"1.1.0";
const PROVIDES_C: &CStr = c"asr@1";
const REQUIRES_C: &CStr = c"";
pub const FEATURES: [&str; 4] = ["word_timing_native", "cancel", "progress", "pinned_model"];
/// The frozen selection (F05): default first, then fallback, then the compatible alternative.
pub const KNOWN_MODEL_PACKAGES: [&str; 3] = ["bb.asr.fa.shenava-rizeh-v1.5", "bb.asr.fa.tinyasr-en-fa", "bb.asr.fa.shenava-rizeh-v1.6"];
pub const DEFAULT_MODEL_PACKAGE: &str = KNOWN_MODEL_PACKAGES[0];

pub struct Instance {
    host: *const bbf_host_api,
    packages_root: Option<PathBuf>,
    /// native contract 1.5.0 host asset services (None on an older host: model packs then come from packages_root)
    services: Option<assets::Services>,
    model: Mutex<Option<Arc<engine::Loaded>>>,
    /// lease of the resident model's package (instance-owned reference, released on model switch and in destroy)
    model_lease: Mutex<Option<assets::Lease>>,
    decode: Mutex<()>,
    calls: AtomicI32,
    cancel_epoch: AtomicI32,
    live: Mutex<HashSet<usize>>, // result strings owned by the host until free_mem
    workers: Mutex<Vec<JoinHandle<()>>>,
}
unsafe impl Send for Instance {}
unsafe impl Sync for Instance {}

static INSTANCE: AtomicPtr<Instance> = AtomicPtr::new(std::ptr::null_mut());

impl Instance {
    fn log(&self, level: c_int, msg: &str) {
        // only from inside a host call, on the calling thread (never from the decode worker)
        let h = unsafe { &*self.host };
        if let Some(f) = h.log {
            let m = CString::new(msg.replace('\0', " ")).unwrap_or_default();
            unsafe { f(level, MODULE_ID_C.as_ptr(), m.as_ptr()) }
        }
    }
    fn reap_workers(&self) -> i32 {
        let mut w = self.workers.lock().unwrap_or_else(|e| e.into_inner());
        let mut alive = Vec::new();
        for h in w.drain(..) {
            if h.is_finished() {
                let _ = h.join();
            } else {
                alive.push(h);
            }
        }
        let n = alive.len() as i32;
        *w = alive;
        n
    }
    fn active(&self) -> i32 {
        self.calls.load(Ordering::SeqCst) + self.live.lock().map(|l| l.len() as i32).unwrap_or(0) + self.reap_workers()
    }
    fn give(&self, s: String) -> *mut c_char {
        let p = CString::new(s.replace('\0', "")).unwrap_or_default().into_raw();
        self.live.lock().unwrap_or_else(|e| e.into_inner()).insert(p as usize);
        p
    }
}

struct CallGuard<'a>(&'a Instance);
impl<'a> CallGuard<'a> {
    fn new(i: &'a Instance) -> Self {
        i.calls.fetch_add(1, Ordering::SeqCst);
        CallGuard(i)
    }
}
impl Drop for CallGuard<'_> {
    fn drop(&mut self) {
        self.0.calls.fetch_sub(1, Ordering::SeqCst);
    }
}

unsafe fn set_err(err: *mut c_char, cap: usize, msg: &str) {
    if err.is_null() || cap == 0 {
        return;
    }
    // UTF-8 safe truncation
    let mut n = msg.len().min(cap - 1);
    while n > 0 && !msg.is_char_boundary(n) {
        n -= 1;
    }
    std::ptr::copy_nonoverlapping(msg.as_ptr(), err as *mut u8, n);
    *err.add(n) = 0;
}

unsafe fn inst<'a>(m: *mut bbf_module_inst) -> Option<&'a Instance> {
    if m.is_null() || m != INSTANCE.load(Ordering::SeqCst) {
        None
    } else {
        Some(&*m)
    }
}

fn result_json(request_id: &str, op: &str, status: c_int, output: Value, message: &str) -> String {
    let msg: String = message.chars().take(512).collect();
    json!({"schema": "blueberry.engine_result.v1", "request_id": request_id, "capability": BBF_CAP_ASR_V1,
           "operation": op, "status": status_name(status), "output": output, "message": msg})
    .to_string()
}

// ------------------------------------------------------------------ describe

pub fn manifest_json() -> Value {
    json!({
        "schema": "blueberry.engine_manifest.v1",
        "module_id": MODULE_ID,
        "version": MODULE_VERSION,
        "module_abi": BBF_MODULE_ABI,
        "core_api": {"min": BBF_CORE_API, "max": BBF_CORE_API},
        "provides": [{"id": BBF_CAP_ASR_V1, "table_abi": BBF_INTEROP_ABI, "table_min_size": BBF_ASR_V1_MIN_SIZE,
                      "features": FEATURES, "operations": ["transcribe", "list_models"]}],
        "requires": [],
        "optional_packages": KNOWN_MODEL_PACKAGES.iter().map(|p| json!({"package_id": p, "purpose": "model"})).collect::<Vec<_>>(),
        "threading": {"max_concurrent_jobs": 1, "uses_gpu": false},
        "license": "GPL-3.0-or-later"
    })
}

unsafe extern "C" fn t_describe(m: *mut bbf_module_inst, out: *mut *mut c_char) -> c_int {
    let Some(i) = inst(m) else { return BBF_E_ARG };
    if out.is_null() {
        return BBF_E_ARG;
    }
    let _g = CallGuard::new(i);
    *out = i.give(manifest_json().to_string());
    BBF_OK
}

unsafe extern "C" fn t_free_mem(p: *mut c_void) {
    if p.is_null() {
        return;
    }
    let ip = INSTANCE.load(Ordering::SeqCst);
    if ip.is_null() {
        return; // no instance: nothing of ours can be live
    }
    let i = &*ip;
    let known = i.live.lock().unwrap_or_else(|e| e.into_inner()).remove(&(p as usize));
    if known {
        drop(CString::from_raw(p as *mut c_char));
    } else {
        i.log(3, "free_mem: pointer not allocated by bb.asr (or already released) ignored");
    }
}

// ------------------------------------------------------------------ run (list_models)

fn model_scan(i: &Instance) -> catalog::Scan {
    match &i.services {
        Some(sv) => assets::scan(sv),
        None => catalog::scan(i.packages_root.as_deref()),
    }
}

fn list_models(i: &Instance, lm: &request::ListModels) -> Value {
    let scan = model_scan(i);
    for r in &scan.rejected {
        i.log(2, &format!("model pack {}@{} not usable: {} ({})", r.package_id, r.package_version, r.err.msg, status_name(r.err.status)));
    }
    let models: Vec<Value> = scan
        .packs
        .iter()
        .filter(|p| lm.language.as_ref().is_none_or(|l| p.languages.iter().any(|x| x == l)))
        .take(64)
        .map(|p| {
            json!({"package_id": p.package_id, "package_version": p.package_version, "languages": p.languages,
                   "word_timing": p.word_timing, "size": p.installed_bytes, "installed": true})
        })
        .collect();
    json!({"schema": "blueberry.asr_models.v1", "models": models})
}

unsafe extern "C" fn t_run(
    m: *mut bbf_module_inst,
    req: *const c_char,
    _paths: *const *const c_char,
    npaths: i32,
    _progress: *const bbf_progress,
    out: *mut *mut c_char,
    err: *mut c_char,
    errcap: usize,
) -> c_int {
    if !out.is_null() {
        *out = std::ptr::null_mut();
    }
    let Some(i) = inst(m) else { set_err(err, errcap, "invalid module instance"); return BBF_E_ARG };
    if req.is_null() || out.is_null() {
        set_err(err, errcap, "null request or result pointer");
        return BBF_E_ARG;
    }
    let _g = CallGuard::new(i);
    let r = catch_unwind(AssertUnwindSafe(|| -> (c_int, String, Option<String>) {
        let text = match CStr::from_ptr(req).to_str() {
            Ok(t) => t,
            Err(_) => return (BBF_E_FORMAT, "request is not UTF-8".into(), None),
        };
        let env = match request::envelope(text) {
            Ok(e) => e,
            Err((rid, e)) => return (e.status, e.msg, rid.map(|r| result_json(&r, "list_models", e.status, Value::Null, ""))),
        };
        let fail = |e: Err| {
            let j = result_json(&env.request_id, &env.operation, e.status, Value::Null, &e.msg);
            (e.status, e.msg, Some(j))
        };
        match env.operation.as_str() {
            "list_models" => {
                if npaths != 0 {
                    return fail(Err::new(BBF_E_ARG, "list_models takes no local paths"));
                }
                match request::list_models(&env.input) {
                    Ok(lm) => (BBF_OK, String::new(), Some(result_json(&env.request_id, "list_models", BBF_OK, list_models(i, &lm), ""))),
                    Err(e) => fail(e),
                }
            }
            "transcribe" => fail(Err::new(BBF_E_UNSUPPORTED, "transcribe is called through bbf_asr_v1.transcribe with a host PCM source")),
            op => fail(Err::new(BBF_E_ARG, format!("operation {op:?} is not an asr@1 operation"))),
        }
    }));
    match r {
        Ok((rc, msg, j)) => {
            if rc != BBF_OK {
                set_err(err, errcap, &msg);
            }
            if let Some(j) = j {
                *out = i.give(j);
            }
            rc
        }
        Err(_) => {
            set_err(err, errcap, "internal error (panic caught)");
            BBF_E_INTERNAL
        }
    }
}

// ------------------------------------------------------------------ transcribe

fn get_model(i: &Instance, pack: &catalog::ModelPack, lease: Option<assets::Lease>, cancel: &dyn Fn() -> bool) -> Result<(Arc<engine::Loaded>, bool), Err> {
    let mut slot = i.model.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(m) = slot.as_ref() {
        // identity includes the signed manifest SHA-256 on the services path (ModelPack::dir of a lease)
        if m.pack.package_id == pack.package_id && m.pack.package_version == pack.package_version && m.pack.dir == pack.dir {
            return Ok((m.clone(), true)); // the new lease (if any) is dropped: the resident model's lease stays held
        }
    }
    // model switch: release the previous model and its lease first (one resident model; a running decode keeps its Arc)
    *slot = None;
    *i.model_lease.lock().unwrap_or_else(|e| e.into_inner()) = None;
    let m = Arc::new(match &lease {
        Some(l) => engine::load_in(pack, &assets::LeaseFs { lease: l, files: &pack.files }, cancel)?,
        None => engine::load(pack, cancel)?,
    });
    *slot = Some(m.clone());
    *i.model_lease.lock().unwrap_or_else(|e| e.into_inner()) = lease;
    Ok((m, false))
}

/// The pack a transcribe request names: through the host (exact pin when the request carries model_pin, else the
/// package manager's active version), or by the legacy packages-root scan on a pre-1.5 host.
fn resolve_pack(i: &Instance, rq: &request::Transcribe) -> Result<(catalog::ModelPack, Option<assets::Lease>), Err> {
    match &i.services {
        Some(sv) => {
            let lease = match &rq.model_pin {
                Some((id, v, h)) => sv.acquire(id, Some(v), Some(h))?,
                None => sv.acquire(&rq.model_package_id, None, None)?,
            };
            match assets::pack_from_lease(&lease)? {
                Some((p, _)) => {
                    catalog::check_sizes_listed(&p)?;
                    Ok((p, Some(lease)))
                }
                None => Err(Err::new(BBF_E_INCOMPATIBLE, format!("{}@{} is not a model pack for this engine", lease.package_id, lease.version))),
            }
        }
        None => {
            if rq.model_pin.is_some() {
                return Err(Err::new(BBF_E_UNAVAILABLE, "model_pin needs the native 1.5.0 host asset services"));
            }
            let scan = catalog::scan(i.packages_root.as_deref());
            Ok((catalog::resolve(&scan, &rq.model_package_id)?, None))
        }
    }
}

unsafe fn transcribe_impl(
    i: &Instance,
    text: &str,
    pcm: &bbf_pcm_source_v1,
    progress: Option<&bbf_progress>,
) -> (c_int, String, Option<String>) {
    let t_start = Instant::now();
    let env = match request::envelope(text) {
        Ok(e) => e,
        Err((rid, e)) => return (e.status, e.msg, rid.map(|r| result_json(&r, "transcribe", e.status, Value::Null, ""))),
    };
    let fail = |e: Err| {
        let j = result_json(&env.request_id, "transcribe", e.status, Value::Null, &e.msg);
        (e.status, e.msg, Some(j))
    };
    if env.operation != "transcribe" {
        return fail(Err::new(BBF_E_ARG, format!("operation {:?} is not served by transcribe()", env.operation)));
    }
    let rq = match request::transcribe(&env.input) {
        Ok(r) => r,
        Err(e) => return fail(e),
    };
    let declared = rq.total_frames.unwrap_or(-1);
    if declared != pcm.total_frames || rq.start_us != pcm.start_us {
        return fail(Err::new(
            BBF_E_ARG,
            format!("request audio (total_frames {declared}, start_us {}) disagrees with the PCM source ({}, {})", rq.start_us, pcm.total_frames, pcm.start_us),
        ));
    }
    let epoch0 = i.cancel_epoch.load(Ordering::SeqCst);
    let cancel_ptr = progress.map(|p| p.cancel).unwrap_or(std::ptr::null());
    let cancelled = || -> bool {
        (!cancel_ptr.is_null() && std::ptr::read_volatile(cancel_ptr) != 0) || i.cancel_epoch.load(Ordering::SeqCst) != epoch0
    };
    let report = |f: f64, stage: &str| {
        if let Some(p) = progress {
            if let Some(r) = p.report {
                let s = CString::new(stage).unwrap_or_default();
                r(p.user, f, s.as_ptr());
            }
        }
    };
    // model resolution and validation
    let (pack, lease) = match resolve_pack(i, &rq) {
        Ok(p) => p,
        Err(e) => return fail(e),
    };
    let langs: Vec<String> = if rq.language == "auto" {
        pack.languages.clone()
    } else if pack.languages.iter().any(|l| l == &rq.language) {
        vec![rq.language.clone()]
    } else {
        return fail(Err::new(BBF_E_UNSUPPORTED, format!("model {} does not recognise language {} (has {:?})", pack.package_id, rq.language, pack.languages)));
    };
    // one transcription at a time (max_concurrent_jobs 1): a second caller waits here, cancellably
    let _decode = loop {
        match i.decode.try_lock() {
            Ok(g) => break g,
            Err(std::sync::TryLockError::Poisoned(p)) => break p.into_inner(),
            Err(std::sync::TryLockError::WouldBlock) => {
                if cancelled() {
                    return (BBF_CANCELLED, "cancelled".into(), None);
                }
                std::thread::sleep(Duration::from_millis(engine::POLL_MS));
            }
        }
    };
    report(0.0, "load_model");
    let (model, warm) = match get_model(i, &pack, lease, &cancelled) {
        Ok(m) => m,
        Err(e) if e.status == BBF_CANCELLED => return (BBF_CANCELLED, "cancelled".into(), None),
        Err(e) => return fail(e),
    };
    if !warm {
        i.log(1, &format!("model {}@{} loaded: verify {:.0} ms, load {:.0} ms, {} bytes, {} threads, beam {}",
                          pack.package_id, pack.package_version, model.verify_ms, model.load_ms, model.bytes, pack.threads, pack.beam));
    }
    let spawn = |body: Box<dyn FnOnce() + Send>| -> Result<(), Err> {
        let h = std::thread::Builder::new()
            .name("bb-asr-decode".into())
            .spawn(body)
            .map_err(|e| Err::new(BBF_E_INTERNAL, format!("cannot start decode worker: {e}")))?;
        i.workers.lock().unwrap_or_else(|e| e.into_inner()).push(h);
        Ok(())
    };
    let deadline = match env_deadline(text) {
        Some(ms) => Some(t_start + Duration::from_millis(ms)),
        None => None,
    };
    let pl = engine::Pipeline {
        model: model.clone(),
        langs,
        start_us: pcm.start_us,
        total_frames: rq.total_frames,
        cancelled: &cancelled,
        progress: &report,
        deadline,
        spawn: &spawn,
    };
    let out = engine::run(&pl, &engine::Source { pcm });
    let diag = |st: &engine::RunStats, what: &str| {
        if !st.cuts.is_empty() {
            // PH06-H02 F6: window cut positions (stream frames; F = forced inside speech, P = middle of a pause), at most
            // 64 listed. Logged before the "transcribe ..." summary line (hosts parse the latter as the last diagnostic).
            let list: Vec<String> = st.cuts.iter().map(|(f, forced)| format!("{f}{}", if *forced { 'F' } else { 'P' })).collect();
            i.log(1, &format!("window cuts: {}{}", list.join(" "), if st.windows > 65 { " ..." } else { "" }));
        }
        i.log(1, &format!(
            "transcribe {what}: {} frames in {} pulls (max {}), {} windows ({} forced cuts), peak buffer {} frames, declared {}, {:.0} ms",
            st.frames, st.pulls, st.max_pull, st.windows, st.forced_cuts, st.peak_buffer_frames, declared, t_start.elapsed().as_secs_f64() * 1e3));
    };
    match out {
        engine::Outcome::Cancelled(st) => {
            diag(&st, "cancelled");
            (BBF_CANCELLED, "cancelled".into(), None)
        }
        engine::Outcome::Failed(e, st) => {
            diag(&st, "failed");
            fail(e)
        }
        engine::Outcome::Ok(pieces, st) => {
            diag(&st, "ok");
            let language = if rq.language != "auto" {
                rq.language.clone()
            } else {
                // the language most pieces were recognised in; the model default for silence
                let mut c: Vec<(String, usize)> = Vec::new();
                for p in &pieces {
                    match c.iter_mut().find(|x| x.0 == p.lang) {
                        Some(x) => x.1 += p.words.len(),
                        None => c.push((p.lang.clone(), p.words.len())),
                    }
                }
                c.into_iter().max_by_key(|x| x.1).map(|x| x.0).filter(|l| request::is_lang(l)).unwrap_or(pack.default_language.clone())
            };
            let meta = transcript::Meta {
                transcript_id: &rq.transcript_id,
                content_id: &rq.content_id,
                source: &rq.source,
                language: &language,
                package_id: &pack.package_id,
                package_version: &pack.package_version,
                include_words: rq.word_timing != "none",
            };
            let (t, ts) = transcript::build(&meta, &pieces, &transcript::utc_now());
            // last line of defence for F1 (engine::word_time_us already refuses such times): never publish a
            // successful result whose times leave the transcript.v1 range
            if ts.max_us > engine::MAX_TIME_US {
                return fail(Err::new(BBF_E_ARG, format!("transcript time {} us exceeds the maximum 2^53-1 us", ts.max_us)));
            }
            if ts.clamped_start + ts.clamped_end > 0 {
                i.log(2, &format!("timing: {} word starts raised to the previous start, {} ends raised to their start", ts.clamped_start, ts.clamped_end));
            }
            (BBF_OK, String::new(), Some(result_json(&env.request_id, "transcribe", BBF_OK, t, "")))
        }
    }
}

fn env_deadline(text: &str) -> Option<u64> {
    serde_json::from_str::<Value>(text).ok()?.get("deadline_ms")?.as_u64()
}

unsafe extern "C" fn t_transcribe(
    m: *mut bbf_module_inst,
    req: *const c_char,
    pcm: *const bbf_pcm_source_v1,
    progress: *const bbf_progress,
    out: *mut *mut c_char,
    err: *mut c_char,
    errcap: usize,
) -> c_int {
    if !out.is_null() {
        *out = std::ptr::null_mut();
    }
    let Some(i) = inst(m) else { set_err(err, errcap, "invalid module instance"); return BBF_E_ARG };
    if req.is_null() || out.is_null() || pcm.is_null() {
        set_err(err, errcap, "null request, PCM source or result pointer");
        return BBF_E_ARG;
    }
    let s = &*pcm;
    if s.abi != BBF_INTEROP_ABI || (s.size as usize) < std::mem::size_of::<bbf_pcm_source_v1>() || s.read.is_none() {
        set_err(err, errcap, "PCM source: wrong abi/size or no read()");
        return BBF_E_INCOMPATIBLE;
    }
    let _g = CallGuard::new(i);
    let text = match CStr::from_ptr(req).to_str() {
        Ok(t) => t,
        Err(_) => {
            set_err(err, errcap, "request is not UTF-8");
            return BBF_E_FORMAT;
        }
    };
    let prog = if progress.is_null() { None } else { Some(&*progress) };
    match catch_unwind(AssertUnwindSafe(|| transcribe_impl(i, text, s, prog))) {
        Ok((rc, msg, j)) => {
            if rc != BBF_OK {
                set_err(err, errcap, &msg);
            }
            if rc != BBF_CANCELLED {
                if let Some(j) = j {
                    *out = i.give(j);
                }
            }
            rc
        }
        Err(_) => {
            set_err(err, errcap, "internal error (panic caught)");
            BBF_E_INTERNAL
        }
    }
}

static TABLE: bbf_asr_v1 = bbf_asr_v1 {
    abi: BBF_INTEROP_ABI,
    size: std::mem::size_of::<bbf_asr_v1>() as u32,
    describe: Some(t_describe),
    run: Some(t_run),
    free_mem: Some(t_free_mem),
    transcribe: Some(t_transcribe),
};

// ------------------------------------------------------------------ module descriptor

unsafe extern "C" fn m_create(host: *const bbf_host_api, _pkg_dir: *const c_char, out: *mut *mut bbf_module_inst, err: *mut c_char, el: usize) -> c_int {
    if out.is_null() {
        return BBF_E_ARG;
    }
    *out = std::ptr::null_mut();
    if host.is_null() {
        set_err(err, el, "null host API");
        return BBF_E_ARG;
    }
    let h = &*host;
    let need = std::mem::offset_of!(bbf_host_api, path) + std::mem::size_of::<usize>();
    if h.abi != BBF_MODULE_ABI || (h.size as usize) < need {
        set_err(err, el, "host ABI mismatch");
        return BBF_E_INCOMPATIBLE;
    }
    if h.core_api != BBF_CORE_API {
        set_err(err, el, &format!("core API {} unsupported (need 1)", h.core_api));
        return BBF_E_INCOMPATIBLE;
    }
    if !INSTANCE.load(Ordering::SeqCst).is_null() {
        set_err(err, el, "bb.asr already instantiated in this process");
        return BBF_E_STATE;
    }
    let packages_root = h.path.and_then(|f| {
        let p = f(BBF_ROOT_PACKAGES);
        if p.is_null() {
            None
        } else {
            CStr::from_ptr(p).to_str().ok().filter(|s| !s.is_empty()).map(PathBuf::from)
        }
    });
    let i = Box::into_raw(Box::new(Instance {
        host,
        packages_root,
        services: assets::Services::from_host(h),
        model: Mutex::new(None),
        model_lease: Mutex::new(None),
        decode: Mutex::new(()),
        calls: AtomicI32::new(0),
        cancel_epoch: AtomicI32::new(0),
        live: Mutex::new(HashSet::new()),
        workers: Mutex::new(Vec::new()),
    }));
    INSTANCE.store(i, Ordering::SeqCst);
    (*i).log(1, &format!("asr@1 ready: bb.asr {MODULE_VERSION}, tinyasr {} (lib {}), model source {}",
                          transcript::ENGINE_REVISION, tinyasr::version(),
                          if (*i).services.is_some() { "host asset services".to_string() } else {
                              (*i).packages_root.as_ref().map(|p| format!("packages root {}", p.display())).unwrap_or("<none>".into()) }));
    *out = i;
    BBF_OK
}

unsafe extern "C" fn m_destroy(m: *mut bbf_module_inst) {
    let Some(i) = inst(m) else { return };
    let a = i.active();
    if a != 0 {
        i.log(3, &format!("destroy() with active work {a}: refused, instance kept"));
        return;
    }
    // all workers have finished: join them, then drop the model (joins tinyasr's pool threads)
    for h in i.workers.lock().unwrap_or_else(|e| e.into_inner()).drain(..) {
        let _ = h.join();
    }
    *i.model.lock().unwrap_or_else(|e| e.into_inner()) = None;
    // instance-owned reference (Amendment A account 3): released here at the latest, never left to the host
    *i.model_lease.lock().unwrap_or_else(|e| e.into_inner()) = None;
    INSTANCE.store(std::ptr::null_mut(), Ordering::SeqCst);
    drop(Box::from_raw(m));
}

unsafe extern "C" fn m_query(m: *mut bbf_module_inst, cap: *const c_char) -> *const c_void {
    if inst(m).is_none() || cap.is_null() {
        return std::ptr::null();
    }
    if CStr::from_ptr(cap).to_bytes() == BBF_CAP_ASR_V1.as_bytes() {
        &TABLE as *const bbf_asr_v1 as *const c_void
    } else {
        std::ptr::null()
    }
}

unsafe extern "C" fn m_active_work(m: *mut bbf_module_inst) -> c_int {
    inst(m).map(|i| i.active()).unwrap_or(0)
}

unsafe extern "C" fn m_cancel_all(m: *mut bbf_module_inst) {
    if let Some(i) = inst(m) {
        i.cancel_epoch.fetch_add(1, Ordering::SeqCst);
    }
}

unsafe extern "C" fn m_resources(m: *mut bbf_module_inst, r: *mut bbf_mod_resources) {
    let Some(i) = inst(m) else { return };
    if r.is_null() || ((*r).size as usize) < std::mem::size_of::<bbf_mod_resources>() {
        return;
    }
    let model = i.model.lock().map(|g| g.clone()).unwrap_or(None);
    let workers = i.reap_workers();
    (*r).worker_threads = workers + model.as_ref().map(|m| if m.pack.threads > 1 { m.pack.threads as c_int } else { 0 }).unwrap_or(0);
    (*r).open_handles = i.live.lock().map(|l| l.len() as c_int).unwrap_or(0) + model.is_some() as c_int;
    (*r).bytes_reserved = model.as_ref().map(|m| m.bytes).unwrap_or(0);
    (*r).rendering = (i.calls.load(Ordering::SeqCst) > 0 || workers > 0) as c_int;
}

static DESC: bbf_module_desc = bbf_module_desc {
    abi: BBF_MODULE_ABI,
    size: std::mem::size_of::<bbf_module_desc>() as u32,
    id: MODULE_ID_C.as_ptr(),
    version: MODULE_VERSION_C.as_ptr(),
    core_api_min: BBF_CORE_API,
    core_api_max: BBF_CORE_API,
    provides: PROVIDES_C.as_ptr(),
    requires_caps: REQUIRES_C.as_ptr(),
    create: Some(m_create),
    destroy: Some(m_destroy),
    query: Some(m_query),
    active_work: Some(m_active_work),
    cancel_all: Some(m_cancel_all),
    resources: Some(m_resources),
};

#[no_mangle]
pub extern "C" fn bbf_module_entry(host_abi: u32) -> *const bbf_module_desc {
    if host_abi == BBF_MODULE_ABI {
        &DESC
    } else {
        std::ptr::null()
    }
}
