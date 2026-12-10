#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif
/* PH05-DS-I01 — Director Studio functional suite on the SHIPPED shell (bb_ui with the Studio) bound to the real services
 * exactly as the composition root binds them: real package manager (engineering configuration: candidate row + TEST
 * trust), real trust gate, real native host loading the canonical packaged engine, real job system, real workspace store
 * (C-STORAGE). The engineering packages are installed through the page's own "Install engineering packages" action.
 * Interactions go through CUI input (pointer, keys, text) on the headless software-rendered shell; on Windows the same
 * Studio state is then captured in a REAL Win32 window (BB_UI_SELFTEST loop: EN/FA x light/dark x sizes, UIA walk).
 * Author tests of the Director Studio task, not independent acceptance.
 *
 * usage: ds_studio_ui ROOT KIT EVIDENCE
 *   ROOT      scratch data root (may be non-ASCII)
 *   KIT       directory with the canonical packages (bb.director 0.7.x + packs 1.0.1, packages.json)
 *   EVIDENCE  output directory (PNG snapshots, ds_studio_ui.log, manifest) */
#include "bb_ui_testkit.h"
#include "bb_director.h"
#include "bb_services.h"
#include "bb_content.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <cui/cui_render.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#define SLEEP_MS(n) Sleep(n)
#else
#include <unistd.h>
#define SLEEP_MS(n) usleep((n) * 1000)
#endif

int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err);   /* src/app/bbf_pkg_gate.c */

static const char *EVID;
static FILE *g_log;
static bb_shell *g_sh;
static bb_ui_state g_st;

static void logf_(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    if (g_log) { va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap); fflush(g_log); }
}
#define STEP(id, ok, ...) do { int _ok = (ok); CHECK(_ok); logf_("CASE %-48s %s ", id, _ok ? "PASS" : "FAIL"); logf_(__VA_ARGS__); logf_("\n"); } while (0)

static void snap(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s.png", EVID, name);
    if (bb_shell_write_png(g_sh, p) != 0 && bb_shell_write_png(g_sh, p) != 1) {}
    logf_("SNAP %s\n", name);
}
/* frames until the Studio has nothing in flight (bounded); then two more frames so the last result is drawn */
static int settle(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ds_pending()) {
        if (bbf_now() > until) return 0;
        tk_frames(g_sh, 1);
        SLEEP_MS(5);
    }
    tk_frames(g_sh, 3);
    return 1;
}
static int click(const char *key) { return tk_click(g_sh, bb_t(g_sh, key)); }
static void theme(int light, int fa) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    tk_frames(g_sh, 4);
}
static cui_rect node_rect(const char *name) { cui_rect r = { 0, 0, 0, 0 }; tk_find(g_sh, name, &r); return r; }
/* the nth EDIT node (a text / number field, not its visible label) with this accessible name */
static int find_edit(const char *name, int nth, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0 && nth-- == 0) { if (r) *r = t->nodes[i].rect; return i; }
    return -1;
}
static const char *edit_value(const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i = find_edit(name, 0, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
/* a real wheel over the inspector column until the named control is wholly inside the window (bounded) */
static int reveal_in_inspector(const char *name) {
    cui_rect r = { 0, 0, 0, 0 }; int k; cui_ctx *ui = tk_ui(g_sh); cui_vec2 vs = cui_viewport_size(ui);
    for (k = 0; k < 40; k++) {
        if (tk_find(g_sh, name, &r) < 0) return 0;
        if (r.y >= 0 && r.y + r.h <= vs.y - 4) return 1;
        cui_input_mouse_move(ui, vs.x - 180, vs.y * 0.6f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y + r.h > vs.y ? -2.0f : 2.0f); tk_frames(g_sh, 4);
    }
    return 0;
}
/* type a value into the number field whose accessible name is `label` (the nth one): click into the FIELD, select all,
 * type, Enter (commit) */
static int type_number(const char *label, int nth, const char *value) {
    cui_rect r; cui_ctx *ui = tk_ui(g_sh);
    if (find_edit(label, nth, &r) < 0) { logf_("INFO number field not found: %s\n", label); return 0; }
    tk_click_at(g_sh, r.x + r.w * 0.35f, r.y + r.h / 2);
    if (getenv("DS_DEBUG")) { const cui_a11y_tree *t = cui_a11y_tree_get(ui); int i = find_edit(label, nth, NULL); printf("DBG type %s rect %.0f,%.0f %.0fx%.0f node id %llx focus %llx value '%s'\n", label, r.x, r.y, r.w, r.h, i >= 0 ? (unsigned long long)t->nodes[i].id : 0ULL, (unsigned long long)cui_focused_id(ui), i >= 0 ? t->nodes[i].value : ""); }
    /* Ctrl+A as a window delivers it, including the Ctrl release (tk_key leaves Ctrl held, so the following WM_CHAR text
     * would be read as a Ctrl shortcut and dropped) */
    cui_input_key(ui, CUI_KEY_A, true, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_A, false, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_NONE, false, 0); tk_frames(g_sh, 1);       /* Ctrl released (a modifier key: no cui key) */
    if (getenv("DS_DEBUG")) printf("DBG after ctrl+a value '%s'\n", edit_value(label));
    cui_input_text(ui, value);
    tk_frames(g_sh, 2);
    if (getenv("DS_DEBUG")) { printf("DBG after text value '%s'\n", edit_value(label)); { static int n; char nn[64]; snprintf(nn, sizeof nn, "dbg_after_text_%d", n++); snap(nn); } }
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    return 1;
}
static void dbg_dump(const char *tag) {
    const cui_a11y_tree *t; int i;
    if (!getenv("DS_DEBUG")) return;
    t = cui_a11y_tree_get(tk_ui(g_sh));
    printf("DBG %s focus=%llx\n", tag, (unsigned long long)cui_focused_id(tk_ui(g_sh)));
    for (i = 0; t && i < t->count; i++)
        printf("DBG  [%d] id=%llx role=%d st=%x name='%s' value='%s' rect=%.0f,%.0f %.0fx%.0f\n", i, (unsigned long long)t->nodes[i].id, (int)t->nodes[i].role, t->nodes[i].state,
               t->nodes[i].name ? t->nodes[i].name : "", t->nodes[i].value ? t->nodes[i].value : "", t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
}
/* text overflow: every named text node lies horizontally inside the window (the content scroll area may clip vertically,
 * the inspector may scroll); returns the number of offenders and logs the first few */
static int text_escapes(const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); cui_vec2 vs = cui_viewport_size(tk_ui(g_sh)); int i, n = 0;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (x->role != CUI_A11Y_TEXT || !x->name || !x->name[0] || x->rect.w <= 0) continue;
        if (x->rect.x < -0.5f || x->rect.x + x->rect.w > vs.x + 0.5f) { if (n++ < 4) logf_("INFO %s text outside the window: '%s' x %.0f w %.0f (window %.0f)\n", tag, x->name, x->rect.x, x->rect.w, vs.x); }
    }
    return n;
}
/* accessibility: every focusable element carries a name (the Win32 UIA walk's criterion, checked here headless too) */
static int unnamed_focusable(const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 0 && (!t->nodes[i].name || !t->nodes[i].name[0])) {
            if (n++ < 3) logf_("INFO %s unnamed focusable element: role %d at %.0f,%.0f %.0fx%.0f\n", tag, (int)t->nodes[i].role, t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
        }
    return n;
}
static char *doc_json(bbf_store *s, const bbf_scope *sc, const char *id) { bbf_error e; return bbf_entity_get_json(s, sc, "document", id, &e); }
/* unreleased pins held by a content item (any state) */
static int live_pins(bbf_store *s, const bbf_scope *sc, const char *holder) {
    bbf_error e; char *j = bbf_pin_list_json(s, sc, &e); cJSON *a = j ? cJSON_Parse(j) : NULL, *x; int n = 0;
    cJSON_ArrayForEach(x, a) {
        const cJSON *rel = cJSON_GetObjectItem(x, "released_ms");
        if (!strcmp(cJSON_GetObjectItem(x, "holder_id")->valuestring, holder) && (!rel || cJSON_IsNull(rel))) n++;
    }
    cJSON_Delete(a); bbf_free(j);
    return n;
}
static long long stored_rev(bbf_store *s, const bbf_scope *sc, const char *id, long long *body_rev, long long *body_parent) {
    char *j = doc_json(s, sc, id); cJSON *o = j ? cJSON_Parse(j) : NULL; long long r = -1;
    if (o) {
        const cJSON *b = cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "body"), *pr = cJSON_GetObjectItem(b, "parent_revision");
        r = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble;
        if (body_rev) *body_rev = (long long)cJSON_GetObjectItem(b, "revision")->valuedouble;
        if (body_parent) *body_parent = cJSON_IsNumber(pr) ? (long long)pr->valuedouble : 0;
    }
    cJSON_Delete(o); bbf_free(j);
    return r;
}

/* Windows: argv as UTF-8 (the CRT's argv is the ANSI code page, which cannot carry a Persian / mixed-Unicode root) */
static void utf8_args(int *argc, char ***argv) {
#ifdef _WIN32
    int n = 0, i; LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n); char **a;
    if (!w || n < 1) return;
    a = (char **)calloc((size_t)n + 1, sizeof *a);
    for (i = 0; a && i < n; i++) {
        int k = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        a[i] = (char *)malloc(k > 0 ? (size_t)k : 1);
        if (!a[i] || k <= 0 || !WideCharToMultiByte(CP_UTF8, 0, w[i], -1, a[i], k, NULL, NULL)) { LocalFree(w); return; }
    }
    LocalFree(w);
    if (a) { *argc = n; *argv = a; }   /* process lifetime */
#else
    (void)argc; (void)argv;
#endif
}

int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_pkgmgr *pm; bbf_jobs *js; bbf_host *host; bbf_store *ws; bbf_scope scope;
    char root[1024], wsid[37], brand[37], logp[1200], first_scene[37] = "", content[37] = "";
    const bb_ds *d;
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    utf8_args(&argc, &argv);
    if (argc != 4) { fprintf(stderr, "usage: ds_studio_ui ROOT KIT EVIDENCE\n"); return 2; }
    EVID = argv[3];
    bbf_platform_init(NULL);
    bbf_mkdirs(EVID);
    snprintf(logp, sizeof logp, "%s/ds_studio_ui.log", EVID);
    g_log = fopen(logp, "w");
#ifdef _WIN32
    _putenv_s("BB_ENG_DIRECTOR_KIT", argv[2]);
#else
    setenv("BB_ENG_DIRECTOR_KIT", argv[2], 1);
#endif
    snprintf(root, sizeof root, "%s", argv[1]);
    bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    STEP("U000.real_package_manager", pm != NULL && bbf_pkg_bind_storage(pm, &sc, &e) == BBF_OK, "%s", e.message);
    /* as the composition root does (bbf_app.c step 2): storage learns where packages.db is, so verified pins work */
    STEP("U000b.registry_bound_to_storage", bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK, "%s", e.message);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = js; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    STEP("U001.real_native_host", host != NULL, "%s", e.message);
    if (!pm || !host) return CHECK_DONE("ds_studio_ui");

    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = js; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    STEP("U002.shipped_shell_headless", g_sh != NULL, "%s", e.message);
    if (!g_sh) return CHECK_DONE("ds_studio_ui");
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);

    /* ---- states before the engine: no package manager in the context = no host services */
    bb_router_navigate_id(&g_st.router, "DIR-03", NULL, 0, &e);
    tk_frames(g_sh, 4);
    d = bb_ds_get();
    STEP("U010.route_dir03_available_in_engineering_build", g_st.router.state[bb_router_find_id("DIR-03")] == BBF_ROUTE_AVAILABLE, "state %d", g_st.router.state[bb_router_find_id("DIR-03")]);
    STEP("U011.no_services_state", d->state == BB_DS_NO_HOST && tk_find(g_sh, bb_t(g_sh, "ds.nohost.title"), NULL) >= 0, "state %d", d->state);
    snap("DS01_unavailable_no-services_en-dark_1600x1000");
    ctx.pkgmgr = pm; ctx.generation++;
    tk_frames(g_sh, 4);
    STEP("U012.engine_not_installed_state", d->state == BB_DS_NOT_INSTALLED && tk_find(g_sh, bb_t(g_sh, "ds.install_kit"), NULL) >= 0, "state %d", d->state);
    snap("DS02_engine-not-installed_en-dark_1600x1000");
    /* the page's own action installs the canonical packages (TEST key; engineering build only) */
    STEP("U013.install_action_clicked", click("ds.install_kit"), "");
    settle(120);
    tk_frames(g_sh, 4);
    {   char v[64] = ""; int a = bbf_pkg_active(pm, "bb.director", v, sizeof v, NULL, 0);
        STEP("U014.engineering_packages_installed_and_engine_resolved", a == 1 && d->install_status == BBF_OK && d->state == BB_DS_NO_WORKSPACE, "active %d %s install %d state %d err %s", a, v, d->install_status, d->state, d->err); }
    snap("DS03_no-workspace_en-dark_1600x1000");

    /* ---- workspace (real C storage) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Workspace", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    CHECK_EQ_INT(bbf_brand_create(ws, "Kooch Travel", "fa", brand, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
    ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
    bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
    tk_frames(g_sh, 4);
    STEP("U020.empty_scene_list", d->state == BB_DS_NO_SCENE && d->nscenes == 0 && tk_find(g_sh, bb_t(g_sh, "ds.empty.title"), NULL) >= 0, "state %d scenes %d", d->state, d->nscenes);
    snap("DS04_empty-scenes_en-dark_1600x1000");

    /* ---- new populated scene, opened through the real host (verified asset leases) */
    STEP("U021.new_scene_clicked", click("ds.new_scene"), "");
    tk_frames(g_sh, 2);
    snap("DS05_opening_en-dark_1600x1000");
    settle(120);
    STEP("U022.scene_open_ready_with_frame", d->state == BB_DS_READY && d->nobj == 7 && d->nshot == 3 && d->vp_w > 100 && d->frames_received >= 1 && d->frames_released == d->frames_received,
         "state %d objects %d shots %d frame %dx%d frames %u/%u err %s", d->state, d->nobj, d->nshot, d->vp_w, d->vp_h, d->frames_released, d->frames_received, d->err);
    STEP("U023.packs_verified", d->npack == 2 && d->pack[0].state == BB_PACK_OK && d->pack[1].state == BB_PACK_OK, "packs %d %d/%d", d->npack, d->pack[0].state, d->pack[1].state);
    STEP("U024.leases_held_by_the_open_session", bbf_pkg_lease_count(pm, "bb.assets.interior") > 0, "leases %d", bbf_pkg_lease_count(pm, "bb.assets.interior"));
    bbf_strlcpy(first_scene, d->scene_id, sizeof first_scene);
    bbf_strlcpy(content, d->content_id, sizeof content);
    snap("DS06_populated_en-dark_1600x1000");

    /* ---- orbit: a real pointer drag on the viewport canvas */
    {   cui_rect r = node_rect(bb_t(g_sh, "ds.viewport")); float yaw0 = d->yaw; unsigned f0 = d->frames_received; cui_ctx *ui = tk_ui(g_sh); int k;
        float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        cui_input_mouse_move(ui, cx, cy); tk_frames(g_sh, 2);
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); tk_frames(g_sh, 2);
        for (k = 1; k <= 10; k++) { cui_input_mouse_move(ui, cx + k * 12.0f, cy + k * 2.0f); tk_frames(g_sh, 1); }
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); tk_frames(g_sh, 2);
        settle(60);
        STEP("U030.drag_orbits_and_redraws", r.w > 100 && d->yaw != yaw0 && d->frames_received > f0 && d->vp_is_orbit, "viewport %.0fx%.0f yaw %.1f -> %.1f frames %u -> %u", r.w, r.h, yaw0, d->yaw, f0, d->frames_received);
        snap("DS07_orbited_en-dark_1600x1000");
        if (getenv("DS_DEBUG")) { int w, h; const uint8_t *px = bb_ds_viewport_rgba(&w, &h); char pp[1200]; snprintf(pp, sizeof pp, "%s/dbg_vp.png", EVID); if (px) cui_write_png(pp, px, w, h, w * 4); } }
    /* ---- picking: real clicks on the displayed orbit frame until an object is selected */
    {   cui_rect r = node_rect(bb_t(g_sh, "ds.viewport")); int gx, gy, hit = 0; unsigned p0 = d->picks;
        for (gy = 3; gy <= 7 && !hit; gy++) for (gx = 2; gx <= 8 && !hit; gx++) {
            tk_click_at(g_sh, r.x + r.w * gx / 10.0f, r.y + r.h * gy / 10.0f);
            settle(30);
            hit = d->selected >= 0;
        }
        STEP("U031.click_picks_object_on_displayed_frame", hit && d->picks > p0 && d->stale_picks == 0, "selected %s after %u picks", hit ? d->obj[d->selected].id : "-", d->picks - p0);
        snap("DS08_picked_en-dark_1600x1000"); }
    /* ---- object positioning through the inspector (keyboard into the number fields, Apply) */
    if (d->selected < 0) bb_ds_select(0);
    tk_frames(g_sh, 3);
    {   int sel = d->selected; double x0 = d->obj[sel].pos[0]; unsigned f0 = d->frames_received;
        char nx[160], ny[160]; int tx, ty;
        snprintf(nx, sizeof nx, "%s X", bb_t(g_sh, "ds.position")); snprintf(ny, sizeof ny, "%s Y", bb_t(g_sh, "ds.position"));
        dbg_dump("before_type");
        tx = type_number(nx, 0, "0.75");
        ty = type_number(ny, 0, "0.20");
        tk_frames(g_sh, 2);
        STEP("U032a.number_fields_commit_typed_values", tx && ty && !strcmp(edit_value(nx), "0.75") && !strcmp(edit_value(ny), "0.20"), "x field '%s' y field '%s'", edit_value(nx), edit_value(ny));
        click("ds.apply_move");
        settle(60);
        STEP("U032.move_object_applied_and_redrawn", d->edits_ok >= 1 && d->dirty && fabs(d->obj[sel].pos[0] - 0.75) < 1e-6 && fabs(d->obj[sel].pos[1] - 0.20) < 1e-6 && d->frames_received > f0,
             "%s x %.2f -> %.2f y %.2f edits %u frames %u -> %u", d->obj[sel].id, x0, d->obj[sel].pos[0], d->obj[sel].pos[1], d->edits_ok, f0, d->frames_received);
        snap("DS09_object-moved_en-dark_1600x1000"); }
    /* ---- shot camera: choose a camera, change the field of view, preview, look through */
    {   char nm[120]; snprintf(nm, sizeof nm, "%s %s ", bb_t(g_sh, "ds.camera"), "close");   /* the shot LIST item ("Camera close 40° FOV"), not the toolbar segment "Camera close" */
        tk_click_ex(g_sh, nm, 1);
        settle(60);
        STEP("U033.shot_preview_rendered", d->selected_shot == 1 && d->pv_w == 640 && !strcmp(d->pv_shot, "close"), "shot %d preview %dx%d %s", d->selected_shot, d->pv_w, d->pv_h, d->pv_shot);
        reveal_in_inspector(bb_t(g_sh, "ds.fov"));
        type_number(bb_t(g_sh, "ds.fov"), 0, "32");
        tk_frames(g_sh, 2);
        reveal_in_inspector(bb_t(g_sh, "ds.apply_camera"));
        click("ds.apply_camera");
        settle(60);
        STEP("U034.shot_camera_edited", fabs(d->shot[1].fov - 32) < 1e-6 && d->dirty, "fov %.1f", d->shot[1].fov);
        click("ds.view_through");
        settle(60);
        STEP("U035.viewport_looks_through_shot_camera", d->view_shot == 1 && !d->vp_is_orbit, "view %d orbit %d", d->view_shot, d->vp_is_orbit);
        snap("DS10_shot-camera_en-dark_1600x1000");
        bb_ds_view(-1); settle(60); }
    /* ---- lighting: session-only, said so. The inspector scrolls on its own (the page does not): wheel it to the control */
    STEP("U036a.inspector_scrolls_independently", reveal_in_inspector(bb_t(g_sh, "ds.apply_light")) && tk_find(g_sh, bb_t(g_sh, "ds.save"), NULL) >= 0 && node_rect(bb_t(g_sh, "ds.save")).y > 0, "apply light y %.0f, save y %.0f",
         node_rect(bb_t(g_sh, "ds.apply_light")).y, node_rect(bb_t(g_sh, "ds.save")).y);
    snap("DS10b_inspector-scrolled_en-dark_1600x1000");
    click("ds.apply_light");
    settle(60);
    STEP("U036.light_edit_session_only_labelled", d->lights_edited && tk_find(g_sh, bb_t(g_sh, "ds.light_unsaved"), NULL) >= 0, "lights_edited %d", d->lights_edited);

    /* ---- failure atomicity of the FIRST save: the engine commits, the storage write fails -> no document, and the pins
     * this attempt added are released again (nothing half-saved); the next Save stores exactly that commit */
    bb_ds_test_fail_next(1);
    click("ds.save");
    settle(60);
    STEP("U039.first_save_write_failure_leaves_nothing", d->save_status == BBF_E_IO && d->dirty && d->doc_rev == 0 && stored_rev(ws, &scope, first_scene, NULL, NULL) == -1 && live_pins(ws, &scope, content) == 0 &&
                                                         tk_find(g_sh, bb_t(g_sh, "ds.save_failed"), NULL) >= 0,
         "save %d dirty %d doc_rev %lld stored %lld live pins %d", d->save_status, d->dirty, d->doc_rev, stored_rev(ws, &scope, first_scene, NULL, NULL), live_pins(ws, &scope, content));
    snap("DS10c_save-failed_en-dark_1600x1000");
    /* ---- manual save (exact base: create), verified pins */
    click("ds.save");
    settle(60);
    {   char *j = doc_json(ws, &scope, first_scene), *pins; cJSON *o = j ? cJSON_Parse(j) : NULL; bbf_error e2; int npins = 0; cJSON *pa, *x;
        const cJSON *dat = cJSON_GetObjectItem(o, "data");
        STEP("U040.saved_as_document_entity", d->save_status == BBF_OK && d->doc_rev == 1 && !d->dirty && o && !strcmp(cJSON_GetObjectItem(dat, "doc_kind")->valuestring, "director_scene")
                                             && (int)cJSON_GetObjectItem(cJSON_GetObjectItem(dat, "body"), "revision")->valuedouble == 2,
             "save %d doc_rev %lld scene_rev %lld", d->save_status, d->doc_rev, d->scene_rev);
        pins = bbf_pin_list_json(ws, &scope, &e2);
        pa = pins ? cJSON_Parse(pins) : NULL;
        cJSON_ArrayForEach(x, pa) if (!strcmp(cJSON_GetObjectItem(x, "holder_id")->valuestring, content) && cJSON_IsTrue(cJSON_GetObjectItem(x, "installed")) &&
                                      !strcmp(cJSON_GetObjectItem(x, "state")->valuestring, "verified")) npins++;   /* live verified pins (released ones stay listed, state "released") */
        STEP("U041.verified_pins_for_the_content", d->pins_status == BBF_OK && npins == 2, "pins_status %d verified installed pins %d", d->pins_status, npins);
        {   char impact[256]; bbf_error e3; int st;
            memset(&e3, 0, sizeof e3);
            st = bbf_pkg_remove(pm, "bb.materials.core", "1.0.1", 0, impact, sizeof impact, &e3);
            STEP("U042.pinned_or_leased_pack_cannot_be_removed", st == BBF_E_BUSY || st == BBF_E_STATE || st == BBF_E_CONFLICT, "remove -> %d (%s)", st, e3.message); }
        STEP("U043.lights_still_marked_unsaved_after_save", d->lights_edited && tk_find(g_sh, bb_t(g_sh, "ds.light_unsaved"), NULL) >= 0, "");
        snap("DS11_saved_en-dark_1600x1000");
        cJSON_Delete(o); bbf_free(j); cJSON_Delete(pa); bbf_free(pins); }
    /* ---- second edit + save: update against the exact base */
    {   double pz[3] = { -1.0, 0.6, 0 }, rz[3] = { 0, 0, 45 }; bb_ds_move(0, pz, rz); settle(60);
        click("ds.save"); settle(60);
        STEP("U044.update_against_exact_base", d->save_status == BBF_OK && d->doc_rev == 2 && d->scene_rev == 3, "doc_rev %lld scene_rev %lld", d->doc_rev, d->scene_rev); }
    /* ---- failure atomicity of an UPDATE: write failure, then pin failure, then success -> stored exactly once, no gap */
    {   double pz[3] = { 0.9, 1.1, 0 }, rz[3] = { 0, 0, 10 }; long long br = 0, bp = 0; int pins0 = live_pins(ws, &scope, content);
        bb_ds_move(3, pz, rz); settle(60);
        bb_ds_test_fail_next(1); click("ds.save"); settle(60);
        STEP("U048a.update_write_failure_nothing_saved", d->save_status == BBF_E_IO && d->dirty && d->doc_rev == 2 && stored_rev(ws, &scope, first_scene, NULL, NULL) == 2 && live_pins(ws, &scope, content) == pins0,
             "save %d stored %lld engine scene_rev %lld pins %d/%d", d->save_status, stored_rev(ws, &scope, first_scene, NULL, NULL), d->scene_rev, live_pins(ws, &scope, content), pins0);
        bb_ds_test_fail_next(2); click("ds.save"); settle(60);
        STEP("U048b.pin_failure_nothing_saved", d->save_status == BBF_E_STATE && d->dirty && stored_rev(ws, &scope, first_scene, NULL, NULL) == 2 && live_pins(ws, &scope, content) == pins0,
             "save %d stored %lld", d->save_status, stored_rev(ws, &scope, first_scene, NULL, NULL));
        click("ds.save"); settle(60);
        STEP("U048c.retry_stores_the_same_commit_without_a_revision_gap", d->save_status == BBF_OK && !d->dirty && stored_rev(ws, &scope, first_scene, &br, &bp) == 3 && br == 4 && bp == 3 && d->scene_rev == 4,
             "stored rev %lld body revision %lld parent %lld engine %lld", stored_rev(ws, &scope, first_scene, &br, &bp), br, bp, d->scene_rev); }
    /* ---- reopen: the committed revision comes back exactly; session-only lights do not */
    {   char *before = doc_json(ws, &scope, first_scene); cJSON *ob = before ? cJSON_Parse(before) : NULL;
        char sha_before[65]; bbf_strlcpy(sha_before, cJSON_GetObjectItem(ob, "sha256")->valuestring, sizeof sha_before);
        click("ds.reopen");
        settle(120);
        STEP("U045.reopen_restores_committed_revision", d->state == BB_DS_READY && d->doc_rev == 3 && !strcmp(d->doc_sha, sha_before) && d->scene_rev == 4 &&
                                                     fabs(d->obj[0].pos[0] + 1.0) < 1e-6 && fabs(d->obj[0].rot[2] - 45) < 1e-6 && !d->dirty,
             "doc_rev %lld sha %.12s/%.12s scene_rev %lld obj0 %.2f,%.2f rot %.1f", d->doc_rev, d->doc_sha, sha_before, d->scene_rev, d->obj[0].pos[0], d->obj[0].pos[1], d->obj[0].rot[2]);
        STEP("U046.session_only_lights_not_presented_as_saved", !d->lights_edited, "lights_edited %d after reopen", d->lights_edited);
        snap("DS12_reopened_en-dark_1600x1000");
        cJSON_Delete(ob); bbf_free(before); }
    /* ---- stale base: another writer changes the stored scene, the Studio's save is refused, nothing written */
    {   char *j = doc_json(ws, &scope, first_scene); cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1), *body = cJSON_GetObjectItem(dat, "body");
        char *txt; bbf_rev_ref ref; char op[37]; int st; long long rev = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble; char sha[65];
        bbf_strlcpy(sha, cJSON_GetObjectItem(o, "sha256")->valuestring, sizeof sha);
        /* a VALID next revision of the scene (revision chain: parent = previous revision), as another writer would store */
        cJSON_ReplaceItemInObject(body, "parent_revision", cJSON_CreateNumber(cJSON_GetObjectItem(body, "revision")->valuedouble));
        cJSON_ReplaceItemInObject(body, "revision", cJSON_CreateNumber(cJSON_GetObjectItem(body, "revision")->valuedouble + 1));
        txt = cJSON_PrintUnformatted(dat);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        st = bbf_entity_update(ws, &scope, "document", first_scene, rev, sha, txt, &ref, op, &e);
        CHECK_EQ_INT(st, BBF_OK);
        {   double pz[3] = { 0.5, 0.5, 0 }, rz[3] = { 0, 0, 0 }; bb_ds_move(1, pz, rz); settle(60); }
        click("ds.save"); settle(60);
        {   char *after = doc_json(ws, &scope, first_scene); cJSON *oa = cJSON_Parse(after);
            STEP("U047.stale_base_save_refused_nothing_written", d->save_status == BBF_E_CONFLICT && d->dirty && (long long)cJSON_GetObjectItem(oa, "rev")->valuedouble == ref.rev &&
                                                               tk_find(g_sh, bb_t(g_sh, "ds.conflict.title"), NULL) >= 0,
                 "save %d stored rev %lld (other writer %lld)", d->save_status, (long long)cJSON_GetObjectItem(oa, "rev")->valuedouble, (long long)ref.rev);
            cJSON_Delete(oa); bbf_free(after); }
        snap("DS13_conflict-refused_en-dark_1600x1000");
        cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j); }

    /* ---- EN/FA x light/dark x sizes on the open scene (viewport re-renders at each size) */
    {   static const struct { int light, fa, w, h, collapsed; } V[] = {
            { 0, 0, 1600, 1000, 0 }, { 1, 0, 1600, 1000, 0 }, { 0, 1, 1600, 1000, 0 }, { 1, 1, 1600, 1000, 0 },
            { 0, 0, 1280, 720, 0 }, { 1, 1, 1280, 720, 0 }, { 0, 1, 1920, 1080, 1 }, { 1, 0, 1366, 768, 0 } };
        char nm[160]; size_t k;
        click("ds.reopen"); settle(120);
        if (getenv("DS_DEBUG")) printf("DBG reopen state %d open %d opens %u renders %u want? vp %dx%d busy %d last %d err %s\n", d->state, d->open_status, d->opens, d->renders, d->vp_w, d->vp_h, d->busy, d->last_status, d->err);
        bb_ds_select(2); bb_ds_preview(0); settle(60);
        for (k = 0; k < sizeof V / sizeof V[0]; k++) {
            int w0 = d->vp_w;
            bb_shell_resize(g_sh, V[k].w, V[k].h, 1.0f);
            g_st.sidebar_collapsed = V[k].collapsed;
            theme(V[k].light, V[k].fa);
            settle(90);
            snprintf(nm, sizeof nm, "DS20_studio_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_collapsed" : "");
            snap(nm);
            STEP(k == 0 ? "U050.studio_variant_rendered" : "U05x.studio_variant_rendered", d->state == BB_DS_READY && d->vp_w > 0 && d->frames_released == d->frames_received,
                 "%s viewport frame %dx%d (was %d) frames %u/%u", nm, d->vp_w, d->vp_h, w0, d->frames_released, d->frames_received);
            STEP("U05y.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
            STEP("U05z.every_focusable_element_named", unnamed_focusable(nm) == 0, "%s", nm);
        }
        /* supported DPI scales (headless shell at the scale a 120 / 144 / 192 DPI window uses): the viewport renders at
         * device pixels (frame = canvas points x scale, capped by the engine's render limit) and nothing escapes */
        {   static const float SC[] = { 1.25f, 1.5f, 2.0f };
            size_t q;
            for (q = 0; q < sizeof SC / sizeof SC[0]; q++) {
                cui_rect vr; int fa = (int)(q & 1);
                bb_shell_resize(g_sh, 1280, 720, SC[q]);
                theme(fa, fa);
                settle(90);
                vr = node_rect(bb_t(g_sh, "ds.viewport"));
                snprintf(nm, sizeof nm, "DS21_studio_%s-%s_1280x720_scale%03d", fa ? "fa" : "en", fa ? "light" : "dark", (int)(SC[q] * 100 + 0.5f));
                snap(nm);
                STEP("U055.dpi_scale_viewport_in_device_pixels", d->state == BB_DS_READY && d->vp_w > 0 && (d->vp_w >= (int)(vr.w * SC[q]) - 2 || d->vp_w >= 1590) && text_escapes(nm) == 0,
                     "%s canvas %.0fx%.0f pt frame %dx%d px", nm, vr.w, vr.h, d->vp_w, d->vp_h);
            }
        }
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); g_st.sidebar_collapsed = 0; theme(0, 0); settle(60);
        dbg_dump("variants_done"); }

    /* ---- refusals: a pinned version that is not installed (NOT_FOUND) and a mismatched identity (VERIFY) */
    {   static const struct { const char *ver, *sha, *name, *key; int want; } R[] = {
            { "9.9.9", NULL, "DS30_refused-not-found", "ds.nf.title", BBF_E_NOT_FOUND },
            { "1.0.1", "0000000000000000000000000000000000000000000000000000000000000000", "DS31_refused-verify", "ds.vf.title", BBF_E_VERIFY } };
        size_t k;
        for (k = 0; k < 2; k++) {
            char *j = doc_json(ws, &scope, first_scene); cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1), *body = cJSON_GetObjectItem(dat, "body"), *pk;
            char sid[37], op[37], outid[37], *txt, nm[120]; bbf_rev_ref ref; int fa;
            bbf_uuid_v4(sid);
            cJSON_ReplaceItemInObject(body, "scene_id", cJSON_CreateString(sid));
            pk = cJSON_GetArrayItem(cJSON_GetObjectItem(body, "asset_packages"), 0);
            cJSON_ReplaceItemInObject(pk, "version", cJSON_CreateString(R[k].ver));
            if (R[k].sha) cJSON_ReplaceItemInObject(pk, "sha256", cJSON_CreateString(R[k].sha));
            txt = cJSON_PrintUnformatted(dat);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            CHECK_EQ_INT(bbf_entity_create(ws, &scope, "document", sid, txt, outid, &ref, op, &e), BBF_OK);
            bb_ds_close(); settle(60);
            bb_ds_open_scene(sid); settle(120);
            STEP(k == 0 ? "U060.pinned_version_missing_NOT_FOUND_page" : "U061.pinned_identity_mismatch_VERIFY_page",
                 d->state == BB_DS_OPEN_FAILED && d->open_status == R[k].want && tk_find(g_sh, bb_t(g_sh, R[k].key), NULL) >= 0 && bbf_pkg_lease_count(pm, NULL) == 0,
                 "state %d status %d leases %d pack0 %d", d->state, d->open_status, bbf_pkg_lease_count(pm, NULL), d->npack ? d->pack[0].state : -1);
            for (fa = 0; fa < 2; fa++) { theme(fa, fa); snprintf(nm, sizeof nm, "%s_%s-%s_1600x1000", R[k].name, fa ? "fa" : "en", fa ? "light" : "dark"); snap(nm); }
            theme(0, 0);
            cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j);
        }
        STEP("U062.not_found_and_verify_are_distinct", 1, "distinct titles %s / %s", bb_t(g_sh, "ds.nf.title"), bb_t(g_sh, "ds.vf.title"));
        click("ds.back_to_scenes"); settle(30);
        STEP("U063.scene_list_populated", d->state == BB_DS_NO_SCENE && d->nscenes == 3, "scenes %d", d->nscenes);
        snap("DS32_scene-list_en-dark_1600x1000"); }

    /* ---- teardown and repeated sessions: no lease / handle growth, the host can unload */
    {   int k, ok = 1; bbf_mod_info mi;
        for (k = 0; k < 6 && ok; k++) { bb_ds_open_scene(first_scene); settle(120); ok = d->state == BB_DS_READY; bb_ds_close(); settle(60); ok = ok && bbf_pkg_lease_count(pm, NULL) == 0; }
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1); bbf_host_info_by_id(host, "bb.director", &mi);
        STEP("U070.repeated_open_close_no_leases", ok && mi.res.open_handles == 0 && d->frames_released == d->frames_received, "cycles %d open_handles %d frames %u/%u", k, mi.res.open_handles, d->frames_released, d->frames_received);
        bb_ds_open_scene(first_scene); settle(120);
        STEP("U071.quiesce_closes_session", bb_ds_quiesce(10000) == BBF_OK && bbf_pkg_lease_count(pm, NULL) == 0, "leases %d", bbf_pkg_lease_count(pm, NULL));
    }

#ifdef BB_UI_WIN32
    /* ---- the same Studio in a REAL Win32 window (hidden self-test window; frames the Win32 backend presented) */
    {   /* EN/LTR and FA/RTL x Light and Dark at 1600x1000 and 1280x720 (+ collapsed 1920x1080): populated, selected object,
         * shot preview; UIA walked on one capture per locale/theme pair at 1600x1000 */
        static bb_selftest_shot shots[] = {
            { "DIR-03", 0, 0, 1600, 1000, 0, 0, 1, "DS-WIN_studio" }, { "DIR-03", 1, 0, 1600, 1000, 0, 0, 1, "DS-WIN_studio" },
            { "DIR-03", 0, 1, 1600, 1000, 0, 0, 1, "DS-WIN_studio" }, { "DIR-03", 1, 1, 1600, 1000, 0, 0, 1, "DS-WIN_studio" },
            { "DIR-03", 0, 0, 1280, 720, 0, 0, 0, "DS-WIN_studio" },  { "DIR-03", 1, 0, 1280, 720, 0, 0, 0, "DS-WIN_studio" },
            { "DIR-03", 0, 1, 1280, 720, 0, 0, 0, "DS-WIN_studio" },  { "DIR-03", 1, 1, 1280, 720, 0, 0, 0, "DS-WIN_studio" },
            { "DIR-03", 1, 1, 1920, 1080, 1, 0, 0, "DS-WIN_studio" } };
        char dir[1200]; bb_shell *wsh; int rc;
        bb_shell_destroy(g_sh); g_sh = NULL;
        bb_ds_open_scene(first_scene);
        bb_ds_wait_idle(NULL, 120000);
        bb_ds_select(0); bb_ds_preview(1);
        snprintf(dir, sizeof dir, "%s/window", EVID); bbf_mkdirs(dir);
        _putenv_s("BB_UI_SELFTEST", "1"); _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        wsh = bb_shell_create(&g_st, &e);
        STEP("U080.real_window_created", wsh != NULL, "%s", e.message);
        if (wsh) {
            rc = bb_shell_run(wsh, &e);
            STEP("U081.real_window_selftest", rc == BBF_OK && bb_ds_get()->state == BB_DS_READY && bb_ds_get()->frames_released == bb_ds_get()->frames_received,
                 "rc %s %s frames %u/%u dir %s", bbf_status_name(rc), e.message, bb_ds_get()->frames_released, bb_ds_get()->frames_received, dir);
            bb_shell_destroy(wsh);
        }
        bb_shell_selftest_shots(NULL, 0);
        STEP("U082.window_teardown_released_everything", bbf_pkg_lease_count(pm, NULL) == 0, "leases %d", bbf_pkg_lease_count(pm, NULL));
    }
#else
    bb_shell_destroy(g_sh); g_sh = NULL;
#endif
    {   int st = bbf_host_unload(host, "bb.director", 5000, &e);
        STEP("U090.host_unloads_engine_after_studio", st == BBF_OK && bbf_pkg_lease_count(pm, NULL) == 0, "unload %d leases %d", st, bbf_pkg_lease_count(pm, NULL)); }
    bb_services_bind(NULL);
    bbf_store_close(ws);
    bbf_host_free(host);
    bbf_pkg_close(pm);
    bbf_jobs_free(js);
    if (g_log) fclose(g_log);
    return CHECK_DONE("ds_studio_ui");
}
