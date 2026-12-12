#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* PH06-MA-I02-FINAL MA-06: the REAL producer -> consumer transcript handoff, Media workflow (PR #101) -> Subtitle Studio
 * (PR #93), in a throw-away combined build (BB_ENG_MEDIA_WORKFLOW=ON + BB_ENG_SUBTITLE_STUDIO=ON, CI merge of the pinned
 * heads; nothing of #93 is committed to #101 and NO consumer patch is applied: the Studio is exercised exactly as PR #93
 * implements it, through its own Media handoff entry bb_ss_import_transcript(content_id, transcript_doc_id)).
 * Each check is classed:
 *   P  shared requirement the combination must meet; a FAIL fails the job
 *   C  consumer-side requirement owned by PR #93; the observed outcome is recorded as PASS or FINDING (CF-n, handed to
 *      the PR #93 owner in tools/ci/ma06/CONSUMER_FINDINGS.md) and does not fail this job
 *   H01  an existing Studio project with saved manual overrides - its stored entities recorded            (P)
 *   H02  Media transcribes sp_off.mkv (+12.345 s) with the pinned model; verified handoff file exported   (P)
 *   H03  the Studio opens the Media transcript document through bb_ss_import_transcript                    (P)
 *   H04a word ids, text, segment ids, absolute start/end, confidence (null kept) equal                     (P)
 *   H04b source asset id + digest equal (original content identity of the media)                          (P)
 *   H04c engine/model identity, transcript_id and language equal (provenance)                             (P)
 *   H04d content identity: project + project transcript on the Media content item, no new content item     (P)
 *   H04e transcript reuse: the stored Media transcript document reused, not copied                         (P, D1)
 *   H04f the Media transcript document itself unchanged (rev 1, body byte-equal)                           (P)
 *   H05  the existing project's stored entities (rev + sha + bytes) and its overrides unchanged            (P)
 *   H05a overrides on the imported project saved; close + reopen: every word, overrides kept               (P)
 *   H05b idempotent re-import: the same transcript again reopens that project with its overrides, nothing  (P, D1)
 *        created
 *   H05c a repeated handoff never alters the first project or the Media document                          (P)
 *   MA-06 D1 on the long (multi-part) transcript, final contract e76354bf, consumer PR #93 I04 c711c85f:
 *   H06a handoff of one of its stored part documents: refused long_gated, nothing written (editing gated)       (P)
 *   H06b its handoff file through the file import: refused long_gated, nothing written (editing gated)          (P)
 *   H06c POSITIVE interoperability (gates D1): the consumer verifies the producer's transcript_ref over the     (P)
 *        exact producer part set - complete (every word, every part), the same compose digest as Media, then
 *        gated with nothing written; the same import repeated gives the same outcome (idempotent); no copied
 *        transcript document exists; every producer part document byte-identical to its stored bytes before
 *        the consumer ran; Media reassembles every word from the same set
 *   H06d NEGATIVE control: truncated reference (final part dropped) keeping its commitment -> R13a refusal      (P)
 *        by the consumer and by Media, nothing written, nothing composed
 *   H06e NEGATIVE control: the truncated reference recommitted to the prefix -> R14 (unreferenced_part)        (P)
 *        refusal by the consumer and by Media, nothing written, nothing composed
 *   H06f NEGATIVE control (last; storage never deletes): an intentionally duplicated source part -> R14        (P)
 *        refusal by Media and by the consumer (MS-F2), nothing written, nothing composed
 *   A correct refusal in H06d-H06f is a passing negative control, never Media-Subtitle interoperability.
 * usage: ma_ss_handoff ROOT KIT FX PINS DIST... ; writes ROOT/ma_ss.json (+ ROOT/ma_ss_findings.json) */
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
static int g_findings;
static void rep_c(const char *id, char cls, const char *cf, int ok, const char *fmt, va_list ap) {
    char b[2048];
    cJSON *o = cJSON_CreateObject();
    const char *v = ok ? "PASS" : (cls == 'P' ? "FAIL" : "FINDING");
    vsnprintf(b, sizeof b, fmt, ap);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "class", cls == 'P' ? "shared" : "consumer");
    if (cf) cJSON_AddStringToObject(o, "finding", cf);
    cJSON_AddStringToObject(o, "verdict", v);
    cJSON_AddStringToObject(o, "evidence", b);
    cJSON_AddItemToArray(g_rep, o);
    printf("%s %s%s%s %s\n", v, id, cf ? " " : "", cf ? cf : "", b);
    if (cls == 'P') CHECK(ok); else if (!ok) g_findings++;
}
static void rep(const char *id, int ok, const char *fmt, ...) { va_list ap; va_start(ap, fmt); rep_c(id, 'P', NULL, ok, fmt, ap); va_end(ap); }
static void repc(const char *id, const char *cf, int ok, const char *fmt, ...) { va_list ap; va_start(ap, fmt); rep_c(id, 'C', cf, ok, fmt, ap); va_end(ap); }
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
    char wsid[37], brand[37], proj1[37] = "", tdoc1[37] = "", pj[37] = "", *e_proj = NULL, *e_tdoc = NULL, path[1300];
    const bb_ss *d;
    const char *root, *kit, *fx, *pins;
    int i, ok, nproj0 = 0;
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
        /* H03 the Studio's own Media handoff entry on the stored Media transcript document */
        {
            int docs0 = ndocs(ws, &scope), cont0 = ncontent(ws, &scope), ist;
            char *tdoc0 = entity(ws, &scope, j.transcript_doc_id);
            bb_ss_refresh_projects(); settle(30); nproj0 = d->nproj;
            ist = bb_ss_import_transcript(a.content_id, j.transcript_doc_id); settle(180);
            bbf_strlcpy(pj, d->doc_id, sizeof pj);
            rep("H03", ist == BBF_OK && d->import_status == BBF_OK && d->state == BB_SS_READY && strcmp(d->doc_id, proj1) && d->compose_status == BBF_OK,
                "bb_ss_import_transcript(%s, %s): %s/%s, new project %s (existing %s), compose %s, %d words, %d cues (%s)", a.content_id, j.transcript_doc_id,
                bbf_status_name(ist), bbf_status_name(d->import_status), d->doc_id, proj1, bbf_status_name(d->compose_status), d->nwords, d->ncues, d->import_err);
            st = studio_transcript();
            {
                const cJSON *ms = cJSON_GetObjectItemCaseSensitive(mt, "source"), *ss = cJSON_GetObjectItemCaseSensitive(st, "source");
                const cJSON *me = cJSON_GetObjectItemCaseSensitive(mt, "engine"), *se = cJSON_GetObjectItemCaseSensitive(st, "engine");
                int w = mt && st && words_equal(mt, st, why, sizeof why);
                int docs1 = ndocs(ws, &scope), cont1 = ncontent(ws, &scope), ntd = ntranscript_docs(ws, &scope, js(mt, "transcript_id"));
                char *tdocA = entity(ws, &scope, j.transcript_doc_id);
                rep("H04a", w, "%s", why);
                rep("H04b", mt && st && !strcmp(js(ms, "asset_id"), js(ss, "asset_id")) && !strcmp(js(ms, "asset_sha256"), js(ss, "asset_sha256")) &&
                                !strcmp(js(ms, "asset_sha256"), a.sha256),
                    "source identity kept: asset %s sha %s (Studio %s %s)", js(ms, "asset_id"), js(ms, "asset_sha256"), js(ss, "asset_id"), js(ss, "asset_sha256"));
                rep("H04c", mt && st && !strcmp(js(me, "package_id"), js(se, "package_id")) && !strcmp(js(me, "package_version"), js(se, "package_version")) &&
                                !strcmp(js(mt, "transcript_id"), js(st, "transcript_id")) && !strcmp(js(mt, "language"), js(st, "language")),
                    "provenance kept: model %s@%s, transcript_id %s, language %s (Studio %s@%s %s %s)", js(me, "package_id"), js(me, "package_version"),
                    js(mt, "transcript_id"), js(mt, "language"), js(se, "package_id"), js(se, "package_version"), js(st, "transcript_id"), js(st, "language"));
                rep("H04d", mt && st && !strcmp(js(mt, "content_id"), d->content_id) && !strcmp(js(st, "content_id"), d->content_id) && cont1 == cont0,
                    "content identity: Media content_id %s, Studio project content_id %s, project transcript content_id %s; content items %d -> %d",
                    js(mt, "content_id"), d->content_id, js(st, "content_id"), cont0, cont1);
                rep("H04e", !strcmp(d->transcript_doc_id, j.transcript_doc_id) && ntd == 1 && docs1 == docs0 + 1,
                     "Studio source transcript doc %s vs Media doc %s; documents holding transcript %s: %d; documents %d -> %d (reuse = +1, the project only)",
                     d->transcript_doc_id, j.transcript_doc_id, js(mt, "transcript_id"), ntd, docs0, docs1);
                rep("H04f", tdoc0 && tdocA && !strcmp(tdoc0, tdocA), "Media transcript document %s byte-identical after the handoff (%s)", j.transcript_doc_id, tdoc0 && tdocA && !strcmp(tdoc0, tdocA) ? "yes" : "NO");
                bbf_free(tdocA);
            }
            bbf_free(tdoc0);
        }
        cJSON_Delete(st);
        /* H05 the existing project is untouched */
        {
            char *a1 = entity(ws, &scope, proj1), *a2 = entity(ws, &scope, tdoc1);
            int same = a1 && a2 && e_proj && e_tdoc && !strcmp(a1, e_proj) && !strcmp(a2, e_tdoc);
            int ov = 0;
            bb_ss_close(); settle(30);
            if (bb_ss_open(proj1) == BBF_OK) { settle(60); ov = d->noverrides; bb_ss_close(); settle(30); }
            rep("H05", same && ov >= 2, "existing project and its transcript byte-identical after the handoff (%s), overrides still %d", same ? "yes" : "NO", ov);
            bbf_free(a1); bbf_free(a2);
        }
        /* H05a overrides on the imported project, save, close + reopen; H05b/H05c repeated handoff */
        {
            int nw = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(mt, "words")), ok1 = 0, ok2, docs0, cont0, ov = 0, words = 0, ist;
            char *pj_e, *td_e, *pj_a, *td_a;
            cJSON *rt;
            if (bb_ss_open(pj) == BBF_OK && settle(60) && d->state == BB_SS_READY) {
                bb_ss_set_override_highlight(2, 1); settle(60); bb_ss_set_override_break(4, 1); settle(60); bb_ss_save(); settle(60);
                ok1 = d->save_status == BBF_OK;
            }
            bb_ss_close(); settle(30);
            if (bb_ss_open(pj) == BBF_OK) { settle(60); ov = d->noverrides; words = d->nwords; }
            rt = studio_transcript();
            ok2 = rt && words_equal(mt, rt, why, sizeof why) && words == nw && ov >= 2;
            cJSON_Delete(rt);
            bb_ss_close(); settle(30);
            rep("H05a", ok1 && ok2, "handed-off project %s: overrides saved (%s); reopened with %d of %d words, %d overrides (%s)", pj, ok1 ? "yes" : "NO", words, nw, ov, why);
            pj_e = entity(ws, &scope, pj); td_e = entity(ws, &scope, j.transcript_doc_id);
            bb_ss_refresh_projects(); settle(30); nproj0 = d->nproj;
            docs0 = ndocs(ws, &scope); cont0 = ncontent(ws, &scope);
            ist = bb_ss_import_transcript(a.content_id, j.transcript_doc_id); settle(180);
            {
                int same_proj = d->state == BB_SS_READY && !strcmp(d->doc_id, pj), docs1 = ndocs(ws, &scope), cont1 = ncontent(ws, &scope);
                int reop = d->import_reopened, ov2 = d->state == BB_SS_READY ? d->noverrides : -1;
                char got[37]; bbf_strlcpy(got, d->doc_id, sizeof got);
                bb_ss_close(); settle(30);
                bb_ss_refresh_projects(); settle(30);
                rep("H05b", ist == BBF_OK && d->import_status == BBF_OK && same_proj && reop && ov2 >= 2 && docs1 == docs0 && cont1 == cont0 && d->nproj == nproj0,
                    "repeated handoff of transcript %s -> %s/%s, open project %s (first %s, reopened %d), overrides kept %d, projects %d -> %d, documents %d -> %d, "
                    "content items %d -> %d (idempotent = the first project reopened with its overrides, nothing created)", j.transcript_doc_id, bbf_status_name(ist),
                    bbf_status_name(d->import_status), got, pj, reop, ov2, nproj0, d->nproj, docs0, docs1, cont0, cont1);
            }
            pj_a = entity(ws, &scope, pj); td_a = entity(ws, &scope, j.transcript_doc_id);
            rep("H05c", pj_e && td_e && pj_a && td_a && !strcmp(pj_e, pj_a) && !strcmp(td_e, td_a),
                "after the repeated handoff: first project %s and Media transcript %s byte-identical (%s); content items unchanged (%d)", pj, j.transcript_doc_id,
                pj_e && pj_a && !strcmp(pj_e, pj_a) && td_e && td_a && !strcmp(td_e, td_a) ? "yes" : "NO", ncontent(ws, &scope));
            bbf_free(pj_e); bbf_free(td_e); bbf_free(pj_a); bbf_free(td_a);
        }
        /* H06 the long (range-parts) transcript */
        {
            static bb_ma_job lj;
            char aid2[37], jid2[37], real2[37], lp[1300];
            bb_ma_asset a2;
            int rc, ist, docs0, cont0, docs1, cont1, nwopen = -1;
            snprintf(path, sizeof path, "%s/sp_long60.mkv", fx);
            memset(&e, 0, sizeof e);
            bb_ma_import(&g_rt, path, aid2, dp, &e); settle(300);
            if (bb_ma_import_resolve(aid2, real2) == BBF_OK) bbf_strlcpy(aid2, real2, sizeof aid2);
            bb_ma_asset_get(ws, aid2, &a2, &e);
            memset(&e, 0, sizeof e);
            bb_ma_transcribe(&g_rt, aid2, "fa", &md[0].pin, NULL, jid2, &e); settle(1800);
            bb_ma_job_get(ws, jid2, &lj, &e);
            snprintf(lp, sizeof lp, "%s/handoff long.transcript.json", root);
            rc = bb_ma_transcript_export_job(ws, &scope, &lj, lp, &e);
            {
                bb_ma_store_ctx sc2 = { ws, &scope };
                char *src0[BB_MA_MAX_PARTS], **ids = NULL, sha[65] = "", csha[65] = "", creason[40] = "", *ref = bb_ma_transcript_ref_json(&lj, NULL), *t = NULL;
                int nids = 0, k, foreign, rc14, ok, cw = 0, cseg = 0, proj0, same_bytes;
                bb_ma_tref_result res;
                cJSON *o;
                memset(src0, 0, sizeof src0);
                /* the producer's stored part documents, exactly as stored before the consumer runs */
                for (k = 0; k < lj.nparts && k < BB_MA_MAX_PARTS; k++) src0[k] = entity(ws, &scope, lj.part[k].doc_id);
#define H06_STATE(dv, pv, cv) do { bb_ss_refresh_projects(); settle(30); (pv) = d->nproj; (dv) = ndocs(ws, &scope); (cv) = ncontent(ws, &scope); } while (0)
                /* H06a the Studio's handoff entry on one stored part document: gated, nothing written */
                bb_ss_close(); settle(30);
                H06_STATE(docs0, proj0, cont0);
                ist = bb_ss_import_transcript(a2.content_id, lj.transcript_doc_id); settle(300);
                if (d->state == BB_SS_READY) nwopen = d->nwords;
                bb_ss_close(); settle(30);
                H06_STATE(docs1, nproj0, cont1);
                rep("H06a", ist == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.long_gated") && nwopen < 0 && nproj0 == proj0 && docs1 == docs0 && cont1 == cont0,
                    "long transcript %d words in %d parts (set %s); handoff of part document %s -> %s (%s %s); opened %d; projects %d -> %d, documents %d -> %d, "
                    "content items %d -> %d (gated, nothing written)", lj.transcript_words, lj.nparts, lj.transcript_id, lj.transcript_doc_id, bbf_status_name(ist),
                    d->import_reason_key, d->import_err, nwopen, proj0, nproj0, docs0, docs1, cont0, cont1);
                /* H06b the long handoff file through the Studio's file import: gated, nothing written */
                nwopen = -1;
                ist = bb_ss_import_file(lp); settle(300);
                if (d->state == BB_SS_READY) nwopen = d->nwords;
                bb_ss_close(); settle(30);
                H06_STATE(docs0, proj0, cont0);
                rep("H06b", rc == BBF_OK && d->import_status == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.long_gated") && nwopen < 0 &&
                    proj0 == nproj0 && docs0 == docs1 && cont0 == cont1,
                    "long handoff file exported (%s); file import -> %s/%s (%s %s); opened %d; projects %d -> %d, documents %d -> %d, content items %d -> %d "
                    "(gated, nothing written)", bbf_status_name(rc), bbf_status_name(ist), bbf_status_name(d->import_status), d->import_reason_key, d->import_err,
                    nwopen, nproj0, proj0, docs1, docs0, cont1, cont0);
                /* H06c POSITIVE interoperability: the consumer verifies the producer's reference over the exact producer set */
                {
                    int ist1, ist2, w1, p1, w2, p2, vrc;
                    char k1[64], k2[64];
                    ist1 = ref ? bb_ss_import_ref(ref) : BBF_E_STATE; settle(120);
                    w1 = d->ref_words; p1 = d->ref_parts; bbf_strlcpy(k1, d->import_reason_key, sizeof k1);
                    bb_ss_close(); settle(30);
                    ist2 = ref ? bb_ss_import_ref(ref) : BBF_E_STATE; settle(120);
                    w2 = d->ref_words; p2 = d->ref_parts; bbf_strlcpy(k2, d->import_reason_key, sizeof k2);
                    bb_ss_close(); settle(30);
                    H06_STATE(docs1, nproj0, cont1);
                    vrc = ref ? bb_ss_verify_ref(ref, lj.content_id, &cw, &cseg, csha, creason) : BBF_E_STATE;
                    memset(&e, 0, sizeof e);
                    bb_ma_set_list_store(&sc2, lj.content_id, lj.transcript_id, &ids, &nids, &e);
                    bb_ma_set_list_free(ids, nids); ids = NULL;
                    foreign = nids - lj.nparts;
                    same_bytes = lj.nparts >= 2;
                    for (k = 0; k < lj.nparts && k < BB_MA_MAX_PARTS; k++) {
                        char *now = entity(ws, &scope, lj.part[k].doc_id);
                        if (!src0[k] || !now || strcmp(src0[k], now)) same_bytes = 0;
                        bbf_free(now);
                    }
                    memset(&res, 0, sizeof res);
                    memset(&e, 0, sizeof e);
                    rc14 = ref ? bb_ma_tref_verify(ref, lj.content_id, bb_ma_rev_read_store, bb_ma_set_list_store, &sc2, 0, &res, &e) : BBF_E_STATE;
                    bb_ma_tref_result_free(&res);
                    memset(&e, 0, sizeof e);
                    t = bb_ma_transcript_load_ex(ws, &scope, &lj, sha, &e);
                    o = t ? cJSON_Parse(t) : NULL;
                    k = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(o, "words"));
                    ok = ref && lj.ref_v == 1 &&
                         ist1 == BBF_E_UNSUPPORTED && !strcmp(k1, "ss.reason.long_gated") && w1 == lj.transcript_words && p1 == lj.nparts &&
                         ist2 == ist1 && !strcmp(k2, k1) && w2 == w1 && p2 == p1 &&
                         vrc == BBF_OK && cw == lj.transcript_words && !strcmp(csha, sha) &&
                         nproj0 == proj0 && docs1 == docs0 && cont1 == cont0 &&
                         foreign == 0 && same_bytes && rc14 == BBF_OK && o && k == lj.transcript_words;
                    rep("H06c", ok,
                        "POSITIVE interoperability on transcript %s (%d parts, %d words): consumer import_ref -> %s %s, verified %d words / %d parts; repeated -> %s %s, "
                        "%d / %d (idempotent); consumer verify %s %d words, compose %s; Media verify %s, reassembled %d words, compose %s (%s); projects %d -> %d, "
                        "documents %d -> %d, content items %d -> %d; copied transcript documents %d; producer part documents byte-identical %s",
                        lj.transcript_id, lj.nparts, lj.transcript_words, bbf_status_name(ist1), k1, w1, p1, bbf_status_name(ist2), k2, w2, p2,
                        bbf_status_name(vrc), cw, csha, bbf_status_name(rc14), k, sha, !strcmp(csha, sha) ? "same" : "DIFFERENT", proj0, nproj0, docs0, docs1,
                        cont0, cont1, foreign, same_bytes ? "yes" : "NO");
                    cJSON_Delete(o); bbf_free(t); t = NULL;
                }
                if (ref) { char rp[1300]; snprintf(rp, sizeof rp, "%s/handoff_long.transcript_ref.json", root); bbf_write_file_atomic(rp, ref, strlen(ref)); }
                /* H06d / H06e negative controls on the real reference: truncated keeping its commitment (R13a), then
                 * recommitted to the prefix (R14). Both implementations refuse; nothing written, nothing composed. */
                {
                    cJSON *ro = ref ? cJSON_Parse(ref) : NULL, *pa = cJSON_GetObjectItemCaseSensitive(ro, "parts"), *cm = cJSON_GetObjectItemCaseSensitive(ro, "commitment");
                    int last = cJSON_GetArraySize(pa) - 1, pass;
                    for (pass = 0; pass < 2; pass++) {
                        char *tr, mreason[40] = "", mrule[16] = "", key[64] = "";
                        int mrc, crc, irc, cw2 = 0, cs2 = 0, d0, p0, c0, d1, p1, c1;
                        char cs[65] = "", cr[40] = "";
                        if (pass == 0) cJSON_DeleteItemFromArray(pa, last);
                        else {
                            cJSON *ex = cJSON_GetObjectItemCaseSensitive(cm, "extent_us");
                            cJSON_ReplaceItemInObjectCaseSensitive(cm, "part_count", cJSON_CreateNumber(last));
                            if (ex) cJSON_ReplaceItemInObjectCaseSensitive(ex, "end_us", cJSON_CreateNumber((double)lj.part[last - 1].end_us));
                        }
                        tr = ro && last >= 1 ? cJSON_PrintUnformatted(ro) : NULL;
                        memset(&res, 0, sizeof res); memset(&e, 0, sizeof e);
                        mrc = tr ? bb_ma_tref_verify(tr, lj.content_id, bb_ma_rev_read_store, bb_ma_set_list_store, &sc2, 0, &res, &e) : BBF_E_STATE;
                        bbf_strlcpy(mreason, res.reason, sizeof mreason); bbf_strlcpy(mrule, res.rule, sizeof mrule);
                        bb_ma_tref_result_free(&res);
                        crc = tr ? bb_ss_verify_ref(tr, lj.content_id, &cw2, &cs2, cs, cr) : BBF_E_STATE;
                        H06_STATE(d0, p0, c0);
                        irc = tr ? bb_ss_import_ref(tr) : BBF_E_STATE; settle(120);
                        bbf_strlcpy(key, d->import_reason_key, sizeof key);
                        bb_ss_close(); settle(30);
                        H06_STATE(d1, p1, c1);
                        if (pass == 0)
                            rep("H06d", mrc == BBF_E_VERIFY && !strcmp(mrule, "R13a") && !strcmp(mreason, "incomplete_set") && crc != BBF_OK && !strcmp(cr, "incomplete_set") &&
                                irc != BBF_OK && strcmp(key, "ss.reason.long_gated") && d1 == d0 && p1 == p0 && c1 == c0,
                                "NEGATIVE control: reference truncated to %d of %d parts, commitment kept -> Media %s %s/%s; consumer verify %s %s; consumer import %s (%s); "
                                "projects %d -> %d, documents %d -> %d, content items %d -> %d (refused, nothing written)", last, lj.nparts, bbf_status_name(mrc), mreason,
                                mrule, bbf_status_name(crc), cr, bbf_status_name(irc), key, p0, p1, d0, d1, c0, c1);
                        else
                            rep("H06e", mrc == BBF_E_VERIFY && !strcmp(mrule, "R14") && !strcmp(mreason, "unreferenced_part") && crc != BBF_OK && !strcmp(cr, "unreferenced_part") &&
                                irc != BBF_OK && strcmp(key, "ss.reason.long_gated") && d1 == d0 && p1 == p0 && c1 == c0,
                                "NEGATIVE control: truncated reference recommitted to %d parts -> Media %s %s/%s; consumer verify %s %s; consumer import %s (%s); "
                                "projects %d -> %d, documents %d -> %d, content items %d -> %d (refused, nothing written)", last, bbf_status_name(mrc), mreason, mrule,
                                bbf_status_name(crc), cr, bbf_status_name(irc), key, p0, p1, d0, d1, c0, c1);
                        if (tr) cJSON_free(tr);
                    }
                    cJSON_Delete(ro);
                }
                /* H06f negative control (last: storage never deletes): an intentional duplicate of source part 0 */
                {
                    char *pd = NULL, ps[65] = "", dup[37] = "", op[37] = "";
                    int crc, n2;
                    bbf_rev_ref dref;
                    BBF_STRUCT_INIT_HEADER(dref, bbf_rev_ref, 1);
                    memset(&e, 0, sizeof e);
                    crc = bb_ma_rev_read_store(&sc2, lj.part[0].doc_id, 1, &pd, ps, &e);
                    if (crc == BBF_OK) crc = bbf_entity_create(ws, &scope, "document", NULL, pd, dup, &dref, op, &e);
                    bbf_free(pd);
                    memset(&res, 0, sizeof res); memset(&e, 0, sizeof e);
                    rc14 = ref ? bb_ma_tref_verify(ref, lj.content_id, bb_ma_rev_read_store, bb_ma_set_list_store, &sc2, 0, &res, &e) : BBF_E_STATE;
                    memset(&e, 0, sizeof e);
                    t = bb_ma_transcript_load_ex(ws, &scope, &lj, sha, &e);
                    ids = NULL; nids = 0;
                    bb_ma_set_list_store(&sc2, lj.content_id, lj.transcript_id, &ids, &nids, &e);
                    bb_ma_set_list_free(ids, nids);
                    n2 = nids;
                    {   /* MS-F2: the consumer refuses the same reference over the same store (R14), nothing written */
                        int cvr, cir, cw3 = 0, cs3 = 0, d0, p0, c0, d1, p1, c1;
                        char cs[65] = "", cr[40] = "", key[64] = "";
                        cvr = ref ? bb_ss_verify_ref(ref, lj.content_id, &cw3, &cs3, cs, cr) : BBF_E_STATE;
                        H06_STATE(d0, p0, c0);
                        cir = ref ? bb_ss_import_ref(ref) : BBF_E_STATE; settle(120);
                        bbf_strlcpy(key, d->import_reason_key, sizeof key);
                        bb_ss_close(); settle(30);
                        H06_STATE(d1, p1, c1);
                        rep("H06f", crc == BBF_OK && n2 == lj.nparts + 1 && rc14 == BBF_E_VERIFY && !strcmp(res.reason, "unreferenced_part") && !strcmp(res.rule, "R14") && t == NULL &&
                            cvr == BBF_E_VERIFY && !strcmp(cr, "unreferenced_part") && cir != BBF_OK && strcmp(key, "ss.reason.long_gated") && d1 == d0 && p1 == p0 && c1 == c0,
                            "NEGATIVE control: duplicate %s of source part %s stored (%s); stored documents of this transcript %d (producer %d); Media refused "
                            "%s/%s/%s, nothing composed (%s); consumer verify %s %s; consumer import %s (%s); projects %d -> %d, documents %d -> %d, content items %d -> %d",
                            dup, lj.part[0].doc_id, bbf_status_name(crc), n2, lj.nparts, bbf_status_name(rc14), res.reason, res.rule, t ? "COMPOSED" : "ok",
                            bbf_status_name(cvr), cr, bbf_status_name(cir), key, p0, p1, d0, d1, c0, c1);
                    }
                    bb_ma_tref_result_free(&res);
                    bbf_free(t);
                }
#undef H06_STATE
                for (k = 0; k < BB_MA_MAX_PARTS; k++) bbf_free(src0[k]);
                bbf_free(ref);
            }
        }
        cJSON_Delete(mt);
    }
    bbf_free(e_proj); bbf_free(e_tdoc);
    {
        char out[1200], *s = cJSON_Print(g_rep);
        snprintf(out, sizeof out, "%s/ma_ss.json", root);
        if (s) { bbf_write_file_atomic(out, s, strlen(s)); cJSON_free(s); }
        snprintf(out, sizeof out, "%s/ma_ss_findings.txt", root);
        {   char f[128]; int n = snprintf(f, sizeof f, "consumer_findings=%d\n", g_findings); bbf_write_file_atomic(out, f, (size_t)n); }
        printf("consumer findings (PR #93, recorded, not failing): %d\n", g_findings);
    }
    bb_ma_quiesce(&g_rt, 20000);
    bb_ss_quiesce(5000);
    bb_services_bind(NULL);
    return CHECK_DONE("ma_ss_handoff");
}
