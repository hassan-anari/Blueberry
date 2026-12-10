#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* PH06-MA-I02 MA-06: the REAL producer -> consumer transcript handoff, Media workflow (PR #101) -> Subtitle Studio
 * (PR #93), in a throw-away combined build (BB_ENG_MEDIA_WORKFLOW=ON + BB_ENG_SUBTITLE_STUDIO=ON, CI merge of both heads;
 * nothing of #93 is committed to #101). One shell, one composition (real package manager with the exact issued
 * Media/ASR packages and the canonical Studio packages, real trust gate, real native host, real jobs, real storage):
 *   H01 an existing Studio project with saved manual overrides (highlight + line break) - its stored entities recorded
 *   H02 Media transcribes sp_off.mkv (+12.345 s) with the pinned model; the verified handoff file is exported
 *   H03 the Studio imports that file through bb_ss_import_file (its own import path, with the MA-06 dependent patch of
 *       PR #93 applied in this throw-away tree only: tools/ci/ma06/pr93_ma06_import.patch)
 *   H04 word ids, text, absolute start/end, segment ids, confidence (null kept) equal; source asset id + digest and the
 *       engine/model identity equal; transcript_id equal; H04d content identity: the Studio project is on the Media
 *       content item (no new content item) and the stored Media transcript document is reused (no duplicate document)
 *   H05 the existing project's stored entities (rev + sha + bytes) and its overrides are unchanged
 *   H05b overrides on the imported project saved; close + reopen: every word (no truncation), overrides kept;
 *        importing the same file again reopens that project (nothing created)
 *   H06 the long (range-parts) transcript: refused explicitly by the Studio (more words than one project edits, D-SS-01
 *       gated) BEFORE anything is created: documents, content items and projects unchanged
 * usage: ma_ss_handoff ROOT KIT FX PINS DIST... ; writes ROOT/ma_ss.json */
#include "bb_ui_testkit.h"
#include "bb_subtitle.h"
#include "bb_media.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <stdarg.h>
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SLEEP_MS(x) bbf_sleep_ms(x)

static bb_ui_state g_st;
static bb_shell *g_sh;
static cJSON *g_rep;
static bb_ma_rt g_rt;
static void rep(const char *id, int ok, const char *fmt, ...) {
    char b[2048];
    va_list ap;
    cJSON *o = cJSON_CreateObject();
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "verdict", ok ? "PASS" : "FAIL");
    cJSON_AddStringToObject(o, "evidence", b);
    cJSON_AddItemToArray(g_rep, o);
    printf("%s %s %s\n", ok ? "PASS" : "FAIL", id, b);
    CHECK(ok);
}
static int settle(int seconds) {   /* frames of the shipped shell + both runtimes until nothing is pending */
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ss_pending() || bb_ma_poll(&g_rt)) {
        if (bbf_now() > until) return 0;
        tk_frames(g_sh, 1);
        SLEEP_MS(5);
    }
    tk_frames(g_sh, 3);
    return 1;
}
static int count_json(char *j) { cJSON *a = j ? cJSON_Parse(j) : NULL; int n = cJSON_IsArray(a) ? cJSON_GetArraySize(a) : -1; cJSON_Delete(a); bbf_free(j); return n; }
static int ndocs(bbf_store *s, const bbf_scope *sc) { bbf_error e; memset(&e, 0, sizeof e); return count_json(bbf_entity_list_json(s, sc, "document", 0, &e)); }
static int ncontent(bbf_store *s, const bbf_scope *sc) { bbf_error e; memset(&e, 0, sizeof e); return count_json(bbf_content_list_json(s, sc, 0, &e)); }
static int ntranscript_docs(bbf_store *s, const bbf_scope *sc, const char *tid) {   /* documents holding this transcript_id */
    bbf_error e; char *j; cJSON *a, *o; int n = 0;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(s, sc, "document", 0, &e);
    a = j ? cJSON_Parse(j) : NULL; bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data");
        const char *k = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(d, "doc_kind")), *t = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(d, "body"), "transcript_id"));
        if (k && !strcmp(k, "transcript") && t && !strcmp(t, tid)) n++;
    }
    cJSON_Delete(a);
    return n;
}
static char *entity(bbf_store *s, const bbf_scope *sc, const char *id) { bbf_error e; memset(&e, 0, sizeof e); return id && id[0] ? bbf_entity_get_json(s, sc, "document", id, &e) : NULL; }
static const char *js(const cJSON *o, const char *k) { const char *v = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k)); return v ? v : ""; }
static cJSON *studio_transcript(void) {   /* the transcript inside the open Studio project (bb_ss_body_json) */
    char *b = bb_ss_body_json();
    cJSON *o = b ? cJSON_Parse(b) : NULL, *t = o ? cJSON_DetachItemFromObjectCaseSensitive(o, "transcript") : NULL;
    cJSON_Delete(o);
    free(b);
    return t;
}
static int words_equal(const cJSON *a, const cJSON *b, char *why, size_t cap) {
    const cJSON *wa = cJSON_GetObjectItemCaseSensitive(a, "words"), *wb = cJSON_GetObjectItemCaseSensitive(b, "words"), *x, *y;
    int n = 0;
    if (cJSON_GetArraySize(wa) != cJSON_GetArraySize(wb)) { snprintf(why, cap, "word count %d vs %d", cJSON_GetArraySize(wa), cJSON_GetArraySize(wb)); return 0; }
    for (x = wa ? wa->child : NULL, y = wb ? wb->child : NULL; x && y; x = x->next, y = y->next, n++) {
        const cJSON *ca = cJSON_GetObjectItemCaseSensitive(x, "confidence"), *cb = cJSON_GetObjectItemCaseSensitive(y, "confidence");
        if (strcmp(js(x, "id"), js(y, "id")) || strcmp(js(x, "text"), js(y, "text")) || strcmp(js(x, "segment_id"), js(y, "segment_id")) ||
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(x, "start_us")) != cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(y, "start_us")) ||
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(x, "end_us")) != cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(y, "end_us")) ||
            cJSON_IsNull(ca) != cJSON_IsNull(cb)) { snprintf(why, cap, "word %d (%s) differs", n, js(x, "id")); return 0; }
    }
    snprintf(why, cap, "%d words identical (id, text, segment, absolute start/end, confidence null-ness)", n);
    return 1;
}

int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_jobs *js_; bbf_host *host; bbf_store *ws; bbf_scope scope; bbf_pkgmgr *pm;
    char wsid[37], brand[37], proj1[37] = "", tdoc1[37] = "", *e_proj = NULL, *e_tdoc = NULL, path[1300];
    const bb_ss *d;
    const char *root, *kit, *fx, *pins;
    int i, ok;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 6) { fprintf(stderr, "usage: ma_ss_handoff ROOT KIT FX PINS DIST...\n"); return 2; }
    root = argv[1]; kit = argv[2]; fx = argv[3]; pins = argv[4]; (void)pins;
    bbf_platform_init(NULL);
    g_rep = cJSON_CreateArray();
#ifdef _WIN32
    _putenv_s("BB_ENG_SUBTITLE_KIT", kit);
#else
    setenv("BB_ENG_SUBTITLE_KIT", kit, 1);
#endif
    bbf_rmtree(root); bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm && bbf_pkg_bind_storage(pm, &sc, &e) == BBF_OK && bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK);
    if (!pm) return CHECK_DONE("ma_ss_handoff");
    bb_ma_engineering_trust(pm);
    {   /* the exact issued Media/ASR packages and the pinned model (never rebuilt here) */
        static const char *const ORDER[][2] = { { "runtime.ffmpeg-min", "8.1.4-bb.4" }, { "module.media", "1.1.1" }, { "module.asr", "1.1.0" }, { "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0" } };
        size_t k; int n = 0;
        for (k = 0; k < 4; k++) for (i = 5; i < argc; i++) {
            char dir[1200], probe[1300]; FILE *f;
            snprintf(dir, sizeof dir, "%s/packages/%s", argv[i], ORDER[k][0]);
            snprintf(probe, sizeof probe, "%s/%s-%s.manifest.json", dir, ORDER[k][0], ORDER[k][1]);
            if (!(f = fopen(probe, "rb"))) continue;
            fclose(f);
            memset(&e, 0, sizeof e);
            if (bbf_pkg_import(pm, dir, ORDER[k][0], ORDER[k][1], NULL, &e) == BBF_OK) n++; else printf("import %s: %s\n", ORDER[k][0], e.message);
        }
        rep("H00a", n == 4, "issued Media/ASR packages + model imported: %d of 4", n);
    }
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 3;
    js_ = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = js_; hc.trust = &gate; hc.locale = "fa";
    host = bbf_host_new(&hc, &e);
    CHECK(host != NULL);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1; ctx.pkgmgr = pm;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = js_; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    CHECK(g_sh != NULL);
    if (!g_sh || !host) return CHECK_DONE("ma_ss_handoff");
    bb_services_bind(&ctx);
    d = bb_ss_get();
    /* the Studio's own engineering install (canonical bb.subtitle 1.1.0, templates, fonts; TEST key) */
    bb_router_navigate_id(&g_st.router, "SUB-01", NULL, 0, &e);
    tk_frames(g_sh, 4);
    bb_ss_install_engineering();
    settle(180);
    rep("H00b", d->install_status == BBF_OK, "Studio engineering packages: install %s (%s)", bbf_status_name(d->install_status), d->err);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "\xd8\xb1\xd8\xb3\xd8\xa7\xd9\x86\xd9\x87 Handoff", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    CHECK_EQ_INT(bbf_brand_create(ws, "Kooch", "fa", brand, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
    ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
    bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
    g_rt.host = host; g_rt.jobs = js_; g_rt.pm = pm; g_rt.store = ws; g_rt.sc = &scope;
    tk_frames(g_sh, 4); settle(60);

    /* H01 an existing Studio project with saved manual overrides */
    bb_ss_import_sample(); settle(120);
    ok = d->state == BB_SS_READY && d->import_status == BBF_OK && d->nwords > 3;
    if (ok) { bb_ss_set_override_highlight(1, 1); settle(60); bb_ss_set_override_break(2, 1); settle(60); bb_ss_save(); settle(60); }
    bbf_strlcpy(proj1, d->doc_id, sizeof proj1); bbf_strlcpy(tdoc1, d->transcript_doc_id, sizeof tdoc1);
    e_proj = entity(ws, &scope, proj1); e_tdoc = entity(ws, &scope, tdoc1);
    rep("H01", ok && d->save_status == BBF_OK && d->noverrides >= 2 && e_proj && e_tdoc, "existing project %s (transcript %s): %d overrides saved at rev %lld, save %s",
        proj1, tdoc1, d->noverrides, d->doc_rev, bbf_status_name(d->save_status));
    bb_ss_close(); settle(30);

    /* H02 Media: import + transcription with the pinned model + verified handoff export */
    {
        char aid[37], jid[37], real[37];
        bb_ma_dep dp[BB_MA_DEP_COUNT];
        static bb_ma_job j;
        bb_ma_asset a;
        const bb_ma_model_decl *md;
        cJSON *mt = NULL, *st = NULL;
        char *mtj, why[300];
        bb_ma_model_decls(&md);
        snprintf(path, sizeof path, "%s/sp_off.mkv", fx);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_ma_import(&g_rt, path, aid, dp, &e), BBF_OK);
        settle(120);
        if (bb_ma_import_resolve(aid, real) == BBF_OK) bbf_strlcpy(aid, real, sizeof aid);
        bb_ma_asset_get(ws, aid, &a, &e);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_ma_transcribe(&g_rt, aid, "fa", &md[0].pin, NULL, jid, &e), BBF_OK);
        settle(900);
        bb_ma_job_get(ws, jid, &j, &e);
        snprintf(path, sizeof path, "%s/handoff \xd9\x85\xd8\xaa\xd9\x86.transcript.json", root);
        memset(&e, 0, sizeof e);
        rep("H02", j.state == BB_MA_JOB_SUCCEEDED && bb_ma_transcript_export_job(ws, &scope, &j, path, &e) == BBF_OK,
            "Media job %s %s, %d words, exported %s (%s)", jid, bb_ma_job_state_name(j.state), j.transcript_words, path, e.message);
        mtj = bb_ma_transcript_load(ws, &scope, &j, &e);
        mt = mtj ? cJSON_Parse(mtj) : NULL;
        bbf_free(mtj);
        /* H03 the Studio's own import of the handoff file (into the Media content item) */
        {
            int docs0 = ndocs(ws, &scope), cont0 = ncontent(ws, &scope);
            bb_ss_import_file(path); settle(180);
            rep("H03", d->import_status == BBF_OK && d->state == BB_SS_READY && strcmp(d->doc_id, proj1) && d->compose_status == BBF_OK && d->import_reused == 1,
                "Studio import: %s, new project %s (existing %s) bound as %d (1 = existing content item), compose %s, %d words, %d cues (%s)", bbf_status_name(d->import_status),
                d->doc_id, proj1, d->import_reused, bbf_status_name(d->compose_status), d->nwords, d->ncues, d->import_err);
            st = studio_transcript();
            {
                const cJSON *ms = cJSON_GetObjectItemCaseSensitive(mt, "source"), *ss = cJSON_GetObjectItemCaseSensitive(st, "source");
                const cJSON *me = cJSON_GetObjectItemCaseSensitive(mt, "engine"), *se = cJSON_GetObjectItemCaseSensitive(st, "engine");
                int w = mt && st && words_equal(mt, st, why, sizeof why);
                int docs1 = ndocs(ws, &scope), cont1 = ncontent(ws, &scope), ntd = ntranscript_docs(ws, &scope, js(mt, "transcript_id"));
                rep("H04a", w, "%s", why);
                rep("H04b", mt && st && !strcmp(js(ms, "asset_id"), js(ss, "asset_id")) && !strcmp(js(ms, "asset_sha256"), js(ss, "asset_sha256")) &&
                                !strcmp(js(ms, "asset_sha256"), a.sha256),
                    "source identity kept: asset %s sha %s (Studio %s %s)", js(ms, "asset_id"), js(ms, "asset_sha256"), js(ss, "asset_id"), js(ss, "asset_sha256"));
                rep("H04c", mt && st && !strcmp(js(me, "package_id"), js(se, "package_id")) && !strcmp(js(me, "package_version"), js(se, "package_version")) &&
                                !strcmp(js(mt, "transcript_id"), js(st, "transcript_id")) && !strcmp(js(mt, "language"), js(st, "language")),
                    "provenance kept: model %s@%s, transcript_id %s, language %s (Studio %s@%s %s %s)", js(me, "package_id"), js(me, "package_version"),
                    js(mt, "transcript_id"), js(mt, "language"), js(se, "package_id"), js(se, "package_version"), js(st, "transcript_id"), js(st, "language"));
                rep("H04d", mt && st && !strcmp(js(mt, "content_id"), d->content_id) && !strcmp(js(st, "content_id"), d->content_id) && cont1 == cont0 &&
                                !strcmp(d->transcript_doc_id, j.transcript_doc_id) && ntd == 1 && docs1 == docs0 + 1,
                    "content identity: Media content_id %s, Studio project content_id %s, project transcript content_id %s; content items %d -> %d; "
                    "Studio source transcript doc %s = Media doc %s; documents holding transcript %s: %d; documents %d -> %d (+1 = the project only)",
                    js(mt, "content_id"), d->content_id, js(st, "content_id"), cont0, cont1, d->transcript_doc_id, j.transcript_doc_id, js(mt, "transcript_id"), ntd, docs0, docs1);
            }
        }
        cJSON_Delete(st);
        /* H05 the existing project is untouched */
        {
            char *a1 = entity(ws, &scope, proj1), *a2 = entity(ws, &scope, tdoc1);
            int same = a1 && a2 && e_proj && e_tdoc && !strcmp(a1, e_proj) && !strcmp(a2, e_tdoc);
            int ov = 0;
            if (bb_ss_open(proj1) == BBF_OK) { settle(60); ov = d->noverrides; bb_ss_close(); settle(30); }
            rep("H05", same && ov >= 2, "existing project and its transcript byte-identical after the handoff (%s), overrides still %d", same ? "yes" : "NO", ov);
            bbf_free(a1); bbf_free(a2);
        }
        /* H05b the imported project: overrides saved, close + reopen without truncation, re-import reopens it */
        {
            char pj[37];
            int nw = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(mt, "words")), ok1, ok2, docs0, cont0, ov = 0, words = 0;
            cJSON *rt;
            bb_ss_import_file(path); settle(180);   /* the H03 project is not open after H05: the same import reopens it */
            bbf_strlcpy(pj, d->doc_id, sizeof pj);
            ok1 = d->import_status == BBF_OK && d->import_reused == 2 && d->state == BB_SS_READY;
            if (ok1) { bb_ss_set_override_highlight(2, 1); settle(60); bb_ss_set_override_break(4, 1); settle(60); bb_ss_save(); settle(60); }
            ok1 = ok1 && d->save_status == BBF_OK;
            bb_ss_close(); settle(30);
            if (bb_ss_open(pj) == BBF_OK) { settle(60); ov = d->noverrides; words = d->nwords; }
            rt = studio_transcript();
            ok2 = rt && words_equal(mt, rt, why, sizeof why) && words == nw && ov >= 2;
            cJSON_Delete(rt);
            bb_ss_close(); settle(30);
            docs0 = ndocs(ws, &scope); cont0 = ncontent(ws, &scope);
            bb_ss_import_file(path); settle(180);
            rep("H05b", ok1 && ok2 && d->import_status == BBF_OK && d->import_reused == 2 && !strcmp(d->doc_id, pj) && d->noverrides >= 2 &&
                            ndocs(ws, &scope) == docs0 && ncontent(ws, &scope) == cont0,
                "imported project %s: overrides saved (%s); reopened with %d of %d words, %d overrides (%s); re-import of the same file -> %s bound %d, project %s, "
                "overrides %d, documents %d -> %d, content items %d -> %d (nothing created)", pj, ok1 ? "yes" : "NO", words, nw, ov, why,
                bbf_status_name(d->import_status), d->import_reused, d->doc_id, d->noverrides, docs0, ndocs(ws, &scope), cont0, ncontent(ws, &scope));
            bb_ss_close(); settle(30);
        }
        /* H06 the long (range-parts) transcript handed off: outcome recorded, nothing partial */
        {
            static bb_ma_job lj;
            char aid2[37], jid2[37], real2[37], lp[1300];
            int before = d->nproj, rc;
            snprintf(path, sizeof path, "%s/sp_long60.mkv", fx);
            memset(&e, 0, sizeof e);
            bb_ma_import(&g_rt, path, aid2, dp, &e); settle(300);
            if (bb_ma_import_resolve(aid2, real2) == BBF_OK) bbf_strlcpy(aid2, real2, sizeof aid2);
            memset(&e, 0, sizeof e);
            bb_ma_transcribe(&g_rt, aid2, "fa", &md[0].pin, NULL, jid2, &e); settle(1800);
            bb_ma_job_get(ws, jid2, &lj, &e);
            snprintf(lp, sizeof lp, "%s/handoff long.transcript.json", root);
            rc = bb_ma_transcript_export_job(ws, &scope, &lj, lp, &e);
            bb_ss_refresh_projects(); settle(30); before = d->nproj;
            {
                int docs0 = ndocs(ws, &scope), cont0 = ncontent(ws, &scope), ist;
                ist = bb_ss_import_file(lp); settle(300);
                bb_ss_refresh_projects(); settle(30);
                rep("H06", rc == BBF_OK && lj.nparts >= 2 && lj.parts_state == BB_MA_PARTS_COMPLETE &&
                                ist == BBF_OK && d->import_status == BBF_E_UNSUPPORTED && strstr(d->import_err, "nothing was created") &&
                                d->nproj == before && ndocs(ws, &scope) == docs0 && ncontent(ws, &scope) == cont0,
                    "long transcript: %d words in %d parts (set %s) reassembled and exported (%s); Studio import refused explicitly: %s (%s); "
                    "projects %d -> %d, documents %d -> %d, content items %d -> %d (nothing created; long-transcript Studio editing stays gated, D-SS-01)",
                    lj.transcript_words, lj.nparts, lj.parts_set_id, bbf_status_name(rc), bbf_status_name(d->import_status), d->import_err, before, d->nproj,
                    docs0, ndocs(ws, &scope), cont0, ncontent(ws, &scope));
            }
        }
        cJSON_Delete(mt);
    }
    bbf_free(e_proj); bbf_free(e_tdoc);
    {
        char out[1200], *s = cJSON_Print(g_rep);
        snprintf(out, sizeof out, "%s/ma_ss.json", root);
        if (s) { bbf_write_file_atomic(out, s, strlen(s)); cJSON_free(s); }
    }
    bb_ma_quiesce(&g_rt, 20000);
    bb_ss_quiesce(5000);
    bb_services_bind(NULL);
    return CHECK_DONE("ma_ss_handoff");
}
