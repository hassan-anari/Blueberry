/* bb_mt_reader.h — host-side media@1 reader binding for one Media→ASR job on the product host (PH06-GH02).
 *
 * Wires per-reader cancellation (media@1 minor 1, native contract 1.5.0) into the job host: a job cancel sets the
 * job's flag (seen by the bb_mpcm adapter on every read() and by asr@1 through progress->cancel) AND interrupts exactly
 * this job's decoder through the host's gated media@1.cancel (bbf_host__media_reader_cancel: verified table of the
 * current load generation, signed table_min_size 72 + feature reader_cancel). A provider without the signed minor
 * gives BBF_E_UNSUPPORTED and the job falls back to the flag only (a pull already inside the decoder finishes,
 * bounded by bb_mpcm_config.media_pull_frames). cancel_all() is never used to cancel one job.
 *
 * Lifetime: the reader belongs to the job thread (media@1 "thread: owner"); cancel may come from any thread at any
 * time, including before open() returned and after close(): a mutex orders cancel against close so media@1.cancel is
 * never called on a closed reader (contract: "must not be called after close() returned"). The table and instance are
 * generation-scoped: obtained by the caller from bbf_host_require on the main thread for the current load generation
 * and used only while the job holds the module (bbf_host_submit keeps it loaded; account 1). Host code only: not a
 * module, not a shared contract, no new ABI. */
#ifndef BB_MT_READER_H
#define BB_MT_READER_H
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"

typedef struct bb_mt_reader {
    bbf_host *host;
    const bbf_media_v1 *media;      /* verified media@1 table of the current generation */
    bbf_module_inst *inst;
    bbf_job *job;                   /* optional: the host job whose flag is the job flag */
    volatile int *flag;             /* job flag (adapter + progress->cancel) */
    bbf_mutex *mu;
    bbf_media_reader *r;            /* NULL before open and after close */
    int cancel_requested;
    int per_reader_rc;              /* result of the host-gated media@1.cancel (BBF_OK, BBF_E_UNSUPPORTED, ...); 1000 = not called */
    double t_cancel;                /* bbf_now() of the first cancel request */
} bb_mt_reader;

int bb_mt_reader_init(bb_mt_reader *x, bbf_host *h, const bbf_media_v1 *media, bbf_module_inst *inst, bbf_job *job,
                      volatile int *flag);
/* job thread: media->open; a cancel that arrived meanwhile is applied to the new reader at once */
int bb_mt_reader_open(bb_mt_reader *x, const char *local_path, char *err, size_t errcap);
/* any thread: job flag + this reader's decoder (host-gated); idempotent */
void bb_mt_reader_cancel(bb_mt_reader *x);
/* job thread: close under the mutex (no cancel can race it); idempotent */
void bb_mt_reader_close(bb_mt_reader *x);
void bb_mt_reader_free(bb_mt_reader *x);
#endif
