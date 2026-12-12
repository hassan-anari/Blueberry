#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* BB-PRODUCT-I02 — integrated content workflow on the ACCEPTED engines (closes QA01-R1; live part of QA01-F1).
 * Part of the integrated navigation suite (test_ui_product_nav N01-N09 run headless everywhere); this executable needs
 * the accepted engineering packages and runs on the Windows x64 runner of product-i01-integrated:
 *   bb.director 0.8.2 + packs 1.0.1 (designated combined bytes, run 48769611455), bb.subtitle 1.1.0 + bb.tpl.core + fonts
 *   (preservation artifact 16431312166, inner 16424446582), runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1 + module.asr
 *   1.1.0 (preservation bundle, inner 16423014801 / 16425675775). Nothing is rebuilt or reissued here: each module installs
 *   them through its own engineering-kit action (Director, Subtitle) or the package manager import of the issued
 *   directories (Media, as ma_ss_handoff does). The shipped shell (bb_ui, headless) is bound to the real package manager,
 *   trust gate, native host, job system and workspace storage. Every case checks the STORED records, not only the UI:
 *   L01 PLAN-04 -> Director on the exact content UUID (route cnt + Director content key; never the newest item)
 *   L02 Director scene creation on that page: the saved scene document is bound to exactly that item; no new item
 *   L03 a scene of another item is refused (bb_ds_open_scene_of VERIFY; route open stated, nothing opened); a clean scene
 *       of another item left open is closed when Director is entered from the item
 *   L04 Media import into the originating item: the registry asset and the Media record carry that content_id, the
 *       registered SHA-256 is the file's, no new content item
 *   L05 refusal when the target is deleted, another brand's or unknown (Media import job and Director scene creation):
 *       nothing registered, no record, no content item, no scene document
 *   L06 Subtitle Studio with real persisted projects: SUB-01?cnt lists only that item's projects; QA01-F1 on the Studio
 *       and Export tabs: a clean project of another item is closed, a route naming one is refused, a dirty one is stated
 *       and kept (never discarded) until saved from the standalone page; deleted / unknown / other-brand origins stop the
 *       page; standalone navigation unchanged; restart reopens the item's project and refuses another item's
 *   L07 Back to content: Director, Media and Subtitle return to work/content/<the exact originating uuid>
 * usage: test_ui_product_live ROOT DIRECTOR_KIT SUBTITLE_KIT PKGDIR... ; writes ROOT/product_live.json */
#include "bb_ui_testkit.h"
#include "bb_director.h"
#include "bb_subtitle.h"
#include "bb_media.h"
#include "bb_nav.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bb_ui_state g_st;
static bb_shell *g_sh;
static cJSON *g_rep;
static bb_ma_rt g_rt;
static bbf_store *g_ws;
static bbf_scope g_sa;

static void rep(const char *id, int ok, const char *fmt, ...) {
    char b[2048];
    va_list ap;
    cJSON *o = cJSON_CreateObject();
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "verdict", ok ? "PASS" : "FAIL");
    cJSON_AddStringToObject(o, "evidence", b);
    cJSON_AddItemToArray(g_rep, o);
    printf("CASE %s %s %s\n", id, ok ? "PASS" : "FAIL", b);
    CHECK(ok);
}
static void ident(const char *name, const char *value) {   /* storage identities of the run, in the report */
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", "identity");
    cJSON_AddStringToObject(o, "name", name);
    cJSON_AddStringToObject(o, "value", value ? value : "");
    cJSON_AddItemToArray(g_rep, o);
    printf("IDENTITY %s %s\n", name, value ? value : "");
}
/* frames of the shipped shell until the module's work is done (each module polls on its own page) */
static int settle_ds(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ds_pending()) { if (bbf_now() > until) return 0; tk_frames(g_sh, 1); bbf_sleep_ms(5); }
    tk_frames(g_sh, 3);
    return 1;
}
static int settle_ss(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ss_pending()) { if (bbf_now() > until) return 0; tk_frames(g_sh, 1); bbf_sleep_ms(5); }
    tk_frames(g_sh, 3);
    return 1;
}
static int settle_ma(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ma_poll(&g_rt)) { if (bbf_now() > until) return 0; tk_frames(g_sh, 1); bbf_sleep_ms(5); }
    tk_frames(g_sh, 3);
    return 1;
}
static void go(const char *path) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (bb_router_navigate_path(&g_st.router, path, &e) != BBF_OK) printf("navigate %s: %s\n", path, e.message);
    tk_frames(g_sh, 6);
}
static int tree_has(const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
    int i;
    for (i = 0; t && needle && needle[0] && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static int has_key(const char *key) { return tree_has(bb_t(g_sh, key)); }
static const bb_location *cur(void) { return bb_router_current(&g_st.router); }
static const char *cur_id(void) { return bb_router_id(cur()->index); }
static const char *js(const cJSON *o, const char *k) { const char *v = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k)); return v ? v : ""; }
static int count_json(char *j) { cJSON *a = j ? cJSON_Parse(j) : NULL; int n = cJSON_IsArray(a) ? cJSON_GetArraySize(a) : -1; cJSON_Delete(a); bbf_free(j); return n; }
static int ncontent(void) { bbf_error e; memset(&e, 0, sizeof e); return count_json(bbf_content_list_json(g_ws, &g_sa, 0, &e)); }
static int ndocs(void) { bbf_error e; memset(&e, 0, sizeof e); return count_json(bbf_entity_list_json(g_ws, &g_sa, "document", 0, &e)); }
static char *doc_json(const char *id) { bbf_error e; memset(&e, 0, sizeof e); return id && id[0] ? bbf_entity_get_json(g_ws, &g_sa, "document", id, &e) : NULL; }
/* data.<field> of a stored document ("" when absent); body_field: data.body.<field> */
static void doc_field(const char *id, const char *field, int body_field, char *out, size_t cap) {
    char *j = doc_json(id);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (body_field) d = cJSON_GetObjectItemCaseSensitive(d, "body");
    bbf_strlcpy(out, js(d, field), cap);
    cJSON_Delete(o);
    bbf_free(j);
}
static int nscene_docs_for(const char *content_id) {   /* stored Director scene documents bound to content_id */
    bbf_error e; char *j; cJSON *a, *o; int n = 0;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(g_ws, &g_sa, "document", 0, &e);
    a = j ? cJSON_Parse(j) : NULL;
    bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data");
        if (!strcmp(js(d, "doc_kind"), "director_scene") && !strcmp(js(d, "content_id"), content_id)) n++;
    }
    cJSON_Delete(a);
    return n;
}
static int nassets_registered(const char *content_id) {   /* Media records of registered assets (content_id NULL: all) */
    static bb_ma_asset lst[BB_MA_MAX_ASSETS];
    bbf_error e; int n, i, k = 0;
    memset(&e, 0, sizeof e);
    n = bb_ma_assets_list(g_ws, lst, BB_MA_MAX_ASSETS, &e);
    for (i = 0; i < n && i < BB_MA_MAX_ASSETS; i++)
        if (!bb_ma_asset_is_import(lst[i].state) && (!content_id || !strcmp(lst[i].content_id, content_id))) k++;
    return k;
}
/* a short 16 kHz mono PCM WAV (distinct bytes per frequency: the library never registers the same bytes twice) */
static int write_wav(const char *path, int hz) {
    enum { RATE = 16000, N = 16000 };
    static unsigned char buf[44 + N * 2];
    unsigned char *p = buf;
    int i;
    uint32_t v;
#define PUT4(x) do { v = (uint32_t)(x); p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); p += 4; } while (0)
#define PUT2(x) do { v = (uint32_t)(x); p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p += 2; } while (0)
    memcpy(p, "RIFF", 4); p += 4; PUT4(36 + N * 2); memcpy(p, "WAVEfmt ", 8); p += 8;
    PUT4(16); PUT2(1); PUT2(1); PUT4(RATE); PUT4(RATE * 2); PUT2(2); PUT2(16);
    memcpy(p, "data", 4); p += 4; PUT4(N * 2);
    for (i = 0; i < N; i++) {   /* triangle wave: integer only, no libm */
        int period = RATE / hz, ph = i % period, s = ph < period / 2 ? -12000 + ph * 48000 / period : 12000 - (ph - period / 2) * 48000 / period;
        PUT2((uint16_t)(int16_t)s);
    }
#undef PUT4
#undef PUT2
    return bbf_write_file_atomic(path, buf, sizeof buf);
}
static int content_rev(const char *id, int64_t *rev) {
    bbf_error e; char *j; cJSON *o;
    memset(&e, 0, sizeof e);
    j = bbf_content_get_json(g_ws, &g_sa, id, &e);
    o = j ? cJSON_Parse(j) : NULL;
    *rev = o ? (int64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(o, "rev")) : 0;
    cJSON_Delete(o);
    bbf_free(j);
    return *rev > 0 ? BBF_OK : BBF_E_NOT_FOUND;
}
static int back_to(const char *id) {   /* "Back to content" on the current module page -> PLAN-04 of exactly id */
    int clicked = tk_click(g_sh, bb_t(g_sh, "nav.ctx.back"));
    tk_frames(g_sh, 6);
    return clicked && !strcmp(cur_id(), "PLAN-04") && cur()->nparams > 0 && !strcmp(cur()->val[0], id);
}

int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_jobs *jobs; bbf_host *host; bbf_pkgmgr *pm; bbf_scope sb;
    char wsid[37], ba[37], bbr[37], x[37], y[37], z[37], w[37], path[1400], f1[64], f2[64];
    char sx[37] = "", sy[37] = "", p1[37] = "", c1[37] = "", p2[37] = "", c2[37] = "", saved[512];
    const char *root, *unknown = "0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b";
    const bb_ds *dd;
    const bb_ss *sd;
    int64_t rev;
    int i, ok;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 5) { fprintf(stderr, "usage: test_ui_product_live ROOT DIRECTOR_KIT SUBTITLE_KIT PKGDIR...\n"); return 2; }
    root = argv[1];
    bbf_platform_init(NULL);
    g_rep = cJSON_CreateArray();
#ifdef _WIN32
    _putenv_s("BB_ENG_DIRECTOR_KIT", argv[2]);
    _putenv_s("BB_ENG_SUBTITLE_KIT", argv[3]);
#else
    setenv("BB_ENG_DIRECTOR_KIT", argv[2], 1);
    setenv("BB_ENG_SUBTITLE_KIT", argv[3], 1);
#endif
    bbf_rmtree(root);
    bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm && bbf_pkg_bind_storage(pm, &sc, &e) == BBF_OK && bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK);
    if (!pm) return CHECK_DONE("test_ui_product_live");
    bb_ma_engineering_trust(pm);
    {   /* the exact issued Media packages (never rebuilt): <dir>/packages/<id> or <dir>/<id> */
        static const char *const ORDER[][2] = { { "runtime.ffmpeg-min", "8.1.4-bb.4" }, { "module.media", "1.1.1" }, { "module.asr", "1.1.0" } };
        bb_ma_dep dp[BB_MA_DEP_COUNT];
        int k, n = 0, bad;
        for (k = 0; k < 3; k++) {
            int done = 0;
            for (i = 4; i < argc && !done; i++) {
                int lay;
                for (lay = 0; lay < 2 && !done; lay++) {
                    char dir[1200], probe[1300]; FILE *f;
                    snprintf(dir, sizeof dir, lay ? "%s/%s" : "%s/packages/%s", argv[i], ORDER[k][0]);
                    snprintf(probe, sizeof probe, "%s/%s-%s.manifest.json", dir, ORDER[k][0], ORDER[k][1]);
                    if (!(f = fopen(probe, "rb"))) continue;
                    fclose(f);
                    memset(&e, 0, sizeof e);
                    if (bbf_pkg_import(pm, dir, ORDER[k][0], ORDER[k][1], NULL, &e) == BBF_OK) { n++; done = 1; }
                    else printf("import %s: %s\n", ORDER[k][0], e.message);
                }
            }
        }
        bad = bb_ma_deps_check(pm, 1, dp);
        rep("L00a.media_packages", n == 3 && bad == 0, "issued runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0 imported %d of 3; exact pins deep-verified: %d not OK", n, bad);
    }
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 3;
    jobs = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = jobs; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    CHECK(host != NULL);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1; ctx.pkgmgr = pm;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = jobs; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    CHECK(g_sh != NULL);
    if (!g_sh || !host) return CHECK_DONE("test_ui_product_live");
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);
    dd = bb_ds_get();
    sd = bb_ss_get();

    /* ---- L00 the modules' own engineering-kit installs of the accepted identities */
    go("subtitles");
    bb_ss_install_engineering();
    settle_ss(240);
    {   char v[64] = ""; int a = bbf_pkg_active(pm, "bb.subtitle", v, sizeof v, NULL, 0);
        rep("L00b.subtitle_kit", sd->install_status == BBF_OK && a == 1 && !strcmp(v, "1.1.0"), "Subtitle Studio kit install %s, bb.subtitle active %d %s (%s)", bbf_status_name(sd->install_status), a, v, sd->err); }
    bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e);
    tk_frames(g_sh, 4);
    bb_ds_install_engineering();
    settle_ds(240);
    tk_frames(g_sh, 4);
    {   char v[64] = ""; int a = bbf_pkg_active(pm, "bb.director", v, sizeof v, NULL, 0);
        rep("L00c.director_kit", dd->install_status == BBF_OK && a == 1 && !strcmp(v, "0.8.2"), "Director kit install %s, bb.director active %d %s (%s)", bbf_status_name(dd->install_status), a, v, dd->err); }

    /* ---- workspace on the real storage: x chosen, y newer, z deleted, w another brand's */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsid, &e), BBF_OK);
    g_ws = bbf_store_open(&sc, wsid, &e);
    CHECK(g_ws != NULL);
    if (!g_ws) return CHECK_DONE("test_ui_product_live");
    CHECK_EQ_INT(bbf_brand_create(g_ws, "Kooch Travel", "fa", ba, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(g_ws, "Second Brand", "en", bbr, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_ws, ba, &g_sa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_ws, bbr, &sb, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(g_ws, &g_sa, "Chalus road tea houses", x, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(g_ws, &g_sa, "Newest item on the board", y, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(g_ws, &g_sa, "Deleted desert reel", z, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_delete(g_ws, &g_sa, z, rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(g_ws, &sb, "Other brand item", w, &rev, &e), BBF_OK);
    ctx.workspace = g_ws; ctx.scope = g_sa; ctx.generation++;
    bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
    g_rt.host = host; g_rt.jobs = jobs; g_rt.pm = pm; g_rt.store = g_ws; g_rt.sc = &g_sa;
    ident("workspace", wsid); ident("brand_a", ba); ident("brand_b", bbr);
    ident("content_x", x); ident("content_y_newer", y); ident("content_z_deleted", z); ident("content_w_other_brand", w);
    go("work/board");
    settle_ma(30);

    /* ---- L01 PLAN-04 -> Director on the exact content UUID */
    snprintf(path, sizeof path, "work/content/%s", x);
    go(path);
    ok = tk_click(g_sh, bb_t(g_sh, "cnt.open_director"));
    tk_frames(g_sh, 6);
    settle_ds(60);
    {   bb_nav_item it;
        int st = bb_nav_resolve(cur()->cnt, 1, &it);
        rep("L01.plan04_director_exact_uuid", ok && !strcmp(cur_id(), "DIR-03") && !strcmp(cur()->cnt, x) && cur()->nparams > 0 && !strcmp(cur()->val[0], x) &&
            st == BB_NAV_LIVE && !strcmp(it.id, x) && tree_has("Chalus road tea houses") && !tree_has("Newest item on the board") && dd->state == BB_DS_NO_SCENE,
            "entry clicked %d -> %s path %s cnt %s key %s; resolver %d id %s title '%s'; Director state %d", ok, cur_id(), cur()->path, cur()->cnt,
            cur()->nparams > 0 ? cur()->val[0] : "", st, it.id, it.title, dd->state);
    }

    /* ---- L02 Director scene creation on that page, bound to exactly x */
    {   int c0 = ncontent(), n0 = nscene_docs_for(x), clicked, rdy;
        char dcid[37], bcid[37], kind[40];
        clicked = tk_click(g_sh, bb_t(g_sh, "ds.new_scene"));
        settle_ds(240);
        rdy = dd->state == BB_DS_READY && !strcmp(dd->content_id, x);
        if (rdy) { bb_ds_save(); settle_ds(180); }
        bbf_strlcpy(sx, dd->scene_id, sizeof sx);
        doc_field(sx, "doc_kind", 0, kind, sizeof kind);
        doc_field(sx, "content_id", 0, dcid, sizeof dcid);
        doc_field(sx, "content_id", 1, bcid, sizeof bcid);
        tk_frames(g_sh, 4);
        rep("L02.director_scene_bound_to_origin", clicked && rdy && dd->save_status == BBF_OK && dd->saved_rev > 0 && !strcmp(kind, "director_scene") &&
            !strcmp(dcid, x) && !strcmp(bcid, x) && ncontent() == c0 && nscene_docs_for(x) == n0 + 1 &&
            !strcmp(cur_id(), "DIR-03") && !strcmp(cur()->cnt, x) && cur()->nparams > 1 && !strcmp(cur()->val[0], x) && !strcmp(cur()->val[1], sx),
            "new scene clicked %d ready %d; saved %s rev %lld; stored document %s kind %s data.content_id %s body.content_id %s; content items %d -> %d; "
            "scenes of x %d -> %d; route %s", clicked, rdy, bbf_status_name(dd->save_status), dd->saved_rev, sx, kind, dcid, bcid, c0, ncontent(), n0,
            nscene_docs_for(x), cur()->path);
        ident("scene_x", sx);
    }

    /* ---- L03 a scene of another item: refused; a clean one left open is closed under the item */
    bb_ds_close();
    settle_ds(60);
    go("director/:id/scene/:scene");   /* standalone page (accepted behaviour) */
    settle_ds(30);
    {   int c0 = ncontent(), rc_y, rc_open, rc_w, rc_z;
        char ycid[37];
        rc_y = bb_ds_new_scene_for(y, "Scene of the newer item");
        settle_ds(240);
        if (rc_y == BBF_OK && dd->state == BB_DS_READY) { bb_ds_save(); settle_ds(180); }
        bbf_strlcpy(sy, dd->scene_id, sizeof sy);
        doc_field(sy, "content_id", 0, ycid, sizeof ycid);
        ident("scene_y", sy);
        bb_ds_close();
        settle_ds(60);
        rc_open = bb_ds_open_scene_of(sy, x);
        settle_ds(60);
        rep("L03a.open_scene_of_another_item_refused", rc_y == BBF_OK && !strcmp(ycid, y) && ncontent() == c0 && rc_open == BBF_E_VERIFY &&
            dd->state != BB_DS_READY && dd->state != BB_DS_OPENING,
            "scene %s stored for y (data.content_id %s, create %s); bb_ds_open_scene_of(scene of y, x) = %s; Director state %d", sy, ycid,
            bbf_status_name(rc_y), bbf_status_name(rc_open), dd->state);
        snprintf(path, sizeof path, "director/%s/scene/%s?cnt=%s", x, sy, x);   /* a route (link / restart) naming it under x */
        go(path);
        settle_ds(60);
        tk_frames(g_sh, 4);
        rep("L03b.route_scene_of_another_item_stated", !(dd->state == BB_DS_READY && !strcmp(dd->scene_id, sy)) && has_key("ds.ctx.scene_not_found") && tree_has("Chalus road tea houses"),
            "route %s -> state %d open scene '%s', stated %d", path, dd->state, dd->scene_id, has_key("ds.ctx.scene_not_found"));
        go("director/:id/scene/:scene");
        settle_ds(30);
        rc_open = bb_ds_open_scene(sy);
        settle_ds(120);
        ok = dd->state == BB_DS_READY && !strcmp(dd->content_id, y) && !dd->dirty;
        snprintf(path, sizeof path, "director/%s/scene/:scene?cnt=%s", x, x);
        go(path);
        settle_ds(60);
        tk_frames(g_sh, 4);
        rep("L03c.clean_scene_of_another_item_closed", rc_open == BBF_OK && ok && dd->state != BB_DS_READY && dd->state != BB_DS_OPENING && tree_has("Chalus road tea houses"),
            "scene of y open standalone %d (%s); entered from x -> state %d scene '%s'", ok, bbf_status_name(rc_open), dd->state, dd->scene_id);
        /* L05 (Director part): creation for a deleted / other-brand item is refused, nothing created */
        c0 = ncontent();
        {   int d0 = ndocs();
            rc_z = bb_ds_new_scene_for(z, "never");
            rc_w = bb_ds_new_scene_for(w, "never");
            settle_ds(30);
            rep("L05a.director_create_refused_deleted_other_brand", rc_z != BBF_OK && rc_w != BBF_OK && ncontent() == c0 && ndocs() == d0 &&
                nscene_docs_for(z) == 0 && nscene_docs_for(w) == 0 && dd->state != BB_DS_READY,
                "deleted item: %s, other brand: %s; content items %d -> %d, documents %d -> %d", bbf_status_name(rc_z), bbf_status_name(rc_w), c0, ncontent(), d0, ndocs());
        }
    }

    /* ---- L04 Media import into the originating item */
    snprintf(path, sizeof path, "media?cnt=%s", x);
    go(path);
    settle_ma(30);
    {   char file[1200], prov[37] = "", real[37] = "", sha[65] = "", *aj;
        bb_ma_dep dp[BB_MA_DEP_COUNT];
        bb_ma_asset a;
        cJSON *ao;
        uint64_t nb = 0;
        int c0 = ncontent(), n0 = nassets_registered(x), rc;
        snprintf(file, sizeof file, "%s/i02_into_x.wav", root);
        CHECK_EQ_INT(write_wav(file, 440), BBF_OK);
        bbf_sha256_file(file, sha, &nb);
        memset(&e, 0, sizeof e);
        rc = bb_ma_import_into(&g_rt, file, x, prov, dp, &e);
        settle_ma(240);
        if (bb_ma_import_resolve(prov, real) != BBF_OK) real[0] = 0;
        memset(&a, 0, sizeof a);
        if (real[0]) bb_ma_asset_get(g_ws, real, &a, &e);
        memset(&e, 0, sizeof e);
        aj = real[0] ? bbf_asset_get_json(g_ws, &g_sa, real, &e) : NULL;
        ao = aj ? cJSON_Parse(aj) : NULL;
        tk_frames(g_sh, 4);
        rep("L04.media_import_into_origin", rc == BBF_OK && real[0] && !strcmp(a.content_id, x) && !bb_ma_asset_is_import(a.state) && ao &&
            !strcmp(js(ao, "content_id"), x) && !strcmp(js(ao, "sha256"), sha) && ncontent() == c0 && nassets_registered(x) == n0 + 1,
            "bb_ma_import_into(x) %s (%s): provisional %s -> asset %s; Media record content_id %s state %d; registry content_id %s sha256 %s (file %s, %llu bytes); "
            "content items %d -> %d; assets of x %d -> %d", bbf_status_name(rc), e.message, prov, real, a.content_id, a.state, js(ao, "content_id"), js(ao, "sha256"),
            sha, (unsigned long long)nb, c0, ncontent(), n0, nassets_registered(x));
        ident("asset_x", real);
        cJSON_Delete(ao);
        bbf_free(aj);
    }

    /* ---- L05 Media import refused for a deleted, another brand's or unknown target: nothing registered */
    {   const char *tgt[3]; const char *nm[3] = { "deleted", "other_brand", "unknown" };
        int k;
        tgt[0] = z; tgt[1] = w; tgt[2] = unknown;
        for (k = 0; k < 3; k++) {
            char file[1200], prov[37] = "", real[37] = "", id[64];
            bb_ma_dep dp[BB_MA_DEP_COUNT];
            bb_ma_asset pa;
            int c0 = ncontent(), n0 = nassets_registered(NULL), rc, expect;
            snprintf(file, sizeof file, "%s/i02_refused_%s.wav", root, nm[k]);
            CHECK_EQ_INT(write_wav(file, 600 + 160 * k), BBF_OK);
            memset(&e, 0, sizeof e);
            rc = bb_ma_import_into(&g_rt, file, tgt[k], prov, dp, &e);
            settle_ma(240);
            memset(&pa, 0, sizeof pa);
            if (prov[0]) bb_ma_asset_get(g_ws, prov, &pa, &e);
            expect = k == 0 ? (pa.probe_rc == BBF_E_STATE || pa.probe_rc == BBF_E_NOT_FOUND) : k == 1 ? (pa.probe_rc == BBF_E_FORBIDDEN || pa.probe_rc == BBF_E_NOT_FOUND) : (pa.probe_rc == BBF_E_NOT_FOUND);
            snprintf(id, sizeof id, "L05%c.media_import_refused_%s", 'b' + k, nm[k]);
            rep(id, (rc != BBF_OK || (pa.state == BB_MA_ASSET_IMPORT_FAILED && expect)) && bb_ma_import_resolve(prov, real) != BBF_OK &&
                nassets_registered(NULL) == n0 && nassets_registered(tgt[k]) == 0 && ncontent() == c0,
                "bb_ma_import_into(%s %s) %s; provisional %s state %d reason %s; registered assets %d -> %d (of the target %d); content items %d -> %d",
                nm[k], tgt[k], bbf_status_name(rc), prov, pa.state, bbf_status_name(pa.probe_rc), n0, nassets_registered(NULL), nassets_registered(tgt[k]), c0, ncontent());
        }
        snprintf(path, sizeof path, "media?cnt=%s", z);
        go(path);
        rep("L05e.media_page_deleted_item_stated", has_key("nav.ctx.deleted") && !has_key("ma.ctx.all") && !tree_has("Newest item on the board"),
            "media?cnt=<deleted>: stated %d, library shown %d", has_key("nav.ctx.deleted"), has_key("ma.ctx.all"));
    }

    /* ---- L06 Subtitle Studio on real persisted projects (+ QA01-F1 on the Studio / Export tabs) */
    go("subtitles");
    settle_ss(60);
    {   char k1[37], k2[37], *before, *after;
        int c0 = ncontent(), tabclick;
        bb_ss_import_sample();
        settle_ss(240);
        bbf_strlcpy(p1, sd->doc_id, sizeof p1); bbf_strlcpy(c1, sd->content_id, sizeof c1);
        bb_ss_close(); settle_ss(60);
        snprintf(path, sizeof path, "%s/samples/markup_l1.srt", argv[3]);
        bb_ss_import_file(path);
        settle_ss(240);
        bbf_strlcpy(p2, sd->doc_id, sizeof p2); bbf_strlcpy(c2, sd->content_id, sizeof c2);
        bb_ss_close(); settle_ss(60);
        doc_field(p1, "content_id", 0, k1, sizeof k1);
        doc_field(p2, "content_id", 0, k2, sizeof k2);
        snprintf(f1, sizeof f1, "%s", "transcript_synthetic_mixed_fa");
        snprintf(f2, sizeof f2, "%s", "markup_l1");
        ident("subtitle_project_1", p1); ident("subtitle_content_1", c1); ident("subtitle_project_2", p2); ident("subtitle_content_2", c2);
        rep("L06a.persisted_projects", p1[0] && p2[0] && strcmp(p1, p2) && c1[0] && c2[0] && strcmp(c1, c2) && !strcmp(k1, c1) && !strcmp(k2, c2) && ncontent() == c0 + 2,
            "project %s stored on content %s (data.content_id %s); project %s stored on content %s (data.content_id %s); content items %d -> %d",
            p1, c1, k1, p2, c2, k2, c0, ncontent());
        snprintf(path, sizeof path, "subtitles?cnt=%s", c1);
        go(path); settle_ss(30);
        ok = tree_has(p1) && !tree_has(p2);
        snprintf(path, sizeof path, "subtitles?cnt=%s", c2);
        go(path); settle_ss(30);
        ok = ok && tree_has(p2) && !tree_has(p1);
        snprintf(path, sizeof path, "subtitles?cnt=%s", x);
        go(path); settle_ss(30);
        rep("L06b.project_list_filtered_by_origin", ok && !tree_has(p1) && !tree_has(p2) && has_key("ss.ctx.none") && sd->state == BB_SS_LIST,
            "SUB-01?cnt=c1 lists only %s, ?cnt=c2 only %s, ?cnt=x (no project) none and states it: %d; nothing auto-opened (state %d)", p1, p2, ok, sd->state);
        go("subtitles"); settle_ss(30);
        ok = tree_has(p1) && tree_has(p2);
        rep("L06c.standalone_list_unchanged", ok, "SUB-01 without ?cnt lists both projects: %d", ok);

        /* F1: a clean project of ANOTHER item open, Studio tab entered from c1 -> closed, never shown */
        snprintf(path, sizeof path, "subtitles/%s", p2);
        go(path); settle_ss(120);
        ok = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2) && !sd->dirty;
        before = doc_json(p2);
        snprintf(path, sizeof path, "subtitles?cnt=%s", c1);
        go(path); settle_ss(30);
        tabclick = tk_click(g_sh, bb_t(g_sh, "ss.tab.studio"));
        if (!tabclick || strcmp(cur_id(), "SUB-02")) bb_router_navigate_ctx(&g_st.router, "SUB-02", NULL, 0, c1, &e);   /* the route the tab makes */
        tk_frames(g_sh, 6); settle_ss(60);
        after = doc_json(p2);
        rep("L06d.F1_studio_tab_clean_other_item_closed", ok && !strcmp(cur_id(), "SUB-02") && !strcmp(cur()->cnt, c1) && strcmp(cur()->val[0], p2) &&
            !(sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2)) && !tree_has(f2) && has_key("ss.ctx.other_project") && before && after && !strcmp(before, after),
            "project of c2 open %d; Studio tab from c1 (clicked %d) -> %s; open project '%s' state %d; its title shown %d; stated %d; stored project unchanged %d",
            ok, tabclick, cur()->path, sd->doc_id, sd->state, tree_has(f2), has_key("ss.ctx.other_project"), before && after && !strcmp(before, after));
        bbf_free(before); bbf_free(after);
        /* F1: the Export tab, same */
        snprintf(path, sizeof path, "subtitles/%s", p2);
        go("subtitles"); settle_ss(10);
        go(path); settle_ss(120);
        ok = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2);
        snprintf(path, sizeof path, "subtitles/%s/export?cnt=%s", p2, c1);
        go(path); settle_ss(60);
        rep("L06e.F1_export_tab_clean_other_item_closed", ok && !strcmp(cur_id(), "SUB-04") && !(sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2)) && !tree_has(f2) &&
            !has_key("ss.outputs") && has_key("ss.ctx.other_project"),
            "project of c2 open %d; %s -> open project '%s' state %d; title shown %d; export controls shown %d", ok, path, sd->doc_id, sd->state, tree_has(f2), has_key("ss.outputs"));
        /* F1: a route (link / restart / Back) naming another item's project under c1: refused, closed at once */
        go("subtitles"); settle_ss(10);
        snprintf(path, sizeof path, "subtitles/%s?cnt=%s", p2, c1);
        go(path); settle_ss(60);
        rep("L06f.F1_route_naming_other_item_project_refused", !(sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2)) && !tree_has(f2) && has_key("ss.ctx.other_project"),
            "%s -> open project '%s' state %d; title shown %d", path, sd->doc_id, sd->state, tree_has(f2));
        /* F1: a DIRTY project of another item: stated, not shown, kept (never discarded); saved later from its own page */
        go("subtitles"); settle_ss(10);
        snprintf(path, sizeof path, "subtitles/%s", p2);
        go(path); settle_ss(120);
        if (sd->state == BB_SS_READY && sd->nwords > 1) { bb_ss_set_override_highlight(1, 1); settle_ss(60); }
        {   long long r0 = sd->doc_rev; int pre = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2) && sd->dirty, kept, exp_kept;
            snprintf(path, sizeof path, "subtitles?cnt=%s", c1);
            go(path); settle_ss(30);
            tabclick = tk_click(g_sh, bb_t(g_sh, "ss.tab.studio"));
            if (!tabclick || strcmp(cur_id(), "SUB-02")) bb_router_navigate_ctx(&g_st.router, "SUB-02", NULL, 0, c1, &e);
            tk_frames(g_sh, 6); settle_ss(30);
            kept = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2) && sd->dirty;
            rep("L06g.F1_studio_tab_dirty_other_item_kept_not_shown", pre && kept && has_key("ss.ctx.other_open") && !tree_has(f2) && tk_find(g_sh, bb_t(g_sh, "ss.save"), NULL) < 0,
                "dirty project of c2 (rev %lld) %d; Studio tab from c1 -> still open and dirty %d; stated %d; title shown %d; Save offered %d",
                r0, pre, kept, has_key("ss.ctx.other_open"), tree_has(f2), tk_find(g_sh, bb_t(g_sh, "ss.save"), NULL) >= 0);
            bb_router_navigate_ctx(&g_st.router, "SUB-04", NULL, 0, c1, &e);
            tk_frames(g_sh, 6); settle_ss(30);
            exp_kept = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2) && sd->dirty;
            rep("L06h.F1_export_tab_dirty_other_item_kept_not_shown", exp_kept && has_key("ss.ctx.other_open") && !has_key("ss.outputs"),
                "Export tab from c1 -> still open and dirty %d; stated %d; export controls shown %d", exp_kept, has_key("ss.ctx.other_open"), has_key("ss.outputs"));
            snprintf(path, sizeof path, "subtitles/%s", p2);   /* its own (standalone) page: shown with the edits, saved */
            go(path); settle_ss(30);
            ok = sd->state == BB_SS_READY && sd->dirty && !strcmp(sd->doc_id, p2);
            bb_ss_save(); settle_ss(120);
            rep("L06i.F1_dirty_edits_saved_from_own_page", ok && sd->save_status == BBF_OK && sd->doc_rev > r0 && !sd->dirty,
                "standalone page shows the dirty project %d; saved %s rev %lld -> %lld", ok, bbf_status_name(sd->save_status), r0, sd->doc_rev);
            go(path); settle_ss(10);
            bb_router_navigate_ctx(&g_st.router, "SUB-02", NULL, 0, c1, &e);   /* now clean: closed when entered from c1 */
            tk_frames(g_sh, 6); settle_ss(30);
            rep("L06j.F1_saved_project_then_closed_under_origin", !(sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2)) && !tree_has(f2),
                "after the save, Studio tab from c1 -> open project '%s' state %d", sd->doc_id, sd->state);
        }
        /* F1: deleted / unknown / other-brand origin: the Studio and Export tabs stop; the named project is not opened */
        {   const char *tgt[3]; const char *why[3] = { "nav.ctx.deleted", "nav.ctx.other_scope", "nav.ctx.not_found" };
            int k, t, all = 1;
            char line[600] = "";
            tgt[0] = z; tgt[1] = w; tgt[2] = unknown;
            bb_ss_close(); settle_ss(30);
            for (t = 0; t < 2; t++) for (k = 0; k < 3; k++) {
                int r;
                go("subtitles"); settle_ss(10);
                snprintf(path, sizeof path, t ? "subtitles/%s/export?cnt=%s" : "subtitles/%s?cnt=%s", p1, tgt[k]);
                go(path); settle_ss(30);
                r = has_key(why[k]) && sd->state != BB_SS_READY && !tree_has(f1) && !has_key("ss.tab.projects") && !has_key("ss.outputs");
                all = all && r;
                snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s:%d", line[0] ? " " : "", path, r);
            }
            rep("L06k.F1_non_live_origin_stops_studio_and_export", all, "%s", line);
        }
        /* standalone Studio / Export unchanged */
        go("subtitles"); settle_ss(10);
        snprintf(path, sizeof path, "subtitles/%s", p1);
        go(path); settle_ss(120);
        ok = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p1) && tk_find(g_sh, bb_t(g_sh, "ss.save"), NULL) >= 0 && !has_key("nav.ctx.for");
        snprintf(path, sizeof path, "subtitles/%s/export", p1);
        go(path); settle_ss(30);
        rep("L06l.standalone_studio_export_unchanged", ok && !strcmp(cur_id(), "SUB-04") && has_key("ss.outputs") && sd->state == BB_SS_READY && !strcmp(sd->doc_id, p1),
            "SUB-02/<p1> editor with Save %d; SUB-04/<p1> export controls %d", ok, has_key("ss.outputs"));
        /* restart: the item's project route reopens exactly that project; a saved route naming another item's is refused */
        bb_ss_close(); settle_ss(30);
        go("subtitles"); settle_ss(10);
        bb_router_navigate_ctx(&g_st.router, "SUB-02", (const char *const[]){ p1 }, 1, c1, &e);
        tk_frames(g_sh, 6); settle_ss(120);
        ok = sd->state == BB_SS_READY && !strcmp(sd->doc_id, p1) && !strcmp(sd->content_id, c1);
        CHECK(bb_router_save(&g_st.router, saved, sizeof saved) > 0);
        bb_ss_close(); settle_ss(30);
        go("subtitles"); settle_ss(10);   /* a fresh page state as after a restart (the Studio re-reads the route) */
        {   int r1 = bb_router_restore(&g_st.router, saved, &e), reopened;
            tk_frames(g_sh, 6); settle_ss(120);
            reopened = r1 == BBF_OK && !strcmp(cur_id(), "SUB-02") && !strcmp(cur()->cnt, c1) && sd->state == BB_SS_READY && !strcmp(sd->doc_id, p1) && !strcmp(sd->content_id, c1);
            rep("L06m.restart_reopens_origin_project", ok && reopened && tree_has(c1), "saved %s; restored %s -> open project '%s' (content %s)",
                saved, bbf_status_name(r1), sd->doc_id, sd->content_id);
        }
        /* Back to content from the Studio (L07 for Subtitle) */
        ok = back_to(c1);   /* evaluated before the evidence line reads the route */
        rep("L07c.subtitle_back_to_exact_content", ok, "Back to content -> %s %s", cur_id(), cur()->path);
        bb_ss_close();
        go("subtitles"); settle_ss(30);
        snprintf(saved, sizeof saved, "bb-route/1|en|/subtitles/%s?cnt=%s", p2, c1);
        {   int r2 = bb_router_restore(&g_st.router, saved, &e);
            tk_frames(g_sh, 6); settle_ss(60);
            rep("L06n.restart_route_naming_other_item_project_refused", r2 == BBF_OK && !(sd->state == BB_SS_READY && !strcmp(sd->doc_id, p2)) && !tree_has(f2) && has_key("ss.ctx.other_project"),
                "restored %s (%s) -> open project '%s' state %d", saved, bbf_status_name(r2), sd->doc_id, sd->state);
        }
        /* the origin item of a persisted project deleted afterwards: its route stops, the project is not opened */
        {   int drc = content_rev(c2, &rev) == BBF_OK ? bbf_content_delete(g_ws, &g_sa, c2, rev, &e) : BBF_E_NOT_FOUND;
            ctx.generation++;
            go("subtitles"); settle_ss(30);
            snprintf(path, sizeof path, "subtitles/%s?cnt=%s", p2, c2);
            go(path); settle_ss(30);
            if (drc == BBF_OK)
                rep("L06o.deleted_origin_of_persisted_project_stops", has_key("nav.ctx.deleted") && sd->state != BB_SS_READY && !tree_has(f2),
                    "%s after deleting %s -> stated %d, state %d", path, c2, has_key("nav.ctx.deleted"), sd->state);
            else printf("NOTE L06o not run: storage refused deleting content %s with its project (%s: %s)\n", c2, bbf_status_name(drc), e.message);
        }
    }

    /* ---- L07 Back to the exact originating content from Director and Media */
    snprintf(path, sizeof path, "director/%s/scene/:scene?cnt=%s", x, x);
    go(path);
    settle_ds(60);
    ok = back_to(x) && tree_has("Chalus road tea houses");
    rep("L07a.director_back_to_exact_content", ok, "Back to content -> %s %s", cur_id(), cur()->path);
    snprintf(path, sizeof path, "media?cnt=%s", x);
    go(path);
    settle_ma(30);
    ok = back_to(x) && tree_has("Chalus road tea houses");
    rep("L07b.media_back_to_exact_content", ok, "Back to content -> %s %s", cur_id(), cur()->path);

    {
        char out[1300], *s = cJSON_Print(g_rep);
        snprintf(out, sizeof out, "%s/product_live.json", root);
        if (s) { bbf_write_file_atomic(out, s, strlen(s)); cJSON_free(s); }
    }
    go("home");
    bb_ds_close();
    bb_ma_quiesce(&g_rt, 20000);
    bb_ss_quiesce(5000);
    bb_ds_quiesce(5000);
    bb_services_bind(NULL);
    return CHECK_DONE("test_ui_product_live");
}
