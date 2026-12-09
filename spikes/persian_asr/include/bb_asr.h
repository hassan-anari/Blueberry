/* Blueberry Phase 01R-A - provider-independent ASR interface (C99).
 *
 * The application (lab, CLI, later the product) talks only to this header. Engines are plugins
 * (bb_asr_plugin.h) loaded on demand; models are installed packages (bb_pack.h). Nothing here names a
 * specific engine, and the subtitle model consumes bb_asr_result, never engine output.
 *
 * Capabilities are explicit: a field that an engine does not support is reported as unsupported
 * (BB_WORD_TS_NONE, has_confidence = 0, ...) and is never synthesised by the host.
 */
#ifndef BB_ASR_H
#define BB_ASR_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BB_ASR_API_VERSION 1

typedef enum bb_asr_status {
    BB_ASR_OK = 0,
    BB_ASR_CANCELLED = 1,
    BB_ASR_E_ARG = -1,
    BB_ASR_E_NOT_FOUND = -2,     /* engine or package not installed */
    BB_ASR_E_ENGINE_LOAD = -3,   /* plugin library missing / wrong ABI */
    BB_ASR_E_MODEL_LOAD = -4,    /* engine refused the model files */
    BB_ASR_E_UNSUPPORTED = -5,   /* capability not provided by this engine */
    BB_ASR_E_BUSY = -6,
    BB_ASR_E_IO = -7,
    BB_ASR_E_ENGINE = -8,        /* engine reported an error during inference */
    BB_ASR_E_VERIFY = -9,        /* checksum / manifest verification failed */
    BB_ASR_E_INCOMPATIBLE = -10  /* package requires another engine / ABI / platform */
} bb_asr_status;

typedef struct bb_asr_error {
    bb_asr_status code;
    char message[512];
} bb_asr_error;

typedef enum bb_word_ts_kind {
    BB_WORD_TS_NONE = 0,          /* engine gives no word timing */
    BB_WORD_TS_NATIVE = 1,        /* decoder emits word times (transducer / Kaldi lattice) */
    BB_WORD_TS_CTC_AGGREGATED = 2,/* CTC token frames aggregated to words by the plugin */
    BB_WORD_TS_TOKEN = 3          /* token timestamps of an attention decoder (approximate) */
} bb_word_ts_kind;

typedef struct bb_asr_caps {
    int full_file, streaming, segment_ts, confidence, punctuation, cancel, progress, beam, threads;
    bb_word_ts_kind word_ts;
} bb_asr_caps;

typedef struct bb_asr_engine_info {
    char id[64];             /* "tinyasr", "tract-ctc", "vosk", "whisper.cpp" */
    char version[256];       /* engine + pinned revision */
    char runtime[32];        /* rust / c / c++ */
    char license[64];
    char library_path[1024];
    uint64_t library_bytes;
    bb_asr_caps caps;
} bb_asr_engine_info;

typedef struct bb_asr_word {
    char *text;
    double start, end;       /* seconds */
    float confidence;        /* valid only when has_confidence */
    int has_confidence;
} bb_asr_word;

typedef struct bb_asr_segment {
    char *text;
    double start, end;
    bb_asr_word *words;      /* NULL / 0 when the engine has no word timing */
    int n_words;
} bb_asr_segment;

typedef struct bb_asr_result {
    bb_asr_segment *segs;
    int n_segs;
    double audio_s;
    double infer_s;          /* wall time of the transcription call */
    char engine[64], package_id[128], package_version[32];
    bb_word_ts_kind word_ts;
} bb_asr_result;

typedef struct bb_asr_runtime bb_asr_runtime;
typedef struct bb_asr_model bb_asr_model;
typedef struct bb_asr_job bb_asr_job;

typedef struct bb_asr_opts {
    const char *language;    /* "fa" */
    int beam;                /* 0: engine default; 1: greedy */
    int threads;             /* 0: engine default (1) */
} bb_asr_opts;

/* engines_dir: folder with bb_engine_*.dll|.so; packs_dir: folder with installed packages (bb_pack.h) */
bb_asr_runtime *bb_asr_runtime_new(const char *engines_dir, const char *packs_dir, bb_asr_error *err);
void bb_asr_runtime_free(bb_asr_runtime *rt);

/* Engine discovery: lists plugin libraries and reads their info (each is loaded briefly, then unloaded). */
int bb_asr_engine_count(bb_asr_runtime *rt);
int bb_asr_engine_get(bb_asr_runtime *rt, int i, bb_asr_engine_info *out);
int bb_asr_engine_find(bb_asr_runtime *rt, const char *id, bb_asr_engine_info *out);

/* Model loading by installed package id. Loads the engine plugin lazily; unload frees the model and, when no
 * other model uses the plugin, unloads the plugin library too (no idle cost). */
bb_asr_model *bb_asr_model_load(bb_asr_runtime *rt, const char *package_id, bb_asr_error *err);
void bb_asr_model_unload(bb_asr_model *m);
const char *bb_asr_model_info_json(bb_asr_model *m);   /* engine's own model description */
const bb_asr_engine_info *bb_asr_model_engine(bb_asr_model *m);
double bb_asr_model_load_seconds(bb_asr_model *m);     /* plugin + model load wall time */

/* Synchronous full-file transcription of 16 kHz mono float PCM. */
typedef struct bb_asr_progress_cb {
    void *user;
    void (*progress)(void *user, double done_s, double total_s);
    int (*cancelled)(void *user);
} bb_asr_progress_cb;
int bb_asr_transcribe(bb_asr_model *m, const float *pcm, size_t n, const bb_asr_opts *o,
                      const bb_asr_progress_cb *cb, bb_asr_result *out, bb_asr_error *err);

/* Asynchronous job on a worker thread (UI stays responsive). PCM is copied. */
bb_asr_job *bb_asr_job_start(bb_asr_model *m, const float *pcm, size_t n, const bb_asr_opts *o, bb_asr_error *err);
/* returns 0 running, 1 finished (result or error available) */
int bb_asr_job_poll(bb_asr_job *j, double *done_s, double *total_s);
void bb_asr_job_cancel(bb_asr_job *j);
/* after poll()==1: moves the result out; returns the job status */
int bb_asr_job_finish(bb_asr_job *j, bb_asr_result *out, bb_asr_error *err);

/* Streaming (only when caps.streaming). Final segments are appended to `out` as they are committed. */
typedef struct bb_asr_stream bb_asr_stream;
bb_asr_stream *bb_asr_stream_new(bb_asr_model *m, const bb_asr_opts *o, bb_asr_error *err);
int bb_asr_stream_push(bb_asr_stream *s, const float *pcm, size_t n, bb_asr_result *out);
int bb_asr_stream_finish(bb_asr_stream *s, bb_asr_result *out);
void bb_asr_stream_free(bb_asr_stream *s);

void bb_asr_result_free(bb_asr_result *r);
/* whole text, segments joined with spaces; caller frees */
char *bb_asr_result_text(const bb_asr_result *r);

/* process memory (bytes): peak working set / RSS, peak private bytes (Windows; Linux reports peak RSS twice) */
void bb_proc_memory(uint64_t *peak_ws, uint64_t *peak_private, uint64_t *cur_ws, uint64_t *cur_private);
double bb_now(void); /* monotonic seconds */

#ifdef __cplusplus
}
#endif
#endif
