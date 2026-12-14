/* Blueberry optional-engine interoperability — public header (native contract 1.5.0, PH03-CR-002 / CR002-I01).
 *
 * Provenance: contracts/v1/native/bbf_interop_v1.h (F-owned frozen fixture, blueberry.engine 1.0.0) copied unchanged
 * except: (a) bbf_media_v1 gains the size-gated minor-1 member `cancel` (BBF_MEDIA_V1_MIN_SIZE unchanged, frozen v1
 * prefix byte-identical, asserted by tests/interop/test_interop_abi.c against the fixture header), (b) the section
 * "interop minor 1" at the end. Owner: A-CORE. Design: docs/development/phase03/contracts/cr002-design/.
 *
 * Original status line of the fixture: contract fixture only, not in include/bbf and not implemented. Engines are native modules under the accepted
 * module ABI 1 (include/bbf/bbf_module.h): one exported bbf_module_entry, capability tables "<name>@<major>" returned by
 * query(), {abi,size} headers, append-only growth, memory released by the providing module's free_mem. Nothing here
 * changes bbf_module.h, the package manager, trust policy or the capability registry (bbf_caps.h).
 * Capability ids: media@1 (probe/decode/resample, struct table bbf_media_v1), asr@1 (bbf_asr_v1: bbf_engine_v1 layout plus
 * transcribe() over host-supplied PCM), subtitle@1, render@1, director@1 (bbf_engine_v1). Every JSON request/result is
 * validated against schemas/native/engine.v1.json, which dispatches (capability, operation) to operations.v1.json.
 * Phase placement: Director/3D Phase 05; Media/ASR/Subtitle/Render Phase 06 (isolated development earlier against these
 * declarations and fixtures/native; nothing is enabled before N-12 and the interop CR).
 *
 * Common rules (SPEC.md §9):
 *   Time        Media positions in JSON: int64 microseconds. Frame-exact times: bbf_time {pts, timebase}; never floats.
 *   Ownership   A producer owns every buffer it returns. A consumer reads it until it calls release() exactly once,
 *               from any thread. Buffers are read-only for consumers. A module never frees host memory and vice versa.
 *   Paths       Local paths are passed only as separate, host-validated arguments (bbf_path_check_local; no UNC/device/
 *               mapped drives); JSON carries opaque handles (asset ids / OutputRef.handle), never paths.
 *   Threads     create/destroy/query on the host main thread (bbf_module.h). Table functions are "any" unless stated; a
 *               long call runs on a host job and honours bbf_progress.cancel within 250 ms, returning BBF_CANCELLED and
 *               leaving no output under the final name. Engines never call UI code or bbf_net; engines needing data
 *               download it only as packages through the host (explicit user action, D02).
 *   Failure     Return bbf_status; err text is UTF-8 diagnostics, never localised UI text. A feature an engine lacks is
 *               BBF_E_UNSUPPORTED and is never emulated (e.g. word timing, confidence).
 *   Lifecycle   active_work() counts open readers, retained buffers and running calls; the host unloads only at zero.
 *   N-12        Before any native engine package is enabled, every package-manager call from the host trust gate is
 *               routed through the single pm owner/serialiser; the bbf_ui process singleton is documented.
 */
#ifndef BBF_INTEROP_H
#define BBF_INTEROP_H
#include "bbf_module.h"
BBF_EXTERN_C_BEGIN

#define BBF_INTEROP_ABI 1
#define BBF_INTEROP_MINOR 1      /* native contract 1.5.0: everything below "interop minor 1" */
#define BBF_CAP_MEDIA_V1    "media@1"
#define BBF_CAP_ASR_V1      "asr@1"
#define BBF_CAP_SUBTITLE_V1 "subtitle@1"
#define BBF_CAP_RENDER_V1   "render@1"
#define BBF_CAP_DIRECTOR_V1 "director@1"

typedef struct bbf_rational { int32_t num, den; } bbf_rational;      /* den > 0 */
typedef struct bbf_time { int64_t pts; bbf_rational timebase; } bbf_time;

/* enum values are ABI; names equal schemas/native/media.v1.json enums (CI-checked) */
typedef enum bbf_sample_format {
    BBF_SAMPLE_S16 = 1, BBF_SAMPLE_S32 = 2, BBF_SAMPLE_F32 = 3, BBF_SAMPLE_S16P = 4, BBF_SAMPLE_S32P = 5, BBF_SAMPLE_F32P = 6
} bbf_sample_format;
#define BBF_SAMPLE_FORMAT_NAMES { "", "s16", "s32", "f32", "s16p", "s32p", "f32p" }
#define BBF_SAMPLE_FORMAT_COUNT 7

typedef enum bbf_pixel_format {
    BBF_PIX_BGRA8_PREMUL = 1, BBF_PIX_RGBA8_PREMUL = 2, BBF_PIX_RGBA8 = 3, BBF_PIX_NV12 = 4, BBF_PIX_I420 = 5, BBF_PIX_P010 = 6
} bbf_pixel_format;
#define BBF_PIXEL_FORMAT_NAMES { "", "bgra8_premul", "rgba8_premul", "rgba8", "nv12", "i420", "p010" }
#define BBF_PIXEL_FORMAT_COUNT 7

typedef struct bbf_audio_format {
    uint32_t abi, size;
    int32_t sample_rate;          /* asr@1 input: 16000 */
    int32_t channels;             /* asr@1 input: 1 */
    int32_t sample_format;        /* bbf_sample_format; asr@1 input: BBF_SAMPLE_F32 */
} bbf_audio_format;

typedef struct bbf_audio_buffer {
    uint32_t abi, size;
    bbf_audio_format format;
    uint32_t frames;              /* samples per channel */
    const void *planes[16];       /* interleaved formats use planes[0] only */
    bbf_time time;                /* presentation time of the first sample */
    void (*release)(struct bbf_audio_buffer *self);   /* exactly once, any thread */
    void *producer;               /* opaque, for release */
} bbf_audio_buffer;

typedef struct bbf_video_frame {
    uint32_t abi, size;
    int32_t width, height;
    int32_t pixel_format;         /* bbf_pixel_format */
    const uint8_t *planes[4];
    int32_t strides[4];           /* bytes; may be larger than the row */
    bbf_time time, duration;      /* duration.pts 0 when unknown (VFR) */
    int32_t rotation;             /* 0/90/180/270, already applied when the reader was opened with apply_rotation */
    void (*retain)(struct bbf_video_frame *self);     /* keep beyond the call that delivered it */
    void (*release)(struct bbf_video_frame *self);    /* once per delivery + once per retain, any thread */
    void *producer;
} bbf_video_frame;

typedef struct bbf_media_reader bbf_media_reader;   /* opaque, owned by the media module; thread: owner */

typedef struct bbf_media_v1 {
    uint32_t abi, size;           /* abi = BBF_INTEROP_ABI */
    /* blueberry.media_info.v1 JSON (owned, free_mem) */
    int (*probe)(bbf_module_inst *m, const char *local_path, char **out_json, char *err, size_t errcap);
    int (*open)(bbf_module_inst *m, const char *local_path, int32_t apply_rotation, bbf_media_reader **out, char *err, size_t errcap);
    int (*seek)(bbf_media_reader *r, bbf_time t);                     /* to the nearest preceding key frame, then decode */
    /* audio converted to *want; BBF_E_NOT_FOUND at end of stream */
    int (*read_audio)(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out);
    int (*read_video)(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out);
    void (*close)(bbf_media_reader *r);                               /* outstanding buffers stay valid until released */
    void (*free_mem)(void *p);
    /* ---- interop minor 1 (native contract 1.5.0), size-gated: present only when size >= BBF_MEDIA_V1_1_SIZE AND the
     * signed engine manifest declares table_min_size BBF_MEDIA_V1_1_SIZE with feature "reader_cancel".
     * Thread: any (also concurrently with a call on the reader's owner thread). Makes the reader's current call (within
     * one packet/decoder step, <= 250 ms) and every later call return BBF_CANCELLED until close(). Idempotent. Affects no
     * other reader and no probe(). Never frees the reader (close() is still required on its owner thread); delivered
     * buffers stay valid. BBF_OK, or BBF_E_ARG for NULL. Must not be called after close() returned. */
    int (*cancel)(bbf_media_reader *r);
} bbf_media_v1;

/* asr@1, subtitle@1, render@1, director@1 */
typedef struct bbf_engine_v1 {
    uint32_t abi, size;           /* abi = BBF_INTEROP_ABI */
    /* blueberry.engine_manifest.v1 (owned, free_mem); must match bbf_module_desc id/version/provides */
    int (*describe)(bbf_module_inst *m, char **out_json);
    /* request: blueberry.engine_request.v1; result: blueberry.engine_result.v1 (owned). local_paths[i] are the host-
     * validated files the request's handles refer to, in the order the operation's schema defines. */
    int (*run)(bbf_module_inst *m, const char *request_json, const char *const *local_paths, int32_t local_path_count,
               const bbf_progress *progress, char **out_result_json, char *err, size_t errcap);
    void (*free_mem)(void *p);
} bbf_engine_v1;

/* asr@1 PCM transport (architecture decision, Phase 02.5): the HOST decodes the source with media@1
 * (read_audio with want = {16000 Hz, 1 channel, BBF_SAMPLE_F32}) and lends the samples to the ASR engine through a bounded
 * pull source. The ASR engine never opens media files and never embeds a demuxer/decoder (no FFmpeg inside ASR); the
 * recording is never required to be resident in memory.
 *   Ownership  bbf_pcm_source_v1 and ctx are host-owned and valid only during transcribe(). dst is engine-owned; read()
 *              copies into it, so no sample memory crosses the boundary by pointer and nothing is released.
 *   Bounds     max_frames <= BBF_ASR_PCM_MAX_PULL_FRAMES (30 s); the host decodes at most one pull ahead.
 *   Threading  read() is called only on the thread running transcribe(), never after transcribe() returns; it may block
 *              while the host decodes.
 *   Cancel     the engine checks progress->cancel between pulls and at least every 250 ms; read() returns BBF_CANCELLED
 *              once the host cancelled, and the engine then returns BBF_CANCELLED with no result.
 *   End/error  BBF_OK with *got == 0 is end of stream; any other status stops the engine, which returns that status. */
#define BBF_ASR_PCM_SAMPLE_RATE      16000
#define BBF_ASR_PCM_CHANNELS         1
#define BBF_ASR_PCM_MAX_PULL_FRAMES  480000u
typedef struct bbf_pcm_source_v1 {
    uint32_t abi, size;           /* abi = BBF_INTEROP_ABI */
    int64_t total_frames;         /* -1 when unknown (streamed) */
    int64_t start_us;             /* media time of the first sample */
    int (*read)(void *ctx, float *dst, uint32_t max_frames, uint32_t *got);
    void *ctx;
} bbf_pcm_source_v1;

/* asr@1: bbf_engine_v1's layout (describe; run for list_models; free_mem) followed by transcribe(). Field order of the
 * common prefix is identical to bbf_engine_v1 (compile-time asserted). */
typedef struct bbf_asr_v1 {
    uint32_t abi, size;
    int (*describe)(bbf_module_inst *m, char **out_json);
    int (*run)(bbf_module_inst *m, const char *request_json, const char *const *local_paths, int32_t local_path_count,
               const bbf_progress *progress, char **out_result_json, char *err, size_t errcap);
    void (*free_mem)(void *p);
    /* request: engine_request.v1 with capability asr@1, operation transcribe; result: engine_result.v1 whose output is
     * the canonical blueberry.transcript.v1 (owned, free_mem) */
    int (*transcribe)(bbf_module_inst *m, const char *request_json, const bbf_pcm_source_v1 *pcm,
                      const bbf_progress *progress, char **out_result_json, char *err, size_t errcap);
} bbf_asr_v1;

/* minimum sizes the host accepts (bbf_cap_table_check); engine manifests declare exactly these (validate.py) */
#define BBF_MEDIA_V1_MIN_SIZE  (offsetof(bbf_media_v1, free_mem) + sizeof(void (*)(void)))
#define BBF_ENGINE_V1_MIN_SIZE (offsetof(bbf_engine_v1, free_mem) + sizeof(void (*)(void)))
#define BBF_ASR_V1_MIN_SIZE    (offsetof(bbf_asr_v1, transcribe) + sizeof(void (*)(void)))
/* the v1.0 minimum stops at free_mem (the frozen fixture's layout); minor 1 adds cancel (x64: 64 -> 72) */
#define BBF_MEDIA_V1_1_SIZE    (offsetof(bbf_media_v1, cancel) + sizeof(void (*)(void)))

/* operation names per capability (EngineRequest.operation); equal to schemas/native/operations.v1.json x-operations */
#define BBF_ASR_OPS      { "transcribe", "list_models" }
#define BBF_SUBTITLE_OPS { "compose", "render_preview", "import_srt", "export_srt", "export_ass", "export_vtt" }
#define BBF_RENDER_OPS   { "export" }
#define BBF_DIRECTOR_OPS { "validate_scene", "render_preview", "export_shot_list" }

/* ================================================================================================ interop minor 1
 * Native contract 1.5.0 (PH03-CR-002 I01). Additive only: module ABI 1, core API 1, BBF_INTEROP_ABI 1 and every
 * *_MIN_SIZE above are unchanged. Normative text: cr002-design/CONTRACT_DELTA.md (§2-§8, §11). */

/* A reader may touch member m of table t only when t->size covers it (and t is non-NULL). */
#define BBF_TABLE_HAS(t, T, m) ((t) != NULL && (size_t)(t)->size >= offsetof(T, m) + sizeof(((T *)0)->m))

/* feature vocabulary added in 1.5.0 (engine manifest provides[].features); the host sends a feature-gated request member
 * only when the SIGNED manifest declares the feature */
#define BBF_FEATURE_MEDIA_READER_CANCEL   "reader_cancel"
#define BBF_FEATURE_ASR_PINNED_MODEL      "pinned_model"
#define BBF_FEATURE_SUBTITLE_SEMANTIC_RULES "semantic_rules"
#define BBF_FEATURE_SUBTITLE_SEMANTIC_MODEL "semantic_model"
#define BBF_FEATURE_PREVIEW_WARNINGS      "preview_warnings"

/* ------------------------------------------------------------------ host services (bbf_host_api.services)
 * Ownership: every object below is host-owned; a module never frees it except through the matching service function.
 * Threading: callable from any thread INSIDE a host call or host job of the calling module (never from DllMain or a
 * constructor). asset_acquire / runtime_acquire wait for the package-manager owner for at most min(remaining deadline,
 * 2 s) on a job thread and never on the main thread (BBF_E_BUSY). Releases may come from any thread; they never unmap
 * code (final unmapping is the host's main-thread reaper, Amendment A).
 * Lifecycle: instance-owned references (leases obtained here) are NOT counted by active_work(); the instance releases
 * them, at the latest inside destroy(); the host force-releases leftovers after destroy() and logs a contract violation.
 * Trust scope (Amendment C): these services establish identity, verified bytes and lifecycle ownership; they are not a
 * sandbox. Statuses: CONTRACT_DELTA §11 (NOT_FOUND = explicitly requested asset/version not installed; UNAVAILABLE =
 * capability/runtime unavailable; VERIFY = identity/digest mismatch; BUSY = in use). */
typedef struct bbf_asset_lease   bbf_asset_lease;
typedef struct bbf_runtime_lease bbf_runtime_lease;
typedef struct bbf_asset_file    bbf_asset_file;

#define BBF_ASSET_PIN_EXACT 1u      /* `version` (and identity/content pin when given) must match; never substituted */
#define BBF_ASSET_ACTIVE    2u      /* no pin: the package manager's ACTIVE verified version */

typedef struct bbf_asset_ref {
    uint32_t abi, size;             /* abi = 1 */
    const char *package_id;         /* ^[a-z0-9._-]{1,128}$ */
    const char *version;            /* exact version with BBF_ASSET_PIN_EXACT; NULL with BBF_ASSET_ACTIVE */
    const char *manifest_sha256;    /* optional package identity (64 lowercase hex), NULL = not pinned */
    const char *content_path;       /* optional inventory-relative file whose hash is pinned ("pack.json") */
    const char *content_sha256;     /* required iff content_path */
    uint32_t flags;                 /* exactly one of BBF_ASSET_PIN_EXACT | BBF_ASSET_ACTIVE */
} bbf_asset_ref;

typedef struct bbf_asset_info {     /* strings host-owned, valid until asset_release */
    uint32_t abi, size;             /* abi = 1; filled up to the caller's size */
    const char *package_id, *version, *manifest_sha256, *kind;
    int32_t pkg_class;              /* bbf_pkg_class: BBF_PKG_DATA, BBF_PKG_MODEL or BBF_PKG_ASSET */
    uint32_t file_count;
} bbf_asset_info;

typedef struct bbf_asset_view {     /* verified bytes of one inventory file, read-only, host-owned */
    uint32_t abi, size;             /* abi = 1 */
    const uint8_t *data;            /* NULL when the file is larger than BBF_ASSET_VIEW_MAX: use asset_file_read */
    uint64_t bytes;
    char sha256[65];                /* equal to the signed inventory entry */
} bbf_asset_view;
#define BBF_ASSET_VIEW_MAX ((uint64_t)256 * 1024 * 1024)

typedef struct bbf_runtime_info {
    uint32_t abi, size;             /* abi = 1 */
    const char *runtime_id, *version, *manifest_sha256, *interface_abi;   /* interface_abi NULL when none */
} bbf_runtime_info;

typedef struct bbf_host_services_v1 {
    uint32_t abi, size;             /* abi = 1 */
    void (*host_free)(void *module_ctx, void *p);
    int (*asset_acquire)(void *module_ctx, const bbf_asset_ref *ref, bbf_asset_lease **out, bbf_asset_info *info, bbf_error *err);
    int (*asset_file_open)(bbf_asset_lease *l, const char *rel_path, bbf_asset_file **out, bbf_asset_view *view, bbf_error *err);
    int (*asset_file_read)(bbf_asset_file *f, uint64_t offset, void *dst, size_t cap, size_t *got, bbf_error *err);
    void (*asset_file_close)(bbf_asset_file *f);
    int (*asset_inventory_json)(bbf_asset_lease *l, char **out_json, bbf_error *err);
    int (*asset_list)(void *module_ctx, const char *kind_filter, char **out_json, bbf_error *err);
    int (*runtime_acquire)(void *module_ctx, const char *runtime_id, bbf_runtime_lease **out, bbf_runtime_info *info, bbf_error *err);
    void *(*runtime_symbol)(bbf_runtime_lease *l, const char *library_base_name, const char *symbol);
    void (*asset_release)(bbf_asset_lease *l);
    void (*runtime_release)(bbf_runtime_lease *l);
} bbf_host_services_v1;
#define BBF_HOST_SERVICES_V1_SIZE (offsetof(bbf_host_services_v1, runtime_release) + sizeof(void (*)(void)))

/* ------------------------------------------------------------------ runtime manifest (blueberry.runtime_manifest.v1)
 * Payload file of a kind "runtime" package; the package manifest's `entry` names it (schema 1 kept, OD-3). */
#define BBF_RUNTIME_MANIFEST_FILE   "runtime.manifest.json"
#define BBF_RUNTIME_MANIFEST_SCHEMA "blueberry.runtime_manifest.v1"
#define BBF_RUNTIME_MAX_LIBRARIES   64

/* ================================================================================================ native 1.6.0: director_view@1
 * ADMISSION CANDIDATE (BB-PRODUCT-ADMISSION02; source engines/director/studio/candidate/director_view_v1/ on PR #86, the
 * CONTRACT_DELTA §9 IR-07 declarations, plus ADMISSION_AMENDMENT_A1.md). Admitted only when the native-contract owner
 * records 1.6.0 on Issue #79. Additive: module ABI 1, core API 1, BBF_INTEROP_ABI 1 and every earlier size are unchanged.
 * Frozen contract fixture: contracts/v1/native/bbf_director_view_v1.h (byte-identical block, test_interop_abi DV checks).
 *
 * Semantics (normative, docs/development/phase03/contracts/native-1.6.0/CONTRACT_DELTA_1_6_0.md §4):
 *   - struct table, table_abi 1; no operations, no EngineRequest; provided only together with director@1 by one module;
 *   - base: table_min_size = BBF_DIRECTOR_VIEW_V1_MIN_SIZE (8 + 7 pointers, x64 64), no feature;
 *   - interop minor A1 (ABI-06, the media@1 64/72 + reader_cancel shape): table_min_size = BBF_DIRECTOR_VIEW_V1_INFO_SIZE
 *     (x64 72) IFF features contains "frame_info"; a table whose size reaches frame_info while the SIGNED manifest
 *     declares the base size is refused (BBF_E_INCOMPATIBLE, CONTRACT_DELTA §12.14) - no exemption for an issued package;
 *   - open() leases the scene's pinned asset packs through the host's verified asset services: pinned version missing
 *     -> BBF_E_NOT_FOUND, identity mismatch / tampered bytes -> BBF_E_VERIFY, host without services -> BBF_E_UNAVAILABLE,
 *     invalid scene -> BBF_E_FORMAT; it runs on a host job (never the UI thread);
 *   - one session is used by one thread at a time; an open session and every undelivered frame count as the module's
 *     active work (unload / remove of a leased pack -> BBF_E_BUSY); destroy() closes sessions left open;
 *   - render(): BBF_PIX_BGRA8_PREMUL only (else BBF_E_UNSUPPORTED); 16..8192 px; the frame is producer-owned and is
 *     released exactly once by the consumer (retain is a no-op: single delivery);
 *   - pick(x, y) refers to the LAST ORBIT frame this session rendered, in that frame's pixel coordinates;
 *   - edit() is validated and session-local; commit({"scene_id","revision"}) is an exact-base check (stale ->
 *     BBF_E_CONFLICT) and returns the new canonical scene (revision + 1, parent = base, provenance "user"); the HOST
 *     persists it through the canonical document mutation path. set_light is session-only (DS-08 open);
 *   - frame_info (A1 only; a reader checks BBF_TABLE_HAS / the signed feature first): JSON (free_mem) about the LAST
 *     successful render() of the session {"backend":"cpu"|"gpu","requested":"cpu"|"gpu","status":<bbf status of the GPU
 *     path, 0 when used or not asked>,"reason":"<engineering text>","budget_ms":<int>}; before the first successful
 *     render() of the session BBF_E_STATE with *out_json NULL (QA02-F2). */
#ifndef BBF_CAP_DIRECTOR_VIEW_V1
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
    int  (*frame_info)(bbf_director_session *s, char **out_json);   /* interop minor A1: only when size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE */
} bbf_director_view_v1;
#endif
#define BBF_DIRECTOR_VIEW_V1_MIN_SIZE  ((uint32_t)(8u + 7u * sizeof(void (*)(void))))   /* base: x64 64 */
#define BBF_DIRECTOR_VIEW_V1_INFO_SIZE ((uint32_t)(8u + 8u * sizeof(void (*)(void))))   /* minor A1: x64 72 */
#define BBF_DIRECTOR_VIEW_V1_FEATURE_FRAME_INFO "frame_info"

BBF_EXTERN_C_END
#endif
