//! rawtinyasr ASR_FILE VAD_FILE LIST.tsv [threads] [beam]   (LIST: id<TAB>16 kHz mono PCM16 WAV)
//! Prints one JSON summary: files, audio_s, infer_s, rtf (first file excluded, model already loaded), as PR #7.
use std::io::Read;
use std::time::Instant;

fn read_wav(p: &str) -> Vec<f32> {
    let b = std::fs::read(p).expect("wav");
    let (mut i, mut out) = (12usize, Vec::new());
    while i + 8 <= b.len() {
        let sz = u32::from_le_bytes([b[i + 4], b[i + 5], b[i + 6], b[i + 7]]) as usize;
        if &b[i..i + 4] == b"data" {
            let sz = sz.min(b.len() - i - 8);
            out.reserve(sz / 2);
            for k in 0..sz / 2 {
                out.push(i16::from_le_bytes([b[i + 8 + 2 * k], b[i + 9 + 2 * k]]) as f32 / 32768.0);
            }
            break;
        }
        i += 8 + sz + (sz & 1);
    }
    out
}

fn load(p: &str) -> Vec<u8> {
    let raw = std::fs::read(p).expect("model file");
    if p.ends_with(".gz") {
        // tinyasr's upstream en-fa files are gzip; decode with a minimal external-free path: not needed for v1.5/v1.6
        panic!("gzip model files are not supported by this baseline tool; use the Shenava packs")
    }
    raw
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let threads: usize = a.get(4).and_then(|s| s.parse().ok()).unwrap_or(4);
    let beam: usize = a.get(5).and_then(|s| s.parse().ok()).unwrap_or(4);
    let (asr, vad) = (load(&a[1]), load(&a[2]));
    let t0 = Instant::now();
    let mut m = tinyasr::Models::load(tinyasr::Files { asr: &asr, vad: &vad }).expect("tinyasr load");
    m.set_threads(threads);
    let load_s = t0.elapsed().as_secs_f64();
    let mut list = String::new();
    std::fs::File::open(&a[3]).expect("list").read_to_string(&mut list).unwrap();
    let (mut audio_s, mut infer_s, mut n, mut words) = (0f64, 0f64, 0usize, 0usize);
    for (k, line) in list.lines().enumerate() {
        let Some((_, wav)) = line.split_once('\t') else { continue };
        let audio = read_wav(wav);
        let t = Instant::now();
        let mut tr = tinyasr::Transcription::new(&m, &audio, &["fa"], beam);
        while let Some(ws) = tr.next() {
            words += ws.len();
        }
        let s = t.elapsed().as_secs_f64();
        n += 1;
        if k > 0 {
            audio_s += audio.len() as f64 / 16000.0;
            infer_s += s;
        }
    }
    println!(
        "{{\"tool\":\"rawtinyasr\",\"files\":{n},\"threads\":{threads},\"beam\":{beam},\"load_s\":{load_s:.3},\"audio_s\":{audio_s:.3},\"infer_s\":{infer_s:.3},\"rtf\":{:.5},\"words\":{words}}}",
        infer_s / audio_s.max(1e-9)
    );
}
