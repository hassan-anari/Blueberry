//! `#[repr(C)]` mirrors of the accepted C declarations, field for field:
//!   include/bbf/bbf_module.h        (module ABI 1: bbf_module_desc, bbf_host_api, bbf_progress, bbf_mod_resources)
//!   contracts/v1/native/bbf_interop_v1.h (bbf_asr_v1, bbf_pcm_source_v1)
//! Nothing here changes those headers. Layout equality is checked at run time by the C harness
//! (harness/bba_abi_check.c compiles the real headers and compares sizes/offsets with the values exported by
//! `bb_asr_abi_layout`) and by the unit tests below on the build target.
#![allow(non_camel_case_types)]

use std::ffi::{c_char, c_int, c_void};

pub const BBF_MODULE_ABI: u32 = 1;
pub const BBF_INTEROP_ABI: u32 = 1;
pub const BBF_CORE_API: u32 = 1;
pub const BBF_CAP_ASR_V1: &str = "asr@1";
pub const BBF_ASR_PCM_SAMPLE_RATE: u32 = 16000;
pub const BBF_ASR_PCM_MAX_PULL_FRAMES: u32 = 480_000;

// bbf_status (include/bbf/bbf_core.h)
pub const BBF_OK: c_int = 0;
pub const BBF_CANCELLED: c_int = 1;
pub const BBF_E_ARG: c_int = -1;
pub const BBF_E_IO: c_int = -2;
pub const BBF_E_NOT_FOUND: c_int = -3;
pub const BBF_E_FORMAT: c_int = -4;
pub const BBF_E_VERIFY: c_int = -5;
pub const BBF_E_INCOMPATIBLE: c_int = -7;
pub const BBF_E_BUSY: c_int = -10;
pub const BBF_E_STATE: c_int = -11;
pub const BBF_E_UNSUPPORTED: c_int = -20;
pub const BBF_E_TIMEOUT: c_int = -21;
pub const BBF_E_UNAVAILABLE: c_int = -24;
pub const BBF_E_INTERNAL: c_int = -99;

pub fn status_name(s: c_int) -> &'static str {
    match s {
        0 => "BBF_OK",
        1 => "BBF_CANCELLED",
        -1 => "BBF_E_ARG",
        -2 => "BBF_E_IO",
        -3 => "BBF_E_NOT_FOUND",
        -4 => "BBF_E_FORMAT",
        -5 => "BBF_E_VERIFY",
        -6 => "BBF_E_UNTRUSTED",
        -7 => "BBF_E_INCOMPATIBLE",
        -8 => "BBF_E_DEPENDENCY",
        -9 => "BBF_E_UNSAFE",
        -10 => "BBF_E_BUSY",
        -11 => "BBF_E_STATE",
        -12 => "BBF_E_NETWORK",
        -13 => "BBF_E_INTERRUPTED",
        -14 => "BBF_E_CONFLICT",
        -15 => "BBF_E_FORBIDDEN",
        -16 => "BBF_E_OFFLINE",
        -17 => "BBF_E_UNKNOWN_OUTCOME",
        -18 => "BBF_E_DB",
        -19 => "BBF_E_MODULE",
        -20 => "BBF_E_UNSUPPORTED",
        -21 => "BBF_E_TIMEOUT",
        -22 => "BBF_E_DISK_FULL",
        -23 => "BBF_E_NOT_IMPLEMENTED",
        -24 => "BBF_E_UNAVAILABLE",
        _ => "BBF_E_INTERNAL",
    }
}

// bbf_root_kind (include/bbf/bbf_platform.h)
pub const BBF_ROOT_PACKAGES: c_int = 2;

/// Opaque in C; the module owns its definition.
pub type bbf_module_inst = crate::Instance;

#[repr(C)]
pub struct bbf_progress {
    pub user: *mut c_void,
    pub report: Option<unsafe extern "C" fn(user: *mut c_void, fraction: f64, stage: *const c_char)>,
    pub cancel: *const c_int, // volatile int *
}

#[repr(C)]
pub struct bbf_host_api {
    pub abi: u32,
    pub size: u32,
    pub core_api: u32,
    pub log: Option<unsafe extern "C" fn(level: c_int, module_id: *const c_char, msg: *const c_char)>,
    pub require: Option<unsafe extern "C" fn(*const c_char, *const c_char, *mut *mut c_void) -> *const c_void>,
    pub path: Option<unsafe extern "C" fn(root_kind: c_int) -> *const c_char>,
    pub locale: Option<unsafe extern "C" fn() -> *const c_char>,
    pub network_available: Option<unsafe extern "C" fn() -> c_int>,
    // ---- native contract 1.5.0 (bbf_module.h BBF_HOST_API_V1_1_SIZE), size-gated: read only when `size` covers them
    pub module_ctx: *mut c_void,
    pub services: *const bbf_host_services_v1,
}
/// BBF_HOST_API_V1_1_SIZE = offsetof(bbf_host_api, services) + sizeof(void *)
pub const BBF_HOST_API_V1_1_SIZE: usize = std::mem::offset_of!(bbf_host_api, services) + std::mem::size_of::<usize>();

// ---- host services (include/bbf/bbf_interop.h, native contract 1.5.0)
pub const BBF_ASSET_PIN_EXACT: u32 = 1;
pub const BBF_ASSET_ACTIVE: u32 = 2;

#[repr(C)]
pub struct bbf_error {
    pub code: c_int,
    pub domain: [c_char; 32],
    pub message: [c_char; 480],
}
impl bbf_error {
    pub fn new() -> bbf_error {
        bbf_error { code: 0, domain: [0; 32], message: [0; 480] }
    }
    pub fn text(&self) -> String {
        unsafe { std::ffi::CStr::from_ptr(self.message.as_ptr()) }.to_string_lossy().into_owned()
    }
}

#[repr(C)]
pub struct bbf_asset_ref {
    pub abi: u32,
    pub size: u32,
    pub package_id: *const c_char,
    pub version: *const c_char,
    pub manifest_sha256: *const c_char,
    pub content_path: *const c_char,
    pub content_sha256: *const c_char,
    pub flags: u32,
}

#[repr(C)]
pub struct bbf_asset_info {
    pub abi: u32,
    pub size: u32,
    pub package_id: *const c_char,
    pub version: *const c_char,
    pub manifest_sha256: *const c_char,
    pub kind: *const c_char,
    pub pkg_class: i32,
    pub file_count: u32,
}

#[repr(C)]
pub struct bbf_asset_view {
    pub abi: u32,
    pub size: u32,
    pub data: *const u8,
    pub bytes: u64,
    pub sha256: [c_char; 65],
}

pub enum bbf_asset_lease {}
pub enum bbf_asset_file {}

#[repr(C)]
pub struct bbf_host_services_v1 {
    pub abi: u32,
    pub size: u32,
    pub host_free: Option<unsafe extern "C" fn(*mut c_void, *mut c_void)>,
    pub asset_acquire: Option<unsafe extern "C" fn(*mut c_void, *const bbf_asset_ref, *mut *mut bbf_asset_lease, *mut bbf_asset_info, *mut bbf_error) -> c_int>,
    pub asset_file_open: Option<unsafe extern "C" fn(*mut bbf_asset_lease, *const c_char, *mut *mut bbf_asset_file, *mut bbf_asset_view, *mut bbf_error) -> c_int>,
    pub asset_file_read: Option<unsafe extern "C" fn(*mut bbf_asset_file, u64, *mut c_void, usize, *mut usize, *mut bbf_error) -> c_int>,
    pub asset_file_close: Option<unsafe extern "C" fn(*mut bbf_asset_file)>,
    pub asset_inventory_json: Option<unsafe extern "C" fn(*mut bbf_asset_lease, *mut *mut c_char, *mut bbf_error) -> c_int>,
    pub asset_list: Option<unsafe extern "C" fn(*mut c_void, *const c_char, *mut *mut c_char, *mut bbf_error) -> c_int>,
    pub runtime_acquire: Option<unsafe extern "C" fn(*mut c_void, *const c_char, *mut *mut c_void, *mut c_void, *mut bbf_error) -> c_int>,
    pub runtime_symbol: Option<unsafe extern "C" fn(*mut c_void, *const c_char, *const c_char) -> *mut c_void>,
    pub asset_release: Option<unsafe extern "C" fn(*mut bbf_asset_lease)>,
    pub runtime_release: Option<unsafe extern "C" fn(*mut c_void)>,
}
/// BBF_HOST_SERVICES_V1_SIZE
pub const BBF_HOST_SERVICES_V1_SIZE: usize = std::mem::offset_of!(bbf_host_services_v1, runtime_release) + std::mem::size_of::<usize>();

#[repr(C)]
pub struct bbf_mod_resources {
    pub abi: u32,
    pub size: u32,
    pub worker_threads: c_int,
    pub open_handles: c_int,
    pub bytes_reserved: u64,
    pub rendering: c_int,
}

pub type CreateFn =
    unsafe extern "C" fn(*const bbf_host_api, *const c_char, *mut *mut bbf_module_inst, *mut c_char, usize) -> c_int;

#[repr(C)]
pub struct bbf_module_desc {
    pub abi: u32,
    pub size: u32,
    pub id: *const c_char,
    pub version: *const c_char,
    pub core_api_min: u32,
    pub core_api_max: u32,
    pub provides: *const c_char,
    pub requires_caps: *const c_char,
    pub create: Option<CreateFn>,
    pub destroy: Option<unsafe extern "C" fn(*mut bbf_module_inst)>,
    pub query: Option<unsafe extern "C" fn(*mut bbf_module_inst, *const c_char) -> *const c_void>,
    pub active_work: Option<unsafe extern "C" fn(*mut bbf_module_inst) -> c_int>,
    pub cancel_all: Option<unsafe extern "C" fn(*mut bbf_module_inst)>,
    pub resources: Option<unsafe extern "C" fn(*mut bbf_module_inst, *mut bbf_mod_resources)>,
}
// the descriptor holds only 'static string literals and function pointers
unsafe impl Sync for bbf_module_desc {}

pub type PcmReadFn = unsafe extern "C" fn(ctx: *mut c_void, dst: *mut f32, max_frames: u32, got: *mut u32) -> c_int;

#[repr(C)]
pub struct bbf_pcm_source_v1 {
    pub abi: u32,
    pub size: u32,
    pub total_frames: i64,
    pub start_us: i64,
    pub read: Option<PcmReadFn>,
    pub ctx: *mut c_void,
}

pub type DescribeFn = unsafe extern "C" fn(*mut bbf_module_inst, *mut *mut c_char) -> c_int;
pub type RunFn = unsafe extern "C" fn(
    *mut bbf_module_inst,
    *const c_char,
    *const *const c_char,
    i32,
    *const bbf_progress,
    *mut *mut c_char,
    *mut c_char,
    usize,
) -> c_int;
pub type TranscribeFn = unsafe extern "C" fn(
    *mut bbf_module_inst,
    *const c_char,
    *const bbf_pcm_source_v1,
    *const bbf_progress,
    *mut *mut c_char,
    *mut c_char,
    usize,
) -> c_int;

#[repr(C)]
pub struct bbf_asr_v1 {
    pub abi: u32,
    pub size: u32,
    pub describe: Option<DescribeFn>,
    pub run: Option<RunFn>,
    pub free_mem: Option<unsafe extern "C" fn(*mut c_void)>,
    pub transcribe: Option<TranscribeFn>,
}
unsafe impl Sync for bbf_asr_v1 {}

/// BBF_ASR_V1_MIN_SIZE = offsetof(bbf_asr_v1, transcribe) + sizeof(void (*)(void))
pub const BBF_ASR_V1_MIN_SIZE: usize = std::mem::offset_of!(bbf_asr_v1, transcribe) + std::mem::size_of::<usize>();
/// BBF_MODULE_DESC_MIN_SIZE = offsetof(bbf_module_desc, resources) + sizeof(void (*)(void))
pub const BBF_MODULE_DESC_MIN_SIZE: usize =
    std::mem::offset_of!(bbf_module_desc, resources) + std::mem::size_of::<usize>();

/// Layout numbers of the Rust mirrors, compared against the real C headers by harness/bba_abi_check.c.
#[repr(C)]
pub struct AbiLayout {
    pub size_module_desc: u32,
    pub off_desc_resources: u32,
    pub size_host_api: u32,
    pub off_host_path: u32,
    pub size_progress: u32,
    pub off_progress_cancel: u32,
    pub size_resources: u32,
    pub off_resources_rendering: u32,
    pub size_asr_v1: u32,
    pub off_asr_describe: u32,
    pub off_asr_run: u32,
    pub off_asr_free_mem: u32,
    pub off_asr_transcribe: u32,
    pub asr_min_size: u32,
    pub size_pcm: u32,
    pub off_pcm_total: u32,
    pub off_pcm_start: u32,
    pub off_pcm_read: u32,
    pub off_pcm_ctx: u32,
}

pub fn layout() -> AbiLayout {
    use std::mem::{offset_of, size_of};
    AbiLayout {
        size_module_desc: size_of::<bbf_module_desc>() as u32,
        off_desc_resources: offset_of!(bbf_module_desc, resources) as u32,
        size_host_api: size_of::<bbf_host_api>() as u32,
        off_host_path: offset_of!(bbf_host_api, path) as u32,
        size_progress: size_of::<bbf_progress>() as u32,
        off_progress_cancel: offset_of!(bbf_progress, cancel) as u32,
        size_resources: size_of::<bbf_mod_resources>() as u32,
        off_resources_rendering: offset_of!(bbf_mod_resources, rendering) as u32,
        size_asr_v1: size_of::<bbf_asr_v1>() as u32,
        off_asr_describe: offset_of!(bbf_asr_v1, describe) as u32,
        off_asr_run: offset_of!(bbf_asr_v1, run) as u32,
        off_asr_free_mem: offset_of!(bbf_asr_v1, free_mem) as u32,
        off_asr_transcribe: offset_of!(bbf_asr_v1, transcribe) as u32,
        asr_min_size: BBF_ASR_V1_MIN_SIZE as u32,
        size_pcm: size_of::<bbf_pcm_source_v1>() as u32,
        off_pcm_total: offset_of!(bbf_pcm_source_v1, total_frames) as u32,
        off_pcm_start: offset_of!(bbf_pcm_source_v1, start_us) as u32,
        off_pcm_read: offset_of!(bbf_pcm_source_v1, read) as u32,
        off_pcm_ctx: offset_of!(bbf_pcm_source_v1, ctx) as u32,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    #[cfg(target_pointer_width = "64")]
    fn x64_sizes_match_contract() {
        // contracts/v1/SPEC.md §9: x64 asr@1 table_min_size 40
        assert_eq!(BBF_ASR_V1_MIN_SIZE, 40);
        assert_eq!(std::mem::size_of::<bbf_asr_v1>(), 40);
        assert_eq!(std::mem::size_of::<bbf_pcm_source_v1>(), 40);
        assert_eq!(std::mem::size_of::<bbf_module_desc>(), 96);
        assert_eq!(BBF_MODULE_DESC_MIN_SIZE, 96);
        assert_eq!(std::mem::size_of::<bbf_progress>(), 24);
        assert_eq!(std::mem::size_of::<bbf_mod_resources>(), 32);
        // native contract 1.5.0 (CR-002 report §10: host API 72, services 96)
        assert_eq!(BBF_HOST_API_V1_1_SIZE, 72);
        assert_eq!(BBF_HOST_SERVICES_V1_SIZE, 96);
        assert_eq!(std::mem::size_of::<bbf_asset_ref>(), 56);
    }
}
