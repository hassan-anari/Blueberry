//! Model loading and bounded-memory transcription over the host's pull source.
//!
//! Transport (bbf_interop_v1.h): the calling (host job) thread pulls PCM with `read()` in bounded reads
//! (<= BBF_ASR_PCM_MAX_PULL_FRAMES), checks cancellation between pulls, and never touches the source after it
//! returns. Samples are copied into engine-owned windows of at most WINDOW frames. A window is cut inside the longest
//! pause (Silero VAD) of its last CUT_SEARCH seconds, so no word straddles a cut; continuous speech with no pause
//! falls back to the quietest point (counted in diagnostics). Each window is decoded by tinyasr's finished-recording
//! pass (`Transcription`, the PR #7 accepted path: full-context, beam, 20 s pieces) on a decode worker thread while
//! the calling thread reads the next window (at most one window ahead). Memory is bounded by ~2 windows + one
//! piece's decoder state, independent of the recording length.
//!
//! Cancellation: the calling thread polls `progress->cancel` (and cancel_all) at least every POLL_MS while it waits
//! and between pulls, and returns BBF_CANCELLED with no result as soon as it sees it; the decode worker stops at the
//! next piece boundary and is joined later (counted in active_work until it has exited, so the host cannot unload
//! the module under it).
use crate::abi::*;
use crate::catalog::{self, Err, ModelPack};
use crate::transcript::{OutPiece, OutWord};
use std::ffi::{c_int, c_void};
use std::io::Read;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::mpsc;
use std::sync::Arc;
use std::time::{Duration, Instant};

pub const SR: i64 = 16_000;
pub const POLL_MS: u64 = 20;
/// Largest media time transcript.v1 accepts (JSON-safe integer 2^53-1 us; every *_us field has this maximum).
pub const MAX_TIME_US: i64 = 9_007_199_254_740_991;

/// Media time (us) at the end of `frames` delivered samples after `start_us`, rounded up to the next whole us
/// (a frame is 62.5 us). None when that instant lies beyond MAX_TIME_US (or the inputs are out of range), so the
/// stream cannot be described by a schema-valid transcript. Exact integer arithmetic (i128), never saturating.
pub fn stream_end_us(start_us: i64, frames: u64) -> Option<i64> {
    let d = (frames as i128 * 1_000_000).div_euclid(SR as i128) + ((frames as i128 * 1_000_000).rem_euclid(SR as i128) != 0) as i128;
    let t = start_us as i128 + d;
    (start_us >= 0 && t <= MAX_TIME_US as i128).then_some(t as i64)
}

/// start_us + (frames before the window, exact) + recogniser time (f32 s, rounded to whole ms), checked.
/// A non-finite recogniser time is an internal error; a result beyond MAX_TIME_US is refused with BBF_E_ARG (the
/// request's start_us plus the delivered audio leaves the canonical time range). Never clamps.
pub fn word_time_us(start_us: i64, offset_frames: i64, t: f32) -> Result<i64, Err> {
    if !t.is_finite() {
        return Err(Err::new(BBF_E_INTERNAL, "recogniser produced a non-finite word time"));
    }
    let ms = ((t as f64) * 1000.0).round();
    if ms.abs() > 1e15 {
        return Err(Err::new(BBF_E_INTERNAL, format!("recogniser word time {t} s is out of range")));
    }
    let base_us = offset_frames as i128 * 1_000_000 / SR as i128;
    let v = start_us as i128 + base_us + ms as i128 * 1000;
    if v > MAX_TIME_US as i128 {
        return Err(Err::new(
            BBF_E_ARG,
            format!("word time {v} us exceeds the transcript maximum 2^53-1 us (input.audio.start_us {start_us} + delivered audio)"),
        ));
    }
    i64::try_from(v).map_err(|_| Err::new(BBF_E_INTERNAL, "word time out of range"))
}
const VAD_CHUNK: usize = 512;

pub fn window_frames() -> usize {
    // 120 s by default; BB_ASR_WINDOW_S (30..600) exists for tests of long recordings with small windows.
    let s = std::env::var("BB_ASR_WINDOW_S").ok().and_then(|v| v.parse::<usize>().ok()).unwrap_or(120).clamp(30, 600);
    s * SR as usize
}
const CUT_SEARCH_S: usize = 20;

pub struct Loaded {
    pub pack: ModelPack,
    pub models: tinyasr::Models,
    pub vad: tinyasr::Vad,
    pub bytes: u64,
    pub load_ms: f64,
    pub verify_ms: f64,
    /// SHA-256 of the ASR model bytes the recogniser parsed (= the signed inventory entry; diagnostics + F2 tests)
    pub asr_sha256: String,
}

/// Decompresses a `.gz` model file from its verified in-memory bytes (never from disk); other files are used as is.
fn unpack(name: &str, raw: Vec<u8>) -> Result<Vec<u8>, Err> {
    if name.ends_with(".gz") {
        let mut out = Vec::new();
        flate2::read::GzDecoder::new(&raw[..])
            .read_to_end(&mut out)
            .map_err(|e| Err::new(BBF_E_FORMAT, format!("{name}: not a valid gzip stream ({e})")))?;
        Ok(out)
    } else {
        Ok(raw)
    }
}

/// Verifies (size + SHA-256 of every inventory file) and loads a pack. PH06-H02 F2: the recogniser parses exactly
/// the bytes that were hashed (one read per file, `catalog::read_verified`); nothing is read from disk again after
/// verification. Corrupt data that tinyasr rejects is BBF_E_FORMAT; a panic inside the parser is caught and also
/// reported as BBF_E_FORMAT.
pub fn load(pack: &ModelPack, cancel: &dyn Fn() -> bool) -> Result<Loaded, Err> {
    load_in(pack, &catalog::StdFs, cancel)
}

pub fn load_in(pack: &ModelPack, fs: &dyn catalog::PackFs, cancel: &dyn Fn() -> bool) -> Result<Loaded, Err> {
    let t0 = Instant::now();
    let v = catalog::read_verified_in(pack, fs, cancel)?;
    let verify_ms = t0.elapsed().as_secs_f64() * 1e3;
    let t1 = Instant::now();
    let asr = unpack(&v.descriptor.asr_file, v.asr)?;
    let vadb = unpack(&v.descriptor.vad_file, v.vad)?;
    let id = format!("{}@{}", pack.package_id, pack.package_version);
    let r = catch_unwind(AssertUnwindSafe(|| -> Result<(tinyasr::Models, tinyasr::Vad), String> {
        let mut m = tinyasr::Models::load(tinyasr::Files { asr: &asr, vad: &vadb }).map_err(|e| e.to_string())?;
        let vad = tinyasr::Vad::from_onnx(&vadb).map_err(|e| e.to_string())?;
        m.set_threads(v.descriptor.threads);
        Ok((m, vad))
    }));
    let (models, vad) = match r {
        Ok(Ok(x)) => x,
        Ok(Err(e)) => return Err(Err::new(BBF_E_FORMAT, format!("{id}: model data rejected by tinyasr: {e}"))),
        Err(_) => return Err(Err::new(BBF_E_FORMAT, format!("{id}: model data could not be parsed (corrupt or incompatible)"))),
    };
    let langs: Vec<String> = models.langs().iter().map(|s| s.to_string()).collect();
    for l in &v.descriptor.languages {
        if !langs.iter().any(|m| m.eq_ignore_ascii_case(l)) {
            return Err(Err::new(BBF_E_INCOMPATIBLE, format!("{id}: descriptor language {l} is not in the model file ({langs:?})")));
        }
    }
    Ok(Loaded {
        pack: pack.clone(),
        models,
        vad,
        bytes: (asr.len() + vadb.len()) as u64,
        load_ms: t1.elapsed().as_secs_f64() * 1e3,
        verify_ms,
        asr_sha256: v.asr_sha256,
    })
}

/// Index in `buf` where the window is cut: the middle of the longest non-speech run in the last CUT_SEARCH_S
/// seconds (VAD p <= 0.35 after p > 0.5 hysteresis, as tinyasr's own defaults), else the quietest chunk.
/// Returns (cut, forced) where forced = no pause of >= 0.2 s was found.
pub fn find_cut(vad: &tinyasr::Vad, buf: &[f32]) -> (usize, bool) {
    let n = buf.len();
    let from = n.saturating_sub(CUT_SEARCH_S * SR as usize);
    let mut st = tinyasr::VadState::new();
    let chunks = (n - from) / VAD_CHUNK;
    let mut p = Vec::with_capacity(chunks);
    for c in 0..chunks {
        let a = from + c * VAD_CHUNK;
        p.push(vad.chunk(&mut st, &buf[a..a + VAD_CHUNK]));
    }
    let warm = 16; // ~0.5 s for the fresh LSTM state
    let (mut on, mut run_start, mut best) = (false, None::<usize>, (0usize, 0usize));
    for (i, &pi) in p.iter().enumerate() {
        on = pi > 0.5 || (on && pi > 0.35);
        if i < warm {
            continue;
        }
        if !on {
            run_start.get_or_insert(i);
        } else if let Some(s) = run_start.take() {
            if i - s > best.1 {
                best = (s, i - s);
            }
        }
    }
    if let Some(s) = run_start {
        let l = p.len() - s;
        if l > best.1 {
            best = (s, l);
        }
    }
    let min_run = (SR as usize / 5).div_ceil(VAD_CHUNK); // 0.2 s
    if best.1 >= min_run {
        return (from + (best.0 + best.1 / 2) * VAD_CHUNK, false);
    }
    let q = p.iter().enumerate().skip(warm).min_by(|a, b| a.1.total_cmp(b.1)).map(|(i, _)| i).unwrap_or(0);
    let cut = from + q * VAD_CHUNK + VAD_CHUNK / 2;
    (cut.clamp(1, n), true)
}

pub struct Job {
    pub audio: Vec<f32>,
    pub offset_frames: i64,
}

pub enum Done {
    Ok { pieces: Vec<OutPiece>, frames: usize },
    Failed(Err),
    Stopped,
}

/// Decodes one window. Runs on the decode worker; never calls the host.
pub fn decode_window(m: &Loaded, job: &Job, langs: &[String], start_us: i64, stop: &AtomicBool) -> Done {
    let r = catch_unwind(AssertUnwindSafe(|| -> Result<Option<Vec<OutPiece>>, Err> {
        let lr: Vec<&str> = langs.iter().map(String::as_str).collect();
        let mut t = tinyasr::Transcription::new(&m.models, &job.audio, &lr, m.pack.beam);
        let mut pieces = Vec::new();
        loop {
            if stop.load(Ordering::Relaxed) {
                return Ok(None);
            }
            match t.next() {
                Some(ws) => {
                    let lang = t.lang().to_string();
                    // window offset in exact microseconds (frames * 62.5 us); tinyasr's own times are f32 seconds on
                    // its 20/40 ms frame grid, rounded to whole milliseconds so f32 noise never reaches the transcript.
                    // Checked: a time beyond the transcript maximum fails the call (PH06-H02 F1), it is never clamped.
                    let mut words = Vec::with_capacity(ws.len());
                    for w in ws.into_iter().filter(|w| w.text != "\n" && w.text != "\n\n") {
                        let a = word_time_us(start_us, job.offset_frames, w.start);
                        let b = word_time_us(start_us, job.offset_frames, w.end);
                        match (a, b) {
                            (Ok(a), Ok(b)) => words.push(OutWord { start_us: a, end_us: b, text: w.text, join: w.join }),
                            (Err(e), _) | (_, Err(e)) => return Err(e),
                        }
                    }
                    pieces.push(OutPiece { lang, words });
                }
                None => return Ok(Some(pieces)),
            }
        }
    }));
    match r {
        Ok(Ok(Some(pieces))) => Done::Ok { pieces, frames: job.audio.len() },
        Ok(Ok(None)) => Done::Stopped,
        Ok(Err(e)) => Done::Failed(e),
        Err(_) => Done::Failed(Err::new(BBF_E_INTERNAL, "recogniser failed while decoding (internal panic caught)")),
    }
}

#[derive(Default, Debug, Clone)]
pub struct RunStats {
    pub pulls: u64,
    pub frames: u64,
    pub max_pull: u32,
    pub windows: u64,
    pub forced_cuts: u64,
    /// stream frame of the first 64 window cuts and whether each was forced (inside speech) (diagnostics; PH06-H02 F6)
    pub cuts: Vec<(u64, bool)>,
    pub peak_buffer_frames: u64,
    pub decode_wait_ms: f64,
}

pub struct Source<'a> {
    pub pcm: &'a bbf_pcm_source_v1,
}

impl Source<'_> {
    /// One bounded pull into `dst` (engine-owned). Returns (status, got).
    pub fn pull(&self, dst: &mut [f32]) -> (c_int, u32) {
        let max = dst.len().min(BBF_ASR_PCM_MAX_PULL_FRAMES as usize) as u32;
        let mut got: u32 = 0;
        let rd = self.pcm.read.expect("checked");
        let rc = unsafe { rd(self.pcm.ctx as *mut c_void, dst.as_mut_ptr(), max, &mut got) };
        (rc, got)
    }
}

/// Everything transcribe() needs to run the pipeline, independent of the FFI layer.
pub struct Pipeline<'a> {
    pub model: Arc<Loaded>,
    pub langs: Vec<String>,
    pub start_us: i64,
    pub total_frames: Option<i64>,
    pub cancelled: &'a dyn Fn() -> bool,
    pub progress: &'a dyn Fn(f64, &str),
    pub deadline: Option<Instant>,
    pub spawn: &'a dyn Fn(Box<dyn FnOnce() + Send>) -> Result<(), Err>,
}

pub enum Outcome {
    Ok(Vec<OutPiece>, RunStats),
    Cancelled(RunStats),
    Failed(Err, RunStats),
}

pub fn run(p: &Pipeline, src: &Source) -> Outcome {
    let mut st = RunStats::default();
    let win = window_frames();
    let (job_tx, job_rx) = mpsc::sync_channel::<Job>(1);
    let (done_tx, done_rx) = mpsc::channel::<Done>();
    let stop = Arc::new(AtomicBool::new(false));
    let decoded = Arc::new(AtomicU64::new(0));
    {
        let (m, langs, stop, start_us, decoded) = (p.model.clone(), p.langs.clone(), stop.clone(), p.start_us, decoded.clone());
        let body = Box::new(move || {
            while let Ok(job) = job_rx.recv() {
                let d = decode_window(&m, &job, &langs, start_us, &stop);
                if let Done::Ok { frames, .. } = &d {
                    decoded.fetch_add(*frames as u64, Ordering::Relaxed);
                }
                let last = !matches!(d, Done::Ok { .. });
                if done_tx.send(d).is_err() || last {
                    break;
                }
            }
        });
        if let Err(e) = (p.spawn)(body) {
            return Outcome::Failed(e, st);
        }
    }
    // on every exit path: tell the worker to stop at its next piece boundary; dropping job_tx ends its loop
    struct StopOnDrop(Arc<AtomicBool>);
    impl Drop for StopOnDrop {
        fn drop(&mut self) {
            self.0.store(true, Ordering::Relaxed);
        }
    }
    let _guard = StopOnDrop(stop.clone());

    let mut buf: Vec<f32> = Vec::with_capacity(win + BBF_ASR_PCM_MAX_PULL_FRAMES as usize);
    let mut offset: i64 = 0; // frames before buf[0]
    let (mut eos, mut in_flight, mut pieces) = (false, 0usize, Vec::new());
    let report = |st: &RunStats, decoded: u64| {
        if let Some(t) = p.total_frames.filter(|t| *t > 0) {
            (p.progress)((decoded as f64 / t as f64).min(1.0) * 0.98, "transcribe");
        } else {
            let _ = st;
            (p.progress)(-1.0, "transcribe");
        }
    };
    let check = |st: &RunStats| -> Option<Outcome> {
        if (p.cancelled)() {
            return Some(Outcome::Cancelled(st.clone()));
        }
        if p.deadline.is_some_and(|d| Instant::now() > d) {
            return Some(Outcome::Failed(Err::new(BBF_E_TIMEOUT, "request deadline_ms expired"), st.clone()));
        }
        None
    };
    // waits for one decoded window, polling cancellation
    let wait_one = |st: &mut RunStats, pieces: &mut Vec<OutPiece>| -> Option<Outcome> {
        let t = Instant::now();
        loop {
            if let Some(o) = check(st) {
                return Some(o);
            }
            match done_rx.recv_timeout(Duration::from_millis(POLL_MS)) {
                Ok(Done::Ok { pieces: ps, .. }) => {
                    pieces.extend(ps);
                    st.decode_wait_ms += t.elapsed().as_secs_f64() * 1e3;
                    report(st, decoded.load(Ordering::Relaxed));
                    return None;
                }
                Ok(Done::Failed(e)) => return Some(Outcome::Failed(e, st.clone())),
                Ok(Done::Stopped) => return Some(Outcome::Cancelled(st.clone())),
                Err(mpsc::RecvTimeoutError::Timeout) => {}
                Err(mpsc::RecvTimeoutError::Disconnected) => {
                    return Some(Outcome::Failed(Err::new(BBF_E_INTERNAL, "decode worker ended unexpectedly"), st.clone()))
                }
            }
        }
    };
    (p.progress)(0.0, "transcribe");
    loop {
        // fill the window with bounded pulls
        while !eos && buf.len() < win {
            if let Some(o) = check(&st) {
                return o;
            }
            let want = (win - buf.len()).min(BBF_ASR_PCM_MAX_PULL_FRAMES as usize);
            let old = buf.len();
            buf.resize(old + want, 0.0);
            let (rc, got) = src.pull(&mut buf[old..]);
            st.peak_buffer_frames = st.peak_buffer_frames.max(buf.len() as u64);
            if got as usize > want {
                return Outcome::Failed(Err::new(BBF_E_ARG, format!("PCM source returned {got} frames for a {want}-frame read")), st);
            }
            buf.truncate(old + got as usize);
            st.pulls += 1;
            st.max_pull = st.max_pull.max(want as u32);
            if rc == BBF_CANCELLED {
                return Outcome::Cancelled(st);
            }
            if rc != BBF_OK {
                return Outcome::Failed(Err::new(rc, format!("PCM source read failed with {}", status_name(rc))), st);
            }
            st.frames += got as u64;
            // PH06-H02 F1: the delivered audio (not the total_frames hint) bounds the output times. Once start_us plus
            // what has been delivered passes the transcript maximum, no schema-valid transcript can describe the
            // stream: stop pulling and fail with BBF_E_ARG (error result, no transcript).
            if stream_end_us(p.start_us, st.frames).is_none() {
                return Outcome::Failed(
                    Err::new(
                        BBF_E_ARG,
                        format!(
                            "input.audio.start_us {} + {} delivered frames ends past the transcript time maximum 2^53-1 us",
                            p.start_us, st.frames
                        ),
                    ),
                    st,
                );
            }
            if got == 0 {
                eos = true;
            }
        }
        if buf.is_empty() && eos {
            break;
        }
        let cut = if eos {
            buf.len()
        } else {
            let (c, forced) = find_cut(&p.model.vad, &buf);
            st.forced_cuts += forced as u64;
            if st.cuts.len() < 64 {
                st.cuts.push((offset as u64 + c as u64, forced)); // bounded diagnostics
            }
            c
        };
        let rest = buf.split_off(cut);
        let job = Job { audio: std::mem::replace(&mut buf, rest), offset_frames: offset };
        offset += cut as i64;
        st.windows += 1;
        // keep at most one decoded window in flight while the next one is read
        if in_flight == 1 {
            if let Some(o) = wait_one(&mut st, &mut pieces) {
                return o;
            }
            in_flight -= 1;
        }
        if job_tx.send(job).is_err() {
            return Outcome::Failed(Err::new(BBF_E_INTERNAL, "decode worker unavailable"), st);
        }
        in_flight += 1;
        if eos && buf.is_empty() {
            break;
        }
    }
    drop(job_tx);
    while in_flight > 0 {
        if let Some(o) = wait_one(&mut st, &mut pieces) {
            return o;
        }
        in_flight -= 1;
    }
    // a stream shorter or longer than the declared total_frames is decoded as delivered (never padded or
    // stretched); the mismatch is reported in the diagnostics log by the caller
    (p.progress)(1.0, "done");
    Outcome::Ok(pieces, st)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stream_end_bounds() {
        assert_eq!(stream_end_us(0, 0), Some(0));
        assert_eq!(stream_end_us(0, 1), Some(63)); // 62.5 us rounded up
        assert_eq!(stream_end_us(0, 16_000), Some(1_000_000));
        assert_eq!(stream_end_us(5_000_000, 32_000), Some(7_000_000));
        // exactly at the maximum is valid, one microsecond past it is not
        assert_eq!(stream_end_us(MAX_TIME_US - 1_000_000, 16_000), Some(MAX_TIME_US));
        assert_eq!(stream_end_us(MAX_TIME_US - 999_999, 16_000), None);
        assert_eq!(stream_end_us(MAX_TIME_US, 0), Some(MAX_TIME_US));
        assert_eq!(stream_end_us(MAX_TIME_US, 1), None);
        // Q111 / C01 (independent QA): start 2^53-1-1 s, 16.9 s stream -> refused
        assert_eq!(stream_end_us(MAX_TIME_US - 1_000_000, 270_400), None);
        // Q110: start 2^53-1-3.6e9 with the same stream stays valid
        assert!(stream_end_us(MAX_TIME_US - 3_600_000_000, 270_400).is_some());
        // no overflow for absurd inputs
        assert_eq!(stream_end_us(MAX_TIME_US, u64::MAX), None);
        assert_eq!(stream_end_us(-1, 0), None);
    }

    #[test]
    fn word_time_checked() {
        // identical to the pre-H02 formula for valid inputs (offset exact in us, model time rounded to ms)
        assert_eq!(word_time_us(0, 0, 1.2344).unwrap(), 1_234_000);
        assert_eq!(word_time_us(5_000_000, 1, 0.0204).unwrap(), 5_000_000 + 62 + 20_000);
        assert_eq!(word_time_us(1_234_567, 1_920_000, 0.5).unwrap(), 1_234_567 + 120_000_000 + 500_000);
        let near = MAX_TIME_US - 3_600_000_000;
        assert_eq!(word_time_us(near, 0, 16.9).unwrap(), near + 16_900_000);
        // at and past the maximum
        assert_eq!(word_time_us(MAX_TIME_US - 1_000, 0, 0.001).unwrap(), MAX_TIME_US);
        assert_eq!(word_time_us(MAX_TIME_US - 999, 0, 0.001).unwrap_err().status, BBF_E_ARG);
        assert_eq!(word_time_us(MAX_TIME_US - 1_000_000, 0, 16.9).unwrap_err().status, BBF_E_ARG);
        assert_eq!(word_time_us(MAX_TIME_US, i64::MAX, 1.0).unwrap_err().status, BBF_E_ARG);
        // non-finite / absurd recogniser times are internal errors, never wrapped or clamped
        assert_eq!(word_time_us(0, 0, f32::NAN).unwrap_err().status, BBF_E_INTERNAL);
        assert_eq!(word_time_us(0, 0, f32::INFINITY).unwrap_err().status, BBF_E_INTERNAL);
        assert_eq!(word_time_us(0, 0, f32::MAX).unwrap_err().status, BBF_E_INTERNAL);
    }

    // PH06-H02 F2 with REAL model files (gated: needs the pinned weights; CI sets BB_ASR_MCACHE after the verified
    // fetch and runs `cargo test --release -- --ignored`). Shenava v1.5 and v1.6 .tzf have the SAME size
    // (34 619 127 bytes) and both parse: the strongest replacement an attacker of the store could make.
    fn mcache() -> std::path::PathBuf {
        std::path::PathBuf::from(std::env::var("BB_ASR_MCACHE").expect("BB_ASR_MCACHE (model cache of make_packages.py fetch)"))
    }

    #[test]
    #[ignore]
    fn f2_real_models_equal_size_valid_replacement_cannot_be_loaded() {
        use crate::catalog::fake::*;
        let m = mcache();
        let v15 = std::fs::read(m.join("bb.asr.fa.shenava-rizeh-v1.5/shenava-rizeh-v1.5.tzf")).unwrap();
        let v16 = std::fs::read(m.join("bb.asr.fa.shenava-rizeh-v1.6/shenava-rizeh-v1.6.tzf")).unwrap();
        let vad = std::fs::read(m.join("bb.asr.fa.shenava-rizeh-v1.5/silero_vad.onnx")).unwrap();
        assert_eq!(v15.len(), v16.len());
        assert_ne!(sha(&v15), sha(&v16));
        let never = || false;
        // control: the replacement is itself a loadable model when it is what the inventory signs
        let (p, fs) = pack(&v16, &vad, "shenava-rizeh-v1.6.tzf", "silero_vad.onnx");
        let l = load_in(&p, &fs, &never).expect("v1.6 loads under its own inventory");
        assert_eq!(l.asr_sha256, sha(&v16));
        drop(l);
        // (a) replaced BEFORE the single read: refused, nothing parsed
        let (p, mut fs) = pack(&v15, &vad, "shenava-rizeh-v1.5.tzf", "silero_vad.onnx");
        swap(&mut fs, &p, "shenava-rizeh-v1.5.tzf", 0, v16.clone());
        let e = load_in(&p, &fs, &never).err().expect("replacement must be refused");
        assert_eq!(e.status, BBF_E_VERIFY, "{}", e.msg);
        // (b) replaced right AFTER the hash (the F2 window): the pre-H02 loader re-opened the file and parsed v1.6;
        // now the file is opened once and the verified v1.5 bytes are parsed
        let (p, mut fs) = pack(&v15, &vad, "shenava-rizeh-v1.5.tzf", "silero_vad.onnx");
        swap(&mut fs, &p, "shenava-rizeh-v1.5.tzf", 1, v16.clone());
        let l = load_in(&p, &fs, &never).expect("verified v1.5 loads");
        assert_eq!(l.asr_sha256, sha(&v15));
        assert_eq!(fs.opens.borrow()[&p.payload().join("shenava-rizeh-v1.5.tzf")], 1);
        // what the pre-H02 sequence (hash on open #1, parse on open #2) would have consumed in scenario (b)
        let second_open = {
            let mut r = crate::catalog::PackFs::open(&fs, &p.payload().join("shenava-rizeh-v1.5.tzf")).unwrap();
            let mut b = Vec::new();
            r.read_to_end(&mut b).unwrap();
            b
        };
        assert_eq!(sha(&second_open), sha(&v16), "the scenario really serves v1.6 on a re-read");
        println!("F2 real-model regression: v1.5 {} / v1.6 {} ({} bytes each): (a) BBF_E_VERIFY, (b) loaded {} after 1 open",
                 sha(&v15), sha(&v16), v15.len(), l.asr_sha256);
    }
}
