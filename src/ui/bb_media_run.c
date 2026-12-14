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
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_jobs.h"
#include "../core/bbf_admission.h"             /* BB-CORE-RA01: shared heavy-job admission (internal) */
#include "../core/bbf_admission_estimates.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"   /* BB-PRODUCT-I01: exact content item read */
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MOD_MEDIA "module.media"
#define MOD_ASR "module.asr"
#define MAX_LIVE 8

typedef struct tap { const bbf_pcm_source_v1 *inner; bbf_pcm_source_v1 outer; volatile int64_t frames; int64_t total; bbf_job *hj; } tap;

typedef struct live {
    int used, kind;                  /* 1 probe, 2 transcribe, 3 import (fingerprint + registration, I02 F3), 4 frame, 5 waveform */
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

/* I02 F3 import job: everything the worker touches is its own copy (a store handle belongs to the thread that opened
 * it; jobs open their own handle - bbf_storage.h) */
typedef struct ijob {
    live *l;
    char prov_id[37], path[1024], name[256], kind[8];
    char db[1100], user[1100], backups[1100], temp[1100], ws[37];
    bbf_scope sc;
    volatile int phase;              /* 1 fingerprint, 2 register */
    volatile double frac;
    uint64_t size;
    char sha[65], reg_sha[65], asset_id[37], content_id[37];
    char relink_id[37], expect_sha[65];   /* relink mode: the asset and the fingerprint it must keep */
    char target_cnt[37];             /* BB-PRODUCT-I01: attach to EXACTLY this live content item ("" = a new item) */
    int registered;
    char err[300];
} ijob;
static ijob g_ij[MAX_LIVE];
static int g_relink_rc = 1000;
static char g_relink_msg[300];
int bb_ma_relink_result(char *msg, size_t cap) { if (msg && cap) bbf_strlcpy(msg, g_relink_msg, cap); return g_relink_rc; }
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
static int slot_index(const live *l) { return (int)(l - g_live); }
static live *slot_new(void) { int i; for (i = 0; i < MAX_LIVE; i++) if (!g_live[i].used) { memset(&g_live[i], 0, sizeof g_live[i]); g_live[i].used = 1; return &g_live[i]; } return NULL; }
static live *slot_job(const char *job_id) { int i; for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 2 && !strcmp(g_live[i].rec.job_id, job_id)) return &g_live[i]; return NULL; }
static const char *STAGES[] = { "", "open", "decode", "transcribe" };

static volatile int g_selftest_hold_pm;   /* bb_ma__selftest_hold: 0 outside the engineering self-test */
void bb_ma__selftest_hold(int permille) { g_selftest_hold_pm = permille < 0 ? 0 : permille > 1000 ? 1000 : permille; }

static int tap_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    tap *t = (tap *)ctx;
    int rc;
    /* self-test hold point (see bb_media.h): the job stays RUNNING and its cancel (row Cancel, MA-END, shutdown) ends
     * the wait at once, so the hold never outlives the job's own cancellation */
    while (g_selftest_hold_pm > 0 && t->hj && t->total > 0 && t->frames * 1000 >= (int64_t)g_selftest_hold_pm * t->total &&
           !bbf_job_cancelled(t->hj))
        bbf_sleep_ms(10);
    rc = t->inner->read(t->inner->ctx, dst, max_frames, got);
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

/* parent directory, in place (either separator) */
static int up(char *p) {
    char *a = strrchr(p, '/'), *b = strrchr(p, '\\'), *c = a > b ? a : b;
    if (!c) return 0;
    *c = 0;
    return 1;
}
static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }
static int import_fn(bbf_job *hj, void *arg) {
    ijob *t = (ijob *)arg;
    bbf_file *f = NULL;
    bbf_error e;
    bbf_sha256_ctx c;
    uint8_t dig[32];
    unsigned char *buf;
    uint64_t done = 0;
    size_t got = 0;
    int rc;
    bbf_store *s;
    bbf_store_config cfg;
    memset(&e, 0, sizeof e);
    while (!t->l->go) bbf_sleep_ms(1);
    /* phase 1: fingerprint with real byte progress and cooperative cancel (1 MiB reads) */
    t->phase = 1;
    bbf_job_progress(hj, 0.0, "ma.stage.fingerprint");
    if ((rc = bbf_file_open(t->path, BBF_FILE_READ, 0, &f, &e)) != BBF_OK) { bbf_strlcpy(t->err, e.message, sizeof t->err); return rc; }
    bbf_file_size(f, &t->size);
    if (!(buf = (unsigned char *)malloc(1u << 20))) { bbf_file_close(f); return BBF_E_INTERNAL; }
    bbf_sha256_init(&c);
    for (;;) {
        if (bbf_job_cancelled(hj)) { rc = BBF_CANCELLED; break; }
        if ((rc = bbf_file_read(f, buf, 1u << 20, &got, &e)) != BBF_OK) { bbf_strlcpy(t->err, e.message, sizeof t->err); break; }
        if (!got) break;
        bbf_sha256_update(&c, buf, got);
        done += got;
        t->frac = t->size ? (double)done / (double)t->size : 1.0;
        bbf_job_progress(hj, t->frac, "ma.stage.fingerprint");
    }
    free(buf);
    bbf_file_close(f);
    if (rc != BBF_OK) return rc;
    if (done != t->size) { bbf_strlcpy(t->err, "the file changed size while it was being fingerprinted", sizeof t->err); return BBF_E_VERIFY; }
    bbf_sha256_final(&c, dig);
    bbf_hex_encode(dig, 32, t->sha);
    t->sha[64] = 0;
    if (bbf_job_cancelled(hj)) return BBF_CANCELLED;
    /* phase 2: registration on this job's own store handle; the registry reads the file again (no progress available,
     * not interruptible: a cancel takes effect when it returns) */
    t->phase = 2;
    t->frac = -1;
    bbf_job_progress(hj, 1.0, "ma.stage.register");
    BBF_STRUCT_INIT_HEADER(cfg, bbf_store_config, 1);
    cfg.user_root = t->user; cfg.backups_root = t->backups; cfg.temp_root = t->temp;
    if (!(s = bbf_store_open(&cfg, t->ws, &e))) { bbf_strlcpy(t->err, e.message, sizeof t->err); return e.code ? e.code : BBF_E_IO; }
    {
        char a[1100], b[1100];
        bbf_strlcpy(a, bbf_store_db_path(s), sizeof a); bbf_strlcpy(b, t->db, sizeof b);
        slashes(a); slashes(b);
        if (strcmp(a, b)) { bbf_store_close(s); bbf_strlcpy(t->err, "the workspace opened by the import job is not the open workspace", sizeof t->err); return BBF_E_STATE; }
    }
    if (t->relink_id[0]) {   /* relink: the new file must be the same bytes (identity), then the registry records the path */
        int r2;
        if (strcmp(t->sha, t->expect_sha)) { bbf_store_close(s); bbf_strlcpy(t->err, "the chosen file is not the same media (fingerprint differs)", sizeof t->err); return BBF_E_VERIFY; }
        r2 = bbf_asset_relink(s, &t->sc, t->relink_id, t->path, 0, &e);
        bbf_store_close(s);
        if (r2 != BBF_OK) { bbf_strlcpy(t->err, e.message, sizeof t->err); return r2; }
        t->registered = 1;
        bbf_strlcpy(t->asset_id, t->relink_id, sizeof t->asset_id);
        bbf_strlcpy(t->reg_sha, t->sha, sizeof t->reg_sha);
        return bbf_job_cancelled(hj) ? BBF_CANCELLED : BBF_OK;
    }
    {   /* the same bytes already in the library: not registered twice */
        bb_ma_asset *lst = (bb_ma_asset *)calloc(BB_MA_MAX_ASSETS, sizeof *lst);
        int n = lst ? bb_ma_assets_list(s, lst, BB_MA_MAX_ASSETS, &e) : 0, i, dup = 0;
        for (i = 0; i < n && i < BB_MA_MAX_ASSETS && !dup; i++)
            if (!bb_ma_asset_is_import(lst[i].state) && !strcmp(lst[i].sha256, t->sha)) { bbf_strlcpy(t->asset_id, lst[i].asset_id, sizeof t->asset_id); dup = 1; }
        free(lst);
        if (dup) { bbf_store_close(s); snprintf(t->err, sizeof t->err, "already in the library (same fingerprint)"); return BBF_E_CONFLICT; }
    }
    {
        int64_t rev;
        char *aj;
        cJSON *o;
        if (t->target_cnt[0]) {
            /* BB-PRODUCT-I01: the import was started from a content item: the asset is attached to that exact item, read
             * on the job's own handle in the job's scope. Deleted, another brand's or unknown: refused, never another item
             * and never a new one in its place. */
            char *cj = bbf_entity_get_json(s, &t->sc, "content_item", t->target_cnt, &e);
            cJSON *co = cj ? cJSON_Parse(cj) : NULL;
            const char *cid = co ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(co, "id")) : NULL;
            const cJSON *del = co ? cJSON_GetObjectItemCaseSensitive(co, "deleted_at") : NULL;
            if (!cj) rc = e.code ? e.code : BBF_E_IO;
            else if (!cid || strcmp(cid, t->target_cnt)) { rc = BBF_E_FORMAT; bbf_strlcpy(e.message, "content item read returned another id", sizeof e.message); }
            else if (cJSON_IsString(del)) { rc = BBF_E_STATE; bbf_strlcpy(e.message, "the content item is deleted", sizeof e.message); }
            else { rc = BBF_OK; bbf_strlcpy(t->content_id, t->target_cnt, sizeof t->content_id); }
            cJSON_Delete(co);
            bbf_free(cj);
        } else rc = bbf_content_create(s, &t->sc, t->name, t->content_id, &rev, &e);
        if (rc == BBF_OK) rc = bbf_asset_register(s, &t->sc, t->content_id, t->kind, t->path, t->asset_id, &e);
        if (rc != BBF_OK) { bbf_strlcpy(t->err, e.message, sizeof t->err); bbf_store_close(s); return rc; }
        t->registered = 1;
        aj = bbf_asset_get_json(s, &t->sc, t->asset_id, &e);
        o = aj ? cJSON_Parse(aj) : NULL;
        bbf_strlcpy(t->reg_sha, o ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "sha256")) : "", sizeof t->reg_sha);
        cJSON_Delete(o);
        bbf_free(aj);
    }
    bbf_store_close(s);
    /* the registry's fingerprint is the asset identity; it must be the bytes this job fingerprinted */
    if (strcmp(t->reg_sha, t->sha)) { bbf_strlcpy(t->err, "the file changed while it was being imported", sizeof t->err); return BBF_E_VERIFY; }
    if (bbf_job_cancelled(hj)) return BBF_CANCELLED;
    return BBF_OK;
}
/* ------------------------------------------------------------------ previews (I02 MEDIA-01/02) */
#define PV_MAX 24
static bb_ma_preview g_pv[PV_MAX];
static int g_pv_next;
typedef struct pjob {
    live *l;
    bb_ma_preview *pv;
    int64_t t_us, dur_us;
    /* results written by the worker, published to the cache on the UI thread */
    int fw, fh, sw, sh;
    int64_t pts_us;
    unsigned char *rgba;
    float peaks[BB_MA_PEAKS];
    int npeaks;
    double peak;
    int64_t start_us;
    volatile double frac;
} pjob;
static pjob g_pj[MAX_LIVE];
static bb_ma_preview *pv_slot(const char *id, int create) {
    int i;
    for (i = 0; i < PV_MAX; i++) if (!strcmp(g_pv[i].asset_id, id)) return &g_pv[i];
    if (!create) return NULL;
    i = g_pv_next++ % PV_MAX;                   /* oldest entry is reused (its frame buffer freed) */
    free(g_pv[i].rgba);
    memset(&g_pv[i], 0, sizeof g_pv[i]);
    bbf_strlcpy(g_pv[i].asset_id, id, sizeof g_pv[i].asset_id);
    return &g_pv[i];
}
static void put_px(const bbf_video_frame *f, int x, int y, unsigned char *o) {   /* RGBA8 source pixel */
    const uint8_t *p = f->planes[0] + (size_t)y * (size_t)f->strides[0] + (size_t)x * 4u;
    o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 255;
}
static int frame_fn(bbf_job *hj, void *arg) {
    pjob *t = (pjob *)arg;
    live *l = t->l;
    bbf_video_frame f;
    int rc, rot, ow, oh, x, y;
    double sc;
    while (!l->go) bbf_sleep_ms(1);
    bbf_job_progress(hj, 0.0, "ma.stage.open");
    if ((rc = bb_mt_reader_open(&l->rd, l->path, l->err, sizeof l->err)) != BBF_OK) goto out;
    if (t->t_us > 0) {
        bbf_time at;
        at.pts = t->t_us; at.timebase.num = 1; at.timebase.den = 1000000;
        if ((rc = l->media->seek(l->rd.r, at)) != BBF_OK) goto out;
    }
    memset(&f, 0, sizeof f);
    BBF_STRUCT_INIT_HEADER(f, bbf_video_frame, 1);
    if ((rc = l->media->read_video(l->rd.r, BBF_PIX_RGBA8, &f)) != BBF_OK) goto out;
    rot = f.rotation;
    t->sw = (rot == 90 || rot == 270) ? f.height : f.width;
    t->sh = (rot == 90 || rot == 270) ? f.width : f.height;
    sc = 960.0 / t->sw < 540.0 / t->sh ? 960.0 / t->sw : 540.0 / t->sh;
    if (sc > 1.0) sc = 1.0;
    ow = (int)(t->sw * sc); oh = (int)(t->sh * sc);
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    t->rgba = (unsigned char *)malloc((size_t)ow * (size_t)oh * 4u);
    if (t->rgba && f.planes[0]) {
        for (y = 0; y < oh; y++) for (x = 0; x < ow; x++) {   /* nearest sample, display orientation */
            int dx = (int)(x / sc), dy = (int)(y / sc), sx, sy;
            if (dx >= t->sw) dx = t->sw - 1;
            if (dy >= t->sh) dy = t->sh - 1;
            if (rot == 90) { sx = dy; sy = f.height - 1 - dx; }
            else if (rot == 180) { sx = f.width - 1 - dx; sy = f.height - 1 - dy; }
            else if (rot == 270) { sx = f.width - 1 - dy; sy = dx; }
            else { sx = dx; sy = dy; }
            put_px(&f, sx, sy, t->rgba + ((size_t)y * (size_t)ow + (size_t)x) * 4u);
        }
        t->fw = ow; t->fh = oh;
        t->pts_us = f.time.timebase.den > 0 ? f.time.pts * 1000000LL * f.time.timebase.num / f.time.timebase.den : -1;
    } else rc = BBF_E_INTERNAL;
    if (f.release) f.release(&f);
out:
    bb_mt_reader_close(&l->rd);
    if (*l->flag && rc != BBF_OK) rc = BBF_CANCELLED;
    l->rc = rc;
    return rc;
}
static int wave_fn(bbf_job *hj, void *arg) {
    pjob *t = (pjob *)arg;
    live *l = t->l;
    bb_mpcm *ad = NULL;
    bb_mpcm_config cfg;
    const bbf_pcm_source_v1 *src;
    float *buf = NULL;
    int64_t total, at = 0;
    int rc;
    double peak = 0;
    while (!l->go) bbf_sleep_ms(1);
    bbf_job_progress(hj, 0.0, "ma.stage.waveform");
    if ((rc = bb_mt_reader_open(&l->rd, l->path, l->err, sizeof l->err)) != BBF_OK) goto out;
    bb_mpcm_config_init(&cfg);
    cfg.duration_us = t->dur_us > 0 ? t->dur_us : -1;
    cfg.cancel = l->flag;
    if ((rc = bb_mpcm_open(l->media, l->rd.r, &cfg, &ad, l->err, sizeof l->err)) != BBF_OK) goto out;
    src = bb_mpcm_source(ad);
    total = src->total_frames;
    t->start_us = src->start_us;
    if (total <= 0) { rc = BBF_E_UNSUPPORTED; bbf_strlcpy(l->err, "length unknown: no waveform", sizeof l->err); goto out; }
    t->npeaks = BB_MA_PEAKS;
    if (!(buf = (float *)malloc(16000 * sizeof *buf))) { rc = BBF_E_INTERNAL; goto out; }
    for (;;) {
        uint32_t got = 0, i;
        if (*l->flag) { rc = BBF_CANCELLED; break; }
        rc = src->read(src->ctx, buf, 16000, &got);
        if (rc == BBF_E_NOT_FOUND) { rc = BBF_OK; break; }   /* end of stream */
        if (rc != BBF_OK || !got) break;
        for (i = 0; i < got; i++) {
            float v = buf[i] < 0 ? -buf[i] : buf[i];
            int64_t b = (at + i) * BB_MA_PEAKS / total;
            if (b >= BB_MA_PEAKS) b = BB_MA_PEAKS - 1;
            if (v > t->peaks[b]) t->peaks[b] = v;
            if (v > peak) peak = v;
        }
        at += got;
        t->frac = at >= total ? 1.0 : (double)at / (double)total;
        bbf_job_progress(hj, t->frac, "ma.stage.waveform");
    }
    t->peak = peak;
out:
    free(buf);
    if (ad) bb_mpcm_close(ad);
    bb_mt_reader_close(&l->rd);
    if (*l->flag && rc != BBF_OK) rc = BBF_CANCELLED;
    l->rc = rc;
    return rc;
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
/* PRV-R04: only the packages the operation needs (BB_MA_NEED_*) decide; an import never needs module.asr */
static int deps_ok(const bb_ma_rt *rt, int deep, unsigned need, bb_ma_dep d[BB_MA_DEP_COUNT], bbf_error *err) {
    bb_ma_dep tmp[BB_MA_DEP_COUNT], *x = d ? d : tmp;
    bb_ma_deps_check(rt->pm, deep, x);
    return bb_ma_deps_bad_for(x, need) ? bbf_err(err, BBF_E_UNAVAILABLE, "media", "required packages are not the exact verified versions") : BBF_OK;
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
/* the probe of a registered asset (host job, owner module.media) - unchanged from I01 */
static int start_probe(const bb_ma_rt *rt, const bb_ma_asset *a, bbf_error *err) {
    live *l;
    int rc;
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    l->kind = 1;
    bbf_strlcpy(l->asset_id, a->asset_id, sizeof l->asset_id);
    bbf_strlcpy(l->path, a->path, sizeof l->path);
    l->host = rt->host;
    if ((rc = engines(rt, &l->media, &l->minst, 0, err)) != BBF_OK) { l->used = 0; return rc; }
    l->hj = bbf_host_submit(rt->host, MOD_MEDIA, "ma.job.probe", probe_fn, l, err);
    if (!l->hj) { l->used = 0; return err && err->code ? err->code : BBF_E_STATE; }
    l->go = 1;
    return BBF_OK;
}

static int import_start(const bb_ma_rt *rt, const char *path, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], const char *relink_id,
                        const char *expect_sha, const char *target_cnt, bbf_error *err) {
    bb_ma_asset a;
    live *l;
    ijob *t;
    int rc;
    init_once();
    if (out_asset_id) out_asset_id[0] = 0;
    if (!rt || !rt->store || !rt->sc || !path || !path[0]) return bbf_err(err, BBF_E_ARG, "media", "import");
    if (!rt->jobs) return bbf_err(err, BBF_E_UNAVAILABLE, "media", "no job pool in this run");
    if ((rc = deps_ok(rt, 0, BB_MA_NEED_IMPORT, deps, err)) != BBF_OK) return rc;
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    t = &g_ij[slot_index(l)];
    memset(t, 0, sizeof *t);
    t->l = l;
    l->kind = 3;
    if (relink_id) { bbf_strlcpy(t->relink_id, relink_id, sizeof t->relink_id); bbf_strlcpy(t->expect_sha, expect_sha ? expect_sha : "", sizeof t->expect_sha); }
    if (target_cnt && target_cnt[0]) bbf_strlcpy(t->target_cnt, target_cnt, sizeof t->target_cnt);
    bbf_strlcpy(t->path, path, sizeof t->path);
    bbf_strlcpy(t->name, base_name(path), sizeof t->name);
    bbf_strlcpy(t->kind, asset_kind(path), sizeof t->kind);
    t->sc = *rt->sc;
    bbf_strlcpy(t->ws, rt->sc->workspace_id, sizeof t->ws);
    /* the job's own handle opens the same workspace: <user_root>/workspaces/<id>/<db> -> user_root; backups and temp
     * are the user root's siblings (bbf_paths layout); the job verifies it reached the same database file */
    bbf_strlcpy(t->db, bbf_store_db_path(rt->store), sizeof t->db);
    bbf_strlcpy(t->user, t->db, sizeof t->user);
    if (!(up(t->user) && up(t->user) && up(t->user))) { l->used = 0; return bbf_err(err, BBF_E_STATE, "media", "workspace location not recognised"); }
    bbf_strlcpy(t->backups, t->user, sizeof t->backups);
    if (!up(t->backups)) { l->used = 0; return bbf_err(err, BBF_E_STATE, "media", "workspace location not recognised"); }
    bbf_strlcpy(t->temp, t->backups, sizeof t->temp);
    if (bbf_path_join(t->backups, sizeof t->backups, t->temp, "backups") != BBF_OK) { l->used = 0; return bbf_err(err, BBF_E_ARG, "media", "path"); }
    { char base[1100]; bbf_strlcpy(base, t->temp, sizeof base); if (bbf_path_join(t->temp, sizeof t->temp, base, "temp") != BBF_OK) { l->used = 0; return bbf_err(err, BBF_E_ARG, "media", "path"); } }
    /* the provisional record first: an import in progress is visible as such and never as an asset */
    memset(&a, 0, sizeof a);
    if ((rc = bbf_uuid_v4(a.asset_id)) != BBF_OK) { l->used = 0; return bbf_err(err, rc, "media", "uuid"); }
    bbf_strlcpy(t->prov_id, a.asset_id, sizeof t->prov_id);
    bbf_strlcpy(l->asset_id, a.asset_id, sizeof l->asset_id);
    bbf_strlcpy(a.name, t->name, sizeof a.name);
    bbf_strlcpy(a.path, path, sizeof a.path);
    a.state = BB_MA_ASSET_IMPORTING;
    a.audio_stream = -1;
    a.duration_us = a.size = -1;
    a.imported_ms = bbf_unix_ms();
    a.probe_rc = 1000;
    bbf_strlcpy(a.content_id, t->target_cnt, sizeof a.content_id);   /* I01: shown under the item it is for while it imports */
    if ((rc = bb_ma_asset_put(rt->store, &a, err)) != BBF_OK) { l->used = 0; return rc; }
    l->hj = bbf_job_submit((bbf_jobs *)rt->jobs, "module.media", "ma.job.import", import_fn, t, err);
    if (!l->hj) {
        a.state = BB_MA_ASSET_IMPORT_FAILED;
        a.probe_rc = err && err->code ? err->code : BBF_E_STATE;
        bb_ma_asset_put(rt->store, &a, NULL);
        l->used = 0;
        return a.probe_rc;
    }
    l->flag = bbf_job_cancel_flag(l->hj);
    if (out_asset_id) bbf_strlcpy(out_asset_id, a.asset_id, 37);
    l->go = 1;
    return BBF_OK;
}
int bb_ma_import(const bb_ma_rt *rt, const char *path, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], bbf_error *err) {
    return import_start(rt, path, out_asset_id, deps, NULL, NULL, NULL, err);
}
int bb_ma_import_into(const bb_ma_rt *rt, const char *path, const char *content_id, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], bbf_error *err) {
    if (out_asset_id) out_asset_id[0] = 0;
    if (!content_id || !content_id[0]) return bb_ma_import(rt, path, out_asset_id, deps, err);
    if (strlen(content_id) != 36) return bbf_err(err, BBF_E_ARG, "media", "content id is not a canonical UUID");
    return import_start(rt, path, out_asset_id, deps, NULL, NULL, content_id, err);
}
static struct { char prov[37], real[37]; } g_resolved[16];
static int g_resolved_n;
static void resolved_add(const char *prov, const char *real) {
    int k = g_resolved_n++ % 16;
    bbf_strlcpy(g_resolved[k].prov, prov, sizeof g_resolved[k].prov);
    bbf_strlcpy(g_resolved[k].real, real, sizeof g_resolved[k].real);
}
int bb_ma_import_resolve(const char *prov, char out[37]) {
    int i;
    if (out) out[0] = 0;
    if (!prov) return BBF_E_ARG;
    for (i = 0; i < 16; i++) if (!strcmp(g_resolved[i].prov, prov) && g_resolved[i].real[0]) { if (out) bbf_strlcpy(out, g_resolved[i].real, 37); return BBF_OK; }
    return BBF_E_NOT_FOUND;
}
int bb_ma_relink(const bb_ma_rt *rt, const char *asset_id, const char *new_path, bbf_error *err) {
    bb_ma_asset a;
    live *l;
    ijob *t;
    int rc;
    char pid[37];
    bb_ma_dep d[BB_MA_DEP_COUNT];
    if (!rt || !rt->store || !asset_id || !new_path || !new_path[0]) return bbf_err(err, BBF_E_ARG, "media", "relink");
    if ((rc = bb_ma_asset_get(rt->store, asset_id, &a, err)) != BBF_OK) return rc;
    if (bb_ma_asset_is_import(a.state)) return bbf_err(err, BBF_E_STATE, "media", "not an imported asset");
    (void)l; (void)t;
    g_relink_rc = 1000; g_relink_msg[0] = 0;
    return import_start(rt, new_path, pid, d, asset_id, a.sha256, NULL, err);   /* the import job in relink mode */
}
static live *slot_import(const char *prov) { int i; for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 3 && !strcmp(g_live[i].asset_id, prov)) return &g_live[i]; return NULL; }
double bb_ma_import_progress(const char *prov, char *stage, size_t cap) {
    live *l = prov ? slot_import(prov) : NULL;
    ijob *t = l ? &g_ij[slot_index(l)] : NULL;
    if (stage && cap) stage[0] = 0;
    if (!t) return -1;
    if (stage && cap) bbf_strlcpy(stage, t->phase == 2 ? "ma.stage.register" : "ma.stage.fingerprint", cap);
    return t->phase == 1 ? t->frac : -1;
}
int bb_ma_import_cancel(const char *prov) {
    live *l = prov ? slot_import(prov) : NULL;
    if (!l || !l->hj) return BBF_E_NOT_FOUND;
    bbf_job_cancel(l->hj);
    return BBF_OK;
}
static int preview_start(const bb_ma_rt *rt, const char *asset_id, int kind, int64_t t_us, bbf_error *err) {
    bb_ma_asset a;
    bb_ma_preview *pv;
    live *l;
    pjob *t;
    int rc, i;
    init_once();
    if (!rt || !rt->store || !asset_id) return bbf_err(err, BBF_E_ARG, "media", "preview");
    for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == kind && !strcmp(g_live[i].asset_id, asset_id)) return bbf_err(err, BBF_E_BUSY, "media", "preview running");
    if ((rc = bb_ma_asset_get(rt->store, asset_id, &a, err)) != BBF_OK) return rc;
    if (kind == 4 && !a.has_video) return bbf_err(err, BBF_E_UNSUPPORTED, "media", "no video stream");
    if (kind == 5 && a.audio_stream < 0) return bbf_err(err, BBF_E_UNSUPPORTED, "media", "no audio stream");
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    t = &g_pj[slot_index(l)];
    memset(t, 0, sizeof *t);
    t->l = l;
    t->t_us = t_us;
    t->dur_us = a.duration_us;
    pv = pv_slot(asset_id, 1);
    t->pv = pv;
    l->kind = kind;
    bbf_strlcpy(l->asset_id, asset_id, sizeof l->asset_id);
    bbf_strlcpy(l->path, a.path, sizeof l->path);
    l->host = rt->host;
    if ((rc = engines(rt, &l->media, &l->minst, 0, err)) != BBF_OK) { l->used = 0; return rc; }
    l->hj = bbf_host_submit(rt->host, MOD_MEDIA, kind == 4 ? "ma.job.frame" : "ma.job.waveform", kind == 4 ? frame_fn : wave_fn, t, err);
    if (!l->hj) { l->used = 0; return err && err->code ? err->code : BBF_E_STATE; }
    l->flag = bbf_job_cancel_flag(l->hj);
    if ((rc = bb_mt_reader_init(&l->rd, rt->host, l->media, l->minst, l->hj, l->flag)) != BBF_OK) {
        bbf_job_cancel(l->hj); l->go = 1; return bbf_err(err, rc, "media", "reader");
    }
    if (kind == 4) { pv->frame_state = 1; pv->frame_req_us = t_us; }
    else { pv->wave_state = 1; pv->wave_frac = 0; }
    l->go = 1;
    return BBF_OK;
}
int bb_ma_preview_frame(const bb_ma_rt *rt, const char *asset_id, int64_t t_us, bbf_error *err) { return preview_start(rt, asset_id, 4, t_us, err); }
int bb_ma_preview_waveform(const bb_ma_rt *rt, const char *asset_id, bbf_error *err) { return preview_start(rt, asset_id, 5, -1, err); }
const bb_ma_preview *bb_ma_preview_get(const char *asset_id) {
    bb_ma_preview *pv = asset_id ? pv_slot(asset_id, 0) : NULL;
    int i;
    if (pv && pv->wave_state == 1)   /* live progress */
        for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 5 && !strcmp(g_live[i].asset_id, asset_id)) pv->wave_frac = g_pj[i].frac;
    return pv;
}
void bb_ma_preview_cancel(const char *asset_id) {
    int i;
    for (i = 0; i < MAX_LIVE; i++)
        if (g_live[i].used && (g_live[i].kind == 4 || g_live[i].kind == 5) && asset_id && !strcmp(g_live[i].asset_id, asset_id) && g_live[i].hj) {
            bbf_job_cancel(g_live[i].hj);
            bb_mt_reader_cancel(&g_live[i].rd);
        }
}
static void finish_preview(live *l) {
    pjob *t = &g_pj[slot_index(l)];
    bb_ma_preview *pv = t->pv;
    int jr = bbf_job_result(l->hj);
    int st = jr == BBF_OK ? 2 : jr == BBF_CANCELLED ? 4 : 3;
    if (pv && !strcmp(pv->asset_id, l->asset_id)) {
        if (l->kind == 4) {
            pv->frame_state = st;
            pv->frame_rc = jr;
            if (jr == BBF_OK && t->rgba) {
                free(pv->rgba);
                pv->rgba = t->rgba; t->rgba = NULL;
                pv->fw = t->fw; pv->fh = t->fh; pv->src_w = t->sw; pv->src_h = t->sh;
                pv->frame_pts_us = t->pts_us;
                pv->frame_seq++;
            }
        } else {
            pv->wave_state = st;
            pv->wave_rc = jr;
            if (jr == BBF_OK) {
                memcpy(pv->peaks, t->peaks, sizeof pv->peaks);
                pv->npeaks = t->npeaks;
                pv->peak_dbfs = t->peak > 0 ? 20.0 * log10(t->peak) : -200.0;
                pv->wave_start_us = t->start_us;
                pv->wave_dur_us = t->dur_us;
                pv->wave_frac = 1.0;
            }
        }
    }
    free(t->rgba); t->rgba = NULL;
    bb_mt_reader_free(&l->rd);
    bbf_job_release(l->hj);
    l->used = 0;
    g_unload_pending = 1;
}
static void finish_import(const bb_ma_rt *rt, live *l) {
    ijob *t = &g_ij[slot_index(l)];
    int jr = bbf_job_result(l->hj);
    bb_ma_asset p, a;
    bbf_error e;
    memset(&e, 0, sizeof e);
    bb_ma_asset_get(rt->store, t->prov_id, &p, &e);
    if (t->relink_id[0]) {   /* relink: the provisional record only showed progress; the asset keeps its identity */
        bb_ma_asset ra;
        if (jr == BBF_OK && bb_ma_asset_get(rt->store, t->relink_id, &ra, &e) == BBF_OK) { bbf_strlcpy(ra.path, t->path, sizeof ra.path); bb_ma_asset_put(rt->store, &ra, &e); }
        g_relink_rc = jr;
        bbf_strlcpy(g_relink_msg, t->err, sizeof g_relink_msg);
        bb_ma_asset_remove_record(rt->store, t->prov_id, &e);
        bbf_job_release(l->hj);
        l->used = 0;
        return;
    }
    if (jr == BBF_OK && t->registered) {
        /* the real asset record replaces the provisional one; then the probe decides whether it is usable */
        memset(&a, 0, sizeof a);
        bbf_strlcpy(a.asset_id, t->asset_id, sizeof a.asset_id);
        bbf_strlcpy(a.content_id, t->content_id, sizeof a.content_id);
        bbf_strlcpy(a.sha256, t->reg_sha, sizeof a.sha256);
        bbf_strlcpy(a.name, t->name, sizeof a.name);
        bbf_strlcpy(a.path, t->path, sizeof a.path);
        a.state = BB_MA_ASSET_PROBING;
        a.audio_stream = -1;
        a.duration_us = -1;
        a.size = (int64_t)t->size;
        a.imported_ms = p.imported_ms ? p.imported_ms : bbf_unix_ms();
        a.probe_rc = 1000;
        if (bb_ma_asset_put(rt->store, &a, &e) == BBF_OK) {
            memset(&e, 0, sizeof e);
            bb_ma_asset_remove_record(rt->store, t->prov_id, &e);
            resolved_add(t->prov_id, a.asset_id);
            bbf_job_release(l->hj);
            l->used = 0;
            memset(&e, 0, sizeof e);
            if (start_probe(rt, &a, &e) != BBF_OK) { a.state = BB_MA_ASSET_PROBE_FAILED; a.probe_rc = e.code; bb_ma_asset_put(rt->store, &a, NULL); }
            return;
        }
        jr = e.code ? e.code : BBF_E_DB;
    }
    /* not imported: the provisional record says why; a registry row made before a late cancel is never listed */
    p.state = jr == BBF_CANCELLED ? BB_MA_ASSET_IMPORT_CANCELLED : BB_MA_ASSET_IMPORT_FAILED;
    p.probe_rc = jr;
    if (t->sha[0]) bbf_strlcpy(p.sha256, t->sha, sizeof p.sha256);
    if (jr == BBF_E_CONFLICT && t->asset_id[0]) bbf_strlcpy(p.dup_of, t->asset_id, sizeof p.dup_of);   /* the existing asset */
    bbf_strlcpy(p.codec, "", sizeof p.codec);
    bb_ma_asset_put(rt->store, &p, &e);
    bbf_job_release(l->hj);
    l->used = 0;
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
    if ((rc = deps_ok(rt, 1, BB_MA_NEED_TRANSCRIBE, NULL, err)) != BBF_OK) return rc;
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
    {   /* BB-CORE-RA01 (RA-1/RA-2): admission BEFORE the engines are loaded (the ASR model is heavy): memory against the
         * OS figure and every other in-flight heavy job; the job also takes a module.asr running slot (signed
         * max_concurrent_jobs 1: a second transcription waits QUEUED). The pinned model stays resident in module.asr
         * after the job (retained session) until bb_ma_poll's idle unload. A refusal is a failed record + a Job Center
         * row (adm.refused.*), never a silent queue or a substitute. */
        bbf_adm_request aq;
        bbf_adm_ticket *tk = NULL;
        int why = 0;
        memset(&aq, 0, sizeof aq);
        aq.abi = 1; aq.size = (uint32_t)sizeof aq;
        aq.klass = "asr";
        aq.mem_mib = BBF_ADM_EST_ASR_TRANSCRIBE_MIB;
        aq.also_modules[0] = MOD_ASR;
        aq.retain_module = MOD_ASR;
        aq.retain_key = BBF_ADM_KEY_ASR_MODEL;
        aq.refusal_title = "ma.job.transcribe";
        if ((rc = bbf_adm_reserve(rt->host, MOD_MEDIA, &aq, &tk, &why, err)) != BBF_OK) goto refused;
        if ((rc = engines(rt, &l->media, &l->minst, 1, err)) != BBF_OK) { bbf_adm_ticket_drop(tk); goto refused; }
        l->hj = bbf_host_submit_admitted(rt->host, &tk, "ma.job.transcribe", transcribe_fn, t, err);   /* consumes tk */
    }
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

#define PC_MAX 32
static struct { char path[1024]; int state; bb_ma_asset facts; } g_pc[PC_MAX];
static int g_pc_next;
static int pc_find(const char *path) { int i; for (i = 0; i < PC_MAX; i++) if (g_pc[i].path[0] && !strcmp(g_pc[i].path, path)) return i; return -1; }
int bb_ma_precheck(const bb_ma_rt *rt, const char *path, bbf_error *err) {
    live *l;
    int k, rc;
    init_once();
    if (!rt || !path || !path[0]) return bbf_err(err, BBF_E_ARG, "media", "precheck");
    if ((k = pc_find(path)) >= 0 && g_pc[k].state) return BBF_OK;
    if (k < 0) { k = g_pc_next++ % PC_MAX; memset(&g_pc[k], 0, sizeof g_pc[k]); bbf_strlcpy(g_pc[k].path, path, sizeof g_pc[k].path); }
    if (!(l = slot_new())) return bbf_err(err, BBF_E_BUSY, "media", "too many media jobs");
    l->kind = 7;
    bbf_strlcpy(l->path, path, sizeof l->path);
    l->host = rt->host;
    if ((rc = engines(rt, &l->media, &l->minst, 0, err)) != BBF_OK) { l->used = 0; return rc; }
    l->hj = bbf_host_submit(rt->host, MOD_MEDIA, "ma.job.probe", probe_fn, l, err);
    if (!l->hj) { l->used = 0; return err && err->code ? err->code : BBF_E_STATE; }
    g_pc[k].state = 1;
    l->go = 1;
    return BBF_OK;
}
int bb_ma_precheck_get(const char *path, bb_ma_asset *facts) {
    int k = path ? pc_find(path) : -1;
    if (k < 0) return 0;
    if (facts) *facts = g_pc[k].facts;
    return g_pc[k].state;
}
static void finish_precheck(live *l) {
    int k = pc_find(l->path), jr = bbf_job_result(l->hj);
    if (k >= 0) {
        bb_ma_asset a;
        memset(&a, 0, sizeof a);
        if (jr == BBF_OK && l->probe && bb_ma_asset_from_probe(l->probe, &a) == BBF_OK) g_pc[k].state = 2;
        else g_pc[k].state = jr == BBF_OK && a.state == BB_MA_ASSET_UNSUPPORTED ? 3 : 4;
        g_pc[k].facts = a;
    }
    bbf_free(l->probe);
    bbf_job_release(l->hj);
    l->used = 0;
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

int bb_ma_host_job_name(uint64_t host_job_id, char *name, size_t cap) {   /* OV-03: the asset a transcription row is for */
    int i;
    if (name && cap) name[0] = 0;
    for (i = 0; i < MAX_LIVE; i++) if (g_live[i].used && g_live[i].kind == 2 && g_live[i].rec.host_job_id == host_job_id && host_job_id) {
        if (name && cap) bbf_strlcpy(name, g_live[i].rec.asset_name, cap);
        return 1;
    }
    return 0;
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
            if (l->kind == 1) finish_probe(rt, l); else if (l->kind == 3) finish_import(rt, l); else if (l->kind == 7) finish_precheck(l); else if (l->kind >= 4) finish_preview(l); else finish_transcribe(rt, l);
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
    for (i = 0; i < MAX_LIVE; i++) {
        if (g_live[i].used && g_live[i].kind == 2) bb_mt_reader_cancel(&g_live[i].rd);
        if (g_live[i].used && g_live[i].kind == 3 && g_live[i].hj) bbf_job_cancel(g_live[i].hj);
    }
    while (bb_ma_poll(rt)) {
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_sleep_ms(5);
    }
    return BBF_OK;
}
