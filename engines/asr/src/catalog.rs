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
//!     PH06-H02 (F2): every inventory file is opened and read exactly ONCE at load; the bytes are hashed as they are
//!     read into the engine-owned buffer that the recogniser then parses (and the descriptor is re-parsed from its
//!     verified bytes), so content replaced after the hash cannot be loaded (no hash-then-reread window).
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

/// File access for verification and loading. Production is `StdFs`; the regression tests substitute a source whose
/// content changes between opens (the F2 time-of-check/time-of-use scenario).
pub trait PackFs {
    fn len(&self, p: &Path) -> std::io::Result<u64>;
    fn open(&self, p: &Path) -> std::io::Result<Box<dyn Read + '_>>;
}

pub struct StdFs;
impl PackFs for StdFs {
    fn len(&self, p: &Path) -> std::io::Result<u64> {
        std::fs::metadata(p).map(|m| m.len())
    }
    fn open(&self, p: &Path) -> std::io::Result<Box<dyn Read + '_>> {
        Ok(Box::new(std::fs::File::open(p)?))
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
    let d = parse_descriptor(&id, &version, &dbytes, &files)?;
    Ok(Some(ModelPack {
        package_id: id,
        package_version: version,
        dir: dir.to_path_buf(),
        default_language: d.default_language,
        asr_file: d.asr_file,
        vad_file: d.vad_file,
        beam: d.beam,
        threads: d.threads,
        word_timing: "native".into(),
        model_name: d.model_name,
        installed_bytes: files.iter().map(|f| f.bytes).sum(),
        languages: d.languages,
        files,
    }))
}

/// The engine settings a model descriptor (`bb-asr-model.json`) carries.
#[derive(Debug, Clone, PartialEq)]
pub struct Descriptor {
    pub languages: Vec<String>,
    pub default_language: String,
    pub asr_file: String,
    pub vad_file: String,
    pub beam: usize,
    pub threads: usize,
    pub model_name: String,
}

impl ModelPack {
    pub fn descriptor(&self) -> Descriptor {
        Descriptor {
            languages: self.languages.clone(),
            default_language: self.default_language.clone(),
            asr_file: self.asr_file.clone(),
            vad_file: self.vad_file.clone(),
            beam: self.beam,
            threads: self.threads,
            model_name: self.model_name.clone(),
        }
    }
}

pub fn parse_descriptor(id: &str, version: &str, dbytes: &[u8], files: &[InvFile]) -> Result<Descriptor, Err> {
    let d: Value = serde_json::from_slice(dbytes)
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
    Ok(Descriptor { languages: langs, default_language, asr_file, vad_file, beam, threads, model_name: s("model") })
}

/// Every descriptor-named file is in the (host-verified) inventory: the services path has no separate presence check,
/// the host refuses to open a file that is missing or differs from the signed inventory.
pub fn check_sizes_listed(p: &ModelPack) -> Result<(), Err> {
    for f in [&p.asr_file, &p.vad_file] {
        if !p.files.iter().any(|x| &x.path == f) {
            return Err(Err::new(BBF_E_FORMAT, format!("{}@{}: {f} is not in the signed inventory", p.package_id, p.package_version)));
        }
    }
    Ok(())
}

/// Cheap presence/size check of every inventory file.
pub fn check_sizes(p: &ModelPack) -> Result<(), Err> {
    check_sizes_in(p, &StdFs)
}

fn check_sizes_in(p: &ModelPack, fs: &dyn PackFs) -> Result<(), Err> {
    let payload = p.payload();
    for f in &p.files {
        let len = fs.len(&payload.join(&f.path)).map_err(|_| {
            Err::new(BBF_E_UNAVAILABLE, format!("{}@{}: model file {} is missing (incomplete installation)", p.package_id, p.package_version, f.path))
        })?;
        if len != f.bytes {
            return Err(Err::new(
                BBF_E_VERIFY,
                format!("{}@{}: model file {} has {} bytes, signed inventory says {} (incomplete or corrupt)", p.package_id, p.package_version, f.path, len, f.bytes),
            ));
        }
    }
    Ok(())
}

const CHUNK: usize = 1 << 20;

fn hex(d: &[u8]) -> String {
    d.iter().map(|b| format!("{b:02x}")).collect()
}

/// Reads one inventory file through ONE open handle, hashing exactly the bytes read. With `keep`, the bytes are read
/// straight into an engine-owned buffer of the signed size (no second copy, no re-read) and returned for parsing;
/// otherwise they are only hashed (1 MiB chunks). Fewer or more bytes than the signed size, or a different SHA-256,
/// is BBF_E_VERIFY.
fn read_one(p: &ModelPack, fs: &dyn PackFs, f: &InvFile, keep: bool, cancel: &dyn Fn() -> bool) -> Result<Option<Vec<u8>>, Err> {
    let id = format!("{}@{}", p.package_id, p.package_version);
    let short = |got: u64| Err::new(BBF_E_VERIFY, format!("{id}: model file {} ended after {got} bytes, signed inventory says {} (modified during load)", f.path, f.bytes));
    let mut fh = fs.open(&p.payload().join(&f.path)).map_err(|e| Err::new(BBF_E_IO, format!("{id}: cannot open {}: {e}", f.path)))?;
    let rd = |fh: &mut Box<dyn Read + '_>, b: &mut [u8]| -> Result<usize, Err> {
        loop {
            match fh.read(b) {
                Ok(n) => return Ok(n),
                Err(e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
                Err(e) => return Err(Err::new(BBF_E_IO, format!("{id}: read {}: {e}", f.path))),
            }
        }
    };
    let mut h = Sha256::new();
    let mut kept: Option<Vec<u8>> = None;
    if keep {
        let n = usize::try_from(f.bytes).map_err(|_| Err::new(BBF_E_UNSUPPORTED, format!("{id}: {} too large", f.path)))?;
        let mut buf: Vec<u8> = Vec::new();
        buf.try_reserve_exact(n).map_err(|_| Err::new(BBF_E_IO, format!("{id}: cannot allocate {n} bytes for {}", f.path)))?;
        buf.resize(n, 0);
        let mut at = 0usize;
        while at < n {
            if cancel() {
                return Err(Err::new(BBF_CANCELLED, "cancelled"));
            }
            let end = (at + CHUNK).min(n);
            let got = rd(&mut fh, &mut buf[at..end])?;
            if got == 0 {
                return Err(short(at as u64));
            }
            h.update(&buf[at..at + got]);
            at += got;
        }
        kept = Some(buf);
    } else {
        let mut buf = vec![0u8; CHUNK];
        let mut total = 0u64;
        while total < f.bytes {
            if cancel() {
                return Err(Err::new(BBF_CANCELLED, "cancelled"));
            }
            let want = ((f.bytes - total) as usize).min(CHUNK);
            let got = rd(&mut fh, &mut buf[..want])?;
            if got == 0 {
                return Err(short(total));
            }
            h.update(&buf[..got]);
            total += got as u64;
        }
    }
    // the signed size is exact: content that grew since the size check is refused, not truncated
    let mut extra = [0u8; 1];
    if rd(&mut fh, &mut extra)? != 0 {
        return Err(Err::new(BBF_E_VERIFY, format!("{id}: model file {} is longer than the signed {} bytes (modified during load)", f.path, f.bytes)));
    }
    let got = hex(&h.finalize());
    if got != f.sha256 {
        return Err(Err::new(
            BBF_E_VERIFY,
            format!("{id}: model file {} SHA-256 {} does not match the signed inventory {} (corrupt or modified)", f.path, got, f.sha256),
        ));
    }
    Ok(kept)
}

/// The exact bytes a load consumes, each verified against the signed inventory (still gzip-compressed when the file
/// is `.gz`; decompression runs on these verified bytes in memory).
pub struct Verified {
    pub descriptor: Descriptor,
    pub asr: Vec<u8>,
    pub vad: Vec<u8>,
    pub asr_sha256: String,
}

/// Full integrity check before load, single read (F2): size of every inventory file, then each file read once and
/// hashed while it is read; the descriptor, ASR and VAD bytes are kept and returned so that the parser consumes the
/// bytes that were verified. The descriptor is re-parsed from its verified bytes and must equal the one discovery
/// read (else BBF_E_VERIFY).
pub fn read_verified(p: &ModelPack, cancel: &dyn Fn() -> bool) -> Result<Verified, Err> {
    read_verified_in(p, &StdFs, cancel)
}

pub fn read_verified_in(p: &ModelPack, fs: &dyn PackFs, cancel: &dyn Fn() -> bool) -> Result<Verified, Err> {
    check_sizes_in(p, fs)?;
    let (mut desc, mut asr, mut vad) = (None, None, None);
    for f in &p.files {
        let want = f.path == MODEL_DESCRIPTOR || f.path == p.asr_file || f.path == p.vad_file;
        let mut b = read_one(p, fs, f, want, cancel)?;
        if f.path == MODEL_DESCRIPTOR {
            desc = b.clone(); // a few hundred bytes
        }
        if f.path == p.asr_file {
            asr = if f.path == p.vad_file { b.clone() } else { b.take() };
        }
        if f.path == p.vad_file {
            vad = b.take();
        }
    }
    let id = format!("{}@{}", p.package_id, p.package_version);
    let (Some(desc), Some(asr), Some(vad)) = (desc, asr, vad) else {
        return Err(Err::new(BBF_E_FORMAT, format!("{id}: descriptor, ASR or VAD file is not in the signed inventory")));
    };
    let d = parse_descriptor(&p.package_id, &p.package_version, &desc, &p.files)?;
    if d != p.descriptor() {
        return Err(Err::new(BBF_E_VERIFY, format!("{id}: {MODEL_DESCRIPTOR} changed between discovery and load")));
    }
    let asr_sha256 = p.files.iter().find(|f| f.path == p.asr_file).map(|f| f.sha256.clone()).unwrap_or_default();
    Ok(Verified { descriptor: d, asr, vad, asr_sha256 })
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
pub(crate) mod fake {
    //! PH06-H02 F2 regression support: an in-memory pack whose files can serve DIFFERENT content on later opens
    //! (a file replaced between the integrity check and the parser's read). Counts opens per file.
    use super::*;
    use std::cell::RefCell;
    use std::collections::HashMap;

    pub struct FakeFs {
        /// path -> contents served by the 1st, 2nd, ... open (the last one repeats)
        pub files: HashMap<PathBuf, Vec<Vec<u8>>>,
        /// size reported by metadata (the signed size when the attacker keeps it)
        pub lens: HashMap<PathBuf, u64>,
        pub opens: RefCell<HashMap<PathBuf, usize>>,
    }
    impl PackFs for FakeFs {
        fn len(&self, p: &Path) -> std::io::Result<u64> {
            self.lens.get(p).copied().ok_or_else(|| std::io::Error::from(std::io::ErrorKind::NotFound))
        }
        fn open(&self, p: &Path) -> std::io::Result<Box<dyn Read + '_>> {
            let v = self.files.get(p).ok_or_else(|| std::io::Error::from(std::io::ErrorKind::NotFound))?;
            let mut o = self.opens.borrow_mut();
            let k = o.entry(p.to_path_buf()).or_insert(0);
            let c = v[(*k).min(v.len() - 1)].clone();
            *k += 1;
            Ok(Box::new(std::io::Cursor::new(c)))
        }
    }

    pub fn sha(b: &[u8]) -> String {
        hex(&Sha256::digest(b))
    }

    /// A pack at /fake/<id>/<ver> with descriptor + asr + vad (+ one extra inventory file), as `scan` would return it.
    pub fn pack(asr: &[u8], vad: &[u8], asr_name: &str, vad_name: &str) -> (ModelPack, FakeFs) {
        let desc = format!(
            r#"{{"schema":"{DESCRIPTOR_SCHEMA}","engine":"{ENGINE_ID}","engine_abi":1,"min_tinyasr_version":9,"model":"m","languages":["fa"],"default_language":"fa","asr_file":"{asr_name}","vad_file":"{vad_name}","decode":{{"beam":4,"threads":4}}}}"#
        )
        .into_bytes();
        let extra = b"NOTICE: test".to_vec();
        let inv = [(MODEL_DESCRIPTOR, desc.clone()), (asr_name, asr.to_vec()), (vad_name, vad.to_vec()), ("NOTICE.txt", extra)];
        let files: Vec<InvFile> = inv.iter().map(|(n, b)| InvFile { path: n.to_string(), sha256: sha(b), bytes: b.len() as u64 }).collect();
        let dir = PathBuf::from("/fake/bb.asr.test.f2/1.0.0");
        let d = parse_descriptor("bb.asr.test.f2", "1.0.0", &desc, &files).unwrap();
        let p = ModelPack {
            package_id: "bb.asr.test.f2".into(),
            package_version: "1.0.0".into(),
            dir: dir.clone(),
            languages: d.languages.clone(),
            default_language: d.default_language.clone(),
            asr_file: d.asr_file.clone(),
            vad_file: d.vad_file.clone(),
            beam: d.beam,
            threads: d.threads,
            word_timing: "native".into(),
            model_name: d.model_name.clone(),
            installed_bytes: files.iter().map(|f| f.bytes).sum(),
            files,
        };
        let mut fs = FakeFs { files: HashMap::new(), lens: HashMap::new(), opens: RefCell::new(HashMap::new()) };
        for (n, b) in inv {
            let path = dir.join("payload").join(n);
            fs.lens.insert(path.clone(), b.len() as u64);
            fs.files.insert(path, vec![b]);
        }
        (p, fs)
    }

    /// Replace a file's content from its `from`-th open on (0 = from the first open).
    pub fn swap(fs: &mut FakeFs, p: &ModelPack, name: &str, from: usize, content: Vec<u8>) {
        let path = p.payload().join(name);
        let orig = fs.files[&path][0].clone();
        let mut v = vec![orig; from];
        v.push(content);
        fs.files.insert(path, v);
    }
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

    // ---------------------------------------------------------------- PH06-H02 F2: verified bytes are the loaded bytes
    use super::fake::*;
    fn never() -> bool {
        false
    }

    #[test]
    fn f2_each_file_read_once_and_returned_bytes_are_the_verified_bytes() {
        let (asr, vad) = (vec![7u8; 3_000_123], vec![9u8; 70_001]);
        let (p, fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        let v = read_verified_in(&p, &fs, &never).unwrap();
        assert_eq!(v.asr, asr);
        assert_eq!(v.vad, vad);
        assert_eq!(v.asr_sha256, sha(&asr));
        assert_eq!(v.descriptor, p.descriptor());
        for f in &p.files {
            assert_eq!(fs.opens.borrow()[&p.payload().join(&f.path)], 1, "{} opened more than once", f.path);
        }
    }

    #[test]
    fn f2_replacement_after_the_check_is_never_returned() {
        // The pre-H02 loader hashed every file (open #1) and then read the ASR/VAD files again for parsing (open #2):
        // content replaced in between (same size) reached the parser. Now the only read is the verified one.
        let (asr, vad) = (vec![1u8; 1_500_000], vec![2u8; 4096]);
        let evil_asr = vec![0x5au8; asr.len()];
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        swap(&mut fs, &p, "m.tzf", 1, evil_asr.clone());
        swap(&mut fs, &p, "vad.onnx", 1, vec![3u8; vad.len()]);
        let v = read_verified_in(&p, &fs, &never).unwrap();
        assert_eq!(v.asr, asr, "the parser must receive the verified bytes");
        assert_eq!(v.vad, vad);
        assert_ne!(v.asr, evil_asr);
        assert_eq!(fs.opens.borrow()[&p.payload().join("m.tzf")], 1);
    }

    #[test]
    fn f2_unverified_content_at_the_read_is_refused() {
        let (asr, vad) = (vec![1u8; 2_000_000], vec![2u8; 4096]);
        // equal-size replacement before/at the single read -> hash mismatch -> BBF_E_VERIFY
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        let mut evil = asr.clone();
        evil[1_999_999] ^= 1;
        swap(&mut fs, &p, "m.tzf", 0, evil);
        assert_eq!(read_verified_in(&p, &fs, &never).err().unwrap().status, BBF_E_VERIFY);
        // the file grows after the size check (metadata still says the signed size) -> refused, not truncated
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        let mut longer = asr.clone();
        longer.push(0);
        swap(&mut fs, &p, "m.tzf", 0, longer);
        let e = read_verified_in(&p, &fs, &never).err().unwrap();
        assert_eq!(e.status, BBF_E_VERIFY, "{}", e.msg);
        // the file shrinks after the size check -> refused
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        swap(&mut fs, &p, "vad.onnx", 0, vec![2u8; 4000]);
        let e = read_verified_in(&p, &fs, &never).err().unwrap();
        assert_eq!(e.status, BBF_E_VERIFY, "{}", e.msg);
        // a non-model inventory file is still verified (fail closed on any integrity error)
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        swap(&mut fs, &p, "NOTICE.txt", 0, b"NOTICE: tesT".to_vec());
        assert_eq!(read_verified_in(&p, &fs, &never).err().unwrap().status, BBF_E_VERIFY);
        // size mismatch at the cheap check keeps its accepted code (A15) and missing file (A16)
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        fs.lens.insert(p.payload().join("m.tzf"), 5);
        assert_eq!(read_verified_in(&p, &fs, &never).err().unwrap().status, BBF_E_VERIFY);
        let (p, mut fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        fs.lens.remove(&p.payload().join("vad.onnx"));
        assert_eq!(read_verified_in(&p, &fs, &never).err().unwrap().status, BBF_E_UNAVAILABLE);
    }

    #[test]
    fn f2_descriptor_is_parsed_from_its_verified_bytes() {
        let (asr, vad) = (vec![1u8; 10_000], vec![2u8; 100]);
        let (p, fs) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        let dpath = p.payload().join(MODEL_DESCRIPTOR);
        let orig = fs.files[&dpath][0].clone();
        // descriptor edited after discovery (beam 4 -> 9, same length): its hash no longer matches -> BBF_E_VERIFY
        let edited = String::from_utf8(orig.clone()).unwrap().replace("\"beam\":4", "\"beam\":9").into_bytes();
        assert_eq!(edited.len(), orig.len());
        let (p2, mut fs2) = pack(&asr, &vad, "m.tzf", "vad.onnx");
        swap(&mut fs2, &p2, MODEL_DESCRIPTOR, 0, edited);
        assert_eq!(read_verified_in(&p2, &fs2, &never).err().unwrap().status, BBF_E_VERIFY);
        // discovery saw different settings than the signed descriptor now verified -> BBF_E_VERIFY
        let mut p3 = p.clone();
        p3.beam = 2;
        assert_eq!(read_verified_in(&p3, &fs, &never).err().unwrap().status, BBF_E_VERIFY);
    }

    #[test]
    fn f2_cancel_during_verification() {
        let (p, fs) = pack(&vec![1u8; 3 << 20], &[2u8; 10], "m.tzf", "vad.onnx");
        let n = std::cell::Cell::new(0);
        let c = || {
            n.set(n.get() + 1);
            n.get() > 2
        };
        assert_eq!(read_verified_in(&p, &fs, &c).err().unwrap().status, BBF_CANCELLED);
    }
}
