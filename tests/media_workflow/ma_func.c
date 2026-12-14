/* PH06-MA-I01 functional suite on the REAL product path (Windows x64 CI): the real package manager (engineering test
 * trust) importing the EXACT issued package bytes, the real trust gate, the real host and job pool, the real workspace
 * storage, and the product's own Media workflow code (bb_media_core.c + bb_media_run.c) driving media@1 and asr@1.
 * No engine, package or record is mocked.
 *
 *   ma_func run   --root R --pins PINS --dist D [--dist D2 ...] --fx FX --out REPORT.json
 *   ma_func crash --root R --pins PINS --fx FX            (child: starts a long job and dies without cleanup)
 *
 * Cases (each prints PASS/FAIL; the report lists every case with its evidence):
 *   F01 deps before install (MISSING), after import of the issued bytes (OK, deep-verified, exact manifest digests)
 *   F02 import: WAV + mixed-direction name READY with probe facts; video_only.mp4 UNSUPPORTED; unsupported refused
 *   F03 transcription fa: SUCCEEDED, transcript document stored, absolute times (+12.345 s source), pins + provenance,
 *       confidence nulls preserved from the engine output, model package id/version/manifest sha in the record
 *   F04 per-job cancel during open, decode and transcribe: CANCELLED (not failed), no transcript, leases released
 *   F05 restart recovery: a child process dies mid-transcription; reopen -> INTERRUPTED (not resubmitted); explicit
 *       retry -> SUCCEEDED with retry_of
 *   F06 model removal while leased: BBF_E_BUSY during the job; removal after the job; same exact pin -> NOT_FOUND
 *   F07 stale pins: other manifest digest -> VERIFY; uninstalled version -> NOT_FOUND; changed source -> VERIFY
 *   F08 handoff: exported blueberry.transcript.v1 == stored body (ids, times, confidence); re-transcription makes a
 *       new document and leaves the first unchanged */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_media.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "pkg_fixture.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf_check.h"
#include "cJSON.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

typedef struct opts { const char *mode, *root, *pins, *fx, *out, *dist[8]; int ndist; } opts;
typedef struct ctx {
    bbf_pkgmgr *pm; bbf_trust_gate gate; bbf_jobs *js; bbf_host *h;
    bbf_store_config scfg; bbf_store *s; bbf_scope sc; char ws[37], brand[37], user[1100], backups[1100], temp[1100];
    bb_ma_rt rt;
} ctx;

static cJSON *g_rep;
static void rep(const char *id, int pass, const char *fmt, ...) BBF_PRINTF(3, 4);
static void rep(const char *id, int pass, const char *fmt, ...) {
    char b[2048];
    va_list ap;
    cJSON *o = cJSON_CreateObject();
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "verdict", pass ? "PASS" : "FAIL");
    cJSON_AddStringToObject(o, "evidence", b);
    cJSON_AddItemToArray(g_rep, o);
    printf("%s %s %s\n", pass ? "PASS" : "FAIL", id, b);
    CHECK(pass);
}

static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static int add_keys(bbf_pkgmgr *pm, const char *pins) {
    char *d = NULL;
    size_t n = 0;
    cJSON *j, *k;
    if (bbf_read_file(pins, &d, &n) != BBF_OK || !(j = cJSON_ParseWithLength(d, n))) { bbf_free(d); return BBF_E_IO; }
    cJSON_ArrayForEach(k, cJSON_GetObjectItemCaseSensitive(j, "test_keys")) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        bbf_pkg_trust_add(pm, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "key_id")),
                          cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "public_key_hex")),
                          cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "allow")), &e);
    }
    cJSON_Delete(j);
    bbf_free(d);
    return BBF_OK;
}
static int open_ctx(ctx *c, const opts *o, int fresh_ws) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_host_config hc;
    memset(&e, 0, sizeof e);
    memset(c, 0, sizeof *c);
    if (!(c->pm = fx_open(o->root, &e))) { printf("pm: %s\n", e.message); return 0; }
    {   /* storage side of the registry binding, as bbf_app does it (CR-003 §6 step 2: bbf_pkgreg_bind_storage on the
         * packages root); without it every package pin is refused */
        char pk[1100];
        snprintf(pk, sizeof pk, "%s/packages", o->root);
        if (bbf_pkgreg_bind_storage(pk, &e) != BBF_OK) printf("pkgreg bind: %s\n", e.message);
    }
    add_keys(c->pm, o->pins);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 3;
    if (!(c->js = bbf_jobs_new(&jc, &e))) return 0;
    if (bbf_pkg_trust_gate(c->pm, &c->gate, &e) != BBF_OK) return 0;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = c->js; hc.trust = &c->gate; hc.locale = "fa";
    if (!(c->h = bbf_host_new(&hc, &e))) return 0;
    bbf_pkg_set_loaded_query(c->pm, is_loaded_cb, c->h);
    bbf_host_declare(c->h, "module.media", "module.media", NULL);
    bbf_host_declare(c->h, "module.asr", "module.asr", NULL);
    bbf_host_refresh(c->h);
    snprintf(c->user, sizeof c->user, "%s/user", o->root);
    snprintf(c->backups, sizeof c->backups, "%s/backups", o->root);
    snprintf(c->temp, sizeof c->temp, "%s/temp", o->root);
    BBF_STRUCT_INIT_HEADER(c->scfg, bbf_store_config, 1);
    c->scfg.user_root = c->user; c->scfg.backups_root = c->backups; c->scfg.temp_root = c->temp;
    {
        char wsf[1200], *id = NULL;
        size_t n;
        snprintf(wsf, sizeof wsf, "%s/ma_ws.txt", o->root);
        if (!fresh_ws && bbf_read_file(wsf, &id, &n) == BBF_OK && id && n >= 73) {
            memcpy(c->ws, id, 36); memcpy(c->brand, id + 37, 36);
            bbf_free(id);
            if (!(c->s = bbf_store_open(&c->scfg, c->ws, &e))) return 0;
        } else {
            char both[80];
            bbf_free(id);
            if (bbf_store_create_workspace(&c->scfg, "\xd8\xb1\xd8\xb3\xd8\xa7\xd9\x86\xd9\x87 Media", c->ws, &e)) return 0;
            if (!(c->s = bbf_store_open(&c->scfg, c->ws, &e))) return 0;
            if (bbf_brand_create(c->s, "\xd8\xa8\xd8\xb1\xd9\x86\xd8\xaf", "fa", c->brand, &e)) return 0;
            snprintf(both, sizeof both, "%s\n%s\n", c->ws, c->brand);
            {   /* the product's own last-selection setting ("app.workspace" = "<ws>|<brand>", bbf_app_workspace_open writes
                 * it): the product window of the self-test reopens this workspace through its switch path */
                bbf_settings *st = bbf_settings_open(c->user, &e);
                char sel[80];
                snprintf(sel, sizeof sel, "%s|%s", c->ws, c->brand);
                if (st) { bbf_settings_set(st, "app.workspace", sel, &e); bbf_settings_close(st); }
                printf("last selection %s: %s\n", sel, st ? "set" : e.message);
            }
            bbf_write_file_atomic(wsf, both, strlen(both));
        }
        if (bbf_scope_for(c->s, c->brand, &c->sc, &e)) return 0;
    }
    c->rt.host = c->h; c->rt.jobs = c->js; c->rt.pm = c->pm; c->rt.store = c->s; c->rt.sc = &c->sc;
    return 1;
}
static void close_ctx(ctx *c) {
    bb_ma_quiesce(&c->rt, 30000);
    if (c->s) bbf_store_close(c->s);
    if (c->h) bbf_host_free(c->h);
    if (c->js) bbf_jobs_free(c->js);
    if (c->pm) bbf_pkg_close(c->pm);
}
static int wait_idle(ctx *c, int ms) {
    double until = bbf_now() + ms / 1000.0;
    while (bb_ma_poll(&c->rt)) { if (bbf_now() > until) return 0; bbf_sleep_ms(5); }
    return 1;
}
static int import_issued(ctx *c, const opts *o, cJSON *ev) {
    static const char *const ORDER[][2] = { { "runtime.ffmpeg-min", "8.1.4-bb.4" }, { "module.media", "1.1.1" }, { "module.asr", "1.1.0" },
                                            { "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0" }, { "bb.asr.fa.tinyasr-en-fa", "2026.12.5" } };
    size_t k;
    int i, ok = 0;
    for (k = 0; k < sizeof ORDER / sizeof ORDER[0]; k++)
        for (i = 0; i < o->ndist; i++) {
            char dir[1200], probe[1300];
            bbf_error e;
            FILE *f;
            int rc;
            snprintf(dir, sizeof dir, "%s/packages/%s", o->dist[i], ORDER[k][0]);
            snprintf(probe, sizeof probe, "%s/%s-%s.manifest.json", dir, ORDER[k][0], ORDER[k][1]);
            if (!(f = fopen(probe, "rb"))) continue;
            fclose(f);
            memset(&e, 0, sizeof e);
            rc = bbf_pkg_import(c->pm, dir, ORDER[k][0], ORDER[k][1], NULL, &e);
            { char b[1200]; snprintf(b, sizeof b, "%s@%s %s %s", ORDER[k][0], ORDER[k][1], bbf_status_name(rc), e.message); cJSON_AddItemToArray(ev, cJSON_CreateString(b)); }
            if (rc == BBF_OK) ok++;
        }
    bbf_host_refresh(c->h);
    return ok;
}
static const bb_ma_model_decl *model(int i) { const bb_ma_model_decl *d; bb_ma_model_decls(&d); return &d[i]; }
static int run_job(ctx *c, const char *asset, const char *lang, const bb_ma_pin *pin, const char *retry_of, bb_ma_job *out, int ms) {
    char jid[37];
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    rc = bb_ma_transcribe(&c->rt, asset, lang, pin, retry_of, jid, &e);
    if (rc != BBF_OK) { printf("transcribe refused: %s %s\n", bbf_status_name(rc), e.message); if (out && jid[0]) bb_ma_job_get(c->s, jid, out, &e); return rc; }
    wait_idle(c, ms);
    return out ? bb_ma_job_get(c->s, jid, out, &e) : BBF_OK;
}
static int import_file(ctx *c, const char *path, char aid[37], bb_ma_asset *a) {
    bbf_error e;
    bb_ma_dep d[BB_MA_DEP_COUNT];
    int rc;
    memset(&e, 0, sizeof e);
    rc = bb_ma_import(&c->rt, path, aid, d, &e);
    if (rc != BBF_OK) { printf("import: %s %s\n", bbf_status_name(rc), e.message); return rc; }
    wait_idle(c, 60000);
    /* I02: the import returns a provisional record id; the completed import resolves to the registry's asset id */
    { char real[37]; if (bb_ma_import_resolve(aid, real) == BBF_OK) bbf_strlcpy(aid, real, 37); }
    rc = bb_ma_asset_get(c->s, aid, a, &e);
    /* the same bytes are already in the library (I02: no duplicate registration): use that asset */
    if (rc == BBF_OK && a->state == BB_MA_ASSET_IMPORT_FAILED && a->probe_rc == BBF_E_CONFLICT && a->dup_of[0]) {
        bbf_strlcpy(aid, a->dup_of, 37);
        rc = bb_ma_asset_get(c->s, aid, a, &e);
    }
    return rc;
}
static int copy_file(const char *a, const char *b) {
    char *d = NULL;
    size_t n = 0;
    int rc = bbf_read_file(a, &d, &n);
    if (rc == BBF_OK) rc = bbf_write_file_atomic(b, d, n);
    bbf_free(d);
    return rc;
}

/* child: start the 20-minute job and die abruptly once it is transcribing (no cleanup, no record update) */
static int do_crash(const opts *o) {
    ctx c;
    char src[1200], aid[37], jid[37];
    bb_ma_asset a;
    bbf_error e;
    double t0;
    if (!open_ctx(&c, o, 0)) return 3;
    snprintf(src, sizeof src, "%s/sp_long.mkv", o->fx);
    if (import_file(&c, src, aid, &a) != BBF_OK) return 4;
    memset(&e, 0, sizeof e);
    if (bb_ma_transcribe(&c.rt, aid, "fa", &model(0)->pin, NULL, jid, &e) != BBF_OK) return 5;
    t0 = bbf_now();
    for (;;) {
        char st[16];
        bb_ma_poll(&c.rt);
        if (bb_ma_job_progress(jid, st, sizeof st) > 0.02 || bbf_now() - t0 > 120) break;
        bbf_sleep_ms(20);
    }
    {
        char p[1200];
        snprintf(p, sizeof p, "%s/crash_job.txt", o->root);
        bbf_write_file_atomic(p, jid, 36);
    }
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), 9);
#endif
    _Exit(9);
}

static int do_run(const opts *o, const char *self) {
    ctx c;
    bb_ma_dep d[BB_MA_DEP_COUNT];
    cJSON *ev = cJSON_CreateArray();
    char wav[1200], off[1200], vonly[1200], longf[1200], tmp[1200], aid_wav[37] = "", aid_off[37] = "", aid_v[37] = "", aid_long[37] = "";
    bb_ma_asset a;
    bb_ma_job j, j2;
    bbf_error e;
    int bad, rc, i;
    memset(&e, 0, sizeof e);
    bbf_rmtree(o->root);
    bbf_mkdirs(o->root);
    if (!open_ctx(&c, o, 1)) { rep("F00", 0, "composition failed"); return 1; }
    /* F01 */
    bad = bb_ma_deps_check(c.pm, 1, d);
    rep("F01a", bad == 3 && d[0].state == BB_MA_DEP_MISSING && d[1].state == BB_MA_DEP_MISSING && d[2].state == BB_MA_DEP_MISSING,
        "before install: %d not OK (%s, %s, %s)", bad, bb_ma_dep_state_key(d[0].state), bb_ma_dep_state_key(d[1].state), bb_ma_dep_state_key(d[2].state));
    snprintf(tmp, sizeof tmp, "%s/\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 interview (\xdb\xb1).wav", o->root);
    snprintf(wav, sizeof wav, "%s/sp_ref.wav", o->fx);
    copy_file(wav, tmp);
    rc = bb_ma_import(&c.rt, tmp, aid_wav, d, &e);
    rep("F02a", rc == BBF_E_UNAVAILABLE && !aid_wav[0], "import refused before install: %s (missing deps, nothing registered)", bbf_status_name(rc));
    i = import_issued(&c, o, ev);
    bad = bb_ma_deps_check(c.pm, 1, d);
    rep("F01b", bad == 0 && d[0].verify_rc == BBF_OK && d[1].verify_rc == BBF_OK && d[2].verify_rc == BBF_OK &&
                    !strcmp(d[0].found_sha256, "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f") &&
                    !strcmp(d[1].found_sha256, "589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18") &&
                    !strcmp(d[2].found_sha256, "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e"),
        "after importing %d issued packages: %d not OK; runtime %s %s, media %s %s, asr %s %s", i, bad, d[0].found_version, d[0].found_sha256,
        d[1].found_version, d[1].found_sha256, d[2].found_version, d[2].found_sha256);
    /* F02 import */
    rc = import_file(&c, tmp, aid_wav, &a);
    rep("F02b", rc == BBF_OK && a.state == BB_MA_ASSET_READY && a.audio_stream >= 0 && a.duration_us > 80000000 && strlen(a.sha256) == 64 &&
                    strstr(a.name, "\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87") != NULL,
        "WAV %s: state %d stream %d duration_us %lld codec %s container %s sha %s", a.name, a.state, a.audio_stream, (long long)a.duration_us, a.codec, a.container, a.sha256);
    snprintf(vonly, sizeof vonly, "%s/video_only.mp4", o->fx);
    rc = import_file(&c, vonly, aid_v, &a);
    rep("F02c", rc == BBF_OK && a.state == BB_MA_ASSET_UNSUPPORTED && a.audio_stream == -1, "video_only.mp4: state %d (unsupported), probe_rc %d", a.state, a.probe_rc);
    memset(&e, 0, sizeof e);
    rc = bb_ma_transcribe(&c.rt, aid_v, "fa", &model(0)->pin, NULL, tmp, &e);
    rep("F02d", rc == BBF_E_UNSUPPORTED && bb_ma_refusal_of(rc, BB_MA_JOB_FAILED) == BB_MA_R_UNSUPPORTED_MEDIA,
        "transcribe of a file without audio refused before any job: %s", bbf_status_name(rc));
    /* F03 transcription with absolute timing */
    snprintf(off, sizeof off, "%s/sp_off.mkv", o->fx);
    import_file(&c, off, aid_off, &a);
    rc = run_job(&c, aid_off, "fa", &model(0)->pin, NULL, &j, 600000);
    {
        char *dj = j.transcript_doc_id[0] ? bbf_entity_get_json(c.s, &c.sc, "document", j.transcript_doc_id, &e) : NULL;
        cJSON *x = dj ? cJSON_Parse(dj) : NULL, *body = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(x, "data"), "body");
        cJSON *w = cJSON_GetObjectItemCaseSensitive(body, "words"), *w0 = cJSON_GetArrayItem(w, 0);
        double s0 = w0 ? cJSON_GetObjectItemCaseSensitive(w0, "start_us")->valuedouble : -1;
        int nulls = 0, nums = 0, nw = cJSON_GetArraySize(w);
        cJSON *it;
        cJSON_ArrayForEach(it, w) { if (cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(it, "confidence"))) nulls++; else nums++; }
        rep("F03a", rc == BBF_OK && j.state == BB_MA_JOB_SUCCEEDED && nw > 10 && s0 >= 12345000.0,
            "sp_off.mkv (+12.345 s): %s, %d words, first word at %.0f us (absolute), confidence: %d null kept, %d numeric", bb_ma_job_state_name(j.state), nw, s0, nulls, nums);
        rep("F03b", !strcmp(j.model.package_id, model(0)->pin.package_id) && !strcmp(j.model.version, model(0)->pin.version) &&
                        !strcmp(j.model.manifest_sha256, model(0)->pin.manifest_sha256) && !strcmp(j.asset_sha256,
                        cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(body, "source"), "asset_sha256"))),
            "record pins model %s@%s sha %s; transcript source digest == asset digest %s", j.model.package_id, j.model.version, j.model.manifest_sha256, j.asset_sha256);
        {
            char *pl = bbf_pin_list_json(c.s, &c.sc, &e);
            rep("F03c", pl && strstr(pl, model(0)->pin.package_id) && strstr(pl, "module.asr") && strstr(pl, "\"installed\":true"),
                "verified content pins for the transcript's packages: %s (last pin message: %s)", pl ? pl : "(none)", j.message);
            bbf_free(pl);
        }
        {
            char *p = bb_ma_provenance_json(&j);
            rep("F03d", p && strstr(p, j.job_id) && strstr(p, "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f"), "provenance %s", p ? p : "");
            bbf_free(p);
        }
        /* F08 handoff */
        snprintf(tmp, sizeof tmp, "%s/handoff \xd9\x85\xd8\xaa\xd9\x86.transcript.json", o->root);
        rc = bb_ma_transcript_export(c.s, &c.sc, j.transcript_doc_id, tmp, &e);
        {
            char *f = NULL;
            size_t n = 0;
            cJSON *fx = NULL;
            char *a1 = NULL, *a2 = NULL;
            if (rc == BBF_OK && bbf_read_file(tmp, &f, &n) == BBF_OK) fx = cJSON_ParseWithLength(f, n);
            if (fx) a1 = cJSON_PrintUnformatted(fx);
            if (body) a2 = cJSON_PrintUnformatted(body);
            rep("F08a", a1 && a2 && !strcmp(a1, a2), "exported %s: %zu bytes, identical to the stored body", tmp, n);
            if (a1) cJSON_free(a1);
            if (a2) cJSON_free(a2);
            cJSON_Delete(fx);
            bbf_free(f);
        }
        {
            char hand[1300];
            snprintf(hand, sizeof hand, "%s/handoff.path", o->root);
            bbf_write_file_atomic(hand, tmp, strlen(tmp));
        }
        cJSON_Delete(x);
        bbf_free(dj);
    }
    /* F08b re-transcription never overwrites */
    {
        char *before = bbf_entity_get_json(c.s, &c.sc, "document", j.transcript_doc_id, &e), *after;
        rc = run_job(&c, aid_off, "fa", &model(0)->pin, NULL, &j2, 600000);
        after = bbf_entity_get_json(c.s, &c.sc, "document", j.transcript_doc_id, &e);
        rep("F08b", rc == BBF_OK && j2.state == BB_MA_JOB_SUCCEEDED && strcmp(j2.transcript_doc_id, j.transcript_doc_id) && before && after &&
                        !strcmp(before, after), "second transcription -> new document %s; first %s unchanged", j2.transcript_doc_id, j.transcript_doc_id);
        bbf_free(before); bbf_free(after);
    }
    /* F04 cancel in each stage */
    snprintf(longf, sizeof longf, "%s/sp_long.mkv", o->fx);
    import_file(&c, longf, aid_long, &a);
    {
        static const char *const ST[] = { "open", "decode", "transcribe" };
        int s;
        for (s = 0; s < 3; s++) {
            char jid[37], stage[16] = "";
            double t0 = bbf_now(), pr = -1;
            int crc;
            memset(&e, 0, sizeof e);
            rc = bb_ma_transcribe(&c.rt, aid_long, "fa", &model(0)->pin, NULL, jid, &e);
            for (;;) {
                bb_ma_poll(&c.rt);
                pr = bb_ma_job_progress(jid, stage, sizeof stage);
                if (s == 0) break;                                       /* at once: before / inside open */
                if (s == 1 && (!strcmp(stage, "decode") || !strcmp(stage, "transcribe"))) break;
                if (s == 2 && pr > 0.01) break;
                if (bbf_now() - t0 > 120) break;
                bbf_sleep_ms(1);
            }
            crc = bb_ma_cancel(&c.rt, jid);
            wait_idle(&c, 60000);
            bb_ma_job_get(c.s, jid, &j, &e);
            rep(s == 0 ? "F04a" : s == 1 ? "F04b" : "F04c", rc == BBF_OK && crc == BBF_OK && j.state == BB_MA_JOB_CANCELLED && !j.transcript_doc_id[0] &&
                                                         bb_ma_refusal_of(BBF_CANCELLED, j.state) == BB_MA_R_CANCELLED,
                "cancel requested in stage '%s' (target %s, progress %.4f): record %s / %s at stage %s, no transcript", stage, ST[s], pr,
                bb_ma_job_state_name(j.state), j.result, j.stage);
        }
        {   /* the runtime releases engines when idle (bb_ma_poll): bounded wait until module.asr is unloaded */
            double t1 = bbf_now();
            while (bbf_host_is_loaded(c.h, "module.asr") && bbf_now() - t1 < 30) { bb_ma_poll(&c.rt); bbf_sleep_ms(20); }
        }
        rep("F04d", bbf_pkg_lease_count(c.pm, model(0)->pin.package_id) == 0 && bbf_pkg_lease_count(c.pm, "module.asr") == 0 &&
                        !bbf_host_is_loaded(c.h, "module.asr"),
            "after the cancelled jobs (engines idle-unloaded): model leases %d, module.asr leases %d, module.media leases %d, runtime leases %d, asr loaded %d",
            bbf_pkg_lease_count(c.pm, model(0)->pin.package_id), bbf_pkg_lease_count(c.pm, "module.asr"), bbf_pkg_lease_count(c.pm, "module.media"),
            bbf_pkg_lease_count(c.pm, "runtime.ffmpeg-min"), bbf_host_is_loaded(c.h, "module.asr"));
    }
    /* F06 model removal while leased */
    {
        char jid[37], impact[512] = "";
        int rrc, rrc2;
        double t0 = bbf_now();
        memset(&e, 0, sizeof e);
        bb_ma_transcribe(&c.rt, aid_long, "en", &model(2)->pin, NULL, jid, &e);   /* tinyasr en+fa */
        while (bb_ma_job_progress(jid, NULL, 0) < 0.01 && bbf_now() - t0 < 120) { bb_ma_poll(&c.rt); bbf_sleep_ms(2); }
        memset(&e, 0, sizeof e);
        rrc = bbf_pkg_remove(c.pm, model(2)->pin.package_id, model(2)->pin.version, 0, impact, sizeof impact, &e);
        rep("F06a", rrc == BBF_E_BUSY && bb_ma_refusal_of(rrc, BB_MA_JOB_FAILED) == BB_MA_R_BUSY, "removal while the job leases the model: %s (%s)", bbf_status_name(rrc), e.message);
        bb_ma_cancel(&c.rt, jid);
        wait_idle(&c, 60000);
        {   /* the runtime releases engines when idle (bb_ma_poll): bounded wait until module.asr is unloaded */
            double t1 = bbf_now();
            while (bbf_host_is_loaded(c.h, "module.asr") && bbf_now() - t1 < 30) { bb_ma_poll(&c.rt); bbf_sleep_ms(20); }
        }
        memset(&e, 0, sizeof e);
        rrc2 = bbf_pkg_remove(c.pm, model(2)->pin.package_id, model(2)->pin.version, 0, impact, sizeof impact, &e);
        rep("F06b", rrc2 == BBF_OK, "removal after the job (engines released, asr loaded %d, model leases %d): %s %s", bbf_host_is_loaded(c.h, "module.asr"),
            bbf_pkg_lease_count(c.pm, model(2)->pin.package_id), bbf_status_name(rrc2), e.message);
        if (rrc2 == BBF_OK) {
            memset(&e, 0, sizeof e);
            rc = bb_ma_transcribe(&c.rt, aid_off, "en", &model(2)->pin, NULL, jid, &e);
            rep("F06c", rc == BBF_E_NOT_FOUND, "same exact pin after removal: %s (no substitute: %s)", bbf_status_name(rc), e.message);
        }
    }
    /* F09 (I02 F2): a representative long recording (60 min, three copies of the 20-minute fixture made by the reference
     * FFmpeg CLI in CI): the whole transcript is kept as range parts, each within the unchanged document limit, and the
     * reassembled transcript, the reopened one and the handoff file are the engine's complete output */
    {
        char lf[1200], aid_l[37];
        static bb_ma_job lj, back;
        snprintf(lf, sizeof lf, "%s/sp_long60.mkv", o->fx);
        if (import_file(&c, lf, aid_l, &a) != BBF_OK || a.state != BB_MA_ASSET_READY) rep("F09a", 0, "60-minute fixture not imported (state %d)", a.state);
        else {
            double t0 = bbf_now();
            int k, within = 1, words = 0;
            rc = run_job(&c, aid_l, "fa", &model(0)->pin, NULL, &lj, 3600000);
            for (k = 0; k < lj.nparts; k++) {
                char *dj = bbf_entity_get_json(c.s, &c.sc, "document", lj.part[k].doc_id, &e);
                cJSON *x = dj ? cJSON_Parse(dj) : NULL;
                char *d = x ? cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(x, "data")) : NULL;
                if (!d || strlen(d) > BB_MA_DOC_MAX_BYTES) within = 0;
                if (d) cJSON_free(d);
                cJSON_Delete(x);
                bbf_free(dj);
                words += lj.part[k].words;
            }
            rep("F09a", rc == BBF_OK && lj.state == BB_MA_JOB_SUCCEEDED && lj.nparts >= 2 && within && words == lj.transcript_words && lj.transcript_words > 1000,
                "60-minute recording (%.0f s of transcription): %s, %d words in %d range parts, every part <= %u bytes: %s, part words sum %d (%s %s)",
                bbf_now() - t0, bb_ma_job_state_name(lj.state), lj.transcript_words, lj.nparts, BB_MA_DOC_MAX_BYTES, within ? "yes" : "NO", words, lj.result, lj.message);
            {   /* reopen: a new store handle (as after a restart) reassembles and verifies the whole transcript */
                char *whole;
                bbf_store_close(c.s);
                c.s = bbf_store_open(&c.scfg, c.ws, &e);
                c.rt.store = c.s;
                memset(&e, 0, sizeof e);
                bb_ma_job_get(c.s, lj.job_id, &back, &e);
                whole = bb_ma_transcript_load(c.s, &c.sc, &back, &e);
                {   /* I03: the record's transcript_ref (sha256-jcs-rfc8785) verified over the exact stored revisions (R0a..R14)
                     * and reassembled (TRANSCRIPT_REF.md 4); compose digest = SHA-256(JCS(reassembled)), never stored */
                    cJSON *wx = whole ? cJSON_Parse(whole) : NULL;
                    char sha[65] = "", sha2[65] = "", w[256] = "", *ref, rp[1300], hp[1300];
                    char *again;
                    memset(&e, 0, sizeof e);
                    again = bb_ma_transcript_load_ex(c.s, &c.sc, &back, sha, &e);
                    if (whole) bb_ma_jcs_sha256_text(whole, sha2, NULL);
                    ref = bb_ma_transcript_ref_json(&back, &e);
                    rep("F09b", whole && again && !strcmp(again, whole) && back.ref_v == 1 && ref && sha[0] && !strcmp(sha, sha2) &&
                                    cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(wx, "words")) == back.transcript_words &&
                                    bb_ma_transcript_check(whole, &back, w, sizeof w) == BBF_OK,
                        "after reopen: transcript_ref with %d parts (rev 1, revision + body digests, sha256-jcs-rfc8785) verified R0a..R14 over the exact stored "
                        "revisions and reassembled: %d words, compose transcript_sha256 %s (recomputed %s), job check %s %s", back.nparts,
                        cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(wx, "words")), sha, sha2, w[0] ? "failed:" : "ok", w);
                    if (ref) {   /* evidence: the 60-minute transcript_ref (copied by the workflow) */
                        snprintf(rp, sizeof rp, "%s/handoff_long.transcript_ref.json", o->root);
                        bbf_write_file_atomic(rp, ref, strlen(ref));
                        snprintf(hp, sizeof hp, "%s/handoff_long_ref.path", o->root);
                        bbf_write_file_atomic(hp, rp, strlen(rp));
                    }
                    bbf_free(ref);
                    bbf_free(again);
                    cJSON_Delete(wx);
                }
                snprintf(tmp, sizeof tmp, "%s/handoff long \xd9\x85\xd8\xaa\xd9\x86.transcript.json", o->root);
                memset(&e, 0, sizeof e);
                rc = bb_ma_transcript_export_job(c.s, &c.sc, &back, tmp, &e);
                {
                    char *f = NULL, hand[1300];
                    size_t n = 0;
                    if (rc == BBF_OK) bbf_read_file(tmp, &f, &n);
                    rep("F09c", rc == BBF_OK && f && whole && !strcmp(f, whole), "handoff of the long transcript: %s, %zu bytes, identical to the reassembled transcript", bbf_status_name(rc), n);
                    snprintf(hand, sizeof hand, "%s/handoff_long.path", o->root);
                    bbf_write_file_atomic(hand, tmp, strlen(tmp));
                    bbf_free(f);
                }
                bbf_free(whole);
            }
        }
    }
    /* F10 (I02 F3): import off the UI thread with real progress and cancellation; incomplete imports are never assets */
    {
        char big[1200], aid_b[37], st[48];
        bb_ma_dep d10[BB_MA_DEP_COUNT];
        bbf_file *bf = NULL;
        double t0, call_ms, max_poll_ms = 0, last = -1, first_frac = -1;
        int samples = 0, mono = 1, k;
        unsigned char *chunk = (unsigned char *)calloc(1, 8u << 20);
        snprintf(big, sizeof big, "%s/large import \xd9\x81\xd8\xa7\xdb\x8c\xd9\x84.bin", o->root);
        if (chunk && bbf_file_open(big, BBF_FILE_TRUNCATE, (uint64_t)1 << 31, &bf, &e) == BBF_OK) {
            for (k = 0; k < 128; k++) { chunk[k] = (unsigned char)k; bbf_file_write(bf, chunk, 8u << 20, &e); }   /* 1 GiB */
            bbf_file_close(bf);
        }
        free(chunk);
        memset(&e, 0, sizeof e);
        t0 = bbf_now();
        rc = bb_ma_import(&c.rt, big, aid_b, d10, &e);
        call_ms = (bbf_now() - t0) * 1000.0;
        {
            bb_ma_asset pa;
            bb_ma_asset_get(c.s, aid_b, &pa, &e);
            rep("F10a", rc == BBF_OK && call_ms < 500.0 && pa.state == BB_MA_ASSET_IMPORTING,
                "import of a 1 GiB file returned in %.1f ms with a provisional record in state %d (importing): the UI thread does not hash", call_ms, pa.state);
        }
        while (bb_ma_pending()) {
            double p0 = bbf_now(), f;
            bb_ma_poll(&c.rt);
            if ((bbf_now() - p0) * 1000.0 > max_poll_ms) max_poll_ms = (bbf_now() - p0) * 1000.0;
            f = bb_ma_import_progress(aid_b, st, sizeof st);
            if (f >= 0) { if (first_frac < 0) first_frac = f; if (f < last) mono = 0; last = f; samples++; }
            bbf_sleep_ms(10);
            if (bbf_now() - t0 > 600) break;
        }
        {
            char real[37] = "";
            bb_ma_asset ra;
            int rr = bb_ma_import_resolve(aid_b, real);
            memset(&ra, 0, sizeof ra);
            if (rr == BBF_OK) bb_ma_asset_get(c.s, real, &ra, &e);
            rep("F10b", rr == BBF_OK && samples >= 3 && mono && last > 0.9 && max_poll_ms < 250.0 && strlen(ra.sha256) == 64 && !bb_ma_asset_is_import(ra.state),
                "fingerprint progress %d samples, monotonic %d, first %.3f last %.3f; longest UI-thread poll %.1f ms; registered %s sha %s state %d (not media: probe decides)",
                samples, mono, first_frac, last, max_poll_ms, real, ra.sha256, ra.state);
        }
        /* cancel while fingerprinting: not registered, not an asset, record says cancelled */
        {
            bb_ma_asset ca;
            char big2[1300];
            int seen = 0;
            snprintf(big2, sizeof big2, "%s/large import 2.bin", o->root);
            copy_file(big, big2);
            memset(&e, 0, sizeof e);
            rc = bb_ma_import(&c.rt, big2, aid_b, d10, &e);
            t0 = bbf_now();
            while (bb_ma_pending() && bbf_now() - t0 < 120) {
                double f = bb_ma_import_progress(aid_b, st, sizeof st);
                if (f > 0.05 && !seen) { bb_ma_import_cancel(aid_b); seen = 1; }
                bb_ma_poll(&c.rt);
                bbf_sleep_ms(5);
            }
            memset(&ca, 0, sizeof ca);
            bb_ma_asset_get(c.s, aid_b, &ca, &e);
            rep("F10c", rc == BBF_OK && seen && ca.state == BB_MA_ASSET_IMPORT_CANCELLED && ca.probe_rc == BBF_CANCELLED && !ca.content_id[0] &&
                            bb_ma_transcribe(&c.rt, aid_b, "fa", &model(0)->pin, NULL, st, &e) != BBF_OK,
                "cancel during fingerprint: record state %d (import_cancelled), rc %s, nothing registered, transcription refused", ca.state, bbf_status_name(ca.probe_rc));
            memset(&e, 0, sizeof e);
            rep("F10d", bb_ma_asset_dismiss(c.s, aid_b, &e) == BBF_OK && bb_ma_asset_get(c.s, aid_b, &ca, &e) == BBF_E_NOT_FOUND, "cancelled import dismissed from the library");
        }
        /* the same bytes again: refused as a duplicate (same fingerprint), the existing asset unchanged */
        {
            bb_ma_asset da;
            char dup[1300];
            snprintf(dup, sizeof dup, "%s/copy of sp_off.mkv", o->root);
            copy_file(off, dup);
            memset(&e, 0, sizeof e);
            rc = bb_ma_import(&c.rt, dup, aid_b, d10, &e);
            wait_idle(&c, 60000);
            bb_ma_asset_get(c.s, aid_b, &da, &e);
            rep("F10e", rc == BBF_OK && da.state == BB_MA_ASSET_IMPORT_FAILED && da.probe_rc == BBF_E_CONFLICT && !strcmp(da.dup_of, aid_off),
                "same fingerprint as sp_off.mkv: state %d (import_failed) rc %s, names the existing asset %s", da.state, bbf_status_name(da.probe_rc), da.dup_of);
        }
        /* an import that was running when the app stopped is shown as interrupted after restart, never as an asset */
        {
            bb_ma_asset ia;
            memset(&ia, 0, sizeof ia);
            bbf_uuid_v4(ia.asset_id);
            bbf_strlcpy(ia.name, "interrupted.mkv", sizeof ia.name);
            ia.state = BB_MA_ASSET_IMPORTING; ia.audio_stream = -1; ia.duration_us = ia.size = -1;
            bb_ma_asset_put(c.s, &ia, &e);
            k = bb_ma_assets_recover(c.s, &e);
            { char iid[37]; bbf_strlcpy(iid, ia.asset_id, sizeof iid); bb_ma_asset_get(c.s, iid, &ia, &e); }
            rep("F10f", k >= 1 && ia.state == BB_MA_ASSET_IMPORT_INTERRUPTED, "restart recovery: %d import(s) importing -> import_interrupted (state %d)", k, ia.state);
        }
    }
    /* F11-F13 (I02 MEDIA-01/02, OV-06): pre-check, previews and relink, all off the UI thread on the real engines */
    {
        char cam[1200], aid_cam[37], p2[1300], rl[37];
        bb_ma_asset fa, ca, ra;
        const bb_ma_preview *pv;
        double t0;
        int st1, st2, st3;
        snprintf(cam, sizeof cam, "%s/interview_cam.mp4", o->fx);
        memset(&e, 0, sizeof e);
        bb_ma_precheck(&c.rt, cam, &e);
        bb_ma_precheck(&c.rt, vonly, &e);
        snprintf(p2, sizeof p2, "%s/not media.txt", o->root);
        bbf_write_file_atomic(p2, "hello", 5);
        bb_ma_precheck(&c.rt, p2, &e);
        wait_idle(&c, 60000);
        st1 = bb_ma_precheck_get(cam, &fa); st2 = bb_ma_precheck_get(vonly, NULL); st3 = bb_ma_precheck_get(p2, NULL);
        rep("F11", st1 == 2 && fa.has_video && fa.disp_w > 0 && st2 == 3 && st3 == 4,
            "OV-06 pre-check before import (nothing registered): camera file %d (%dx%d %s), video without audio %d, text file %d", st1, fa.disp_w, fa.disp_h, fa.vcodec, st2, st3);
        rc = import_file(&c, cam, aid_cam, &ca);
        rep("F02e", rc == BBF_OK && ca.state == BB_MA_ASSET_READY && ca.has_video && ca.width > 0 && ca.fps_den > 0 && ca.a_rate > 0,
            "video with speech: state %d, %dx%d rot %d, %d/%d fps, tb %d/%d, audio %s %d Hz %d ch, start %lld us", ca.state, ca.width, ca.height, ca.rotation,
            ca.fps_num, ca.fps_den, ca.tb_num, ca.tb_den, ca.codec, ca.a_rate, ca.a_ch, (long long)ca.start_us);
        memset(&e, 0, sizeof e);
        bb_ma_preview_frame(&c.rt, aid_cam, ca.duration_us / 2, &e);
        bb_ma_preview_waveform(&c.rt, aid_off, &e);
        wait_idle(&c, 120000);
        pv = bb_ma_preview_get(aid_cam);
        rep("F12a", pv && pv->frame_state == 2 && pv->fw > 0 && pv->fh > 0 && pv->rgba && pv->frame_pts_us >= 0,
            "MEDIA-02 frame at %.3f s: state %d, %dx%d shown (source %dx%d), decoded pts %lld us", ca.duration_us / 2e6, pv ? pv->frame_state : -1, pv ? pv->fw : 0, pv ? pv->fh : 0,
            pv ? pv->src_w : 0, pv ? pv->src_h : 0, pv ? (long long)pv->frame_pts_us : -1LL);
        pv = bb_ma_preview_get(aid_off);
        rep("F12b", pv && pv->wave_state == 2 && pv->npeaks == BB_MA_PEAKS && pv->peak_dbfs > -60.0 && pv->peak_dbfs <= 0.0,
            "waveform of sp_off.mkv: state %d, %d bins, peak %.1f dBFS, start %lld us", pv ? pv->wave_state : -1, pv ? pv->npeaks : 0, pv ? pv->peak_dbfs : 0.0, pv ? (long long)pv->wave_start_us : -1LL);
        {   /* a long waveform is cancellable */
            static bb_ma_asset la;
            char lf[1200];
            int k;
            snprintf(lf, sizeof lf, "%s/sp_long60.mkv", o->fx);
            memset(&la, 0, sizeof la);
            for (k = 0; k < 1; k++) {
                char ida[37] = "";
                static bb_ma_asset lst[BB_MA_MAX_ASSETS];
                int n = bb_ma_assets_list(c.s, lst, BB_MA_MAX_ASSETS, &e), q;
                for (q = 0; q < n && q < BB_MA_MAX_ASSETS; q++) if (strstr(lst[q].name, "sp_long60")) bbf_strlcpy(ida, lst[q].asset_id, sizeof ida);
                memset(&e, 0, sizeof e);
                bb_ma_preview_waveform(&c.rt, ida, &e);
                t0 = bbf_now();
                while (bb_ma_pending() && bbf_now() - t0 < 60) {
                    pv = bb_ma_preview_get(ida);
                    if (pv && pv->wave_frac > 0.05) { bb_ma_preview_cancel(ida); break; }
                    bb_ma_poll(&c.rt); bbf_sleep_ms(10);
                }
                wait_idle(&c, 60000);
                pv = bb_ma_preview_get(ida);
                rep("F12c", pv && pv->wave_state == 4, "waveform of the 60-minute file cancelled at %.0f%%: state %d (cancelled), nothing kept", pv ? pv->wave_frac * 100.0 : -1.0, pv ? pv->wave_state : -1);
            }
        }
        /* relink: the same bytes in a new place are accepted; other bytes are refused */
        snprintf(p2, sizeof p2, "%s/moved/sp_off moved.mkv", o->root);
        { char d2[1200]; snprintf(d2, sizeof d2, "%s/moved", o->root); bbf_mkdirs(d2); }
        copy_file(off, p2);
        memset(&e, 0, sizeof e);
        rc = bb_ma_relink(&c.rt, aid_off, p2, &e);
        wait_idle(&c, 60000);
        { char m[300]; int rr = bb_ma_relink_result(m, sizeof m); bb_ma_asset_get(c.s, aid_off, &ra, &e);
          rep("F13a", rc == BBF_OK && rr == BBF_OK && !strcmp(ra.path, p2), "relink to the same bytes at a new path: %s, record path %s", bbf_status_name(rr), ra.path); }
        memset(&e, 0, sizeof e);
        rc = bb_ma_relink(&c.rt, aid_off, cam, &e);
        wait_idle(&c, 60000);
        { char m[300]; int rr = bb_ma_relink_result(m, sizeof m); bb_ma_asset_get(c.s, aid_off, &ra, &e);
          rep("F13b", rr == BBF_E_VERIFY && !strcmp(ra.path, p2), "relink to other bytes refused: %s (%s), path unchanged", bbf_status_name(rr), m); }
        (void)rl;
    }
    /* F07 stale pins */
    {
        bb_ma_pin p = model(0)->pin;
        char jid[37];
        p.manifest_sha256[0] = p.manifest_sha256[0] == '0' ? '1' : '0';
        memset(&e, 0, sizeof e);
        rc = bb_ma_transcribe(&c.rt, aid_off, "fa", &p, NULL, jid, &e);
        rep("F07a", rc == BBF_E_VERIFY, "pin with another manifest digest: %s", bbf_status_name(rc));
        p = model(1)->pin;   /* shenava v1.6: never imported in this store */
        memset(&e, 0, sizeof e);
        rc = bb_ma_transcribe(&c.rt, aid_off, "fa", &p, NULL, jid, &e);
        rep("F07b", rc == BBF_E_NOT_FOUND, "pin of an uninstalled model: %s", bbf_status_name(rc));
        snprintf(tmp, sizeof tmp, "%s/\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 interview (\xdb\xb1).wav", o->root);
        {
            char *dd = NULL; size_t n = 0;
            bbf_read_file(tmp, &dd, &n);
            if (dd && n > 4096) { dd[4000] ^= 0x55; bbf_write_file_atomic(tmp, dd, n); }
            bbf_free(dd);
        }
        memset(&e, 0, sizeof e);
        rc = bb_ma_transcribe(&c.rt, aid_wav, "fa", &model(0)->pin, NULL, jid, &e);
        rep("F07c", rc == BBF_E_VERIFY, "source changed after import: %s (%s)", bbf_status_name(rc), e.message);
    }
    close_ctx(&c);
    /* F05 restart recovery */
    {
        char cmd[4000], p[1200], *jid = NULL;
        size_t n;
        int x, changed;
#ifdef _WIN32
        snprintf(cmd, sizeof cmd, "\"\"%s\" crash --root \"%s\" --pins \"%s\" --fx \"%s\"\"", self, o->root, o->pins, o->fx);
#else
        snprintf(cmd, sizeof cmd, "\"%s\" crash --root \"%s\" --pins \"%s\" --fx \"%s\"", self, o->root, o->pins, o->fx);
#endif
        x = system(cmd);
        snprintf(p, sizeof p, "%s/crash_job.txt", o->root);
        bbf_read_file(p, &jid, &n);
        if (!open_ctx(&c, o, 0)) { rep("F05", 0, "reopen failed"); return 1; }
        memset(&e, 0, sizeof e);
        {
            bb_ma_job before;
            char id[37] = "";
            if (jid && n >= 36) memcpy(id, jid, 36);
            bb_ma_job_get(c.s, id, &before, &e);
            changed = bb_ma_jobs_recover(c.s, &e);
            bb_ma_job_get(c.s, id, &j, &e);
            rep("F05a", jid && (before.state == BB_MA_JOB_RUNNING || before.state == BB_MA_JOB_QUEUED) && changed >= 1 && j.state == BB_MA_JOB_INTERRUPTED &&
                            !bb_ma_pending() && bb_ma_refusal_of(BBF_OK, j.state) == BB_MA_R_INTERRUPTED,
                "child exit %d with job %s %s at stage '%s'; after restart: %s (%d record(s) recovered, nothing resubmitted)", x, id,
                bb_ma_job_state_name(before.state), before.stage, bb_ma_job_state_name(j.state), changed);
            {   /* explicit retry of the interrupted job, on a short file to keep CI time bounded: the record keeps retry_of */
                bb_ma_job r;
                rc = run_job(&c, aid_off, "fa", &model(0)->pin, id, &r, 600000);
                rep("F05b", rc == BBF_OK && r.state == BB_MA_JOB_SUCCEEDED && !strcmp(r.retry_of, id) && r.attempt == 2,
                    "explicit retry: %s attempt %d retry_of %s", bb_ma_job_state_name(r.state), r.attempt, r.retry_of);
            }
        }
        bbf_free(jid);
        {
            static bb_ma_job list[BB_MA_MAX_JOBS];   /* I02: records carry the part list (keep off the stack) */
            int k, nn = bb_ma_jobs_list(c.s, list, BB_MA_MAX_JOBS, &e), cnt[BB_MA_JOB_STATE_COUNT] = { 0 };
            for (k = 0; k < nn && k < BB_MA_MAX_JOBS; k++) if (list[k].state >= 0) cnt[list[k].state]++;
            rep("F05c", cnt[BB_MA_JOB_SUCCEEDED] >= 3 && cnt[BB_MA_JOB_CANCELLED] >= 3 && cnt[BB_MA_JOB_INTERRUPTED] >= 1 && cnt[BB_MA_JOB_RUNNING] == 0,
                "persistent history after restart: %d records (succeeded %d, cancelled %d, failed %d, interrupted %d)", nn, cnt[BB_MA_JOB_SUCCEEDED],
                cnt[BB_MA_JOB_CANCELLED], cnt[BB_MA_JOB_FAILED], cnt[BB_MA_JOB_INTERRUPTED]);
        }
        close_ctx(&c);
    }
    {
        char *s = cJSON_Print(g_rep);
        if (o->out && s) bbf_write_file_atomic(o->out, s, strlen(s));
        if (s) cJSON_free(s);
    }
    cJSON_Delete(ev);
    return 0;
}

int main(int argc, char **argv) {
    opts o;
    int i, rc;
    memset(&o, 0, sizeof o);
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    if (argc < 2) return 2;
    o.mode = argv[1];
    for (i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--root")) o.root = argv[i + 1];
        else if (!strcmp(argv[i], "--pins")) o.pins = argv[i + 1];
        else if (!strcmp(argv[i], "--fx")) o.fx = argv[i + 1];
        else if (!strcmp(argv[i], "--out")) o.out = argv[i + 1];
        else if (!strcmp(argv[i], "--dist") && o.ndist < 8) o.dist[o.ndist++] = argv[i + 1];
    }
    if (!o.root || !o.pins || !o.fx) return 2;
    g_rep = cJSON_CreateArray();
    if (!strcmp(o.mode, "crash")) return do_crash(&o);
    rc = do_run(&o, argv[0]);
    if (rc) return rc;
    return CHECK_DONE("ma_func");
}
