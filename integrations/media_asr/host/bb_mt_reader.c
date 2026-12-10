/* bb_mt_reader.c — see bb_mt_reader.h (PH06-GH02). */
#include "bb_mt_reader.h"
#include "bbf_host_internal.h"   /* bbf_host__media_reader_cancel (A-CORE, native contract 1.5.0, CAN-02) */
#include <string.h>

int bb_mt_reader_init(bb_mt_reader *x, bbf_host *h, const bbf_media_v1 *media, bbf_module_inst *inst, bbf_job *job,
                      volatile int *flag) {
    memset(x, 0, sizeof *x);
    if (!h || !media || !flag) return BBF_E_ARG;
    x->host = h;
    x->media = media;
    x->inst = inst;
    x->job = job;
    x->flag = flag;
    x->per_reader_rc = 1000;
    x->mu = bbf_mutex_new();
    return x->mu ? BBF_OK : BBF_E_INTERNAL;
}

static void cancel_locked(bb_mt_reader *x) {
    bbf_error e;
    if (!x->r || x->per_reader_rc != 1000) return;
    memset(&e, 0, sizeof e);
    x->per_reader_rc = bbf_host__media_reader_cancel(x->host, x->media, x->r, &e);
}

int bb_mt_reader_open(bb_mt_reader *x, const char *local_path, char *err, size_t errcap) {
    bbf_media_reader *r = NULL;
    int rc;
    if (*x->flag) return BBF_CANCELLED;
    rc = x->media->open(x->inst, local_path, 0, &r, err, errcap);
    if (rc != BBF_OK) return rc;
    bbf_mutex_lock(x->mu);
    x->r = r;
    if (x->cancel_requested) cancel_locked(x);
    bbf_mutex_unlock(x->mu);
    return BBF_OK;
}

void bb_mt_reader_cancel(bb_mt_reader *x) {
    if (!x || !x->mu) return;
    bbf_mutex_lock(x->mu);
    if (!x->cancel_requested) {
        x->cancel_requested = 1;
        x->t_cancel = bbf_now();
    }
    if (x->job) bbf_job_cancel(x->job);
    *x->flag = 1;
    cancel_locked(x);
    bbf_mutex_unlock(x->mu);
}

void bb_mt_reader_close(bb_mt_reader *x) {
    if (!x || !x->mu) return;
    bbf_mutex_lock(x->mu);
    if (x->r) x->media->close(x->r);
    x->r = NULL;
    bbf_mutex_unlock(x->mu);
}

void bb_mt_reader_free(bb_mt_reader *x) {
    if (!x) return;
    bb_mt_reader_close(x);
    if (x->mu) bbf_mutex_free(x->mu);
    x->mu = NULL;
}
