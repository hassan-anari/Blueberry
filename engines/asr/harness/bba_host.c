/* Test host for the asr@1 module (see bba_host.h). */
#include "bba_host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char g_packages_root[1024];
int g_log_lines, g_log_errors;
char g_last_log[1024];
char g_diag[1024], g_cuts[2048]; /* last "transcribe ..." summary and last "window cuts: ..." line (PH06-H02 F6) */
static int g_quiet_logs;

static void h_log(int level, const char *module_id, const char *msg) {
    g_log_lines++;
    if (level >= 3) g_log_errors++;
    snprintf(g_last_log, sizeof g_last_log, "%s", msg ? msg : "");
    if (msg && !strncmp(msg, "transcribe ", 11)) snprintf(g_diag, sizeof g_diag, "%s", msg);
    if (msg && !strncmp(msg, "window cuts: ", 13)) snprintf(g_cuts, sizeof g_cuts, "%s", msg + 13);
    if (!g_quiet_logs || level >= 2) fprintf(stderr, "  [%s L%d] %s\n", module_id ? module_id : "?", level, msg ? msg : "");
}
static const void *h_require(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }
static const char *h_path(int k) { return k == BBF_ROOT_PACKAGES ? g_packages_root : ""; }
static const char *h_locale(void) { return "fa"; }
static int h_net(void) { return 0; }

int bba_host_load(bba_host *h, const char *dll, char *err, size_t cap) {
    bbf_module_entry_fn entry;
    const bbf_module_desc *d;
    int rc;
    memset(h, 0, sizeof *h);
    snprintf(h->path, sizeof h->path, "%s", dll);
    g_quiet_logs = getenv("BBA_QUIET") != NULL;
    if (!(h->lib = bba_lib_open(dll, err, cap))) return BBF_E_MODULE;
    entry = (bbf_module_entry_fn)bba_lib_sym(h->lib, BBF_MODULE_ENTRY_SYMBOL);
    if (!entry) { snprintf(err, cap, "no %s export", BBF_MODULE_ENTRY_SYMBOL); return BBF_E_MODULE; }
    d = entry(BBF_MODULE_ABI);
    /* the checks bbf_module_negotiate (include/bbf/bbf_module.h) performs, against the real header layout */
    if (!d || d->abi != BBF_MODULE_ABI || d->size < BBF_MODULE_DESC_MIN_SIZE) { snprintf(err, cap, "descriptor ABI/size"); return BBF_E_INCOMPATIBLE; }
    if (d->core_api_min > 1 || d->core_api_max < 1) { snprintf(err, cap, "core API range"); return BBF_E_INCOMPATIBLE; }
    if (!d->id || !d->version || !d->create || !d->destroy || !d->query || !d->active_work || !d->cancel_all || !d->resources) {
        snprintf(err, cap, "descriptor incomplete"); return BBF_E_FORMAT;
    }
    h->desc = d;
    h->api.abi = BBF_MODULE_ABI;
    h->api.size = (uint32_t)sizeof h->api;
    h->api.core_api = 1;
    h->api.log = h_log;
    h->api.require = h_require;
    h->api.path = h_path;
    h->api.locale = h_locale;
    h->api.network_available = h_net;
    if ((rc = d->create(&h->api, "", &h->inst, err, cap)) != BBF_OK) return rc;
    h->asr = (const bbf_asr_v1 *)d->query(h->inst, BBF_CAP_ASR_V1);
    if (!h->asr || h->asr->abi != BBF_INTEROP_ABI || h->asr->size < BBF_ASR_V1_MIN_SIZE) {
        snprintf(err, cap, "asr@1 table missing or too small"); return BBF_E_INCOMPATIBLE;
    }
    return BBF_OK;
}

int bba_host_unload(bba_host *h) {
    int i;
    if (h->inst) {
        for (i = 0; i < 500 && h->desc->active_work(h->inst) != 0; i++) bba_sleep_ms(10);
        if (h->desc->active_work(h->inst) != 0) return BBF_E_BUSY;
        h->desc->destroy(h->inst);
        h->inst = NULL;
    }
    h->asr = NULL;
    h->desc = NULL;
    if (h->lib && bba_lib_close(h->lib) != 0) return BBF_E_MODULE;
    h->lib = NULL;
    return BBF_OK;
}

/* ------------------------------------------------------------------ sources */
static uint32_t rnd(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }

static float sample_at(const bba_source *s, int64_t i) {
    switch (s->kind) {
    case SRC_WAV: return i < s->clip_frames ? s->clip[i] : 0.0f;
    case SRC_LOOP: {
        int64_t period = s->clip_frames + s->gap_frames, k = i % period;
        return k < s->clip_frames ? s->clip[k] : 0.0f;
    }
    default: return 0.0f;
    }
}

static int src_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    bba_source *s = (bba_source *)ctx;
    uint32_t n, i;
    s->reads++;
    if (!s->valid) s->reads_after_close++;
    if (bba_thread_id() != s->owner_thread) s->wrong_thread++;
    if (max_frames > BBF_ASR_PCM_MAX_PULL_FRAMES) s->over_max++;
    if (max_frames > s->max_req) s->max_req = max_frames;
    if (!dst || !got || !max_frames) { s->bad_args++; if (got) *got = 0; return BBF_E_ARG; }
    *got = 0;
    if (s->host_cancel_at >= 0 && s->pos >= s->host_cancel_at) return BBF_CANCELLED;
    if (s->error_at >= 0 && s->pos >= s->error_at) return s->error_status;
    if (s->flag_cancel_at >= 0 && s->pos >= s->flag_cancel_at && s->cancel_flag) *s->cancel_flag = 1;
    n = max_frames;
    if (s->mode == PULL_RANDOM) n = 1 + rnd(&s->rng) % max_frames;           /* partial, variable-sized */
    else if (s->mode == PULL_TINY) n = max_frames < 160 ? max_frames : 160;
    if ((int64_t)n > s->length - s->pos) n = (uint32_t)(s->length - s->pos);
    if (s->error_at >= 0 && s->pos + n > s->error_at) n = (uint32_t)(s->error_at - s->pos); /* deliver up to the fault */
    for (i = 0; i < n; i++) dst[i] = sample_at(s, s->pos + i);
    s->pos += n;
    *got = n;
    return BBF_OK;
}

void bba_source_init(bba_source *s, bba_src_kind kind, const float *clip, int64_t clip_frames, int64_t length,
                     int declare_total, int64_t start_us) {
    memset(s, 0, sizeof *s);
    s->kind = kind;
    s->clip = clip;
    s->clip_frames = clip_frames;
    s->length = length;
    s->rng = 12345u;
    s->error_at = s->host_cancel_at = s->flag_cancel_at = -1;
    s->pcm.abi = BBF_INTEROP_ABI;
    s->pcm.size = (uint32_t)sizeof s->pcm;
    s->pcm.total_frames = declare_total ? length : -1;
    s->pcm.start_us = start_us;
    s->pcm.read = src_read;
    s->pcm.ctx = s;
}

static void prog_report(void *user, double f, const char *stage) {
    bba_progress_rec *r = (bba_progress_rec *)user;
    (void)stage;
    r->reports++;
    if (bba_thread_id() != r->owner_thread) r->bad_thread++;
    if (f >= 0 && f + 1e-9 < r->last) r->non_monotonic++;
    if (f >= 0) r->last = f;
}

void bba_progress_init(bbf_progress *p, bba_progress_rec *r) {
    memset(r, 0, sizeof *r);
    p->user = r;
    p->report = prog_report;
    p->cancel = &r->cancel;
}

int bba_transcribe(bba_host *h, const char *req, bba_source *s, bbf_progress *p, char **out, char *err, size_t cap,
                   double *ms) {
    double t0 = bba_now_ms();
    int rc;
    s->owner_thread = bba_thread_id();
    if (p && p->user) ((bba_progress_rec *)p->user)->owner_thread = s->owner_thread;
    s->valid = 1;
    rc = h->asr->transcribe(h->inst, req, &s->pcm, p, out, err, cap);
    s->valid = 0;
    if (ms) *ms = bba_now_ms() - t0;
    return rc;
}
