/* Media workflow runtime (PH06-MA-I01): import probe and transcription jobs on the REAL host, using the accepted
 * Media->PCM->ASR sequence of integrations/media_asr (ADAPTER_INTERFACE.md §5, ph_e2e.c "transcribe"):
 *   UI thread   bbf_host_require(media@1) + bbf_host_require(asr@1) (generation-scoped tables, trust gate, leases)
 *               -> bbf_host_submit(owner module.media: the host keeps the module loaded while the job runs, account 1)
 *               -> bb_mt_reader_init with the host job's own cancel flag -> go
 *   job thread  stage "open"       bb_mt_reader_open (media@1.open; a cancel that arrived meanwhile is applied at once)
 *               stage "decode"     bb_mpcm_open (media@1 read_audio 16 kHz mono f32 primed; start_us, total_frames)
 *               stage "transcribe" bbf_host_engine_call(asr@1 transcribe, exact model_pin, progress.cancel = job flag)
 *               -> bb_mpcm_close -> bb_mt_reader_close
 *   UI thread   result -> bb_ma_transcript_check -> NEW transcript document -> record succeeded; engines unloaded when
 *               idle (bbf_host_unload_if_idle) so no model, media or runtime lease outlives the work.
 * Per-job cancel = bbf_jobs_cancel_id + bb_mt_reader_cancel (job flag + host-gated media@1.cancel of THIS reader).
 * cancel_all is never called here. Progress = PCM frames the engine actually consumed / the adapter's total_frames
 * (from the probed duration); -1 (indeterminate) when the length is unknown. */
#include "bb_media.h"
#include "bb_media_pcm.h"
#include "bb_mt_reader.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOD_MEDIA "module.media"
#define MOD_ASR "module.asr"
#define MAX_LIVE 8

typedef struct tap { const bbf_pcm_source_v1 *inner; bbf_pcm_source_v1 outer; volatile int64_t frames; int64_t total; bbf_job *hj; } tap;

typedef struct live {
    int used, kind;                  /* 1 probe, 2 transcribe */
    bb_ma_job rec;                   /* transcribe: the record (UI thread copy) */
    char asset_id[37], path[1024];
    bbf_job *hj;
    volatile int *flag;
    bb_mt_reader rd;
    const bbf_media_v1 *media;
    bbf_module_inst *minst;
    bbf_host *host;
    volatile int go, stage;          /* 0 none, 1 open, 2 decode, 3 transcribe */
    int64_t total_frames, start_us;
    tap tp;
    int rc;
    char err[512];
    char req[4096];
    char *result;                    /* engine_result.v1 (owned by bbf_free) */
    char *probe;                     /* media_info.v1 copy (bbf_strdup) */
    int last_state_written;
} live;

static live g_live[MAX_LIVE];
static bbf_mutex *g_mu;
static int g_unload_pending;

static void init_once(void) { if (!g_mu) g_mu = bbf_mutex_new(); }

/* ENGINEERING TEST TRUST ONLY (this file is compiled only with -DBB_ENG_MEDIA_WORKFLOW=ON, whose bb_packages is the
 * BBF_PKG_TEST_TRUST build): the three engineering verification keys the issued identities are signed with
 * (integrations/media_asr/tests/pins.json -> test_keys; public keys only). The package manager keeps fixture keys in
 * memory, so each process inserts them once per package-manager handle; a production build has no such call (F-04). */
void bb_ma_engineering_trust(struct bbf_pkgmgr *pm) {
    static struct bbf_pkgmgr *done;
    static const char *const K[3][3] = {
        { "test-g-media-native", "e906b0e016e678e3f67e47215bf0f1abf47f3dcd8b4f64c74c7642127f25c9c2", "native" },
        { "test-h-asr-native", "d87c98f88a745c3ac3a7a312bec420dac377fbce09be365a05263daec8e80563", "native" },
        { "test-h-asr-model", "1ad3f8db4c185b3f49fe9b695de4b09bfec4cbabcfc3935819b10f2490d1d711", "model" } };
    int i;
    if (!pm || pm == done) return;
    for (i = 0; i < 3; i++) { bbf_error e; memset(&e, 0, sizeof e); bbf_pkg_trust_add(pm, K[i][0], K[i][1], K[i][2], &e); }   /* CONFLICT = present */
    done = pm;
}
static live *slot_new(void) { int i; for (i = 0; i < MAX_LIVE; i++) if (!g_live[i].used) { memset(&g_live[i], 0, sizeof g_live[i]); g_live[i].used = 1; return &g_live[i]; } return NULL; }
static live *slot_job(const char *job_id) { int i; for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 2 && !strcmp(g_live[i].rec.job_id, job_id)) return &g_live[i]; return NULL; }
static const char *STAGES[] = { "", "open", "decode", "transcribe" };

static int tap_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    tap *t = (tap *)ctx;
    int rc = t->inner->read(t->inner->ctx, dst, max_frames, got);
    if (rc == BBF_OK && got) {
        t->frames += *got;
        /* the host job's own progress (OV-03 row): PCM the engine consumed / the adapter's length; only when known */
        if (t->hj && t->total > 0) bbf_job_progress(t->hj, t->frames >= t->total ? 1.0 : (double)t->frames / (double)t->total, "ma.stage.transcribe");
    }
    return rc;
}

/* ------------------------------------------------------------------ job functions (pool thread) */
static int probe_fn(bbf_job *hj, void *arg) {
    live *l = (live *)arg;
    char *out = NULL;
    while (!l->go) bbf_sleep_ms(1);
    if (bbf_job_cancelled(hj)) return BBF_CANCELLED;
    bbf_job_progress(hj, 0.0, "ma.job.probe");
    l->rc = l->media->probe(l->minst, l->path, &out, l->err, sizeof l->err);
    if (out) { l->probe = bbf_strdup(out); l->media->free_mem(out); }
    return l->rc;
}

static void build_request(live *l, const char *request_id, const bb_ma_asset *a) {
    const bb_ma_job *j = &l->rec;
    char tot[32];
    if (l->total_frames < 0) snprintf(tot, sizeof tot, "null"); else snprintf(tot, sizeof tot, "%lld", (long long)l->total_frames);
    snprintf(l->req, sizeof l->req,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"asr@1\",\"operation\":\"transcribe\","
             "\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\",\"transcript_id\":\"%s\",\"content_id\":\"%s\","
             "\"source\":{\"asset_id\":\"%s\",\"asset_sha256\":\"%s\",\"audio_stream\":%d,\"range_us\":null},"
             "\"audio\":{\"transport\":\"host_pcm_stream\",\"sample_rate\":16000,\"channels\":1,\"sample_format\":\"f32\","
             "\"total_frames\":%s,\"start_us\":%lld},\"language\":\"%s\",\"model_package_id\":\"%s\",\"word_timing\":\"preferred\","
             "\"model_pin\":{\"package_id\":\"%s\",\"version\":\"%s\",\"manifest_sha256\":\"%s\"}},\"deadline_ms\":null}",
             request_id, j->transcript_id, j->content_id, j->asset_id, j->asset_sha256, a->audio_stream < 0 ? 0 : a->audio_stream, tot,
             (long long)l->start_us, j->language, j->model.package_id, j->model.package_id, j->model.version, j->model.manifest_sha256);
}

typedef struct tjob { live *l; bb_ma_asset a; char request_id[37]; } tjob;
static tjob g_tj[MAX_LIVE];

static int transcribe_fn(bbf_job *hj, void *arg) {
    tjob *t = (tjob *)arg;
    live *l = t->l;
    bb_mpcm *ad = NULL;
    bb_mpcm_config cfg;
    while (!l->go) bbf_sleep_ms(1);
    l->stage = 1;
    bbf_job_progress(hj, 0.0, "ma.stage.open");
    l->rc = bb_mt_reader_open(&l->rd, l->path, l->err, sizeof l->err);
    if (l->rc != BBF_OK) goto out;
    l->stage = 2;
    bbf_job_progress(hj, 0.0, "ma.stage.decode");
    bb_mpcm_config_init(&cfg);
    cfg.duration_us = t->a.duration_us > 0 ? t->a.duration_us : -1;
    cfg.cancel = l->flag;
    l->rc = bb_mpcm_open(l->media, l->rd.r, &cfg, &ad, l->err, sizeof l->err);
    if (l->rc != BBF_OK) goto out;
    l->start_us = bb_mpcm_source(ad)->start_us;
    l->total_frames = bb_mpcm_source(ad)->total_frames;
    l->tp.inner = bb_mpcm_source(ad);
    l->tp.outer = *l->tp.inner;
    l->tp.outer.read = tap_read;
    l->tp.outer.ctx = &l->tp;
    l->tp.total = l->total_frames;
    l->tp.hj = hj;
    build_request(l, t->request_id, &t->a);
    l->stage = 3;
    bbf_job_progress(hj, 0.0, "ma.stage.transcribe");
    {
        bbf_engine_call call;
        bbf_progress p;
        bbf_error e;
        memset(&p, 0, sizeof p);
        p.cancel = l->flag;
        BBF_STRUCT_INIT_HEADER(call, bbf_engine_call, 1);
        call.cap_id = BBF_CAP_ASR_V1;
        call.request_json = l->req;
        call.pcm = &l->tp.outer;
        call.progress = &p;
        memset(&e, 0, sizeof e);
        l->rc = bbf_host_engine_call(l->host, &call, &l->result, &e);
        if (l->rc != BBF_OK) bbf_strlcpy(l->err, e.message, sizeof l->err);
    }
out:
    if (ad) bb_mpcm_close(ad);
    bb_mt_reader_close(&l->rd);
    if (*l->flag && l->rc != BBF_OK) l->rc = BBF_CANCELLED;   /* a cancelled job is cancelled, whatever stage it stopped in */
    return l->rc;
}

/* ------------------------------------------------------------------ helpers (UI thread) */
/* the composition root declares no optional engine: the workflow declares module.media / module.asr (module id = package
 * id, 1.5.0) on first use; the host then loads them only through the trust gate from the verified store */
static void ensure_declared(bbf_host *h) {
    bbf_mod_info mi;
    int changed = 0;
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(h, MOD_MEDIA, &mi) == BBF_E_NOT_FOUND) changed |= bbf_host_declare(h, MOD_MEDIA, MOD_MEDIA, NULL) == BBF_OK;
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(h, MOD_ASR, &mi) == BBF_E_NOT_FOUND) changed |= bbf_host_declare(h, MOD_ASR, MOD_ASR, NULL) == BBF_OK;
    if (changed) bbf_host_refresh(h);
}
static int engines(const bb_ma_rt *rt, const bbf_media_v1 **media, bbf_module_inst **mi, int need_asr, bbf_error *err) {
    bbf_module_inst *ai = NULL;
    if (!rt->host) return bbf_err(err, BBF_E_UNAVAILABLE, "media", "no native host in this run");
    ensure_declared(rt->host);
    *media = (const bbf_media_v1 *)bbf_host_require(rt->host, BBF_CAP_MEDIA_V1, mi, err);
    if (!*media) return err && err->code ? err->code : BBF_E_UNAVAILABLE;
    if (need_asr && !bbf_host_require(rt->host, BBF_CAP_ASR_V1, &ai, err)) return err && err->code ? err->code : BBF_E_UNAVAILABLE;
    return BBF_OK;
}
static int deps_ok(const bb_ma_rt *rt, int deep, bb_ma_dep d[BB_MA_DEP_COUNT], bbf_error *err) {
    bb_ma_dep tmp[BB_MA_DEP_COUNT];
    int bad = bb_ma_deps_check(rt->pm, deep, d ? d : tmp);
    return bad ? bbf_err(err, BBF_E_UNAVAILABLE, "media", "required packages are not the exact verified versions") : BBF_OK;
}
static const char *asset_kind(const char *p) {   /* registry kind before the probe; the probe decides what is usable */
    static const char *const AUDIO[] = { ".wav", ".mp3", ".m4a", ".aac", ".opus", ".ogg", ".flac", ".wma", NULL };
    const char *dot = strrchr(p, '.');
    int i;
    char ext[8] = "";
    if (dot && strlen(dot) < sizeof ext) { for (i = 0; dot[i]; i++) ext[i] = (char)(dot[i] >= 'A' && dot[i] <= 'Z' ? dot[i] + 32 : dot[i]); ext[i] = 0; }
    for (i = 0; AUDIO[i]; i++) if (!strcmp(ext, AUDIO[i])) return "audio";
    return "video";
}
static const char *base_name(const char *p) {
    const char *b = p, *x;
    for (x = p; *x; x++) if (*x == '/' || *x == '\\') b = x + 1;
    return b;
}

/* ------------------------------------------------------------------ public */
int bb_ma_import(const bb_ma_rt *rt, const char *path, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], bbf_error *err) {
    bb_ma_asset a;
    char *aj;
    cJSON *o;
    int64_t rev;
    int rc;
    live *l;
    init_once();
    if (out_asset_id) out_asset_id[0] = 0;
    if (!rt || !rt->store || !rt->sc || !path || !path[0]) return bbf_err(err, BBF_E_ARG, "media", "import");
    if ((rc = deps_ok(rt, 0, deps, err)) != BBF_OK) return rc;
    memset(&a, 0, sizeof a);
    bbf_strlcpy(a.name, base_name(path), sizeof a.name);
    bbf_strlcpy(a.path, path, sizeof a.path);
    if ((rc = bbf_content_create(rt->store, rt->sc, a.name, a.content_id, &rev, err)) != BBF_OK) return rc;
    /* the registry hashes the file and records path + SHA-256; the user's file is never moved or modified */
    if ((rc = bbf_asset_register(rt->store, rt->sc, a.content_id, asset_kind(path), path, a.asset_id, err)) != BBF_OK) return rc;
    aj = bbf_asset_get_json(rt->store, rt->sc, a.asset_id, err);
    o = aj ? cJSON_Parse(aj) : NULL;
    bbf_strlcpy(a.sha256, o ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "sha256")) : "", sizeof a.sha256);
    cJSON_Delete(o);
    bbf_free(aj);
    a.state = BB_MA_ASSET_PROBING;
    a.audio_stream = -1;
    a.duration_us = a.size = -1;
    a.imported_ms = bbf_unix_ms();
    a.probe_rc = 1000;
    if ((rc = bb_ma_asset_put(rt->store, &a, err)) != BBF_OK) return rc;
    if (out_asset_id) bbf_strlcpy(out_asset_id, a.asset_id, 37);
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    l->kind = 1;
    bbf_strlcpy(l->asset_id, a.asset_id, sizeof l->asset_id);
    bbf_strlcpy(l->path, path, sizeof l->path);
    l->host = rt->host;
    if ((rc = engines(rt, &l->media, &l->minst, 0, err)) != BBF_OK) { l->used = 0; return rc; }
    l->hj = bbf_host_submit(rt->host, MOD_MEDIA, "ma.job.probe", probe_fn, l, err);
    if (!l->hj) { l->used = 0; return err && err->code ? err->code : BBF_E_STATE; }
    l->go = 1;
    return BBF_OK;
}

int bb_ma_transcribe(const bb_ma_rt *rt, const char *asset_id, const char *language, const bb_ma_pin *model, const char *retry_of,
                     char out_job_id[37], bbf_error *err) {
    bb_ma_asset a;
    bb_ma_job j;
    bb_ma_model m[BB_MA_MAX_MODELS];
    char st[16] = "", *list;
    int rc, n, i, found = -1;
    live *l;
    tjob *t;
    init_once();
    if (out_job_id) out_job_id[0] = 0;
    if (!rt || !rt->store || !rt->sc || !asset_id || !language || !model) return bbf_err(err, BBF_E_ARG, "media", "transcribe");
    if ((rc = bb_ma_asset_get(rt->store, asset_id, &a, err)) != BBF_OK) return rc;
    if (a.state != BB_MA_ASSET_READY) return bbf_err(err, BBF_E_UNSUPPORTED, "media", "asset %s has no decodable audio track", asset_id);
    if ((rc = deps_ok(rt, 1, NULL, err)) != BBF_OK) return rc;
    /* exact model pin: installed with these manifest bytes, or NOT_FOUND / VERIFY; never a substitute */
    list = bbf_pkg_list_json(rt->pm, err);
    n = bb_ma_models_eval(list, m, BB_MA_MAX_MODELS);
    bbf_free(list);
    for (i = 0; i < n; i++)
        if (!strcmp(m[i].pin.package_id, model->package_id) && !strcmp(m[i].pin.version, model->version)) found = i;
    if (found < 0) return bbf_err(err, BBF_E_NOT_FOUND, "media", "%s@%s is not an accepted model identity", model->package_id, model->version);
    if (strcmp(m[found].pin.manifest_sha256, model->manifest_sha256)) return bbf_err(err, BBF_E_VERIFY, "media", "model pin digest differs");
    if (m[found].state == BB_MA_DEP_MISSING) return bbf_err(err, BBF_E_NOT_FOUND, "media", "model %s@%s is not installed", model->package_id, model->version);
    if (m[found].state != BB_MA_DEP_OK) return bbf_err(err, BBF_E_VERIFY, "media", "model %s@%s is not the verified pinned bytes", model->package_id, model->version);
    if (!bb_ma_model_supports(m[found].decl, language)) return bbf_err(err, BBF_E_ARG, "media", "model %s does not declare language %s", model->package_id, language);
    /* the source must still be the imported bytes */
    if ((rc = bbf_asset_check(rt->store, rt->sc, asset_id, 1, st, err)) != BBF_OK) return rc;
    if (!strcmp(st, BBF_ASSET_MISSING)) return bbf_err(err, BBF_E_NOT_FOUND, "media", "the source file is missing");
    if (strcmp(st, BBF_ASSET_OK)) return bbf_err(err, BBF_E_VERIFY, "media", "the source file changed since import (%s)", st);
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    memset(&j, 0, sizeof j);
    if (retry_of && retry_of[0]) {
        bb_ma_job old;
        if ((rc = bb_ma_job_get(rt->store, retry_of, &old, err)) != BBF_OK) { l->used = 0; return rc; }
        if (!bb_ma_job_terminal(old.state) || old.state == BB_MA_JOB_SUCCEEDED) { l->used = 0; return bbf_err(err, BBF_E_STATE, "media", "only an interrupted, failed or cancelled job is retried"); }
        if ((rc = bb_ma_job_init(&j, &old)) != BBF_OK) { l->used = 0; return rc; }
    } else if ((rc = bb_ma_job_init(&j, NULL)) != BBF_OK) { l->used = 0; return rc; }
    bbf_strlcpy(j.workspace_id, rt->sc->workspace_id, sizeof j.workspace_id);
    bbf_strlcpy(j.brand_id, rt->sc->brand_id, sizeof j.brand_id);
    bbf_strlcpy(j.content_id, a.content_id, sizeof j.content_id);
    bbf_strlcpy(j.asset_id, a.asset_id, sizeof j.asset_id);
    bbf_strlcpy(j.asset_sha256, a.sha256, sizeof j.asset_sha256);
    bbf_strlcpy(j.asset_name, a.name, sizeof j.asset_name);
    bbf_strlcpy(j.language, language, sizeof j.language);
    j.model = *model;
    j.runtime = *bb_ma_dep_pin(BB_MA_DEP_RUNTIME);
    j.media = *bb_ma_dep_pin(BB_MA_DEP_MEDIA);
    j.asr = *bb_ma_dep_pin(BB_MA_DEP_ASR);
    /* durable BEFORE anything runs: a crash from here on leaves a record recovery shows as interrupted */
    if ((rc = bb_ma_job_put(rt->store, &j, err)) != BBF_OK) { l->used = 0; return rc; }
    l->kind = 2;
    l->rec = j;
    l->host = rt->host;
    l->total_frames = -1;
    bbf_strlcpy(l->path, a.path, sizeof l->path);
    t = &g_tj[l - g_live];
    memset(t, 0, sizeof *t);
    t->l = l;
    t->a = a;
    bbf_uuid_v4(t->request_id);
    if ((rc = engines(rt, &l->media, &l->minst, 1, err)) != BBF_OK) goto refused;
    l->hj = bbf_host_submit(rt->host, MOD_MEDIA, "ma.job.transcribe", transcribe_fn, t, err);
    if (!l->hj) { rc = err && err->code ? err->code : BBF_E_STATE; goto refused; }
    l->flag = bbf_job_cancel_flag(l->hj);
    bb_mt_reader_init(&l->rd, rt->host, l->media, l->minst, l->hj, l->flag);
    {
        bbf_job_info info[BBF_JOBS_HISTORY + 16];
        int k, nn;
        memset(info, 0, sizeof info);
        info[0].abi = 1; info[0].size = sizeof info[0];
        nn = bbf_jobs_list(rt->jobs, info, (int)(sizeof info / sizeof info[0]));
        for (k = 0; k < nn && k < (int)(sizeof info / sizeof info[0]); k++)
            if (!strcmp(info[k].title, "ma.job.transcribe") && info[k].state != BBF_JOB_DONE) l->rec.host_job_id = info[k].id;   /* newest */
    }
    l->go = 1;
    if (out_job_id) bbf_strlcpy(out_job_id, j.job_id, 37);
    return BBF_OK;
refused:   /* nothing ran: the record says so (failed before start), never left queued */
    l->rec.state = BB_MA_JOB_FAILED;
    bbf_strlcpy(l->rec.result, bbf_status_name(rc), sizeof l->rec.result);
    bbf_strlcpy(l->rec.message, err ? err->message : "", sizeof l->rec.message);
    l->rec.finished_ms = bbf_unix_ms();
    { bbf_error e2; memset(&e2, 0, sizeof e2); bb_ma_job_put(rt->store, &l->rec, &e2); }
    if (out_job_id) bbf_strlcpy(out_job_id, j.job_id, 37);
    l->used = 0;
    return rc;
}

int bb_ma_cancel(const bb_ma_rt *rt, const char *job_id) {
    live *l = job_id ? slot_job(job_id) : NULL;
    (void)rt;
    if (!l) return BBF_E_STATE;   /* not running in this process: nothing to cancel (terminal or interrupted) */
    if (l->hj && bbf_job_done(l->hj)) return BBF_E_STATE;
    bb_mt_reader_cancel(&l->rd);   /* job flag + bbf_job_cancel + this reader's decoder; never cancel_all */
    return BBF_OK;
}

double bb_ma_job_progress(const char *job_id, char *stage, size_t cap) {
    live *l = job_id ? slot_job(job_id) : NULL;
    if (stage && cap) stage[0] = 0;
    if (!l) return -1;
    if (stage && cap) bbf_strlcpy(stage, STAGES[l->stage & 3], cap);
    if (l->stage != 3 || l->total_frames <= 0) return -1;
    {
        double f = (double)l->tp.frames / (double)l->total_frames;
        return f < 0 ? 0 : f > 1 ? 1 : f;
    }
}

static void finish_probe(const bb_ma_rt *rt, live *l) {
    bb_ma_asset a;
    bbf_error e;
    int jr = bbf_job_result(l->hj);
    memset(&e, 0, sizeof e);
    if (bb_ma_asset_get(rt->store, l->asset_id, &a, &e) == BBF_OK) {
        a.probe_rc = jr;
        if (jr == BBF_OK && l->probe) bb_ma_asset_from_probe(l->probe, &a);
        else a.state = (jr == BBF_E_FORMAT || jr == BBF_E_UNSUPPORTED) ? BB_MA_ASSET_UNSUPPORTED : BB_MA_ASSET_PROBE_FAILED;
        bb_ma_asset_put(rt->store, &a, &e);
    }
    bbf_free(l->probe);
    bbf_job_release(l->hj);
    l->used = 0;
}

static void finish_transcribe(const bb_ma_rt *rt, live *l) {
    bbf_error e;
    int jr = bbf_job_result(l->hj);
    memset(&e, 0, sizeof e);
    l->rec.finished_ms = bbf_unix_ms();
    bbf_strlcpy(l->rec.stage, STAGES[l->stage & 3], sizeof l->rec.stage);
    if (jr == BBF_OK && l->result) {
        cJSON *r = cJSON_Parse(l->result);
        cJSON *out = cJSON_GetObjectItemCaseSensitive(r, "output");
        char *tj = out ? cJSON_PrintUnformatted(out) : NULL;
        int sr = tj ? bb_ma_transcript_store(rt->store, rt->sc, &l->rec, tj, &e) : BBF_E_FORMAT;
        if (tj) cJSON_free(tj);
        cJSON_Delete(r);
        if (sr == BBF_OK) { l->rec.state = BB_MA_JOB_SUCCEEDED; snprintf(l->rec.result, sizeof l->rec.result, "BBF_OK"); }
        else {
            l->rec.state = BB_MA_JOB_FAILED;
            bbf_strlcpy(l->rec.result, bbf_status_name(sr), sizeof l->rec.result);
            bbf_strlcpy(l->rec.message, e.message, sizeof l->rec.message);
        }
    } else {
        l->rec.state = jr == BBF_CANCELLED ? BB_MA_JOB_CANCELLED : BB_MA_JOB_FAILED;
        bbf_strlcpy(l->rec.result, bbf_status_name(jr), sizeof l->rec.result);
        bbf_strlcpy(l->rec.message, l->err, sizeof l->rec.message);
    }
    memset(&e, 0, sizeof e);
    bb_ma_job_put(rt->store, &l->rec, &e);
    bbf_free(l->result);
    l->result = NULL;
    bb_mt_reader_free(&l->rd);
    bbf_job_release(l->hj);
    l->used = 0;
    g_unload_pending = 1;
}

int bb_ma_pending(void) { int i; for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used) return 1; return 0; }

int bb_ma_poll(const bb_ma_rt *rt) {
    int i;
    init_once();
    if (rt) bb_ma_engineering_trust(rt->pm);
    if (!rt || !rt->store) return bb_ma_pending();
    for (i = 0; i < MAX_LIVE; i++) {
        live *l = &g_live[i];
        if (!l->used || !l->hj) continue;
        if (bbf_job_done(l->hj)) {
            if (l->kind == 1) finish_probe(rt, l); else finish_transcribe(rt, l);
            continue;
        }
        /* a cancel requested elsewhere (OV-03 row: bbf_jobs_cancel_id sets the same job flag) also interrupts THIS job's
         * decoder through the per-reader cancel; never cancel_all */
        if (l->kind == 2 && l->flag && *l->flag && !l->rd.cancel_requested) bb_mt_reader_cancel(&l->rd);
        if (l->kind == 2) {   /* mirror the real state into the durable record when it changes */
            int st = *l->flag ? BB_MA_JOB_CANCEL_REQUESTED : bbf_job_get_state(l->hj) == BBF_JOB_RUNNING ? BB_MA_JOB_RUNNING : BB_MA_JOB_QUEUED;
            int key = st * 4 + (l->stage & 3);
            if (key != l->last_state_written) {
                bbf_error e;
                memset(&e, 0, sizeof e);
                l->rec.state = st;
                if (st != BB_MA_JOB_QUEUED && !l->rec.started_ms) l->rec.started_ms = bbf_unix_ms();
                bbf_strlcpy(l->rec.stage, STAGES[l->stage & 3], sizeof l->rec.stage);
                if (bb_ma_job_put(rt->store, &l->rec, &e) == BBF_OK) l->last_state_written = key;
            }
        }
    }
    if (g_unload_pending && !bb_ma_pending() && rt->host) {   /* release model / media leases: nothing stays leased idle */
        bbf_error e;
        memset(&e, 0, sizeof e);
        bbf_host_unload_if_idle(rt->host, MOD_ASR, &e);       /* destroy() releases the model lease (account 3) */
        memset(&e, 0, sizeof e);
        bbf_host_unload_if_idle(rt->host, MOD_MEDIA, &e);
        /* the host refuses while its job accounts are still draining: retried on the next poll until both are unloaded */
        if (!bbf_host_is_loaded(rt->host, MOD_ASR) && !bbf_host_is_loaded(rt->host, MOD_MEDIA)) g_unload_pending = 0;
    }
    return bb_ma_pending();
}

int bb_ma_quiesce(const bb_ma_rt *rt, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    int i;
    for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 2) bb_mt_reader_cancel(&g_live[i].rd);
    while (bb_ma_poll(rt)) {
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_sleep_ms(5);
    }
    return BBF_OK;
}
