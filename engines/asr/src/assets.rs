//! PH06-GH02 (CR-002 IMPLEMENTATION_PLAN 4.2): model packs through the native contract 1.5.0 host asset services.
//!
//! From 1.5.0 the host no longer hands signed engine modules a packages path (OD-10: `path(BBF_ROOT_PACKAGES)` is NULL).
//! Model packs are reached only through `bbf_host_api.services` (size-gated): `asset_list("asr-model")` lists the
//! package manager's ACTIVE verified model packages this module's signed manifest consumes; `asset_acquire` leases one
//! (exact pin: id + version + manifest SHA-256, never substituted); every file is opened through a NEW held handle the
//! host hashed against the signed inventory, and read in streaming chunks (`asset_file_read`), so the F2 "read once,
//! hash what is parsed" rule of catalog.rs holds and the bytes cannot change underneath (deny-write handles).
//! Leases are instance-owned references (Amendment A account 3): the loaded model's lease is held while the model is
//! resident (the package is "in use" for removal/rollback) and released on model switch and in destroy().
//! The engine never sees a path; `ModelPack::dir` carries a synthetic identity ("lease:<id>@<version>#<sha>") only.
use crate::abi::*;
use crate::catalog::{self, Err, InvFile, ModelPack, PackFs, Rejected, Scan, MODEL_DESCRIPTOR};
use serde_json::Value;
use std::ffi::{c_char, c_void, CStr, CString};
use std::io::Read;
use std::path::{Path, PathBuf};

pub const MODEL_KIND: &str = "asr-model";

#[derive(Clone, Copy)]
pub struct Services {
    ctx: *mut c_void,
    svc: *const bbf_host_services_v1,
}
unsafe impl Send for Services {}
unsafe impl Sync for Services {}

fn cstr(p: *const c_char) -> String {
    if p.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned()
    }
}

impl Services {
    /// The host's services when its `bbf_host_api` covers the 1.5.0 members and offers a complete services table.
    pub unsafe fn from_host(h: &bbf_host_api) -> Option<Services> {
        if (h.size as usize) < BBF_HOST_API_V1_1_SIZE || h.services.is_null() {
            return None;
        }
        let s = &*h.services;
        if s.abi != 1 || (s.size as usize) < BBF_HOST_SERVICES_V1_SIZE || s.asset_acquire.is_none() || s.asset_list.is_none()
            || s.asset_file_open.is_none() || s.asset_file_read.is_none() || s.asset_file_close.is_none()
            || s.asset_inventory_json.is_none() || s.asset_release.is_none() || s.host_free.is_none()
        {
            return None;
        }
        Some(Services { ctx: h.module_ctx, svc: h.services })
    }
    fn s(&self) -> &bbf_host_services_v1 {
        unsafe { &*self.svc }
    }
    unsafe fn take_json(&self, p: *mut c_char) -> Result<Value, Err> {
        if p.is_null() {
            return Err(Err::new(BBF_E_INTERNAL, "host returned no JSON"));
        }
        let t = CStr::from_ptr(p).to_string_lossy().into_owned();
        (self.s().host_free.unwrap())(self.ctx, p as *mut c_void);
        serde_json::from_str(&t).map_err(|e| Err::new(BBF_E_FORMAT, format!("host JSON unparsable: {e}")))
    }

    /// `{"packages":[{"package_id","version","manifest_sha256","kind","bytes"}]}` of the active verified model packs.
    pub fn list(&self) -> Result<Vec<(String, String, String)>, Err> {
        let mut out: *mut c_char = std::ptr::null_mut();
        let mut e = bbf_error::new();
        let k = CString::new(MODEL_KIND).unwrap();
        let rc = unsafe { (self.s().asset_list.unwrap())(self.ctx, k.as_ptr(), &mut out, &mut e) };
        if rc != BBF_OK {
            return Err(Err::new(rc, format!("asset_list({MODEL_KIND}): {}", e.text())));
        }
        let j = unsafe { self.take_json(out)? };
        Ok(j.get("packages")
            .and_then(Value::as_array)
            .map(|a| {
                a.iter()
                    .filter(|p| p.get("kind").and_then(Value::as_str) == Some(MODEL_KIND))
                    .map(|p| {
                        let g = |k: &str| p.get(k).and_then(Value::as_str).unwrap_or("").to_string();
                        (g("package_id"), g("version"), g("manifest_sha256"))
                    })
                    .collect()
            })
            .unwrap_or_default())
    }

    /// Exact lease (version + manifest SHA-256 when given) or the active version (`version` None).
    pub fn acquire(&self, id: &str, version: Option<&str>, manifest_sha256: Option<&str>) -> Result<Lease, Err> {
        let cid = CString::new(id).map_err(|_| Err::new(BBF_E_ARG, "package id"))?;
        let cver = version.map(|v| CString::new(v).unwrap_or_default());
        let csha = manifest_sha256.filter(|s| !s.is_empty()).map(|v| CString::new(v).unwrap_or_default());
        let r = bbf_asset_ref {
            abi: 1,
            size: std::mem::size_of::<bbf_asset_ref>() as u32,
            package_id: cid.as_ptr(),
            version: cver.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            manifest_sha256: csha.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
            content_path: std::ptr::null(),
            content_sha256: std::ptr::null(),
            flags: if version.is_some() { BBF_ASSET_PIN_EXACT } else { BBF_ASSET_ACTIVE },
        };
        let mut info = bbf_asset_info {
            abi: 1,
            size: std::mem::size_of::<bbf_asset_info>() as u32,
            package_id: std::ptr::null(),
            version: std::ptr::null(),
            manifest_sha256: std::ptr::null(),
            kind: std::ptr::null(),
            pkg_class: 0,
            file_count: 0,
        };
        let mut l: *mut bbf_asset_lease = std::ptr::null_mut();
        let mut e = bbf_error::new();
        let rc = unsafe { (self.s().asset_acquire.unwrap())(self.ctx, &r, &mut l, &mut info, &mut e) };
        if rc != BBF_OK || l.is_null() {
            // never read `info` on error (CR-002 report §10)
            let st = if rc == BBF_OK { BBF_E_INTERNAL } else { rc };
            return Err(Err::new(st, format!("model package {id}{}: {} ({})", version.map(|v| format!("@{v}")).unwrap_or_default(), e.text(), status_name(st))));
        }
        let lease = Lease {
            sv: *self,
            l,
            package_id: cstr(info.package_id),
            version: cstr(info.version),
            manifest_sha256: cstr(info.manifest_sha256),
            kind: cstr(info.kind),
        };
        if lease.package_id != id || version.is_some_and(|v| v != lease.version) || lease.kind != MODEL_KIND {
            return Err(Err::new(BBF_E_VERIFY, format!("lease identity {}@{} ({}) does not match the request {id}", lease.package_id, lease.version, lease.kind)));
        }
        Ok(lease)
    }
}

/// One host asset lease (released on drop: the host never unmaps on release, any thread is allowed).
pub struct Lease {
    sv: Services,
    l: *mut bbf_asset_lease,
    pub package_id: String,
    pub version: String,
    pub manifest_sha256: String,
    pub kind: String,
}
unsafe impl Send for Lease {}
unsafe impl Sync for Lease {}
impl Drop for Lease {
    fn drop(&mut self) {
        if !self.l.is_null() {
            unsafe { (self.sv.s().asset_release.unwrap())(self.l) };
            self.l = std::ptr::null_mut();
        }
    }
}

impl Lease {
    /// The pack's synthetic identity directory (no filesystem meaning).
    pub fn dir(&self) -> PathBuf {
        PathBuf::from(format!("lease:{}@{}#{}", self.package_id, self.version, self.manifest_sha256))
    }
    pub fn inventory(&self) -> Result<Vec<InvFile>, Err> {
        let mut out: *mut c_char = std::ptr::null_mut();
        let mut e = bbf_error::new();
        let rc = unsafe { (self.sv.s().asset_inventory_json.unwrap())(self.l, &mut out, &mut e) };
        if rc != BBF_OK {
            return Err(Err::new(rc, format!("{}@{}: inventory: {}", self.package_id, self.version, e.text())));
        }
        let j = unsafe { self.sv.take_json(out)? };
        Ok(j.get("files")
            .and_then(Value::as_array)
            .map(|a| {
                a.iter()
                    .map(|f| InvFile {
                        path: f.get("path").and_then(Value::as_str).unwrap_or("").to_string(),
                        sha256: f.get("sha256").and_then(Value::as_str).unwrap_or("").to_ascii_lowercase(),
                        bytes: f.get("bytes").and_then(Value::as_f64).map(|b| b as u64).unwrap_or(u64::MAX),
                    })
                    .collect()
            })
            .unwrap_or_default())
    }
    fn open(&self, rel: &str) -> std::io::Result<FileReader> {
        let c = CString::new(rel).map_err(|_| std::io::Error::other("path"))?;
        let mut f: *mut bbf_asset_file = std::ptr::null_mut();
        let mut e = bbf_error::new();
        // view NULL: no whole-file copy; the host verified the file through this NEW held handle, reads stream from it
        let rc = unsafe { (self.sv.s().asset_file_open.unwrap())(self.l, c.as_ptr(), &mut f, std::ptr::null_mut(), &mut e) };
        if rc != BBF_OK || f.is_null() {
            return Err(std::io::Error::new(
                if rc == BBF_E_NOT_FOUND { std::io::ErrorKind::NotFound } else { std::io::ErrorKind::InvalidData },
                format!("asset_file_open({rel}): {} ({})", e.text(), status_name(rc)),
            ));
        }
        Ok(FileReader { sv: self.sv, f, off: 0 })
    }
    /// The whole (small) file, e.g. the descriptor.
    pub fn read_all(&self, rel: &str) -> Result<Vec<u8>, Err> {
        let mut r = self.open(rel).map_err(|e| Err::new(BBF_E_UNAVAILABLE, format!("{}@{}: {e}", self.package_id, self.version)))?;
        let mut v = Vec::new();
        r.read_to_end(&mut v).map_err(|e| Err::new(BBF_E_IO, format!("{}@{}: {rel}: {e}", self.package_id, self.version)))?;
        Ok(v)
    }
}

pub struct FileReader {
    sv: Services,
    f: *mut bbf_asset_file,
    off: u64,
}
impl Read for FileReader {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let mut got: usize = 0;
        let mut e = bbf_error::new();
        let rc = unsafe { (self.sv.s().asset_file_read.unwrap())(self.f, self.off, buf.as_mut_ptr() as *mut c_void, buf.len(), &mut got, &mut e) };
        if rc != BBF_OK {
            return Err(std::io::Error::other(format!("asset_file_read: {} ({})", e.text(), status_name(rc))));
        }
        self.off += got as u64;
        Ok(got)
    }
}
impl Drop for FileReader {
    fn drop(&mut self) {
        if !self.f.is_null() {
            unsafe { (self.sv.s().asset_file_close.unwrap())(self.f) };
        }
    }
}

/// catalog::PackFs over one lease: `<dir>/payload/<rel>` -> inventory file `rel` through a held, verified handle.
pub struct LeaseFs<'a> {
    pub lease: &'a Lease,
    pub files: &'a [InvFile],
}
impl LeaseFs<'_> {
    fn rel(&self, p: &Path) -> std::io::Result<String> {
        let payload = self.lease.dir().join("payload");
        let r = p.strip_prefix(&payload).map_err(|_| std::io::Error::new(std::io::ErrorKind::NotFound, "outside the leased payload"))?;
        Ok(r.to_string_lossy().replace('\\', "/"))
    }
}
impl PackFs for LeaseFs<'_> {
    fn len(&self, p: &Path) -> std::io::Result<u64> {
        // the host verified size + SHA-256 of every file at acquire/open time; the signed size is authoritative
        let rel = self.rel(p)?;
        self.files.iter().find(|f| f.path == rel).map(|f| f.bytes).ok_or_else(|| std::io::Error::new(std::io::ErrorKind::NotFound, rel))
    }
    fn open(&self, p: &Path) -> std::io::Result<Box<dyn Read + '_>> {
        Ok(Box::new(self.lease.open(&self.rel(p)?)?))
    }
}

/// A model pack from a held lease (descriptor read through the lease, parsed like catalog::parse_pack).
pub fn pack_from_lease(lease: &Lease) -> Result<Option<(ModelPack, Vec<InvFile>)>, Err> {
    let files = lease.inventory()?;
    if !files.iter().any(|f| f.path == MODEL_DESCRIPTOR) {
        return Ok(None); // an asr-model package for another engine
    }
    let (id, version) = (lease.package_id.clone(), lease.version.clone());
    let dbytes = lease.read_all(MODEL_DESCRIPTOR)?;
    let d = catalog::parse_descriptor(&id, &version, &dbytes, &files)?;
    Ok(Some((
        ModelPack {
            package_id: id,
            package_version: version,
            dir: lease.dir(),
            default_language: d.default_language,
            asr_file: d.asr_file,
            vad_file: d.vad_file,
            beam: d.beam,
            threads: d.threads,
            word_timing: "native".into(),
            model_name: d.model_name,
            installed_bytes: files.iter().map(|f| f.bytes).sum(),
            languages: d.languages,
            files: files.clone(),
        },
        files,
    )))
}

/// Discovery through the host: every active verified asr-model pack this module consumes (leases released again).
pub fn scan(sv: &Services) -> Scan {
    let mut out = Scan::default();
    let list = match sv.list() {
        Ok(l) => l,
        Err(e) => {
            out.rejected.push(Rejected { package_id: "*".into(), package_version: "*".into(), err: e });
            return out;
        }
    };
    for (id, ver, sha) in list {
        match sv.acquire(&id, Some(&ver), Some(&sha)).and_then(|l| pack_from_lease(&l)) {
            Ok(Some((p, _))) => out.packs.push(p),
            Ok(None) => {}
            Err(e) => out.rejected.push(Rejected { package_id: id, package_version: ver, err: e }),
        }
    }
    out.packs.sort_by(|a, b| a.package_id.cmp(&b.package_id));
    out
}
