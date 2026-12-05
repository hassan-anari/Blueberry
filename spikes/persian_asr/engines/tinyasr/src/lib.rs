//! Blueberry ASR plugin for tinyasr (dkaraush/tinyasr): Zipformer2 / Zapformer transducers in .tzf files.
//! One runtime serves every .tzf model pack (original en-fa, Shenava Rizeh v1.5 / v1.6, ...): the pack only
//! changes which file is loaded. Word timestamps are tinyasr's own (transducer emission frames, 40 ms grid).
#![allow(clippy::missing_safety_doc)]
use bb_plugin_util::serde_json::{json, Value};
use bb_plugin_util::*;
use std::ffi::{c_char, c_int, c_void};
use std::io::Read;
use std::path::Path;

const ENGINE_VERSION: &str = "tinyasr 70dc7786290e6481693242ab9f296b6e446576e1 (lib version 9)";

pub struct Model {
    m: tinyasr::Models,
    info: std::ffi::CString,
    lang: String,
    threads: usize,
}

fn load_file(dir: &Path, name: &str) -> Result<Vec<u8>, String> {
    let p = dir.join(name);
    let raw = std::fs::read(&p).map_err(|e| format!("cannot read {}: {e}", p.display()))?;
    if name.ends_with(".gz") {
        let mut out = Vec::new();
        flate2::read::GzDecoder::new(&raw[..]).read_to_end(&mut out).map_err(|e| format!("gunzip {}: {e}", p.display()))?;
        Ok(out)
    } else {
        Ok(raw)
    }
}

fn words_json(ws: &[tinyasr::Word]) -> Value {
    // tinyasr marks "join" words (no space before); Persian output does not use it, but keep it faithful
    let mut text = String::new();
    let arr: Vec<Value> = ws
        .iter()
        .filter(|w| w.text != "\n" && w.text != "\n\n")
        .map(|w| {
            if !text.is_empty() && !w.join { text.push(' ') }
            text.push_str(&w.text);
            json!({"w": w.text, "s": round3(w.start), "e": round3(w.end)})
        })
        .collect();
    let (s, e) = (ws.first().map(|w| w.start).unwrap_or(0.0), ws.last().map(|w| w.end).unwrap_or(0.0));
    json!({"start": round3(s), "end": round3(e), "text": text, "words": arr})
}
fn round3(x: f32) -> f64 { ((x as f64) * 1000.0).round() / 1000.0 }

#[no_mangle]
pub extern "C" fn bbp_abi() -> u32 { 1 }

#[no_mangle]
pub extern "C" fn bbp_engine_info() -> *const c_char {
    static ONCE: std::sync::OnceLock<usize> = std::sync::OnceLock::new();
    *ONCE.get_or_init(|| {
        leak_cstr(json!({
            "engine": "tinyasr", "engine_version": ENGINE_VERSION, "runtime": "rust", "abi": 1,
            "license": "GPL-3.0-or-later",
            "caps": {"full_file": true, "streaming": true, "segment_ts": true, "word_ts": "native",
                     "confidence": false, "punctuation": true, "cancel": true, "progress": true,
                     "beam": true, "threads": true, "vad": "silero (built in)"}
        }).to_string()) as usize
    }) as *const c_char
}

#[no_mangle]
pub unsafe extern "C" fn bbp_model_load(dir: *const c_char, cfg: *const c_char, err: *mut c_char, err_len: usize) -> *mut c_void {
    let dir = Path::new(cstr(dir));
    let cfg = json_arg(cfg);
    let r = (|| -> Result<Model, String> {
        let asr = load_file(dir, opt_str(&cfg, "asr", "model.tzf"))?;
        let vad = load_file(dir, opt_str(&cfg, "vad", "silero_vad.onnx"))?;
        let m = tinyasr::Models::load(tinyasr::Files { asr: &asr, vad: &vad }).map_err(|e| format!("tinyasr: {e}"))?;
        let info = json!({"model": opt_str(&cfg, "model", "tzf"), "languages": m.langs(), "chunk_ms": m.chunk_ms(),
                          "asr_bytes_unpacked": asr.len(), "vad_bytes_unpacked": vad.len()});
        Ok(Model { lang: opt_str(&cfg, "language", "fa").to_string(), m, info: std::ffi::CString::new(info.to_string()).unwrap(), threads: 1 })
    })();
    match r {
        Ok(m) => Box::into_raw(Box::new(m)) as *mut c_void,
        Err(e) => { set_err(err, err_len, &e); std::ptr::null_mut() }
    }
}

#[no_mangle]
pub unsafe extern "C" fn bbp_model_info(m: *mut c_void) -> *const c_char {
    if m.is_null() { return std::ptr::null() }
    (*(m as *mut Model)).info.as_ptr()
}

#[no_mangle]
pub unsafe extern "C" fn bbp_model_free(m: *mut c_void) {
    if !m.is_null() { drop(Box::from_raw(m as *mut Model)) }
}

unsafe fn prep<'a>(m: *mut c_void, opts: *const c_char) -> (&'a mut Model, String, usize) {
    let model = &mut *(m as *mut Model);
    let o = json_arg(opts);
    let th = opt_u64(&o, "threads", 1).max(1) as usize;
    if th != model.threads { model.m.set_threads(th); model.threads = th; }
    let lang = opt_str(&o, "language", &model.lang).to_string();
    let beam = opt_u64(&o, "beam", tinyasr::DEFAULT_BEAM as u64).max(1) as usize;
    (model, lang, beam)
}

#[no_mangle]
pub unsafe extern "C" fn bbp_transcribe(m: *mut c_void, pcm: *const f32, n: usize, opts: *const c_char,
                                        cb: *const Callbacks, err: *mut c_char, err_len: usize) -> c_int {
    if m.is_null() || (pcm.is_null() && n > 0) { set_err(err, err_len, "null model or pcm"); return -1 }
    let (model, lang, beam) = prep(m, opts);
    let cb = cbs(cb);
    let audio = if n == 0 { &[][..] } else { std::slice::from_raw_parts(pcm, n) };
    let total = n as f64 / 16000.0;
    let langs = [lang.as_str()];
    let mut t = tinyasr::Transcription::new(&model.m, audio, &langs, beam);
    cb.progress(0.0, total);
    loop {
        if cb.aborted() { return 1 }
        match t.next() {
            Some(ws) => {
                if !ws.is_empty() { cb.segment(&words_json(&ws)) }
                cb.progress((t.position() as f64).min(total), total);
            }
            None => break,
        }
    }
    cb.progress(total, total);
    0
}

pub struct Stream {
    s: tinyasr::Session<'static>,
}

fn emit(cb: &Callbacks, evs: Vec<tinyasr::Event>) {
    for e in evs {
        match e {
            tinyasr::Event::Commit(ws) if !ws.is_empty() => cb.segment(&words_json(&ws)),
            tinyasr::Event::Replace(ws) if !ws.is_empty() => { let mut v = words_json(&ws); v["replace"] = json!(true); cb.segment(&v) }
            _ => {}
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_new(m: *mut c_void, opts: *const c_char, err: *mut c_char, err_len: usize) -> *mut c_void {
    if m.is_null() { set_err(err, err_len, "null model"); return std::ptr::null_mut() }
    let (model, lang, beam) = prep(m, opts);
    let mref: &'static tinyasr::Models = &*(&model.m as *const tinyasr::Models);
    let lang: &'static str = Box::leak(lang.into_boxed_str());
    let opt = tinyasr::Options { beam, ..Default::default() };
    let s = tinyasr::Session::new(mref, &[lang], opt);
    Box::into_raw(Box::new(Stream { s })) as *mut c_void
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_push(st: *mut c_void, pcm: *const f32, n: usize, cb: *const Callbacks) -> c_int {
    if st.is_null() { return -1 }
    let st = &mut *(st as *mut Stream);
    let x = if n == 0 || pcm.is_null() { &[][..] } else { std::slice::from_raw_parts(pcm, n) };
    emit(cbs(cb), st.s.push(x));
    0
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_finish(st: *mut c_void, cb: *const Callbacks) -> c_int {
    if st.is_null() { return -1 }
    let st = &mut *(st as *mut Stream);
    emit(cbs(cb), st.s.finish());
    0
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_free(st: *mut c_void) {
    if !st.is_null() { drop(Box::from_raw(st as *mut Stream)) }
}
