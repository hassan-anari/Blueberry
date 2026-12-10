//! Canonical blueberry.transcript.v1 (contracts/v1/schemas/native/transcript.v1.json) from recogniser pieces.
//!
//! Content is kept exactly as recognised (text, punctuation, digits, Latin tokens): no normalisation, no rewriting,
//! no external provider. A piece (a sentence-sized stretch the recogniser decodes with full context) becomes one
//! segment; each recognised word becomes one word with a stable id (w000001.., in order) pointing at its segment.
//! Times are media-relative microseconds: pcm.start_us + (frames before the decoded window + the recogniser's own
//! time within it). Confidence is null: tinyasr computes none and the contract forbids synthesising one.
use serde_json::{json, Value};

pub const ENGINE_REVISION: &str = "70dc7786290e6481693242ab9f296b6e446576e1";

#[derive(Clone, Debug)]
pub struct OutWord {
    pub text: String,
    pub start_us: i64,
    pub end_us: i64,
    pub join: bool,
}

#[derive(Clone, Debug)]
pub struct OutPiece {
    pub lang: String,
    pub words: Vec<OutWord>,
}

#[derive(Default, Debug, Clone, Copy)]
pub struct TimingStats {
    pub words: u64,
    pub clamped_start: u64, // start before the previous word's start (window seam), raised to it
    pub clamped_end: u64,   // end before start, raised to start
    pub max_us: i64,        // largest time emitted (PH06-H02 F1: checked against the schema maximum before publishing)
}

pub fn direction(lang: &str) -> &'static str {
    let base = lang.split('-').next().unwrap_or("");
    match base {
        "fa" | "ar" | "ur" | "he" | "ps" | "sd" | "ckb" | "ug" | "yi" | "dv" => "rtl",
        _ => "ltr",
    }
}

/// Truncates at a char boundary to at most `max` chars (schema maxLength counts code points).
fn clip(s: &str, max: usize) -> String {
    s.chars().take(max).collect()
}

pub struct Meta<'a> {
    pub transcript_id: &'a str,
    pub content_id: &'a Value,
    pub source: &'a Value,
    pub language: &'a str,
    pub package_id: &'a str,
    pub package_version: &'a str,
    pub include_words: bool,
}

pub fn build(meta: &Meta, pieces: &[OutPiece], created_at: &str) -> (Value, TimingStats) {
    let mut st = TimingStats::default();
    let mut segs = Vec::new();
    let mut words = Vec::new();
    let (mut prev_start, mut wn, mut sn) = (0i64, 0u64, 0u64);
    for p in pieces {
        let ws: Vec<&OutWord> = p.words.iter().filter(|w| !w.text.trim().is_empty()).collect();
        if ws.is_empty() {
            continue;
        }
        sn += 1;
        let sid = format!("s{sn:06}");
        let mut text = String::new();
        let (mut s0, mut s1) = (i64::MAX, 0i64);
        for w in &ws {
            let mut a = w.start_us.max(0);
            if a < prev_start {
                a = prev_start;
                st.clamped_start += 1;
            }
            let mut b = w.end_us;
            if b < a {
                b = a;
                st.clamped_end += 1;
            }
            prev_start = a;
            st.max_us = st.max_us.max(b);
            s0 = s0.min(a);
            s1 = s1.max(b);
            if !text.is_empty() && !w.join {
                text.push(' ');
            }
            text.push_str(&w.text);
            wn += 1;
            st.words += 1;
            if meta.include_words {
                words.push(json!({"id": format!("w{wn:06}"), "text": clip(&w.text, 200), "start_us": a, "end_us": b,
                                  "confidence": Value::Null, "segment_id": sid}));
            }
        }
        segs.push(json!({"id": sid, "start_us": s0, "end_us": s1, "text": clip(&text, 10000), "confidence": Value::Null}));
    }
    let t = json!({
        "schema": "blueberry.transcript.v1",
        "transcript_id": meta.transcript_id,
        "content_id": meta.content_id,
        "source": meta.source,
        "language": meta.language,
        "direction": direction(meta.language),
        "engine": {"id": "tinyasr", "version": ENGINE_REVISION, "package_id": meta.package_id,
                   "package_version": meta.package_version, "word_timing": if meta.include_words { "native" } else { "none" }},
        "low_confidence_threshold": 0.5,
        "segments": segs,
        "words": words,
        "created_at": created_at,
    });
    (t, st)
}

/// RFC 3339 UTC with milliseconds and 'Z' (common.v1.json UtcTimestamp).
pub fn utc_now() -> String {
    let d = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default();
    fmt_utc_ms(d.as_millis() as i64)
}

pub fn fmt_utc_ms(ms: i64) -> String {
    let (secs, milli) = (ms.div_euclid(1000), ms.rem_euclid(1000));
    let (days, sod) = (secs.div_euclid(86400), secs.rem_euclid(86400));
    // civil from days (H. Hinnant)
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z - era * 146_097;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = yoe + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = if m <= 2 { y + 1 } else { y };
    format!("{y:04}-{m:02}-{d:02}T{:02}:{:02}:{:02}.{milli:03}Z", sod / 3600, sod % 3600 / 60, sod % 60)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn utc() {
        assert_eq!(fmt_utc_ms(0), "1970-01-01T00:00:00.000Z");
        assert_eq!(fmt_utc_ms(1_796_796_000_123), "2026-12-09T06:00:00.123Z");
    }
    #[test]
    fn ids_and_monotonic() {
        let w = |t: &str, a, b| OutWord { text: t.into(), start_us: a, end_us: b, join: false };
        let pieces = vec![
            OutPiece { lang: "fa".into(), words: vec![w("سلام", 100, 400), w("به", 450, 500)] },
            OutPiece { lang: "fa".into(), words: vec![w(" ", 0, 0)] },
            OutPiece { lang: "fa".into(), words: vec![w("2026", 300, 470), w("Blueberry", 900, 1200)] },
        ];
        let src = json!({"asset_id":"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d","asset_sha256":"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","audio_stream":1,"range_us":null});
        let m = Meta { transcript_id: "5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d", content_id: &Value::Null, source: &src, language: "fa",
                       package_id: "bb.asr.fa.shenava-rizeh-v1.5", package_version: "1.5.0", include_words: true };
        let (t, st) = build(&m, &pieces, "2026-12-09T06:00:00.000Z");
        assert_eq!(t["segments"].as_array().unwrap().len(), 2);
        assert_eq!(t["segments"][1]["id"], "s000002");
        assert_eq!(t["words"][2]["id"], "w000003");
        assert_eq!(t["words"][2]["start_us"], 450); // raised to previous start
        assert_eq!(t["words"][2]["end_us"], 470);
        assert_eq!(t["segments"][0]["text"], "سلام به");
        assert_eq!(t["direction"], "rtl");
        assert_eq!((st.clamped_start, st.clamped_end), (1, 0));
    }
}
