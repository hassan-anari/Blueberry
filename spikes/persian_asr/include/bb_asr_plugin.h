/* Blueberry Phase 01R-A - ASR engine plugin ABI, version 1.
 *
 * An engine is a shared library (bb_engine_<id>.dll / .so) that exports the functions below with C linkage.
 * The host (bb_asr_core.c) loads it lazily with LoadLibrary/dlopen only when a model of that engine is used,
 * and unloads it when no model of it is loaded. Engines never see UI, packages or subtitle structures:
 * they receive 16 kHz mono float PCM and report segments as small JSON documents.
 *
 * Segment JSON (one per on_segment call, UTF-8):
 *   {"start":s,"end":s,"text":"...","words":[{"w":"...","s":s,"e":s,"c":conf?}, ...]}
 *   - times in seconds from the start of the PCM given to bbp_transcribe / the stream
 *   - "c" present ONLY when the engine genuinely computes a per-word confidence
 *   - "words" omitted (not empty) when the engine has no word timing
 * Engine info JSON (bbp_engine_info):
 *   {"engine":"tinyasr","engine_version":"...","runtime":"rust|c|c++","abi":1,
 *    "caps":{"full_file":true,"streaming":true,"segment_ts":true,"word_ts":"native|ctc_aggregated|token|none",
 *            "confidence":false,"punctuation":true,"cancel":true,"progress":true,"beam":true,"threads":true}}
 * Every unsupported capability is reported as false / "none"; the host never assumes one.
 *
 * Threading: one model may serve one transcription at a time (the host serialises); calls come from a worker thread.
 * Return codes: 0 ok, 1 cancelled (should_abort returned non-zero), negative = error with message in err.
 */
#ifndef BB_ASR_PLUGIN_H
#define BB_ASR_PLUGIN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BB_ASR_PLUGIN_ABI 1u

typedef struct bbp_callbacks {
    void *user;
    int (*should_abort)(void *user);                         /* non-zero: stop as soon as possible */
    void (*on_progress)(void *user, double done_s, double total_s);
    void (*on_segment)(void *user, const char *segment_json); /* final segment, in order */
} bbp_callbacks;

typedef uint32_t (*bbp_abi_fn)(void);
typedef const char *(*bbp_engine_info_fn)(void);
/* model_dir: installed package directory; config_json: the package manifest "engine_config" object (may be "{}") */
typedef void *(*bbp_model_load_fn)(const char *model_dir, const char *config_json, char *err, size_t err_len);
typedef const char *(*bbp_model_info_fn)(void *model); /* {"model":"...","languages":["fa"],...} */
typedef void (*bbp_model_free_fn)(void *model);
/* opts_json: {"language":"fa","beam":4,"threads":4} - unknown keys ignored */
typedef int (*bbp_transcribe_fn)(void *model, const float *pcm, size_t n, const char *opts_json,
                                 const bbp_callbacks *cb, char *err, size_t err_len);
/* Optional streaming (exported only when caps.streaming is true). */
typedef void *(*bbp_stream_new_fn)(void *model, const char *opts_json, char *err, size_t err_len);
typedef int (*bbp_stream_push_fn)(void *stream, const float *pcm, size_t n, const bbp_callbacks *cb);
typedef int (*bbp_stream_finish_fn)(void *stream, const bbp_callbacks *cb);
typedef void (*bbp_stream_free_fn)(void *stream);

#ifdef __cplusplus
}
#endif
#endif
