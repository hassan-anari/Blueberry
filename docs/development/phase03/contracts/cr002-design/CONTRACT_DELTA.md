# D1 — Proposed native capability contract delta (CR-002 extension, target native contract 1.5.0)

Status: PROPOSAL. Exact declarations for owner/contract review; **no file outside this directory is changed**. Every
item is additive: module ABI 1, core API 1, `BBF_INTEROP_ABI` 1, `bbf_trust_gate.abi` 1, every existing struct layout,
function prototype, status value and `*_MIN_SIZE` stay as they are. x64 sizes below are computed from the declarations
(LLP64/LP64, 8-byte pointers); they must be asserted by `tools/contracts/native_abi_test.c` on Windows x64 (compile **and
execute**, closing the SPEC §9 "not executed on Windows" gap). The design sandbox had no C compiler: sizes are **NOT RUN**
here and are marked "computed".

## 1. Carrier and versioning

| Item | Proposal |
|---|---|
| Public header | `include/bbf/bbf_interop.h`: (a) the body of `contracts/v1/native/bbf_interop_v1.h` **unchanged** (as CR-002 planned), then (b) a section `/* ---- interop minor 1 (native contract 1.5.0, CR-002) ---- */` with §4–§6 below. `contracts/v1/native/bbf_interop_v1.h` stays the frozen fixture; F adds `bbf_interop_v1_1.h` as the fixture of section (b) |
| Version macros | `#define BBF_INTEROP_ABI 1` (unchanged); new `#define BBF_INTEROP_MINOR 1` |
| Contract version | `BBF_CONTRACT_VERSION` 1.4.0 → **1.5.0** in ONE coordinated commit with `validate.py`, `qa_cr003.c`, `test_status.c`, `native_abi_test.c` (the 1.4.0 procedure of `CONTRACT_1_4_ADOPTION.md`) |
| Wire | `blueberry.engine_request.v1` / `engine_result.v1` / all operation schemas stay **v1**; new JSON members are optional and sent only behind signed feature tokens (§8) |
| Placement of host-side additions | `bbf_module.h` (append to `bbf_host_api`), `bbf_host.h` (append to `bbf_trust_gate`), `bbf_pkg.h` (lease functions), `bbf_interop.h` (services table) |

## 2. Negotiation rule (normative, unchanged principle made explicit)

```c
/* bbf_interop.h — a reader may touch member m of table t only when t->size covers it */
#define BBF_TABLE_HAS(t, T, m) ((t) != NULL && (size_t)(t)->size >= offsetof(T, m) + sizeof(((T *)0)->m))
```
- Host → module tables (`bbf_host_api`, `bbf_host_services_v1`, `bbf_pcm_source_v1`): the module reads appended members
  only when `BBF_TABLE_HAS`; an older module simply never reads them.
- Module → host tables (`bbf_media_v1`, `bbf_engine_v1`, `bbf_asr_v1`): the host accepts `size ≥ *_MIN_SIZE` (unchanged)
  and calls an appended function only when `BBF_TABLE_HAS` **and** the signed engine manifest declares that table's
  `table_min_size` ≥ the minor size (§8.1) — the package, not the DLL, is the trust source for what is offered.
- A member that is present but NULL is "not offered" (same as absent).

## 3. Common-rule amendments (SPEC §9 text; no layout change)

| Topic | Current rule | Amendment (normative text) |
|---|---|---|
| Request validation | "host side strict" (CR-002 plan) | The host validates every `engine_request.v1` against `engine.v1.json` + the (capability, operation) input schema **before** the call; a request that fails is never sent. Engines keep their own strict validation (defence in depth) and refuse unknown members (`BBF_E_ARG` with an error result; malformed JSON `BBF_E_FORMAT`, no result). |
| Result validation | not stated for the host | The host validates every returned result: schema; `request_id`, `capability`, `operation` equal to the request; `status` equal to the function's return; `output` non-null iff `BBF_OK`; output against the operation's output schema; identity echoes (§3 "Revision binding"). Any violation → the call's status becomes `BBF_E_FORMAT`, the result is freed with the module's `free_mem` and discarded, the event is logged with module id@version; the first violation quarantines the module at once (new calls refused, `BBF_E_STATE`); it is unloaded only through the idle path and then ends FAILED (retry allowed) — Amendment A. |
| Dispatch | `BBF_*_OPS` equal to `x-operations` | Unchanged. The host dispatches only operations listed in the signed engine manifest's `provides[].operations` (pm already checks subset-of-capability); an unlisted operation is refused by the host (`BBF_E_UNSUPPORTED`) without calling the engine. `asr@1 transcribe` only through `bbf_asr_v1.transcribe`; `run(transcribe)` stays `BBF_E_UNSUPPORTED`. |
| Buffer ownership | producer owns, consumer releases once | Unchanged, plus: (1) host services memory (`asset_list` JSON, `bbf_asset_view`) is host-owned and released only through `services->host_free` / `lease_release`; (2) the host never releases a module buffer after that module's `destroy()`; (3) instance-owned asset and runtime references are **not** part of `active_work()` (Amendment A): they are counted by the host and released by `destroy()` at the latest. |
| Revision binding | per schema | Each operation's identity inputs are **echoed and verified**: subtitle `compose` → `SubtitleDocument.transcript.{id,sha256}` equal to the request; every subtitle render/export → `StyleRef.{template_id, template_version, template_sha256}` resolved to exactly that inventory file (ASSET_RESOLUTION §4) or `BBF_E_UNAVAILABLE`/`BBF_E_VERIFY`; Director → `scene_id`, `revision`, every `asset_packages[]` pin used exactly or reported missing (placeholders only for **unpinned** content — see ASSET_RESOLUTION §5); ASR → `transcript_id`, `source.{asset_id, asset_sha256}` copied; model version recorded (§8.3). The host rejects a result whose echo differs (`BBF_E_FORMAT`). |
| Cancellation | `progress->cancel` checked ≤ 250 ms; `cancel_all` process-wide | Per-call cancellation is **always** `progress->cancel` (job flag). `cancel_all()` is reserved for shutdown/unload (it cancels every call of the instance and, for Media, every reader). Per-reader Media cancellation is `bbf_media_v1.cancel` (§4) when offered. A cancelled call returns `BBF_CANCELLED`, no result, no output under the final name. |
| Deadlines | `deadline_ms` in the request | `deadline_ms` is relative to the call's start on the host monotonic clock; the engine returns `BBF_E_TIMEOUT` (no result, no output) when it expires. The host also arms the job's cancel flag at `deadline_ms + 250 ms`; a `BBF_CANCELLED` caused by that host arm is reported as `BBF_E_TIMEOUT`. `deadline_ms = 0` means "no deadline" only where the schema allows 0. |
| Threading | create/destroy/query main; long calls on host jobs | Unchanged, plus: `services->*` are callable from any thread **inside** a host call or host job of the calling module; `asset_acquire`/`runtime_acquire` may block a job thread for at most min(remaining deadline, 2 s) waiting for the pm owner, never the main thread (`BBF_E_BUSY`). `bbf_media_reader` stays "thread: owner"; `bbf_media_v1.cancel` is "any". |
| Lifecycle | unload only at `active_work()==0` | Unchanged; five accounts and the quiesce/drain/destroy/unmap state machine of RUNTIME_TRUST §4 (Amendment A); the host never calls `FreeLibrary` from a non-main thread or at the instant a count reaches 0 (Media §6.5). |
| Paths | separate, host-validated `local_paths` | Unchanged for user media and outputs. **Package content is never a path**: from 1.5.0 the host returns `NULL` from `host->path(BBF_ROOT_PACKAGES)` to modules of signed engine packages (they use `services`), and engines must not derive a store layout from `package_dir`. |

## 4. `media@1` minor 1 — per-reader cancellation

```c
/* bbf_interop.h, interop minor 1 */
typedef struct bbf_media_v1 {
    uint32_t abi, size;                                        /* abi = BBF_INTEROP_ABI */
    int (*probe)(bbf_module_inst *m, const char *local_path, char **out_json, char *err, size_t errcap);
    int (*open)(bbf_module_inst *m, const char *local_path, int32_t apply_rotation, bbf_media_reader **out, char *err, size_t errcap);
    int (*seek)(bbf_media_reader *r, bbf_time t);
    int (*read_audio)(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out);
    int (*read_video)(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out);
    void (*close)(bbf_media_reader *r);
    void (*free_mem)(void *p);
    /* ---- minor 1 (size-gated). Thread: any (including concurrently with a call on the reader's owner thread).
     * Makes the reader's current call (within one packet/decoder step, ≤ 250 ms) and every later call return
     * BBF_CANCELLED until close(). Idempotent. Does not affect other readers or probe(). Never frees the reader:
     * close() is still required on the owner thread. Delivered buffers stay valid. Returns BBF_OK, or BBF_E_ARG for
     * NULL. Must not be called after close() returned. */
    int (*cancel)(bbf_media_reader *r);
} bbf_media_v1;
#define BBF_MEDIA_V1_1_SIZE (offsetof(bbf_media_v1, cancel) + sizeof(void (*)(void)))   /* x64: 72 (computed) */
```
- `BBF_MEDIA_V1_MIN_SIZE` stays 64: a 1.0.2 Media module (size 64) remains valid; the host then cancels a job by its
  flag only and accepts that a `read_audio` already inside the decoder finishes its pull (GH §3.2; bounded by
  `media_pull_frames`). The host never uses `cancel_all()` for one job.
- The engine manifest of a Media package that offers it declares `table_min_size: 72` for `media@1`; pm's approved
  table records both sizes {64, 72} (`APPROVED[]` gains `nfn_minor = 8`), refusing any other value.
- Media→ASR adapter: `bb_mpcm_config` gains no field; the job host calls `media->cancel(reader)` when it sets the job
  flag, if offered (private host library change).

## 5. `bbf_host_api` append (module ABI 1, size-gated)

```c
/* bbf_module.h */
typedef struct bbf_host_api {
    uint32_t abi, size;
    uint32_t core_api;
    void (*log)(int level, const char *module_id, const char *msg);
    const void *(*require)(const char *module_id, const char *cap_id, bbf_module_inst **provider);
    const char *(*path)(int root_kind);        /* 1.5.0: returns NULL for BBF_ROOT_PACKAGES to signed engine modules */
    const char *(*locale)(void);
    int (*network_available)(void);
    /* ---- native contract 1.5.0 (CR-002 minor 1), size-gated ---- */
    void *module_ctx;                          /* host-owned, opaque, distinct per module load generation; first argument
                                                * of every services function; valid from create() until destroy() returns */
    const struct bbf_host_services_v1 *services;   /* NULL when this host offers none */
} bbf_host_api;
#define BBF_HOST_API_V1_SIZE   (offsetof(bbf_host_api, network_available) + sizeof(void (*)(void)))   /* x64: 56 */
#define BBF_HOST_API_V1_1_SIZE (offsetof(bbf_host_api, services) + sizeof(void *))                     /* x64: 72 */
```
Compatibility: the host gives **each module load generation its own copy** of `bbf_host_api` (the existing callbacks are
process-wide functions, so copies are behaviour-identical for old modules). This resolves "host callbacks carry no user
pointer" without changing any existing prototype. Old modules (Director F11 checks `size` ≥ through `path`) keep working.

## 6. `bbf_host_services_v1` — assets and runtimes

```c
/* bbf_interop.h, interop minor 1 */
typedef struct bbf_asset_lease   bbf_asset_lease;     /* opaque, host-owned */
typedef struct bbf_runtime_lease bbf_runtime_lease;   /* opaque, host-owned */
typedef struct bbf_asset_file    bbf_asset_file;      /* opaque, host-owned, belongs to one asset lease */

#define BBF_ASSET_PIN_EXACT     1u   /* version (and identity when given) must match exactly; never substituted */
#define BBF_ASSET_ACTIVE        2u   /* no pin: the package manager's ACTIVE verified version */

typedef struct bbf_asset_ref {
    uint32_t abi, size;              /* abi = 1 */
    const char *package_id;          /* required, ^[a-z0-9._-]{1,128}$ */
    const char *version;             /* exact package version with BBF_ASSET_PIN_EXACT; NULL with BBF_ASSET_ACTIVE */
    const char *manifest_sha256;     /* optional exact package identity (hex), NULL = not pinned at package level */
    const char *content_path;        /* optional: inventory-relative file whose hash is pinned (e.g. "pack.json") */
    const char *content_sha256;      /* required iff content_path: SHA-256 the signed inventory must list for it */
    uint32_t flags;                  /* exactly one of BBF_ASSET_PIN_EXACT | BBF_ASSET_ACTIVE */
} bbf_asset_ref;

typedef struct bbf_asset_info {      /* filled by asset_acquire; strings host-owned, valid until lease_release */
    uint32_t abi, size;
    const char *package_id, *version, *manifest_sha256, *kind;   /* kind = package manifest kind */
    int32_t pkg_class;               /* bbf_pkg_class: DATA, MODEL or ASSET only */
    uint32_t file_count;
} bbf_asset_info;

typedef struct bbf_asset_view {      /* a verified file's bytes, read-only, host-owned */
    uint32_t abi, size;
    const uint8_t *data;             /* mapped from the held, verified file; valid until asset_file_close */
    uint64_t bytes;
    char sha256[65];                 /* equal to the signed inventory entry */
} bbf_asset_view;

typedef struct bbf_runtime_info {
    uint32_t abi, size;
    const char *runtime_id, *version, *manifest_sha256, *interface_abi;   /* interface_abi NULL when none */
} bbf_runtime_info;

typedef struct bbf_host_services_v1 {
    uint32_t abi, size;              /* abi = 1 */
    /* host-owned memory returned by services (JSON) */
    void (*host_free)(void *module_ctx, void *p);

    /* ---- assets (ASSET_RESOLUTION.md). Thread: any, inside a call/job of the calling module (see §3 Threading). */
    int (*asset_acquire)(void *module_ctx, const bbf_asset_ref *ref, bbf_asset_lease **out, bbf_asset_info *info,
                         bbf_error *err);
    /* rel_path: inventory-relative, validated (bbf_path_component_safe); the file is opened deny-write/deny-delete,
     * hashed through the handle and compared with the signed inventory BEFORE any byte is returned. */
    int (*asset_file_open)(bbf_asset_lease *l, const char *rel_path, bbf_asset_file **out, bbf_asset_view *view,
                           bbf_error *err);
    /* streaming alternative for large files: reads the held, verified file (no reopen by path) */
    int (*asset_file_read)(bbf_asset_file *f, uint64_t offset, void *dst, size_t cap, size_t *got, bbf_error *err);
    void (*asset_file_close)(bbf_asset_file *f);
    /* inventory listing of a leased package: owned JSON {"files":[{"path","bytes","sha256"}]} (host_free) */
    int (*asset_inventory_json)(bbf_asset_lease *l, char **out_json, bbf_error *err);
    /* discovery: ACTIVE verified packages of the kinds this module's signed manifest "consumes" (owned JSON
     * {"packages":[{"package_id","version","manifest_sha256","kind","bytes"}]}, host_free); never lists INDETERMINATE,
     * broken, fenced or untrusted versions; kind_filter NULL = all consumed kinds */
    int (*asset_list)(void *module_ctx, const char *kind_filter, char **out_json, bbf_error *err);

    /* ---- runtimes (RUNTIME_TRUST.md). On-demand companions only; load-time runtimes are mapped by the host before
     * the module. Thread: any, inside a call/job of the calling module, never from DllMain/constructors. */
    int (*runtime_acquire)(void *module_ctx, const char *runtime_id, bbf_runtime_lease **out, bbf_runtime_info *info,
                           bbf_error *err);
    /* exported symbol of the runtime's declared interface library (or of a named listed library when the runtime has
     * no interface); NULL when absent. Valid until runtime_release. */
    void *(*runtime_symbol)(bbf_runtime_lease *l, const char *library_base_name, const char *symbol);

    /* releases an asset or runtime lease (exactly once, any thread); closes its files; may unmap a runtime */
    void (*asset_release)(bbf_asset_lease *l);
    void (*runtime_release)(bbf_runtime_lease *l);
} bbf_host_services_v1;
#define BBF_HOST_SERVICES_V1_SIZE (offsetof(bbf_host_services_v1, runtime_release) + sizeof(void (*)(void)))  /* x64: 96 (computed) */
```
x64 offsets (computed): `host_free` 8, `asset_acquire` 16, `asset_file_open` 24, `asset_file_read` 32,
`asset_file_close` 40, `asset_inventory_json` 48, `asset_list` 56, `runtime_acquire` 64, `runtime_symbol` 72,
`asset_release` 80, `runtime_release` 88 → size 96.

Status semantics: ASSET_RESOLUTION §5 and RUNTIME_TRUST §8. Every function writes `*out = NULL` on failure; `err` is
diagnostics only.

## 7. Trust gate and package-manager additions (host ↔ pm, not visible to engines)

```c
/* bbf_host.h — bbf_trust_gate, appended after verify_table (native contract 1.5.0), size-gated */
    /* lease every file of a runtime package for `consumer_id` (RUNTIME_TRUST §3 steps 1-5); *lease is pm-owned;
     * *manifest_json (owned, bbf_free) = the verified runtime manifest + per-file {path, canonical_load_path,
     * volume, file_id, sha256} */
    int (*lease_runtime)(void *user, const char *consumer_id, const char *runtime_id, void **lease,
                         char **manifest_json, bbf_error *err);
    /* lease an asset package (exact pin or active) for consumer_id; checks "consumes"; *info_json (owned) */
    int (*lease_asset)(void *user, const char *consumer_id, const char *package_id, const char *version,
                       const char *manifest_sha256, void **lease, char **info_json, bbf_error *err);
    /* open+verify one inventory file of a lease through a held handle (returns the held handle) */
    int (*lease_file)(void *user, void *lease, const char *rel_path, struct bbf_file **held, char sha256[65],
                      uint64_t *bytes, bbf_error *err);
    void (*lease_release)(void *user, void *lease);
#define BBF_TRUST_GATE_V1_5_SIZE (offsetof(bbf_trust_gate, lease_release) + sizeof(void (*)(void)))  /* x64: 88 (computed; v1.4 size 56) */
```
- `bbf_pkg.h` gains the functions these members adapt (`bbf_pkg_lease_runtime`, `bbf_pkg_lease_asset`,
  `bbf_pkg_lease_file`, `bbf_pkg_lease_release`) with identical parameters plus `bbf_pkgmgr *pm` first; all run under
  the N-12 owner; `bbf_pkg_trust_gate` wires them. A gate smaller than `BBF_TRUST_GATE_V1_5_SIZE` → the host offers
  **no** `services` (fail closed: engines that need assets/runtimes report `BBF_E_UNAVAILABLE`).
- Activation lease change (behavioural, stricter): `bbf_pkg_native_entry_ex`'s lease keeps **all** binary handles until
  the host releases the lease after `FreeLibrary` (new `bbf_pkg_lease_release` on the activation lease); `PKG_LEASE_FILES`
  becomes a manifest-bounded limit (≤ 64) instead of 16.
- Loaded query: the host's `is_loaded(user, id)` returns 1 for any id with a live module, runtime **or asset** lease
  (no prototype change; `bbf_pkg_set_loaded_query` is reused).
- pm refuses `bbf_pkg_native_entry`/`_ex` for kind `runtime` (`BBF_E_INCOMPATIBLE`) and module discovery skips it.

## 8. Signed-manifest and JSON deltas (schemas: PROPOSED, not edited)

### 8.1 `blueberry.engine_manifest.v1` (engine.v1.json `EngineManifest`)
| Member | Change | Compatibility |
|---|---|---|
| `provides[].table_min_size` | may be the capability's minor size (media@1: 64 or 72) | pm ≤1.4 refuses 72 → new Media package needs pm 1.5 (fail closed) |
| `provides[].features` | vocabulary additions: `media@1`: `reader_cancel`; `asr@1`: `pinned_model`; `subtitle@1`: `semantic_rules`, `semantic_model`, `preview_warnings`; `director@1`: `preview_warnings` | additive vocabulary (pm `APPROVED[]`, schema enums, header comments, CI equality check) |
| `consumes` (new, optional) | array of package kinds the module may lease as assets: e.g. `["asr-model"]`, `["subtitle-template","template-pack","font","semantic-model"]`, `["asset-pack","3d-asset"]` | old pm refuses the unknown key → package not installable on old pm (fail closed) |
| `optional_packages[]` | `purpose: "runtime"` entries are the only runtimes `runtime_acquire` grants; new optional member `version` (exact) | additive |
| `requires_runtimes` | **not added** — load-time runtimes are ordinary exact package dependencies | — |

### 8.2 `blueberry.runtime_manifest.v1` (new schema `schemas/native/runtime.v1.json`)
As specified in RUNTIME_TRUST §2.2 (members `schema, runtime_id, version, platform, libraries[{path, role}], interface,
system_imports, unload_policy, shadows_system, provenance`; no unknown keys; ≤ 64 libraries).

### 8.3 Operation inputs/outputs gated by features (engines refuse unknown keys, so the host sends a member only when the
engine's **signed** manifest declares the feature)

```json
// operations.v1.json $defs, new shared definition
"PackagePin": { "type": "object", "additionalProperties": false,
  "required": ["package_id", "version", "manifest_sha256"],
  "properties": { "package_id": {"type":"string","pattern":"^[a-z0-9._-]{1,128}$"},
                  "version": {"type":"string","maxLength":64},
                  "manifest_sha256": {"$ref":"../common.v1.json#/$defs/Sha256Hex"} } }

// AsrTranscribeInput, feature "pinned_model": optional member
"model_pin": { "$ref": "#/$defs/PackagePin" }
// rule: when present, model_pin.package_id == model_package_id; the engine resolves exactly this version through
// asset_acquire(BBF_ASSET_PIN_EXACT); Transcript provenance records {package_id, version, manifest_sha256}.

// SubtitleComposeInput, features "semantic_rules" / "semantic_model": optional member
"semantic": { "type": "object", "additionalProperties": false,
  "required": ["provider", "overrides"],
  "properties": {
    "provider": {"enum": ["off", "rules", "model", "auto"]},
    "model_pin": {"oneOf": [{"type":"null"}, {"$ref": "#/$defs/PackagePin"}]},
    "overrides": {"type":"array","maxItems":20000,"items":{"type":"object","additionalProperties":false,
       "required":["word_id","field","value","approved"],
       "properties":{"word_id":{"type":"string"},"field":{"enum":["emphasis","highlight","break_after"]},
                     "value":{"type":["number","boolean"]},"approved":{"type":"boolean"}}}} } }
// result: SubtitleDocument gains (feature-gated) "semantic_provenance": {provider_used, rules_version, model{package_id,
// version, manifest_sha256}|null, runtime{runtime_id, version, manifest_sha256}|null, fallback_reason|null,
// projection_sha256, scores_are_not_asr_confidence: true}; cue words keep emphasis/highlight (visual mapping is the
// composer's). Semantic stays private: no semantic@1, no public semantic result schema.

// PreviewOutput, feature "preview_warnings" (subtitle@1, director@1): optional member
"warnings": {"type":"array","maxItems":64,"items":{"type":"object","additionalProperties":false,
  "required":["code","ref"],"properties":{"code":{"enum":["unpinned_asset_missing","placeholder_drawn","font_fallback"]},
  "ref":{"type":"string","maxLength":256}}}}
```

## 9. Deferred declarations (exact, NOT proposed for 1.5.0 adoption)

`director_view@1` (Director IR-07) — recorded so the Studio work has a fixed target; adoption waits for the Director
Studio UI task and its own QA. Struct table, `{abi,size}`, main-thread-free session API:

```c
#define BBF_CAP_DIRECTOR_VIEW_V1 "director_view@1"
typedef struct bbf_director_session bbf_director_session;
typedef struct bbf_director_view_v1 {
    uint32_t abi, size;
    int  (*open)(bbf_module_inst *m, const char *scene_json, bbf_director_session **out, char *err, size_t errcap);
    int  (*render)(bbf_director_session *s, const char *view_json, int32_t w, int32_t h, int32_t pixel_format /* BGRA8_PREMUL */,
                   const bbf_progress *progress, bbf_video_frame *out);           /* producer-owned frame, release once */
    int  (*pick)(bbf_director_session *s, const char *view_json, int32_t x, int32_t y, char **out_json);
    int  (*edit)(bbf_director_session *s, const char *edit_json, char **out_json);  /* validated, session-local */
    int  (*commit)(bbf_director_session *s, const char *base_revision_ref_json, char **out_scene_json);  /* new revision, host persists */
    void (*close)(bbf_director_session *s);
    void (*free_mem)(void *p);
} bbf_director_view_v1;
```
Also deferred: Director IR-02 lights, IR-03 backend hint (GPU disabled), IR-04 location layer, IR-09 shot-list locale,
IR-10 proposal envelope; Subtitle IR-05 `style_override` key set, IR-06 font identity by PostScript name (see
INTERFACE_RECONCILIATION).

## 10. Compatibility reasoning (summary)

| Combination | Result |
|---|---|
| 1.4 host + any 1.5-built module | module sees `size` 56 host API → no services → asset/runtime-dependent features `BBF_E_UNAVAILABLE`; engine packages needing `consumes`/runtime manifests are not installable on a 1.4 pm (unknown key / entry rules) — fail closed |
| 1.5 host + existing frozen-v1 module (Media 1.0.2, ASR 1.0.1, Director M02, Subtitle I0x) | loads (tables unchanged, MIN sizes unchanged); `path(BBF_ROOT_PACKAGES)` returns NULL for signed engine modules → their store-layout lookups find nothing → pinned assets fail truthfully (ASR `BBF_E_UNAVAILABLE`, Director placeholders for pinned packs are **not** acceptable → Director must adopt services before activation; see IMPLEMENTATION_PLAN). No engine is active today, so no shipped behaviour changes |
| 1.5 host + Media 1.0.2 (size 64) | per-job cancel by flag only; `cancel` never called |
| 1.4 pm + new runtime package (`entry` = `runtime.manifest.json`) | host `LoadLibrary` of a JSON file fails → module FAILED, nothing executed |
| Existing `contracts/v1/fixtures/native/*` | unchanged and still valid (no member removed or retyped; new members optional and feature-gated); `manifest-media.json` (`table_min_size` 64) stays valid |
| Old v1-size or v1.4-size trust gates (tests, fakes) | still accepted with their rules; no services offered |

## 11. Status mapping (Amendment B, owner 2026-12-10) — operation-specific, frozen values unchanged

| Operation | Condition | Status |
|---|---|---|
| `asset_acquire` | explicitly requested package/version not installed, fenced or removed; no active version | `BBF_E_NOT_FOUND` |
| `asset_acquire` | `manifest_sha256` or content pin hash differs; signature definitively invalid | `BBF_E_VERIFY` |
| `asset_acquire` | INDETERMINATE (trust not ready) | `BBF_E_STATE` |
| `asset_acquire` | kind not in `consumes` / not in `optional_packages`; class NATIVE or PLACEHOLDER | `BBF_E_FORBIDDEN` |
| `asset_file_open` | path not in the signed inventory | `BBF_E_NOT_FOUND` |
| `asset_file_open` | size or SHA-256 through the held handle differs (version marked broken) | `BBF_E_VERIFY` |
| `runtime_acquire` | runtime package not installed / no active version | `BBF_E_UNAVAILABLE` |
| `runtime_acquire` | not a declared optional runtime of the caller | `BBF_E_FORBIDDEN` |
| `runtime_acquire`, load-time runtimes | exact bound version absent or different | `BBF_E_DEPENDENCY` |
| runtime lease | inventory / runtime manifest / signature mismatch; mapping audit finds an unexpected image | `BBF_E_VERIFY` |
| runtime lease | closure or shadowing violation | `BBF_E_UNSAFE` |
| runtime lease | same base name already mapped with another identity | `BBF_E_CONFLICT` |
| any service | host offers no services / module not READY / called outside a call of the module | `BBF_E_UNAVAILABLE` / `BBF_E_STATE` |
| `bbf_pkg_remove` / `rollback` / `install` / `import` | the id is leased (module, runtime or asset) | `BBF_E_BUSY` |
| any pm-backed service | N-12 owner busy (main thread never waits; job threads bounded) | `BBF_E_BUSY` |
| `bbf_host_engine_call` | no provider installed for the capability | `BBF_E_UNAVAILABLE` |
| `bbf_host_engine_call` | request invalid (schema/dispatch) | `BBF_E_ARG` (malformed JSON `BBF_E_FORMAT`); engine not called |
| `bbf_host_engine_call` | operation not in the signed manifest | `BBF_E_UNSUPPORTED`; engine not called |
| `bbf_host_engine_call` | result invalid or echo mismatch | `BBF_E_FORMAT`; module quarantined |
| `bbf_host_engine_call` | module quarantined / unloading | `BBF_E_STATE` |
| Subtitle `compose`/`render_preview`/exports (engine) | pinned template not installed | `BBF_E_NOT_FOUND` (accepted I02 behaviour; OD-13 not approved) |

## 12. Implementation record (PH03-CR002-I01) — what was compiled, executed and amended

The design's computed sizes (§2-§7) were replaced by **executed** values (`tests/interop/test_interop_abi.c`, run in
every CI configuration on Windows x64 MinGW UCRT64 and Linux x64; TEST_EVIDENCE.md carries the run ids):

| Item | Design (computed) | Executed x64 | Note |
|---|---|---|---|
| `BBF_MEDIA_V1_MIN_SIZE` / frozen prefix | 64 | 64, every v1 offset equal to the fixture header | `abi_fixture.c` compiles `contracts/v1/native/bbf_interop_v1.h` in its own TU |
| `BBF_MEDIA_V1_1_SIZE` (`cancel` at 64) | 72 | 72 | |
| `sizeof(bbf_host_api)` / `BBF_HOST_API_V1_SIZE` | 72 / 56 | 72 / 56 | `module_ctx` 56, `services` 64 |
| `BBF_HOST_SERVICES_V1_SIZE` | 96 | 96 | |
| `BBF_TRUST_GATE_V1_5_SIZE` | 88 | **112** | implementation amendment: three further members (below) |
| `sizeof(bbf_asset_view)` | — | 96 | char[65] padded |
| `sizeof(bbf_asset_ref / info / runtime_info / engine_call)` | — | 56 / 48 / 40 / 56 | |

Implementation amendments (documented here; all additive, none changes a frozen value):
1. **Trust gate v1.5 has seven members**, not four: `lease_runtime`, `lease_asset`, `lease_file`, **`lease_inventory`**,
   **`list_assets`**, **`binding_json`**, `lease_release`. The three additions keep `asset_inventory_json`, `asset_list`
   and strict dispatch inside the single trust authority (the package manager) instead of the host reading files.
2. `verify_native_entry_ex`'s binding tail gains `;runtimes=N` (number of load-time runtime dependencies). A v1.5 host
   leases load-time runtimes when N > 0 or when the tail does not say (fail closed). Modules without runtime dependencies
   take exactly the pre-1.5 load path (no extra owner round-trip; keeps independent N-12 suites with wrapper gates valid).
3. The verified binding (signed operations/features/consumes/optional_packages, `bbf_pkg_native_binding_json`, which
   now carries them) is fetched once per load generation at the first `bbf_host_engine_call`, not during load.
4. Public additions outside bbf_interop.h: `bbf_host_engine_call` / `bbf_host_is_quarantined` (bbf_host.h),
   `bbf_pkg_lease_*` (bbf_pkg.h), `bbf_dl_open_ex` / `bbf_dl_enum` / `bbf_dl_is_system_path` / `bbf_dl_system_has`
   (bbf_platform.h), `bbf_file_seek` (bbf_file.h). The stub configuration implements the package ones fail-closed
   (`BBF_E_NOT_IMPLEMENTED`).
5. `active_work()` does not count instance-owned leases (Amendment A); the host counts them (`inst_assets`,
   `inst_runtimes`) and its own dispatched calls (`calls`, account 1).
6. Schemas: `engine.v1.json` and `operations.v1.json` x-contract 1.0.0 → **1.1.0** (members marked `x-since: 1.1.0`);
   new `runtime.v1.json` (blueberry.runtime 1.0.0). `SubtitleDocument.semantic_provenance` (design §8.3) is **deferred**
   to the Subtitle adoption task (no engine emits it in I01). server-ci's contract pin
   (`docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256`) was re-pinned for exactly the I01 contract
   files under owner decision OD-1 (additions only; every earlier pin unchanged).
7. Defect fixed in passing: the strict JSON reader (`src/net/bbf_json.c`) leaked nesting depth on every empty `{}`/`[]`,
   so documents with many empty containers were refused as "nesting too deep" (found by the validator parity vectors).
8. **Operation-specific identity and echo validation (I01 continuation, `src/core/bbf_host_echo.c`).** After the
   envelope and operation schema checks, `bbf_host_engine_call` applies, per operation:
   - *before the engine is called* — `subtitle@1 compose`: `transcript_sha256` must equal SHA-256(JCS(`transcript`))
     (host-private RFC 8785 canonicaliser `src/core/bbf_jcs.c`, the same number/ordering rules as
     `contractlib.canonical` and the storage canonicaliser) → **`BBF_E_VERIFY`** on mismatch (Amendment B: digest
     mismatch); `asr@1 transcribe`: `model_pin.package_id` must equal `model_package_id` (schema description) →
     `BBF_E_ARG` (an inconsistent request, not a verification of installed content). The engine is not called.
   - *on a `BBF_OK` result* (any mismatch → `BBF_E_FORMAT`, module quarantined, Amendment A) — `asr@1 transcribe`:
     `transcript_id`, `content_id`, `source` copied from the request; with `model_pin`, `engine.package_id/
     package_version` equal the pin (transcript provenance = leased identity), else `engine.package_id` equals
     `model_package_id`. `subtitle@1 compose`: `document_id`, `content_id`, `transcript.transcript_id`,
     `transcript.sha256 == transcript_sha256`, and `style_ref` canonically equal to the request's (template pin:
     id, version, sha256, params). `director@1 export_shot_list`: `scene_id` and `revision` equal the request scene's
     (scene revision). `render@1 export`: `job_id` and `output.handle`. Every operation whose input carries an
     `OutputRef` (`render_preview`, `export_srt/ass/vtt`): the result's `output.handle` equals the request's.
   - Not host-checkable and therefore left to the engine adoption tasks (recorded, not claimed): Director pack pins
     inside the scene (`asset_packages[].sha256`, OD-9/ID-07) are resolved by the engine through asset leases, whose
     identity the host already verifies at lease time (ID-01..05); `SubtitleDocument.semantic_provenance` stays
     deferred (item 6).
   Reference model and parity: `tools/contracts/gen_jcs_vectors.py` writes `tests/interop/jcs_vectors.json`
   (120 JCS digests over every native fixture, every embedded transcript and number/ordering edge cases; 44 echo cases
   = 13 request/result fixture pairs + their mutations, verdicts from a Python implementation of the same rules).
   `test_interop_validate` must reproduce all of them; the Linux workflow regenerates the vectors (`--check`).
9. **Sanitizer job hygiene (no product change).** The CR-002 runtime fixtures (`bbtestrt_*`) are built
   uninstrumented in the ASan/UBSan job because an instrumented `.so` imports `libasan`, which the package manager
   correctly refuses as an undeclared system import (TMP-07); two base test files freed what they leaked
   (`tests/storage/test_storage_sync.c`, `tests/packages/test_pkg_native.c` — test-code allocations only, first exposed
   by this job); `qa_dll` DLL-13 (private-byte growth over 150 load/unload cycles) is classified SANITIZER-ENVIRONMENT
   in that job only when it is the sole failing check (+4.4 MB under ASan quarantine, every handle/thread/module count
   flat) and stays authoritative on Windows.
10. **Native contract 1.5.0 transition — prepared, not applied.** `contract_1_5_0_transition.patch` (this directory)
    is the single coordinated change: `BBF_CONTRACT_VERSION` "1.4.0" → "1.5.0" and `_MINOR` 4 → 5 with the 1.5.0
    history entry (`include/bbf/bbf_contract.h`), `native_abi_test.c` CT_ASSERT, `validate.py` contract check,
    `tests/contract/test_status.c`, `tests/acceptance/qa_cr003.c` AB-01. The smoke step and `qa.h` read the header and
    follow automatically. Verified locally with the patch applied: native ABI + `validate.py` 3942/0, `test_status`
    472/0, `qa_cr003` 16/0 (AB-01 PASS). It is **not applied** because (a) `qa_cr003.c` AB-01 and `validate.py` are
    authoritative E/F guards whose change needs independent review together with ABI-06 (item 11), and (b) PR #55
    (INT02) records ODR-INT02-01: the Phase 03 OD-10 interface candidate is also to be versioned "in coordination with
    the CR-002 1.5.0 foundation". **Combined-head obligation:** exactly one version step is assigned on
    `phase03/integration-candidate` — either both changes form 1.5.0 or one of them takes the following minor; this
    branch neither imports OD-10 nor claims a number that would conflict.
11. **ABI-06 QA expectation (`tests/acceptance/qa_abi.c`) — pending independent review, not self-approved.**
    Original criterion (E, PR #9 baseline, preserved here verbatim): `sizeof(bbf_host_api) == 56` with offsets
    core_api 8, log 16, require 24, path 32, locale 40, network_available 48 — "bbf_host_api layout equals PR #9 (56 B)".
    Implementer change on this branch (commit `c714f85`): `BBF_HOST_API_V1_SIZE == 56 && sizeof(bbf_host_api) == 72`,
    same offsets — "v1 prefix equals PR #9 (56 B); 1.5.0 size 72 B". Evidence for the reviewer: the v1 prefix offsets
    are executed on W and L by `test_interop_abi` (`host_api_v1=56 host_api=72`, frozen v1 header compiled in its own
    TU) and the 1.5.0 members are size-gated (ABI-05 / REC-06: a 56-byte table means no services). The change is
    needed for any 1.5.0 build to compile the suite; whether ABI-06 is re-baselined, split (v1 prefix + 1.5.0 size) or
    kept as a separate frozen-v1 check is E's decision.
12. **Trust gate v1.5 size (112 B vs design 88 B).** Executed on Windows x64 (MinGW UCRT64, phase03-build release,
    run 48425317742) and Linux x64 (gcc ASan job run 48425317599; zig/clang locally): `trust_gate_v1=32
    trust_gate_v1_4=56 trust_gate_v1_5=112`. Delta = 3 additional 8-byte function pointers (`lease_inventory`,
    `list_assets`, `binding_json`, item 1). The v1 and v1.4 prefixes are unchanged and a gate's `size` selects the
    members a host may read (`BBF_TABLE_HAS`, ABI-03); lifetime: every lease returned by a v1.5 member is owned by the
    package manager until `lease_release`, and is detached (not freed) by `bbf_pkg_close` so a late release never
    touches a closed manager.
13. **Authority model and handle lifetime (I01 final, CAN-06 / ID-10; no layout or status value changed).**
    - *Instance / load-generation authority* = `module_ctx`. Admitted by the host when the generation begins (before
      `create()`), withdrawn when `destroy()` has returned. Inside that window every service is legitimate from any
      thread the module runs (its own worker threads, calls, jobs) and outside any call (assets or runtimes an instance
      keeps for its lifetime). Leases taken with it are instance references (Amendment A account 3) — this is the
      *explicitly admitted instance authority* the owner's instruction distinguishes; it is **not** prohibited.
    - *Call-scoped authority* = what the host lends to ONE engine call: the call's `bbf_progress` record (report +
      cancel flag) and, for `asr@1 transcribe`, the `bbf_pcm_source_v1` (whose own contract already says "only during
      transcribe(), only on its thread"). The host now wraps both in a host call record: `report()` / `read()` after
      the call returned or from another thread are refused (`read()` → `BBF_E_STATE`, `report()` ignored) and logged as
      contract violations. Records are pooled per generation and freed only after the module's FreeLibrary, so a late
      access is never a use-after-free. This is the enforceable reading of ACCEPTANCE_MATRIX CAN-06 ("after the
      call/job returned or from an unrelated thread → `BBF_E_STATE`, logged"); for instance-scoped services the same
      row cannot mean "outside a call" without contradicting Amendment A and the owner's instruction — **E decides**
      whether this interpretation is accepted (not self-approved).
    - *Handles.* `module_ctx` and every asset lease / asset file / runtime lease the services return are opaque
      registry handles (`sequence << 16 | slot`, sequences never reused), not host addresses. A lookup never
      dereferences the value passed: forged or garbage values → `BBF_E_ARG`; a handle of an ended generation or a
      released lease → `BBF_E_STATE` (while remembered) or `BBF_E_ARG`; both logged. A lookup pins the object; release
      marks it dead and the last user frees it, so a racing late call (e.g. a module thread that outlived `destroy()`)
      cannot touch freed memory. This **closes** the limitation recorded in the earlier handoff ("a lease released after
      destroy() passes a pointer the host already freed"). `module_ctx` is now generation-unique (previously the stable
      address of the module slot was reused by the next generation, so a stale context was accepted).
    - *Unchanged limitation (Amendment C, ID-10):* code that holds a genuine live handle of another module (or runs
      inside the process at all) is not distinguishable; no isolation from malicious native code is claimed.
14. **ABI-06 at table verification (D-PACKAGES, `bbf_pkg__check_cap_table`).** A capability table whose `size` reaches
    the interop-minor member (media@1 `cancel` at offset 64, i.e. size ≥ 72) while the signed manifest declares only
    the base `table_min_size` (64) is refused `BBF_E_INCOMPATIBLE` at load. Before this change only `size < min` was
    refused, so the matrix row ABI-06 ("a DLL with size 72 but manifest 64 is refused at verify_table") did not hold.
    Host side: `bbf_host__media_reader_cancel` (internal, `bbf_host_internal.h`) calls `media@1.cancel(reader)` only for
    the provider's verified table with size ≥ 72, signed `table_min_size` 72 **and** feature `reader_cancel`; otherwise
    `BBF_E_UNSUPPORTED` (the job is cancelled by its flag only). The Media→ASR adapter that will call it is not on this
    branch (adapter/Media adoption); the primitive and its isolation are tested with a test-only media engine (CAN-02).
15. **Package-manager close (N-12 lifetime review of `3b77cfb`).** The unbounded wait of `3b77cfb` stays. Added:
    (a) a close from the thread that currently owns the manager (from inside a pm call or callback on that thread:
    progress, loaded-query) is refused and logged — it would otherwise free the manager under the owner's own frames
    (the re-entrant `enter_mode` made it succeed); (b) a second concurrent close of the same handle returns without
    touching it (previously both could pass the liveness check and free twice); (c) a main-thread close that waits
    > 5 s logs that it waits for the current owner (still unbounded; owners are bounded package operations and the
    composition root cancels and joins jobs before closing, N-7). Main-thread services still never wait; job-thread
    service waits stay ≤ 2 s (CAN-04/05 unchanged).
16. **VAL-06 gate precision.** `subtitle@1 compose input.semantic` with provider `model`/`auto` or a non-null
    `model_pin` needs the signed feature `semantic_model`; `semantic_rules` alone admits only provider `rules`/`off`
    without a model pin (SemanticOptions description in `operations.v1.json`). Previously either feature admitted any
    provider. Exhaustive gate table (16 feature subsets × 13 member cases + no-binding) and asr@1/subtitle@1 test
    engines end to end: TEST_EVIDENCE §0.6.
17. **Approved architectural decisions (owner, issue #71 D-CR002-QA01-01…07; independent QA PR #75 at
    `27d2693a41ab2c9339327758d1e9369439ae672b`).** No longer awaiting owner approval: trust gate v1.5 = **112 B** x64
    with seven appended members (offsets 56/64/72/80/88/96/104; design figure 88 superseded), v1 32 B and v1.4 56 B
    prefixes preserved, all-or-none services admission (-01); historical QA-ABI-06 prefix criterion preserved, ABI-06b
    added only with the coordinated native 1.5.0 transition, MX-ABI-06 media cancellation distinct (-02; the transition
    is still **not applied** on this branch: OD-10 / combined head); deterministic owner-close probe and separate N12-C
    safety/liveness thresholds, matched baseline for any environmental classification, N-12/N-13 re-acceptance on the
    combined head (-03); CAN-06a/06b and ID-10a/10b with mandatory generation-context hardening (-04 — satisfied by the
    handle registry of §12.13: a stale-generation `module_ctx` is refused `BBF_E_STATE`, fabricated/foreign-host
    `BBF_E_ARG`, never dereferenced); quarantine policy (-05, item 18); G-4 diagnostic classification (-06, item 19);
    evidence wording (-07, TEST_EVIDENCE §G.0). These decisions are recorded, not re-decided by the author.
18. **Quarantine authority (D-CR002-QA01-05, R1).** Engine calls were already refused for a quarantined module. The
    services now refuse every **new** authority with `BBF_E_STATE` while the module is quarantined: `asset_acquire`,
    `runtime_acquire`, `asset_list`, `asset_inventory_json` and `asset_file_open` (a further file of a held lease is a new
    resource). Still allowed, so admitted work can drain and cleanup is never blocked: `asset_file_read` on an open file,
    `runtime_symbol` on a held runtime lease, `asset_file_close`, `asset_release`, `runtime_release`, `host_free`. No
    code is unmapped early: a released runtime set still goes to the main-thread reaper, and the module itself only
    through the quarantine idle path (no calls, no jobs, no active work, no dependents). Race safety: the flag is set
    and read under `h->mu`; an acquisition re-checks it under `h->mu` (or, for a file, immediately before linking) when
    it publishes, so an acquisition racing the quarantine is either published first (then it is an already-held
    resource) or undone (handle retired, pm lease released, mapped set queued for the reaper). Quarantine ends with the
    generation; the next generation has full instance authority. No new cleanup authority was opened; refusals are
    counted (`bbf_host__diag_quarantine_refusals`) and are not contract violations (the module may not know yet).
    Regression `t_quarantine` (TEST_EVIDENCE §G.2).
19. **G-4 DLL-13 sanitizer classification (D-CR002-QA01-06, R2).** Replaces the identity-only rule of item 9. The
    ASan+UBSan job runs `tools/ci/dll13_classify.py` on its CTest log: classification only when `qa_dll` is the only
    failed/crashed/timed-out test, `dll/DLL-13` its only failing check, no AddressSanitizer/LeakSanitizer/UBSan report
    appears anywhere, the DLL-13 `retention:` line shows threads and mapped modules unchanged and handles not grown,
    and private growth is in (0, 8 MiB]. The 8 MiB figure is a **diagnostic cap, not an acceptance threshold**; DLL-13
    keeps its original criterion (< 1 MiB, flat counts) in `tests/acceptance/qa_dll.c` (unchanged). A classified run
    is reported "DLL-13 RESULT: FAIL (classified SANITIZER-DIAGNOSTIC, inconclusive) - NOT A PASS" (workflow warning
    annotation, `evidence/dll13.txt`); anything else fails the job. Strict non-sanitized controls: new job
    `linux-native` (gcc Debug, same tree, every test strict, DLL-13 `[PASS]` required) and `phase03-build` on Windows
    (DLL-13 `[PASS]` now asserted explicitly). The classifier has a finite 13-case self-test
    (`tools/ci/test_dll13_classify.py`) run in the job before it is used.
20. **Artifact separation.** `phase03-build` now uploads the runnable engineering ZIP as its own artifact
    (`blueberry-ph03-win64-<sha12>`, ZIP only) and the verification evidence as a separate artifact
    (`blueberry-ph03-evidence-<config>-<attempt>`); previously the release artifact carried both. SHA-256 of the ZIP
    and of `blueberry.exe` are in the evidence artifact (`SHA256SUMS.txt`) and the job summary.
