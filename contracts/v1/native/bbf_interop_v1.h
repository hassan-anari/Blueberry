/* Blueberry optional-engine interoperability — PROPOSED capability tables for Phase 05/06 (blueberry.engine 1.0.0).
 *
 * Status: contract fixture only, not in include/bbf and not implemented. Engines are native modules under the accepted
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
#ifndef BBF_INTEROP_V1_H
#define BBF_INTEROP_V1_H
#include "bbf/bbf_module.h"
BBF_EXTERN_C_BEGIN

#define BBF_INTEROP_ABI 1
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

/* operation names per capability (EngineRequest.operation); equal to schemas/native/operations.v1.json x-operations */
#define BBF_ASR_OPS      { "transcribe", "list_models" }
#define BBF_SUBTITLE_OPS { "compose", "render_preview", "import_srt", "export_srt", "export_ass", "export_vtt" }
#define BBF_RENDER_OPS   { "export" }
#define BBF_DIRECTOR_OPS { "validate_scene", "render_preview", "export_shot_list" }

BBF_EXTERN_C_END
#endif
