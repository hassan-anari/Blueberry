//! Blueberry ASR plugin: NeMo FastConformer cache-aware streaming CTC graphs (Shenava Rizeh / Rizeh-Pizeh
//! "tract-streaming" exports) executed by sonos/tract (pure Rust, no ONNX Runtime).
//!
//! Pipeline (all in this crate):
//!   16 kHz PCM -> NeMo AudioToMelSpectrogramPreprocessor port (preemph 0.97, |STFT|^2 of a 25 ms symmetric Hann window
//!   in a 512-point FFT, 10 ms hop, centred with zero padding, 80 Slaney mel bands 0-8 kHz, ln(x + 2^-24),
//!   normalize = NA, no dither) -> cache-aware streaming steps -> greedy CTC with the previous token carried across
//!   chunk boundaries -> SentencePiece pieces (U+2581 = word start) -> words.
//! Chunking: the model card describes 121-frame steps (shift 112, first 105), but the published graphs at the pinned
//! revisions declare audio_signal [1,80,25] and, when fed 121 frames, emit only 2 output frames per step while the
//! cache advances by 14 (measured, Phase 01R-A): the export is hard-wired to NeMo context [70,1]. So the defaults are
//! the [70,1] schedule: 25-frame steps = 9-frame pre-encode cache + 16 new frames (shift 160 ms), first step 9 frames
//! zero-padded with its true length. All three values stay overridable from the package manifest.
//! Word timing is CTC-aggregated: a word starts at the first encoder frame (80 ms) that emitted one of its tokens
//! and ends after the last frame that emitted one of its tokens. CTC spikes are peaky, so ends are approximate;
//! TIMESTAMP_VALIDATION.md measures how approximate. No confidence is reported.
#![allow(clippy::missing_safety_doc)]
use bb_plugin_util::serde_json::{json, Value};
use bb_plugin_util::*;
use std::ffi::{c_char, c_int, c_void};
use std::path::Path;
use tract_onnx::prelude::*;

const ENGINE_VERSION: &str = "sonos/tract 0.23.11 (tract-onnx, includes sonos/tract#2441) + Blueberry NeMo featurizer/CTC v1";
const HOP: usize = 160;
const WIN: usize = 400;
const NFFT: usize = 512;
const NMEL: usize = 80;
const FRAME_S: f64 = 0.08; // encoder frame = 8 x 10 ms

type Plan = std::sync::Arc<TypedSimplePlan>;

pub struct Model {
    plan: Plan,
    tokens: Vec<String>,
    blank: usize,
    chunk: usize,     // frames per step incl. pre-encode cache (121)
    first: usize,     // frames of the first step (105)
    pre: usize,       // pre-encode overlap (9)
    cache_ch: Vec<usize>,
    cache_t: Vec<usize>,
    mel: Vec<f32>,    // NMEL x (NFFT/2+1)
    window: Vec<f32>, // NFFT, Hann(400, symmetric) centred
    info: std::ffi::CString,
    threads: usize,
}

// ------------------------------------------------------------------ featurizer
fn hz_to_mel(f: f64) -> f64 { // Slaney (librosa htk=False)
    let (f_sp, min_log_hz) = (200.0 / 3.0, 1000.0);
    let min_log_mel = min_log_hz / f_sp;
    let logstep = (6.4f64).ln() / 27.0;
    if f >= min_log_hz { min_log_mel + (f / min_log_hz).ln() / logstep } else { f / f_sp }
}
fn mel_to_hz(m: f64) -> f64 {
    let (f_sp, min_log_hz) = (200.0 / 3.0, 1000.0);
    let min_log_mel = min_log_hz / f_sp;
    let logstep = (6.4f64).ln() / 27.0;
    if m >= min_log_mel { min_log_hz * (logstep * (m - min_log_mel)).exp() } else { f_sp * m }
}
fn mel_filters() -> Vec<f32> { // librosa.filters.mel(sr=16000, n_fft=512, n_mels=80, fmin=0, fmax=8000, norm='slaney')
    let nb = NFFT / 2 + 1;
    let fft_f: Vec<f64> = (0..nb).map(|i| i as f64 * 16000.0 / NFFT as f64).collect();
    let (lo, hi) = (hz_to_mel(0.0), hz_to_mel(8000.0));
    let pts: Vec<f64> = (0..NMEL + 2).map(|i| mel_to_hz(lo + (hi - lo) * i as f64 / (NMEL + 1) as f64)).collect();
    let mut w = vec![0f32; NMEL * nb];
    for m in 0..NMEL {
        let (l, c, r) = (pts[m], pts[m + 1], pts[m + 2]);
        let enorm = 2.0 / (r - l);
        for (k, &f) in fft_f.iter().enumerate() {
            let up = (f - l) / (c - l);
            let down = (r - f) / (r - c);
            let v = up.min(down).max(0.0);
            w[m * nb + k] = (v * enorm) as f32;
        }
    }
    w
}
fn window() -> Vec<f32> { // torch.hann_window(400, periodic=False), zero-padded to 512 centred (torch.stft)
    let mut w = vec![0f32; NFFT];
    let off = (NFFT - WIN) / 2;
    for i in 0..WIN {
        w[off + i] = (0.5 - 0.5 * (2.0 * std::f64::consts::PI * i as f64 / (WIN - 1) as f64).cos()) as f32;
    }
    w
}

// radix-2 complex FFT, in place
fn fft(re: &mut [f64], im: &mut [f64]) {
    let n = re.len();
    let mut j = 0;
    for i in 1..n {
        let mut bit = n >> 1;
        while j & bit != 0 { j ^= bit; bit >>= 1; }
        j |= bit;
        if i < j { re.swap(i, j); im.swap(i, j); }
    }
    let mut len = 2;
    while len <= n {
        let ang = -2.0 * std::f64::consts::PI / len as f64;
        let (wr, wi) = (ang.cos(), ang.sin());
        for s in (0..n).step_by(len) {
            let (mut cr, mut ci) = (1.0f64, 0.0f64);
            for k in 0..len / 2 {
                let (ar, ai) = (re[s + k], im[s + k]);
                let (br, bi) = (re[s + k + len / 2] * cr - im[s + k + len / 2] * ci, re[s + k + len / 2] * ci + im[s + k + len / 2] * cr);
                re[s + k] = ar + br; im[s + k] = ai + bi;
                re[s + k + len / 2] = ar - br; im[s + k + len / 2] = ai - bi;
                let t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
        len <<= 1;
    }
}

/// one log-mel frame (NeMo: centre padding of n_fft/2 zeros each side; frames = len/hop + 1)
fn frame_at(pcm: &[f32], f: usize, mel: &[f32], win: &[f32], re: &mut [f64], im: &mut [f64]) -> [f32; NMEL] {
    let n = pcm.len();
    let nb = NFFT / 2 + 1;
    let start = (f * HOP) as isize - (NFFT / 2) as isize;
    for k in 0..NFFT {
        let idx = start + k as isize;
        let v = if idx >= 0 && (idx as usize) < n {
            let i = idx as usize;
            pcm[i] as f64 - if i > 0 { 0.97 * pcm[i - 1] as f64 } else { 0.0 } // pre-emphasis
        } else { 0.0 };
        re[k] = v * win[k] as f64; im[k] = 0.0;
    }
    fft(re, im);
    let guard = 2f64.powi(-24);
    let mut row = [0f32; NMEL];
    for m in 0..NMEL {
        let w = &mel[m * nb..(m + 1) * nb];
        let mut acc = 0f64;
        for k in 0..nb { acc += w[k] as f64 * (re[k] * re[k] + im[k] * im[k]); }
        row[m] = (acc + guard).ln() as f32;
    }
    row
}

/// all log-mel frames [len/hop + 1][80] of a finished signal
pub fn features(pcm: &[f32], mel: &[f32], win: &[f32]) -> Vec<[f32; NMEL]> {
    let (mut re, mut im) = (vec![0f64; NFFT], vec![0f64; NFFT]);
    (0..pcm.len() / HOP + 1).map(|f| frame_at(pcm, f, mel, win, &mut re, &mut im)).collect()
}

// ------------------------------------------------------------------ model
fn load(dir: &Path, cfg: &Value) -> TractResult<Model> {
    let onnx = dir.join(opt_str(cfg, "onnx", "model.int4.onnx"));
    let tok = std::fs::read_to_string(dir.join(opt_str(cfg, "tokens", "tokens.txt")))?;
    let mut tokens = Vec::new();
    for l in tok.lines() {
        let mut it = l.rsplitn(2, ' ');
        let id: usize = it.next().unwrap_or("0").trim().parse().unwrap_or(0);
        let p = it.next().unwrap_or("").to_string();
        if tokens.len() <= id { tokens.resize(id + 1, String::new()); }
        tokens[id] = p;
    }
    let chunk = opt_u64(cfg, "chunk_frames", 25) as usize;
    let first = opt_u64(cfg, "first_chunk_frames", 9) as usize;
    let pre = opt_u64(cfg, "pre_encode_frames", 9) as usize;
    let layers = opt_u64(cfg, "layers", 16) as usize;
    let d = opt_u64(cfg, "d_model", 256) as usize;
    let left = opt_u64(cfg, "left_context", 70) as usize;
    let conv = opt_u64(cfg, "conv_cache", 8) as usize;
    let blank = opt_u64(cfg, "blank", tokens.len() as u64) as usize;
    let cache_ch = vec![1, layers, left, d];
    let cache_t = vec![1, layers, d, conv];
    let model = tract_onnx::onnx()
        .model_for_path(&onnx)?
        .with_input_fact(0, f32::fact([1, NMEL, chunk]).into())?
        .with_input_fact(1, i64::fact([1]).into())?
        .with_input_fact(2, f32::fact(&cache_ch).into())?
        .with_input_fact(3, f32::fact(&cache_t).into())?
        .with_input_fact(4, i64::fact([1]).into())?
        .into_optimized()?
        .into_runnable()?;
    let info = json!({"model": opt_str(cfg, "model", "nemo-ctc"), "onnx": onnx.file_name().map(|s| s.to_string_lossy().to_string()),
                      "vocab": tokens.len(), "blank": blank, "chunk_frames": chunk, "first_chunk_frames": first,
                      "pre_encode_frames": pre, "layers": layers, "d_model": d, "languages": ["fa"]});
    Ok(Model { plan: model, tokens, blank, chunk, first, pre, cache_ch, cache_t, mel: mel_filters(), window: window(),
               info: std::ffi::CString::new(info.to_string()).unwrap(), threads: 1 })
}

struct Decoder<'a> {
    m: &'a Model,
    c_ch: Tensor,
    c_t: Tensor,
    c_len: Tensor,
    prev: usize,
    frame: usize,                       // absolute encoder frame of the next output
    words: Vec<(String, usize, usize)>, // text, first frame, last frame
    emitted: usize,                     // words already given out
}

impl<'a> Decoder<'a> {
    fn new(m: &'a Model) -> Decoder<'a> {
        Decoder { m, c_ch: Tensor::zero::<f32>(&m.cache_ch).unwrap(), c_t: Tensor::zero::<f32>(&m.cache_t).unwrap(),
                  c_len: tensor1(&[0i64]), prev: m.blank, frame: 0, words: Vec::new(), emitted: 0 }
    }
    /// one step on `valid` frames (<= chunk), zero-padded to the fixed chunk
    fn step(&mut self, feats: &[[f32; NMEL]]) -> TractResult<()> {
        let m = self.m;
        let valid = feats.len();
        let mut a = vec![0f32; NMEL * m.chunk];
        for (t, row) in feats.iter().enumerate() {
            for k in 0..NMEL { a[k * m.chunk + t] = row[k]; }
        }
        let audio = Tensor::from_shape(&[1, NMEL, m.chunk], &a)?;
        let out = m.plan.run(tvec!(audio.into(), tensor1(&[valid as i64]).into(), self.c_ch.clone().into(),
                                   self.c_t.clone().into(), self.c_len.clone().into()))?;
        let lp = out[0].to_plain_array_view::<f32>()?;
        let enc_len = out[1].cast_to::<i64>()?.to_plain_array_view::<i64>()?.iter().next().copied().unwrap_or(0).max(0) as usize;
        self.c_ch = out[2].clone().into_tensor();
        self.c_t = out[3].clone().into_tensor();
        self.c_len = out[4].cast_to::<i64>()?.into_owned();
        let shape = lp.shape().to_vec();
        if std::env::var("BB_DEBUG").is_ok() {
            eprintln!("step valid={valid} logprobs={shape:?} enc_len={enc_len} cache_len={:?}", self.c_len);
        }
        let (tn, v) = (shape[1].min(enc_len.max(0)).min(shape[1]), shape[2]);
        for t in 0..tn {
            let mut best = 0; let mut bv = f32::NEG_INFINITY;
            for k in 0..v { let x = lp[[0, t, k]]; if x > bv { bv = x; best = k; } }
            let f = self.frame + t;
            if best != m.blank && best != self.prev {
                let p = m.tokens.get(best).map(|s| s.as_str()).unwrap_or("");
                if !(p.starts_with('<') && p.ends_with('>')) {
                    let starts = p.starts_with('\u{2581}');
                    let piece = p.trim_start_matches('\u{2581}');
                    if starts || self.words.is_empty() {
                        if !piece.is_empty() || starts { self.words.push((piece.to_string(), f, f)); }
                    } else if let Some(w) = self.words.last_mut() {
                        w.0.push_str(piece); w.2 = f;
                    }
                }
            } else if best != m.blank && best == self.prev {
                if let Some(w) = self.words.last_mut() { w.2 = f; } // repeated frames of the same token
            }
            self.prev = best;
        }
        self.frame += tn;
        Ok(())
    }
    /// words finished (all but the last open one unless `all`)
    fn take(&mut self, all: bool) -> Vec<(String, usize, usize)> {
        let upto = if all { self.words.len() } else { self.words.len().saturating_sub(1) };
        let r: Vec<_> = self.words[self.emitted..upto].iter().filter(|w| !w.0.is_empty()).cloned().collect();
        self.emitted = upto.max(self.emitted);
        r
    }
}

fn seg_json(ws: &[(String, usize, usize)]) -> Value {
    let words: Vec<Value> = ws.iter().map(|(w, a, b)| json!({"w": w, "s": r3(*a as f64 * FRAME_S), "e": r3((*b + 1) as f64 * FRAME_S)})).collect();
    let text = ws.iter().map(|w| w.0.as_str()).collect::<Vec<_>>().join(" ");
    json!({"start": r3(ws[0].1 as f64 * FRAME_S), "end": r3((ws[ws.len() - 1].2 + 1) as f64 * FRAME_S), "text": text, "words": words})
}
fn r3(x: f64) -> f64 { (x * 1000.0).round() / 1000.0 }

/// split finished words into segments at pauses >= 0.6 s (CTC has no sentence boundary of its own)
fn emit_words(cb: &Callbacks, ws: Vec<(String, usize, usize)>, pending: &mut Vec<(String, usize, usize)>, flush: bool) {
    for w in ws {
        if let Some(last) = pending.last() {
            if (w.1 as f64 - last.2 as f64) * FRAME_S >= 0.6 || pending.len() >= 40 {
                cb.segment(&seg_json(pending)); pending.clear();
            }
        }
        pending.push(w);
    }
    if flush && !pending.is_empty() { cb.segment(&seg_json(pending)); pending.clear(); }
}

fn set_threads(m: &mut Model, n: usize) {
    if n == m.threads { return }
    m.threads = n;
    let ex = if n > 1 { tract_linalg::multithread::Executor::multithread(n) } else { tract_linalg::multithread::Executor::SingleThread };
    tract_linalg::multithread::set_default_executor(ex);
}

#[no_mangle]
pub extern "C" fn bbp_abi() -> u32 { 1 }

#[no_mangle]
pub extern "C" fn bbp_engine_info() -> *const c_char {
    static ONCE: std::sync::OnceLock<usize> = std::sync::OnceLock::new();
    *ONCE.get_or_init(|| leak_cstr(json!({
        "engine": "tract-ctc", "engine_version": ENGINE_VERSION, "runtime": "rust", "abi": 1, "license": "MIT OR Apache-2.0 (tract)",
        "caps": {"full_file": true, "streaming": true, "segment_ts": true, "word_ts": "ctc_aggregated", "confidence": false,
                 "punctuation": true, "cancel": true, "progress": true, "beam": false, "threads": true, "vad": "none"}
    }).to_string()) as usize) as *const c_char
}

#[no_mangle]
pub unsafe extern "C" fn bbp_model_load(dir: *const c_char, cfg: *const c_char, err: *mut c_char, err_len: usize) -> *mut c_void {
    let cfg = json_arg(cfg);
    match load(Path::new(cstr(dir)), &cfg) {
        Ok(m) => Box::into_raw(Box::new(m)) as *mut c_void,
        Err(e) => { set_err(err, err_len, &format!("tract: {e:#}")); std::ptr::null_mut() }
    }
}
#[no_mangle]
pub unsafe extern "C" fn bbp_model_info(m: *mut c_void) -> *const c_char {
    if m.is_null() { std::ptr::null() } else { (*(m as *mut Model)).info.as_ptr() }
}
#[no_mangle]
pub unsafe extern "C" fn bbp_model_free(m: *mut c_void) { if !m.is_null() { drop(Box::from_raw(m as *mut Model)) } }

/// chunk schedule over the whole feature sequence: (start, end) frame ranges
fn schedule(m: &Model, nf: usize) -> Vec<(usize, usize)> {
    let mut v = vec![(0, m.first.min(nf))];
    let shift = m.chunk - m.pre;
    let mut pos = m.first;
    while pos < nf {
        let s = pos - m.pre;
        v.push((s, (s + m.chunk).min(nf)));
        pos += shift;
    }
    v
}

#[no_mangle]
pub unsafe extern "C" fn bbp_transcribe(m: *mut c_void, pcm: *const f32, n: usize, opts: *const c_char,
                                        cb: *const Callbacks, err: *mut c_char, err_len: usize) -> c_int {
    if m.is_null() { set_err(err, err_len, "null model"); return -1 }
    let model = &mut *(m as *mut Model);
    let o = json_arg(opts);
    set_threads(model, opt_u64(&o, "threads", 1).max(1) as usize);
    let cb = cbs(cb);
    let audio = if n == 0 || pcm.is_null() { &[][..] } else { std::slice::from_raw_parts(pcm, n) };
    let total = n as f64 / 16000.0;
    let feats = features(audio, &model.mel, &model.window);
    let mut dec = Decoder::new(model);
    let mut pending = Vec::new();
    cb.progress(0.0, total);
    for (s, e) in schedule(model, feats.len()) {
        if cb.aborted() { return 1 }
        if let Err(x) = dec.step(&feats[s..e]) { set_err(err, err_len, &format!("tract run: {x:#}")); return -2 }
        let ws = dec.take(false);
        emit_words(cb, ws, &mut pending, false);
        cb.progress((e as f64 * 0.01).min(total), total);
    }
    let ws = dec.take(true);
    emit_words(cb, ws, &mut pending, true);
    cb.progress(total, total);
    0
}

// ------------------------------------------------------------------ streaming: incremental features, steps as frames arrive
pub struct Stream {
    m: *mut Model,
    dec: Decoder<'static>,
    pcm: Vec<f32>,
    feats: Vec<[f32; NMEL]>, // final frames so far
    next: usize,             // first new frame of the next step
    started: bool,
    pending: Vec<(String, usize, usize)>,
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_new(m: *mut c_void, opts: *const c_char, err: *mut c_char, err_len: usize) -> *mut c_void {
    if m.is_null() { set_err(err, err_len, "null model"); return std::ptr::null_mut() }
    let model = &mut *(m as *mut Model);
    let o = json_arg(opts);
    set_threads(model, opt_u64(&o, "threads", 1).max(1) as usize);
    let mref: &'static Model = &*(model as *const Model);
    Box::into_raw(Box::new(Stream { m: model, dec: Decoder::new(mref), pcm: Vec::new(), feats: Vec::new(), next: 0,
                                    started: false, pending: Vec::new() })) as *mut c_void
}

unsafe fn stream_run(st: &mut Stream, cb: &Callbacks, fin: bool) -> c_int {
    let m = &*st.m;
    let (mut re, mut im) = (vec![0f64; NFFT], vec![0f64; NFFT]);
    // a frame is final once its whole window is buffered; at finish the tail is computed with zero padding
    let total = if fin { st.pcm.len() / HOP + 1 } else { (st.pcm.len().saturating_sub(NFFT / 2)) / HOP + usize::from(st.pcm.len() >= NFFT / 2) };
    while st.feats.len() < total {
        let f = st.feats.len();
        st.feats.push(frame_at(&st.pcm, f, &m.mel, &m.window, &mut re, &mut im));
    }
    let avail = st.feats.len();
    loop {
        let (s, e) = if !st.started { (0, m.first) } else { (st.next - m.pre, st.next - m.pre + m.chunk) };
        let more = if !st.started { avail > 0 } else { st.next < avail };
        if e <= avail || (fin && more) {
            let e = e.min(avail);
            if st.dec.step(&st.feats[s..e]).is_err() { return -2 }
            if !st.started { st.started = true; st.next = m.first } else { st.next += m.chunk - m.pre }
            let ws = st.dec.take(false);
            emit_words(cb, ws, &mut st.pending, false);
            if e < s + if s == 0 && st.next == m.first { m.first } else { m.chunk } { break } // partial tail step done
        } else { break }
    }
    if fin { let ws = st.dec.take(true); emit_words(cb, ws, &mut st.pending, true); }
    0
}

#[no_mangle]
pub unsafe extern "C" fn bbp_stream_push(st: *mut c_void, pcm: *const f32, n: usize, cb: *const Callbacks) -> c_int {
    if st.is_null() { return -1 }
    let st = &mut *(st as *mut Stream);
    if n > 0 && !pcm.is_null() { st.pcm.extend_from_slice(std::slice::from_raw_parts(pcm, n)); }
    stream_run(st, cbs(cb), false)
}
#[no_mangle]
pub unsafe extern "C" fn bbp_stream_finish(st: *mut c_void, cb: *const Callbacks) -> c_int {
    if st.is_null() { return -1 }
    stream_run(&mut *(st as *mut Stream), cbs(cb), true)
}
#[no_mangle]
pub unsafe extern "C" fn bbp_stream_free(st: *mut c_void) { if !st.is_null() { drop(Box::from_raw(st as *mut Stream)) } }
