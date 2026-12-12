/* Test host for the asr@1 module: loads the DLL, negotiates module ABI 1 with the REAL accepted headers
 * (include/bbf/bbf_module.h, contracts/v1/native/bbf_interop_v1.h), supplies a host API and independent synthetic
 * bbf_pcm_source_v1 sources. Harness only — the product host is Core (activation blocked until N-12 / CR-002). */
#ifndef BBA_HOST_H
#define BBA_HOST_H
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h" /* bbf_root_kind */
#include "../../../contracts/v1/native/bbf_interop_v1.h"
#include "bba_plat.h"

typedef struct bba_host {
    bba_lib *lib;
    char path[1024];
    const bbf_module_desc *desc;
    bbf_module_inst *inst;
    const bbf_asr_v1 *asr;
    bbf_host_api api;
} bba_host;

/* global host state the callbacks use */
extern char g_packages_root[1024];
extern int g_log_lines, g_log_errors;
extern char g_last_log[1024];
extern char g_diag[1024], g_cuts[2048];

int bba_host_load(bba_host *h, const char *dll, char *err, size_t cap);  /* entry + negotiate + create + query */
int bba_host_unload(bba_host *h);                                       /* destroy + FreeLibrary */

/* ---- synthetic PCM sources (independent of media@1; host-owned; valid only during transcribe) */
typedef enum { SRC_WAV = 0, SRC_SILENCE = 1, SRC_LOOP = 2 } bba_src_kind;
typedef enum { PULL_FULL = 0, PULL_RANDOM = 1, PULL_TINY = 2 } bba_pull_mode;

typedef struct bba_source {
    bbf_pcm_source_v1 pcm;
    bba_src_kind kind;
    bba_pull_mode mode;
    const float *clip;          /* SRC_WAV / SRC_LOOP */
    int64_t clip_frames;
    int64_t gap_frames;         /* SRC_LOOP: silence after each repetition */
    int64_t length;             /* frames the source delivers */
    int64_t pos;
    uint32_t rng;
    int64_t error_at;           /* >=0: read returns error_status once pos reaches it */
    int error_status;
    int64_t host_cancel_at;     /* >=0: read returns BBF_CANCELLED once pos reaches it */
    int64_t flag_cancel_at;     /* >=0: sets *cancel_flag once pos reaches it (cooperative cancel between pulls) */
    volatile int *cancel_flag;
    /* observations */
    int valid;                  /* 1 only while transcribe() runs */
    int reads, reads_after_close, wrong_thread, over_max, bad_args;
    uint32_t max_req;
    uint64_t owner_thread;
} bba_source;

void bba_source_init(bba_source *s, bba_src_kind kind, const float *clip, int64_t clip_frames, int64_t length,
                     int declare_total, int64_t start_us);

typedef struct bba_progress_rec {
    volatile int cancel;
    int reports, bad_thread, non_monotonic;
    double last;
    uint64_t owner_thread;
} bba_progress_rec;
void bba_progress_init(bbf_progress *p, bba_progress_rec *r);

/* runs transcribe() on the calling thread with the source marked valid for exactly its duration */
int bba_transcribe(bba_host *h, const char *req, bba_source *s, bbf_progress *p, char **out, char *err, size_t cap,
                   double *ms);
#endif
