//! Model discovery and validation (read-only).
//!
//! Model packs are ordinary signed packages of class `model` (manifest `kind` = "asr-model", packaging/manifests/
//! package-manifest.v1.md) installed by the host package manager (D-PACKAGES) into its immutable store:
//!     <BBF_ROOT_PACKAGES>/store/<id>/<version>/{manifest.json, manifest.sig, payload/...}
//! The engine never downloads, installs, writes or removes anything there. It reads each `manifest.json`, keeps the
//! `asr-model` packages whose payload carries the engine descriptor `bb-asr-model.json`, and validates them:
//!   - discovery (list_models): descriptor schema, engine id and engine ABI, every inventory file present with the
//!     signed size (cheap, no hashing);
//!   - load (transcribe): additionally the SHA-256 of every model file against the signed inventory, so a corrupt,
//!     truncated or swapped file is refused with BBF_E_VERIFY before it reaches the recogniser.
//! Signature/trust is the package manager's job (verified at install and before native entry); the registry's
//! broken/fenced state is not visible to modules at contract 1.3.0 — see ASR_ENGINE.md "integration obligations".
use crate::abi::*;
use serde_json::Value;
use sha2::{Digest, Sha256};
use std::ffi::c_int;
use std::io::Read;
use std::path::{Path, PathBuf};

pub const MODEL_DESCRIPTOR: &str = "bb-asr-model.json";
pub const DESCRIPTOR_SCHEMA: &str = "blueberry.asr_model_pack.v1";
pub const ENGINE_ID: &str = "tinyasr";
/// model-pack format generation this engine reads (descriptor `engine_abi`)
pub const ENGINE_PACK_ABI: u64 = 1;
/// tinyasr library version at the frozen revision (tinyasr::version())
pub const TINYASR_LIB_VERSION: u64 = 9;

#[derive(Debug, Clone)]
pub struct Err {
    pub status: c_int,
    pub msg: String,
}
impl Err {
    pub fn new(status: c_int, msg: impl Into<String>) -> Err {
        Err { status, msg: msg.into() }
    }
}

#[derive(Debug, Clone)]
pub struct InvFile {
    pub path: String,
    pub sha256: String,
    pub bytes: u64,
}

#[derive(Debug, Clone)]
pub struct ModelPack {
    pub package_id: String,
    pub package_version: String,
    pub dir: PathBuf, // .../store/<id>/<version>
    pub languages: Vec<String>,
    pub default_language: String,
    pub asr_file: String,
    pub vad_file: String,
    pub beam: usize,
    pub threads: usize,
    pub word_timing: String,
    pub model_name: String,
    pub installed_bytes: u64,
    pub files: Vec<InvFile>,
}

impl ModelPack {
    pub fn payload(&self) -> PathBuf {
        self.dir.join("payload")
    }
}

/// A package that looked like an ASR model pack but cannot be used (reported by transcribe, not listed).
#[derive(Debug, Clone)]
pub struct Rejected {
    pub package_id: String,
    pub package_version: String,
    pub err: Err,
}

#[derive(Debug, Default)]
pub struct Scan {
    pub packs: Vec<ModelPack>,
    pub rejected: Vec<Rejected>,
}

fn safe_rel(p: &str) -> bool {
    !p.is_empty()
        && !p.starts_with('/')
        && !p.contains('\\')
        && !p.contains(':')
        && p.split('/').all(|c| !c.is_empty() && c != "." && c != "..")
}

fn semver_cmp(a: &str, b: &str) -> std::cmp::Ordering {
    // core triple numerically, then the full string (pre-release/build ordering is not needed for selection)
    let core = |s: &str| -> Vec<u64> {
        s.split(['-', '+']).next().unwrap_or("").split('.').map(|x| x.parse::<u64>().unwrap_or(0)).collect()
    };
    core(a).cmp(&core(b)).then_with(|| a.cmp(b))
}

fn parse_pack(dir: &Path) -> Result<Option<ModelPack>, Err> {
    let mtext = std::fs::read(dir.join("manifest.json"))
        .map_err(|e| Err::new(BBF_E_IO, format!("{}: manifest.json unreadable: {e}", dir.display())))?;
    let m: Value = serde_json::from_slice(&mtext)
        .map_err(|e| Err::new(BBF_E_FORMAT, format!("{}: manifest.json is not JSON: {e}", dir.display())))?;
    if m.get("kind").and_then(Value::as_str) != Some("asr-model") {
        return Ok(None);
    }
    let id = m.get("id").and_then(Value::as_str).unwrap_or("").to_string();
    let version = m.get("version").and_then(Value::as_str).unwrap_or("").to_string();
    let files: Vec<InvFile> = m
        .get("files")
        .and_then(Value::as_array)
        .map(|a| {
            a.iter()
                .map(|f| InvFile {
                    path: f.get("path").and_then(Value::as_str).unwrap_or("").to_string(),
                    sha256: f.get("sha256").and_then(Value::as_str).unwrap_or("").to_ascii_lowercase(),
                    bytes: f.get("bytes").and_then(Value::as_u64).unwrap_or(u64::MAX),
                })
                .collect()
        })
        .unwrap_or_default();
    if !files.iter().any(|f| f.path == MODEL_DESCRIPTOR) {
        return Ok(None); // an asr-model package for another engine
    }
    if id.is_empty() || version.is_empty() {
        return Err(Err::new(BBF_E_FORMAT, format!("{}: manifest without id/version", dir.display())));
    }
    for f in &files {
        if !safe_rel(&f.path) || f.sha256.len() != 64 || f.bytes == u64::MAX {
            return Err(Err::new(BBF_E_FORMAT, format!("{id}@{version}: invalid inventory entry {:?}", f.path)));
        }
    }
    let payload = dir.join("payload");
    let dbytes = std::fs::read(payload.join(MODEL_DESCRIPTOR))
        .map_err(|e| Err::new(BBF_E_UNAVAILABLE, format!("{id}@{version}: {MODEL_DESCRIPTOR} missing ({e})")))?;
    let d: Value = serde_json::from_slice(&dbytes)
        .map_err(|e| Err::new(BBF_E_FORMAT, format!("{id}@{version}: {MODEL_DESCRIPTOR} is not JSON: {e}")))?;
    let s = |k: &str| d.get(k).and_then(Value::as_str).unwrap_or("").to_string();
    if s("schema") != DESCRIPTOR_SCHEMA {
        return Err(Err::new(BBF_E_INCOMPATIBLE, format!("{id}@{version}: descriptor schema {:?} (need {DESCRIPTOR_SCHEMA})", s("schema"))));
    }
    if s("engine") != ENGINE_ID {
        return Err(Err::new(BBF_E_INCOMPATIBLE, format!("{id}@{version}: model pack for engine {:?}, this engine is {ENGINE_ID}", s("engine"))));
    }
    let abi = d.get("engine_abi").and_then(Value::as_u64).unwrap_or(0);
    if abi != ENGINE_PACK_ABI {
        return Err(Err::new(BBF_E_INCOMPATIBLE, format!("{id}@{version}: model pack engine_abi {abi}, this engine reads {ENGINE_PACK_ABI}")));
    }
    let need_lib = d.get("min_tinyasr_version").and_then(Value::as_u64).unwrap_or(1);
    if need_lib > TINYASR_LIB_VERSION {
        return Err(Err::new(BBF_E_INCOMPATIBLE, format!("{id}@{version}: needs tinyasr library {need_lib}, engine has {TINYASR_LIB_VERSION}")));
    }
    let langs: Vec<String> = d
        .get("languages")
        .and_then(Value::as_array)
        .map(|a| a.iter().filter_map(Value::as_str).map(str::to_string).collect())
        .unwrap_or_default();
    if langs.is_empty() {
        return Err(Err::new(BBF_E_FORMAT, format!("{id}@{version}: descriptor lists no languages")));
    }
    let (asr_file, vad_file) = (s("asr_file"), s("vad_file"));
    for f in [&asr_file, &vad_file] {
        if !files.iter().any(|x| &x.path == f) {
            return Err(Err::new(BBF_E_FORMAT, format!("{id}@{version}: descriptor file {f:?} is not in the signed inventory")));
        }
    }
    let dec = d.get("decode").cloned().unwrap_or(Value::Null);
    let beam = dec.get("beam").and_then(Value::as_u64).unwrap_or(tinyasr::DEFAULT_BEAM as u64).clamp(1, 16) as usize;
    let threads = dec.get("threads").and_then(Value::as_u64).unwrap_or(4).clamp(1, 64) as usize;
    let default_language = {
        let l = s("default_language");
        if l.is_empty() { langs[0].clone() } else { l }
    };
    Ok(Some(ModelPack {
        package_id: id,
        package_version: version,
        dir: dir.to_path_buf(),
        default_language,
        asr_file,
        vad_file,
        beam,
        threads,
        word_timing: "native".into(),
        model_name: s("model"),
        installed_bytes: files.iter().map(|f| f.bytes).sum(),
        languages: langs,
        files,
    }))
}

/// Cheap presence/size check of every inventory file.
pub fn check_sizes(p: &ModelPack) -> Result<(), Err> {
    let payload = p.payload();
    for f in &p.files {
        let md = std::fs::metadata(payload.join(&f.path)).map_err(|_| {
            Err::new(BBF_E_UNAVAILABLE, format!("{}@{}: model file {} is missing (incomplete installation)", p.package_id, p.package_version, f.path))
        })?;
        if md.len() != f.bytes {
            return Err(Err::new(
                BBF_E_VERIFY,
                format!("{}@{}: model file {} has {} bytes, signed inventory says {} (incomplete or corrupt)", p.package_id, p.package_version, f.path, md.len(), f.bytes),
            ));
        }
    }
    Ok(())
}

/// Full integrity check before load: size + SHA-256 of every inventory file.
pub fn verify_hashes(p: &ModelPack, cancel: &dyn Fn() -> bool) -> Result<(), Err> {
    check_sizes(p)?;
    let payload = p.payload();
    for f in &p.files {
        let mut fh = std::fs::File::open(payload.join(&f.path))
            .map_err(|e| Err::new(BBF_E_IO, format!("{}: cannot open {}: {e}", p.package_id, f.path)))?;
        let mut h = Sha256::new();
        let mut buf = vec![0u8; 1 << 20];
        loop {
            if cancel() {
                return Err(Err::new(BBF_CANCELLED, "cancelled"));
            }
            let n = fh.read(&mut buf).map_err(|e| Err::new(BBF_E_IO, format!("{}: read {}: {e}", p.package_id, f.path)))?;
            if n == 0 {
                break;
            }
            h.update(&buf[..n]);
        }
        let got: String = h.finalize().iter().map(|b| format!("{b:02x}")).collect();
        if got != f.sha256 {
            return Err(Err::new(
                BBF_E_VERIFY,
                format!("{}@{}: model file {} SHA-256 {} does not match the signed inventory {} (corrupt or modified)", p.package_id, p.package_version, f.path, got, f.sha256),
            ));
        }
    }
    Ok(())
}

/// Scans `<packages_root>/store`. Several installed versions of one id: the highest usable one is listed and used
/// (the package manager pins exact versions for content; version selection by the host is a CR-002 item).
pub fn scan(packages_root: Option<&Path>) -> Scan {
    let mut out = Scan::default();
    let Some(root) = packages_root else { return out };
    let store = root.join("store");
    let Ok(ids) = std::fs::read_dir(&store) else { return out };
    let mut ids: Vec<_> = ids.flatten().filter(|e| e.path().is_dir()).collect();
    ids.sort_by_key(|e| e.file_name());
    for ide in ids {
        let Ok(vers) = std::fs::read_dir(ide.path()) else { continue };
        let mut best: Option<ModelPack> = None;
        for ve in vers.flatten() {
            let vd = ve.path();
            if !vd.join("manifest.json").is_file() {
                continue;
            }
            match parse_pack(&vd) {
                Ok(Some(p)) => match check_sizes(&p) {
                    Ok(()) => {
                        if best.as_ref().is_none_or(|b| semver_cmp(&p.package_version, &b.package_version).is_gt()) {
                            best = Some(p)
                        }
                    }
                    Err(e) => out.rejected.push(Rejected { package_id: p.package_id, package_version: p.package_version, err: e }),
                },
                Ok(None) => {}
                Err(e) => out.rejected.push(Rejected {
                    package_id: ide.file_name().to_string_lossy().into_owned(),
                    package_version: ve.file_name().to_string_lossy().into_owned(),
                    err: e,
                }),
            }
        }
        if let Some(b) = best {
            out.packs.push(b);
        }
    }
    out
}

/// Resolves a requested package id to a usable pack or a precise error.
pub fn resolve(scan: &Scan, package_id: &str) -> Result<ModelPack, Err> {
    if let Some(p) = scan.packs.iter().find(|p| p.package_id == package_id) {
        return Ok(p.clone());
    }
    if let Some(r) = scan.rejected.iter().find(|r| r.package_id == package_id) {
        return Err(r.err.clone());
    }
    Err(Err::new(
        BBF_E_UNAVAILABLE,
        format!("model package {package_id} is not installed (models are installed on demand through the package manager)"),
    ))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rel_paths() {
        assert!(safe_rel("a/b.tzf"));
        for bad in ["", "/a", "a/../b", "a\\b", "c:x", "a//b", "./a"] {
            assert!(!safe_rel(bad), "{bad}");
        }
    }
    #[test]
    fn versions() {
        assert!(semver_cmp("1.6.0", "1.5.0").is_gt());
        assert!(semver_cmp("1.10.0", "1.9.9").is_gt());
        assert!(semver_cmp("2026.12.5", "1.6.0").is_gt());
    }
}
