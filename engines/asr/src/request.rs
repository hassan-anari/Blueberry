//! engine_request.v1 envelopes for asr@1 (contracts/v1/schemas/native/engine.v1.json EngineRequest,
//! operations.v1.json AsrTranscribeInput / AsrListModelsInput). The engine re-checks every rule it relies on (the
//! host validates too; a module never trusts its caller's JSON). Unknown keys are refused as the schemas say
//! (additionalProperties: false).
use crate::abi::*;
use crate::catalog::Err;
use serde_json::{Map, Value};

pub struct Envelope {
    pub request_id: String,
    pub operation: String,
    pub input: Map<String, Value>,
}

pub struct ListModels {
    pub language: Option<String>,
}

#[derive(Clone, Debug)]
pub struct Transcribe {
    pub transcript_id: String,
    pub content_id: Value, // uuid string or null
    pub source: Value,     // copied verbatim into the transcript
    pub total_frames: Option<i64>,
    pub start_us: i64,
    pub language: String, // "fa", ... or "auto"
    pub model_package_id: String,
    pub word_timing: String, // required | preferred | none
    /// native contract 1.5.0 `model_pin` (feature pinned_model): (package_id, version, manifest_sha256), resolved only
    /// by the host as an exact asset lease, never substituted
    pub model_pin: Option<(String, String, String)>,
}

fn arg(msg: impl Into<String>) -> Err {
    Err::new(BBF_E_ARG, msg)
}

pub fn is_uuid(s: &str) -> bool {
    let b = s.as_bytes();
    b.len() == 36
        && b.iter().enumerate().all(|(i, &c)| match i {
            8 | 13 | 18 | 23 => c == b'-',
            _ => c.is_ascii_digit() || (b'a'..=b'f').contains(&c),
        })
        && s != "00000000-0000-0000-0000-000000000000"
}

fn is_sha256(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|c| c.is_ascii_digit() || (b'a'..=b'f').contains(&c))
}

pub fn is_lang(s: &str) -> bool {
    // ^[a-z]{2,3}(-[A-Za-z0-9]{2,8})?$
    let (a, b) = match s.split_once('-') {
        Some((a, b)) => (a, Some(b)),
        None => (s, None),
    };
    (2..=3).contains(&a.len())
        && a.bytes().all(|c| c.is_ascii_lowercase())
        && b.is_none_or(|b| (2..=8).contains(&b.len()) && b.bytes().all(|c| c.is_ascii_alphanumeric()))
}

pub fn is_pkg_id(s: &str) -> bool {
    (1..=128).contains(&s.len()) && s.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"._-".contains(&c))
}

const MAX_SAFE: i64 = 9_007_199_254_740_991;

fn only_keys(o: &Map<String, Value>, what: &str, allowed: &[&str], required: &[&str]) -> Result<(), Err> {
    for k in o.keys() {
        if !allowed.contains(&k.as_str()) {
            return Err(arg(format!("{what}: unknown key {k:?}")));
        }
    }
    for k in required {
        if !o.contains_key(*k) {
            return Err(arg(format!("{what}: missing {k:?}")));
        }
    }
    Ok(())
}

/// Parses the envelope. Returns the request id even when a later check fails, so the error result can carry it.
pub fn envelope(text: &str) -> Result<Envelope, (Option<String>, Err)> {
    let v: Value = serde_json::from_str(text).map_err(|e| (None, Err::new(BBF_E_FORMAT, format!("request is not JSON: {e}"))))?;
    let Value::Object(o) = v else { return Err((None, Err::new(BBF_E_FORMAT, "request is not a JSON object"))) };
    let rid = o.get("request_id").and_then(Value::as_str).filter(|s| is_uuid(s)).map(str::to_string);
    let fail = |e: Err| (rid.clone(), e);
    only_keys(&o, "request", &["schema", "request_id", "capability", "operation", "input", "deadline_ms"],
              &["schema", "request_id", "capability", "operation", "input", "deadline_ms"]).map_err(fail)?;
    if o["schema"] != "blueberry.engine_request.v1" {
        return Err(fail(arg("request.schema must be blueberry.engine_request.v1")));
    }
    if rid.is_none() {
        return Err(fail(arg("request.request_id must be a canonical lowercase UUID")));
    }
    if o["capability"] != BBF_CAP_ASR_V1 {
        return Err(fail(arg(format!("capability {} is not served by this table (asr@1)", o["capability"]))));
    }
    let op = o["operation"].as_str().unwrap_or("").to_string();
    match &o["deadline_ms"] {
        Value::Null => {}
        Value::Number(n) if n.as_i64().is_some_and(|d| (1..=86_400_000).contains(&d)) => {}
        _ => return Err(fail(arg("request.deadline_ms must be null or 1..86400000"))),
    }
    let Value::Object(input) = o["input"].clone() else { return Err(fail(arg("request.input must be an object"))) };
    Ok(Envelope { request_id: rid.unwrap(), operation: op, input })
}

pub fn list_models(i: &Map<String, Value>) -> Result<ListModels, Err> {
    only_keys(i, "input", &["schema", "language"], &["schema", "language"])?;
    if i["schema"] != "blueberry.asr_list_models_request.v1" {
        return Err(arg("input.schema must be blueberry.asr_list_models_request.v1"));
    }
    let language = match &i["language"] {
        Value::Null => None,
        Value::String(s) if is_lang(s) => Some(s.clone()),
        _ => return Err(arg("input.language must be a language tag or null")),
    };
    Ok(ListModels { language })
}

fn check_source(s: &Value) -> Result<(), Err> {
    let Value::Object(o) = s else { return Err(arg("input.source must be an object")) };
    only_keys(o, "input.source", &["asset_id", "asset_sha256", "audio_stream", "range_us"], &["asset_id", "asset_sha256", "audio_stream", "range_us"])?;
    if !o["asset_id"].as_str().is_some_and(is_uuid) {
        return Err(arg("input.source.asset_id must be a UUID"));
    }
    if !o["asset_sha256"].as_str().is_some_and(is_sha256) {
        return Err(arg("input.source.asset_sha256 must be lowercase SHA-256 hex"));
    }
    if !o["audio_stream"].as_i64().is_some_and(|n| n >= 0) {
        return Err(arg("input.source.audio_stream must be an integer >= 0"));
    }
    match &o["range_us"] {
        Value::Null => {}
        Value::Object(r) => {
            only_keys(r, "input.source.range_us", &["start_us", "end_us"], &["start_us", "end_us"])?;
            let a = r["start_us"].as_i64().filter(|v| (0..=MAX_SAFE).contains(v));
            let b = r["end_us"].as_i64().filter(|v| (0..=MAX_SAFE).contains(v));
            match (a, b) {
                (Some(a), Some(b)) if b >= a => {}
                _ => return Err(arg("input.source.range_us must have 0 <= start_us <= end_us")),
            }
        }
        _ => return Err(arg("input.source.range_us must be an object or null")),
    }
    Ok(())
}

pub fn transcribe(i: &Map<String, Value>) -> Result<Transcribe, Err> {
    let keys = ["schema", "transcript_id", "content_id", "source", "audio", "language", "model_package_id", "word_timing"];
    let allowed = ["schema", "transcript_id", "content_id", "source", "audio", "language", "model_package_id", "word_timing", "model_pin"];
    only_keys(i, "input", &allowed, &keys)?;
    if i["schema"] != "blueberry.asr_transcribe_request.v1" {
        return Err(arg("input.schema must be blueberry.asr_transcribe_request.v1"));
    }
    let transcript_id = i["transcript_id"].as_str().filter(|s| is_uuid(s)).ok_or_else(|| arg("input.transcript_id must be a UUID"))?.to_string();
    match &i["content_id"] {
        Value::Null => {}
        Value::String(s) if is_uuid(s) => {}
        _ => return Err(arg("input.content_id must be a UUID or null")),
    }
    check_source(&i["source"])?;
    let Value::Object(a) = &i["audio"] else { return Err(arg("input.audio must be an object")) };
    let akeys = ["transport", "sample_rate", "channels", "sample_format", "total_frames", "start_us"];
    only_keys(a, "input.audio", &akeys, &akeys)?;
    if a["transport"] != "host_pcm_stream" || a["sample_rate"] != 16000 || a["channels"] != 1 || a["sample_format"] != "f32" {
        return Err(Err::new(BBF_E_UNSUPPORTED, "input.audio must be host_pcm_stream 16000 Hz, 1 channel, f32"));
    }
    let total_frames = match &a["total_frames"] {
        Value::Null => None,
        v => Some(v.as_i64().filter(|n| *n >= 0).ok_or_else(|| arg("input.audio.total_frames must be >= 0 or null"))?),
    };
    let start_us = a["start_us"].as_i64().filter(|v| (0..=MAX_SAFE).contains(v)).ok_or_else(|| arg("input.audio.start_us must be 0..2^53-1"))?;
    let language = match i["language"].as_str() {
        Some("auto") => "auto".to_string(),
        Some(s) if is_lang(s) => s.to_string(),
        _ => return Err(arg("input.language must be a language tag or \"auto\"")),
    };
    let model_package_id = i["model_package_id"].as_str().filter(|s| is_pkg_id(s)).ok_or_else(|| arg("input.model_package_id is invalid"))?.to_string();
    let word_timing = match i["word_timing"].as_str() {
        Some(w @ ("required" | "preferred" | "none")) => w.to_string(),
        _ => return Err(arg("input.word_timing must be required, preferred or none")),
    };
    let model_pin = match i.get("model_pin") {
        None => None,
        Some(Value::Object(p)) => {
            let pk = ["package_id", "version", "manifest_sha256"];
            only_keys(p, "input.model_pin", &pk, &pk)?;
            let id = p["package_id"].as_str().filter(|s| is_pkg_id(s)).ok_or_else(|| arg("input.model_pin.package_id is invalid"))?;
            let v = p["version"].as_str().filter(|s| !s.is_empty() && s.len() <= 64).ok_or_else(|| arg("input.model_pin.version is invalid"))?;
            let h = p["manifest_sha256"].as_str().filter(|s| is_sha256(s)).ok_or_else(|| arg("input.model_pin.manifest_sha256 must be 64 lowercase hex"))?;
            if id != model_package_id {
                return Err(arg("input.model_pin.package_id must equal model_package_id"));
            }
            Some((id.to_string(), v.to_string(), h.to_string()))
        }
        Some(_) => return Err(arg("input.model_pin must be an object")),
    };
    Ok(Transcribe {
        model_pin,
        transcript_id,
        content_id: i["content_id"].clone(),
        source: i["source"].clone(),
        total_frames,
        start_us,
        language,
        model_package_id,
        word_timing,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn tags() {
        assert!(is_lang("fa") && is_lang("fas") && is_lang("fa-IR") && !is_lang("FA") && !is_lang("auto2") && !is_lang("f"));
        assert!(is_uuid("5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d") && !is_uuid("5A6B7C8D-9E0F-4A5B-9C6D-7E8F9A0B1C2D"));
        assert!(!is_uuid("00000000-0000-0000-0000-000000000000"));
    }
}
