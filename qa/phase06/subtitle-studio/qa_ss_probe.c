/* PH06-SS-QA01 qa_ss_probe.c — lines 1-208 copied verbatim from tests/subtitle_studio/ss_studio_ui.c @ 08eb3b8779d23063ad02490daf77a6ee2016b2ff */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif
/* PH06-SS-I01 — Subtitle Studio functional suite on the SHIPPED shell (bb_ui with the Studio) bound to the real services
 * exactly as the composition root binds them: real package manager (engineering configuration: TEST trust), real trust
 * gate, real native host loading the CANONICAL packaged bb.subtitle 1.1.0, real job system, real workspace storage
 * (C-STORAGE). The packages are installed through the page's own "Install engineering packages" action. Interactions go
 * through CUI input (pointer, keys, text) on the headless software-rendered shell; on Windows the same populated Studio
 * is then captured in a REAL Win32 window (EN/FA x Light/Dark x 1600x1000 / 1280x720, UIA walk).
 * Author tests of the Subtitle Studio task (SS-01..SS-09), not independent acceptance.
 *
 * usage: ss_studio_ui ROOT KIT EVIDENCE
 *   ROOT      scratch data root (may be non-ASCII)
 *   KIT       engineering kit: test_key.json, packages/ (the canonical signed packages), samples/ (fixture transcripts,
 *             SRT files) - the kit blueberry.exe reads from engineering\subtitle
 *   EVIDENCE  output directory (PNG snapshots, ss_studio_ui.log) */
#include "bb_ui_testkit.h"
#include "bb_subtitle.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_crypto.h"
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
#define SLEEP_MS(n) Sleep(n)
#else
#include <unistd.h>
#define SLEEP_MS(n) usleep((n) * 1000)
#endif

int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err);   /* src/app/bbf_pkg_gate.c */

static const char *EVID, *KIT;
static FILE *g_log;
static bb_shell *g_sh;
static bb_ui_state g_st;
static bbf_pkgmgr *g_pm;

static void logf_(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    if (g_log) { va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap); fflush(g_log); }
}
#define STEP(id, ok, ...) do { int _ok = (ok); CHECK(_ok); logf_("CASE %-58s %s ", id, _ok ? "PASS" : "FAIL"); logf_(__VA_ARGS__); logf_("\n"); } while (0)

/* argv[i] as UTF-8: a narrow main() on Windows receives the ANSI code page, which cannot carry the Persian scratch root
 * (same technique as tests/storage stg_arg: GetCommandLineW + CommandLineToArgvW). Static storage. */
static const char *ss_arg(int argc, char **argv, int i) {
#ifdef _WIN32
    static char buf[4][2048];
    int wn = 0; LPWSTR *wv;
    if (i < 0 || i >= argc || i >= 4) return NULL;
    wv = CommandLineToArgvW(GetCommandLineW(), &wn);
    if (!wv || wn != argc || WideCharToMultiByte(CP_UTF8, 0, wv[i], -1, buf[i], (int)sizeof buf[i], NULL, NULL) <= 0) { if (wv) LocalFree(wv); return NULL; }
    LocalFree(wv);
    return buf[i];
#else
    return i >= 0 && i < argc ? argv[i] : NULL;
#endif
}
static void snap(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s.png", EVID, name);
    bb_shell_write_png(g_sh, p);
    logf_("SNAP %s\n", name);
}
static int settle(int seconds) {
    double until = bbf_now() + seconds;
    tk_frames(g_sh, 2);
    while (bb_ss_pending()) {
        if (bbf_now() > until) return 0;
        tk_frames(g_sh, 1);
        SLEEP_MS(5);
    }
    tk_frames(g_sh, 3);
    return 1;
}
static void dump_tree(const char *why) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    logf_("INFO a11y tree (%s): %d nodes\n", why, t ? t->count : 0);
    for (i = 0; t && i < t->count && i < 400; i++) if (t->nodes[i].name && t->nodes[i].name[0])
        logf_("INFO  [%d] role %d '%s' rect %.0f,%.0f %.0fx%.0f\n", i, (int)t->nodes[i].role, t->nodes[i].name, t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
}
static int click(const char *key) { int r = tk_click(g_sh, bb_t(g_sh, key)); if (!r && getenv("SS_DEBUG")) dump_tree(key); return r; }
static int found(const char *key) { return tk_find(g_sh, bb_t(g_sh, key), NULL) >= 0; }
static void theme(int light, int fa) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    tk_frames(g_sh, 4);
}
/* the Studio's pages are the shell's module routes (SUB-01 projects, SUB-02 studio, SUB-04 export); the template catalog
 * opens inside SUB-02. 0 projects, 1 studio, 2 templates, 3 export - navigated through the real router like the tab rail */
static void go(int tab) {
    bbf_error e; const bb_ss *d = bb_ss_get(); const char *pp[1]; int np = 0;
    memset(&e, 0, sizeof e);
    pp[0] = d && d->doc_id[0] ? d->doc_id : "";
    if (tab == 1 || tab == 2) np = pp[0][0] ? 1 : 0;
    bb_ss_view_set_tab(tab == 2 ? 2 : 1);
    bb_router_navigate_id(&g_st.router, tab == 0 ? "SUB-01" : tab == 3 ? "SUB-04" : "SUB-02", np ? pp : NULL, np, &e);
    tk_frames(g_sh, 2);
}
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
/* click into the field, select all (real Ctrl release), type, Enter */
static int type_into(const char *label, const char *value) {
    cui_rect r; cui_ctx *ui = tk_ui(g_sh);
    if (find_edit(label, 0, &r) < 0) { logf_("INFO field not found: %s\n", label); return 0; }
    tk_click_at(g_sh, r.x + r.w * 0.35f, r.y + r.h / 2);
    cui_input_key(ui, CUI_KEY_A, true, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_A, false, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
    cui_input_key(ui, CUI_KEY_NONE, false, 0); tk_frames(g_sh, 1);
    cui_input_text(ui, value);
    tk_frames(g_sh, 2);
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    tk_frames(g_sh, 2);
    return 1;
}
/* a real wheel over the inspector column until the named control is inside the window (bounded) */
static int reveal(const char *name) {
    cui_rect r = { 0, 0, 0, 0 }; int k; cui_ctx *ui = tk_ui(g_sh); cui_vec2 vs = cui_viewport_size(ui);
    for (k = 0; k < 60; k++) {
        if (tk_find(g_sh, name, &r) < 0) return 0;
        if (r.y >= 0 && r.y + r.h <= vs.y - 4) return 1;
        cui_input_mouse_move(ui, r.x + r.w / 2 > 0 ? r.x + r.w / 2 : vs.x - 180, vs.y * 0.6f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y + r.h > vs.y ? -2.0f : 2.0f); tk_frames(g_sh, 4);
    }
    return 0;
}
static int text_escapes(const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); cui_vec2 vs = cui_viewport_size(tk_ui(g_sh)); int i, n = 0;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (x->role != CUI_A11Y_TEXT || !x->name || !x->name[0] || x->rect.w <= 0) continue;
        if (x->rect.x < -0.5f || x->rect.x + x->rect.w > vs.x + 0.5f) { if (n++ < 4) logf_("INFO %s text outside the window: '%s' x %.0f w %.0f (window %.0f)\n", tag, x->name, x->rect.x, x->rect.w, vs.x); }
    }
    return n;
}
static cJSON *body(void) { char *t = bb_ss_body_json(); cJSON *o = t ? cJSON_Parse(t) : NULL; free(t); return o; }
static cJSON *doc(void) { char *t = bb_ss_document_json(); cJSON *o = t ? cJSON_Parse(t) : NULL; free(t); return o; }
static const char *jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static const cJSON *doc_word(const cJSON *d, const char *wid) {
    const cJSON *c, *w;
    cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(d, "cues")) cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(c, "words"))
        if (!strcmp(jstr(w, "word_id"), wid)) return w;
    return NULL;
}
static char *entity(bbf_store *s, const bbf_scope *sc, const char *id) { bbf_error e; return bbf_entity_get_json(s, sc, "document", id, &e); }
static long long stored_rev(bbf_store *s, const bbf_scope *sc, const char *id) {
    char *j = entity(s, sc, id); cJSON *o = j ? cJSON_Parse(j) : NULL; long long r = o ? (long long)cJSON_GetObjectItem(o, "rev")->valuedouble : -1;
    cJSON_Delete(o); bbf_free(j); return r;
}
static int live_verified_pins(bbf_store *s, const bbf_scope *sc, const char *holder) {
    bbf_error e; char *j = bbf_pin_list_json(s, sc, &e); cJSON *a = j ? cJSON_Parse(j) : NULL, *x; int n = 0;
    cJSON_ArrayForEach(x, a) {
        const cJSON *rel = cJSON_GetObjectItem(x, "released_ms");
        if (!strcmp(jstr(x, "holder_id"), holder) && (!rel || cJSON_IsNull(rel)) && !strcmp(jstr(x, "state"), "verified")) n++;
    }
    cJSON_Delete(a); bbf_free(j);
    return n;
}
/* stored project: rewrite its style_ref as another writer would (a valid next revision) */
static int other_writer_pin(bbf_store *s, const bbf_scope *sc, const char *id, const char *ver, const char *sha) {
    char *j = entity(s, sc, id), *txt, op[37]; cJSON *o = cJSON_Parse(j), *dat = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1), *sr; bbf_rev_ref ref; bbf_error e; int st;
    sr = cJSON_GetObjectItem(cJSON_GetObjectItem(dat, "body"), "style_ref");
    if (ver) cJSON_ReplaceItemInObject(sr, "template_version", cJSON_CreateString(ver));
    if (sha) cJSON_ReplaceItemInObject(sr, "template_sha256", cJSON_CreateString(sha));
    txt = cJSON_PrintUnformatted(dat);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    st = bbf_entity_update(s, sc, "document", id, (long long)cJSON_GetObjectItem(o, "rev")->valuedouble, jstr(o, "sha256"), txt, &ref, op, &e);
    cJSON_free(txt); cJSON_Delete(dat); cJSON_Delete(o); bbf_free(j);
    return st;
}
static int file_has(const char *path, const char *needle) {
    char *t = NULL; size_t n = 0; int r;
    if (bbf_read_file(path, &t, &n) != BBF_OK) return 0;
    r = strstr(t, needle) != NULL;
    bbf_free(t);
    return r;
}
static int word_by_text(const bb_ss *d, const char *t) { int i; for (i = 0; i < d->nwords; i++) if (!strcmp(d->w[i].text, t)) return i; return -1; }
static int find_tpl(const bb_ss *d, const char *id) { int i; for (i = 0; i < d->ntpl; i++) if (!strcmp(d->tpl[i].id, id)) return i; return -1; }


/* ======================================================================================================================
 * PH06-SS-QA01 INDEPENDENT PROBE (QA-owned; not author evidence). The helpers above are copied VERBATIM from
 * tests/subtitle_studio/ss_studio_ui.c @ 08eb3b8779d2 (lines 1-208) so the probe drives the shipped shell exactly as the
 * existing infrastructure does. Everything below is new and targets the evidence gaps found in review:
 *   G1  R01 relocated controls driven through POINTER/KEYBOARD (author cases call bb_ss_* directly): top-bar Undo/Redo,
 *       Ctrl+Y, word editor End field, Active Word select, Emphasis select, inspector template tile, SUB-03 "Use".
 *   G2  the same edits in FA/RTL (author interactions run in EN/LTR only) and in the narrow tab layout (1280x720).
 *   G3  persistence across a PROCESS RESTART (author U084 reopens inside one process): mode "reopen".
 *   G4  exported SRT timing equals the composed cues after a timing edit (author U091 checks format markers only).
 * usage: qa_ss_probe ROOT KIT EVIDENCE run|reopen
 * ==================================================================================================================== */
#include <ctype.h>
#define QSTEP(id, ok, ...) STEP(id, ok, __VA_ARGS__)
static int find_role(const char *name, int role, int after, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = after + 1; t && i < t->count; i++)
        if ((role < 0 || (int)t->nodes[i].role == role) && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) { if (r) *r = t->nodes[i].rect; return i; }
    return -1;
}
/* scroll (real wheel over the control) until the node is inside the scrolling column's visible band: above the full-width
 * timeline (window height - 240 px) and below the module row; the window bounds alone are not enough (R01 layout) */
static int reveal_node(const char *name, int role, cui_rect *out) {
    cui_rect r = { 0, 0, 0, 0 }; int k; cui_ctx *ui = tk_ui(g_sh); cui_vec2 vs = cui_viewport_size(ui); float lim = vs.y - 240.0f;
    for (k = 0; k < 80; k++) {
        if (find_role(name, role, -1, &r) < 0) return 0;
        if (r.y >= 150 && r.y + r.h <= lim) { if (out) *out = r; return 1; }
        cui_input_mouse_move(ui, r.x + r.w / 2, vs.y * 0.45f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y + r.h > lim ? -1.0f : 1.0f); tk_frames(g_sh, 4);
    }
    if (out) *out = r;
    return 0;
}
/* choose item `want` of a select (n items, currently `cur`): open it with a pointer click on its field, click the option
 * by name when the open list exposes it, otherwise keyboard (Down x (want-cur) mod n, Enter) on the open list */
static int pick(const char *combo, const char *option, int want, int cur, int n, const char *snapname) {
    cui_rect rc; const cui_a11y_tree *t; int i, k, ci;
    if (!reveal_node(combo, CUI_A11Y_COMBOBOX, &rc)) { logf_("INFO combo not revealed: %s rect %.0f,%.0f\n", combo, rc.x, rc.y); }
    if ((ci = find_role(combo, CUI_A11Y_COMBOBOX, -1, &rc)) < 0) { logf_("INFO combo not found: %s\n", combo); return 0; }
    tk_click_at(g_sh, rc.x + rc.w / 2, rc.y + rc.h / 2); tk_frames(g_sh, 10);
    if (snapname) snap(snapname);
    t = cui_a11y_tree_get(tk_ui(g_sh));
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (!x->name || strcmp(x->name, option) || x->rect.w <= 0) continue;
        if (x->rect.y + x->rect.h > rc.y - 1 && x->rect.y < rc.y + rc.h + 1) continue;   /* the field's own text */
        tk_click_at(g_sh, x->rect.x + x->rect.w / 2, x->rect.y + x->rect.h / 2); tk_frames(g_sh, 6);
        logf_("INFO picked %s / %s by pointer\n", combo, option);
        return 1;
    }
    logf_("INFO option %s not exposed in the a11y tree: keyboard on the open list (cur %d want %d)\n", option, cur, want);
    for (k = 0; k < ((want - cur) % n + n) % n; k++) tk_key(g_sh, CUI_KEY_DOWN, 0);
    tk_key(g_sh, CUI_KEY_ENTER, 0); tk_frames(g_sh, 6);
    (void)ci;
    return 2;
}
static int accent_idx(const char *c) { static const char *const A[] = { "", "#ff4d6dff", "#00e0a4ff", "#ffd54fff" }; int i; for (i = 0; i < 4; i++) if (!strcmp(A[i], c ? c : "")) return i; return 0; }
static int emph_idx(const bb_ss *d) { return d->emph_mode == BB_EMPH_TEMPLATE ? 0 : d->emph_mode == BB_EMPH_OFF ? 1 : 1 + accent_idx(d->emph_color); }
static void ctrl(int key) { tk_key(g_sh, key, CUI_MOD_PRIMARY); cui_input_key(tk_ui(g_sh), CUI_KEY_NONE, false, 0); tk_frames(g_sh, 2); }
static long long srt_ms(const char *s) { int h, m, sec, ms; return sscanf(s, "%d:%d:%d,%d", &h, &m, &sec, &ms) == 4 ? ((h * 60LL + m) * 60 + sec) * 1000 + ms : -1; }
/* every "a --> b" line of an SRT file, in order */
static int srt_times(const char *path, long long *a, long long *b, int cap) {
    char *t = NULL, *p; size_t n = 0; int k = 0;
    if (bbf_read_file(path, &t, &n) != BBF_OK) return -1;
    for (p = t; (p = strstr(p, " --> ")) != NULL && k < cap; p += 5) {
        char *ls = p; while (ls > t && ls[-1] != '\n') ls--;
        a[k] = srt_ms(ls); b[k] = srt_ms(p + 5); k++;
    }
    bbf_free(t);
    return k;
}
static int write_text(const char *path, const char *s) { FILE *f = fopen(path, "wb"); if (!f) return 0; fputs(s, f); fclose(f); return 1; }
static void sha_of(const char *s, char out[65]) { out[0] = 0; if (s) bbf_sha256_hex(s, strlen(s), out); }
static char *stored_body(bbf_store *s, const bbf_scope *sc, const char *id, long long *rev, char sha[65]) {
    char *j = entity(s, sc, id), *r = NULL; cJSON *o = j ? cJSON_Parse(j) : NULL;
    if (o) { *rev = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble; bbf_strlcpy(sha, jstr(o, "sha256"), 65);
             r = cJSON_PrintUnformatted(cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "body")); }
    cJSON_Delete(o); bbf_free(j); return r;
}
/* canonical (sorted-key independent) comparison of two JSON texts */
static int json_equal(const char *a, const char *b) { cJSON *x = a ? cJSON_Parse(a) : NULL, *y = b ? cJSON_Parse(b) : NULL; int r = x && y && cJSON_Compare(x, y, 1); cJSON_Delete(x); cJSON_Delete(y); return r; }

int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_jobs *js; bbf_host *host; bbf_store *ws = NULL; bbf_scope scope;
    char root[1024], wsid[64] = "", brand[64] = "", logp[1200], statep[1200], proj[64] = "", content[64] = "";
    const bb_ss *d; int reopen;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 5) { fprintf(stderr, "usage: qa_ss_probe ROOT KIT EVIDENCE run|reopen\n"); return 2; }
    KIT = ss_arg(argc, argv, 2); EVID = ss_arg(argc, argv, 3); reopen = !strcmp(argv[4], "reopen");
    if (!KIT || !EVID || !ss_arg(argc, argv, 1)) return 2;
    bbf_platform_init(NULL);
    bbf_mkdirs(EVID);
    snprintf(logp, sizeof logp, "%s/qa_ss_probe_%s.log", EVID, reopen ? "reopen" : "run");
    snprintf(statep, sizeof statep, "%s/qa_state.json", EVID);
    g_log = fopen(logp, "w");
#ifdef _WIN32
    _putenv_s("BB_ENG_SUBTITLE_KIT", KIT);
#else
    setenv("BB_ENG_SUBTITLE_KIT", KIT, 1);
#endif
    snprintf(root, sizeof root, "%s", ss_arg(argc, argv, 1));
    bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    g_pm = bbf_pkg_open(&pc, &e);
    CHECK(g_pm && bbf_pkg_bind_storage(g_pm, &sc, &e) == BBF_OK);
    CHECK(bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(g_pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = js; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    if (!g_pm || !host) return CHECK_DONE("qa_ss_probe");
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = js; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    if (!g_sh) return CHECK_DONE("qa_ss_probe");
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);
    d = bb_ss_get();
    bb_router_navigate_id(&g_st.router, "SUB-01", NULL, 0, &e);
    ctx.pkgmgr = g_pm; ctx.generation++;
    tk_frames(g_sh, 4);

    if (!reopen) {
        /* ---------------------------------------------------------------- RUN (process 1) */
        click("ss.install_kit"); settle(180); tk_frames(g_sh, 6); settle(60);
        {   char v[64] = ""; QSTEP("Q000.canonical_engine_active_through_page_action", bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0") && bbf_host_is_loaded(host, "bb.subtitle"), "active %s", v); }
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "QA Workspace", wsid, &e), BBF_OK);
        ws = bbf_store_open(&sc, wsid, &e);
        CHECK_EQ_INT(bbf_brand_create(ws, "QA Brand", "fa", brand, &e), BBF_OK);
        CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
        ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
        bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
        tk_frames(g_sh, 4); settle(60);
        /* the Persian UI (RTL), light theme, for every interaction of G1/G2 */
        theme(1, 1); settle(30);
        click("ss.import_sample"); settle(120);
        QSTEP("Q001.import_in_fa_rtl_ui", d->state == BB_SS_READY && d->compose_status == BBF_OK && bb_rtl(g_sh) && d->nwords > 10, "state %d compose %d words %d rtl %d", d->state, d->compose_status, d->nwords, bb_rtl(g_sh));
        bbf_strlcpy(proj, d->doc_id, sizeof proj); bbf_strlcpy(content, d->content_id, sizeof content);
        go(1); settle(30);

        /* G1/G2 SS-01: pointer select + text edit (Enter) in RTL, top-bar Undo / Redo buttons, Ctrl+Z / Ctrl+Y */
        {   int i = 3; char wid[16], old[128]; const char *newt = "\xd9\x88\xdb\x8c\xd8\xb1\xd8\xa7\xdb\x8c\xd8\xb4";   /* "ویرایش" */
            bbf_strlcpy(wid, d->w[i].id, sizeof wid); bbf_strlcpy(old, d->w[i].text, sizeof old);
            tk_click(g_sh, d->w[i].text); settle(30);
            QSTEP("Q010.rtl_word_selected_by_pointer", d->sel == i, "sel %d want %d (%s)", d->sel, i, old);
            bb_ss_select(i); settle(10);
            type_into(bb_t(g_sh, "ss.word_text"), newt); settle(60);
            QSTEP("Q011.rtl_text_edit_via_field_keeps_id_and_composes", !strcmp(d->w[i].id, wid) && !strcmp(d->w[i].text, newt) && d->compose_status == BBF_OK && d->dirty, "id %s text %s", d->w[i].id, d->w[i].text);
            {   unsigned u0 = d->undos; int ok = tk_click(g_sh, bb_t(g_sh, "ss.undo")); settle(60);
                QSTEP("Q012.topbar_undo_button_restores_text", ok && d->undos == u0 + 1 && !strcmp(d->w[i].text, old) && !strcmp(d->w[i].id, wid) && d->compose_status == BBF_OK, "clicked %d text %s", ok, d->w[i].text); }
            {   unsigned r0 = d->redos; int ok = tk_click(g_sh, bb_t(g_sh, "ss.redo")); settle(60);
                QSTEP("Q013.topbar_redo_button_reapplies", ok && d->redos == r0 + 1 && !strcmp(d->w[i].text, newt), "clicked %d text %s", ok, d->w[i].text); }
            ctrl(CUI_KEY_Z); settle(60);
            QSTEP("Q014.ctrl_z", !strcmp(d->w[i].text, old), "text %s", d->w[i].text);
            ctrl(CUI_KEY_Y); settle(60);
            QSTEP("Q015.ctrl_y_redo", !strcmp(d->w[i].text, newt), "text %s", d->w[i].text);
            {   char *b = bb_ss_body_json(); cJSON *o = b ? cJSON_Parse(b) : NULL; const cJSON *w; int found_t = 0;
                cJSON_ArrayForEach(w, cJSON_GetObjectItem(cJSON_GetObjectItem(o, "transcript"), "words")) if (!strcmp(jstr(w, "id"), wid) && !strcmp(jstr(w, "text"), newt)) found_t = 1;
                QSTEP("Q016.body_transcript_carries_edit_under_same_word_id", found_t, ""); cJSON_Delete(o); free(b); } }

        /* G1/G2 SS-02: End field + Apply in RTL (start must stay bit-exact), refusal via the Start field, Undo restores */
        {   int i = 6; long long a0, b0, nb; char v[64], wid[16];
            bb_ss_select(i); settle(30);
            a0 = d->w[i].start_us; b0 = d->w[i].end_us; bbf_strlcpy(wid, d->w[i].id, sizeof wid);
            nb = b0 - 10000 > a0 ? b0 - 10000 : b0;
            snprintf(v, sizeof v, "%.3f", nb / 1e6);
            type_into(bb_t(g_sh, "ss.end"), v);
            reveal(bb_t(g_sh, "ss.apply_word")); click("ss.apply_word"); settle(60);
            QSTEP("Q020.rtl_end_field_apply_exact", d->timing_status == BBF_OK && d->w[i].start_us == a0 && llabs(d->w[i].end_us - nb) <= 500 && d->compose_status == BBF_OK,
                  "start %lld->%lld end %lld->%lld want %lld", a0, d->w[i].start_us, b0, d->w[i].end_us, nb);
            QSTEP("Q021.preview_follows_timing_edit", d->pv_at_us == d->playhead_us && d->pv_doc_seq == d->doc_seq && d->preview_status == BBF_OK, "pv %lld playhead %lld seq %u/%u", d->pv_at_us, d->playhead_us, d->pv_doc_seq, d->doc_seq);
            {   long long e1 = d->w[i].end_us;
                snprintf(v, sizeof v, "%.3f", d->w[i - 1].start_us / 1e6);
                type_into(bb_t(g_sh, "ss.start"), v);
                reveal(bb_t(g_sh, "ss.apply_word")); click("ss.apply_word"); settle(30);
                QSTEP("Q022.rtl_overlap_refused_via_field_nothing_changed", d->timing_status == BBF_E_ARG && d->w[i].start_us == a0 && d->w[i].end_us == e1 && found("ss.timing.refused"), "status %d", d->timing_status);
                click("ss.revert"); settle(10); }
            ctrl(CUI_KEY_Z); settle(60);
            QSTEP("Q023.undo_restores_timing", d->w[i].start_us == a0 && d->w[i].end_us == b0, "%lld %lld", d->w[i].start_us, d->w[i].end_us);
            ctrl(CUI_KEY_Y); settle(60);
            QSTEP("Q024.redo_reapplies_timing", llabs(d->w[i].end_us - nb) <= 500 && d->w[i].start_us == a0 && !strcmp(d->w[i].id, wid), ""); }

        /* G1/G2 SS-03: manual override via buttons in RTL survives Rules re-analysis */
        {   int i, k = -1;
            for (i = 8; i < d->nwords; i++) if (!d->w[i].highlight) { k = i; break; }
            bb_ss_select(k); settle(30);
            reveal(bb_t(g_sh, "ss.ov_emphasise")); click("ss.ov_emphasise"); settle(60);
            click("ss.reanalyse"); settle(60);
            QSTEP("Q030.rtl_override_button_wins_and_survives_reanalysis", k >= 0 && d->w[k].ov_highlight && d->w[k].highlight && !d->w[k].rules_highlight && d->engine_orphans == 0, "word %d", k); }

        /* G1/G2 SS-04/05: Active Word and Emphasis selects (pointer), independent in the stored body */
        {   cJSON *b; char *b0 = bb_ss_body_json(), *b1; int ok1, ok2;
            ok1 = pick(bb_t(g_sh, "ss.active_word"), bb_t(g_sh, "ss.c_mint"), 2, accent_idx(d->active_color), 4, "Q040_active-open_fa-light_1600x1000"); settle(60);
            b = body();
            QSTEP("Q040.active_word_select_sets_template_param_only", ok1 > 0 && !strcmp(d->active_color, "#00e0a4ff") &&
                  !strcmp(jstr(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style_ref"), "params"), "accent"), "#00e0a4ff") && !cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style"), "highlight"),
                  "picked %d active %s", ok1, d->active_color);
            cJSON_Delete(b);
            b1 = bb_ss_body_json();
            ok2 = pick(bb_t(g_sh, "ss.emphasis"), bb_t(g_sh, "ss.c_amber"), 4, emph_idx(d), 5, "Q041_emphasis-open_fa-light_1600x1000"); settle(60);
            b = body();
            {   cJSON *x1 = cJSON_Parse(b1);
                QSTEP("Q041.emphasis_select_sets_style_highlight_only", ok2 > 0 && d->emph_mode == BB_EMPH_COLOR && !strcmp(d->emph_color, "#ffd54fff") &&
                      cJSON_Compare(cJSON_GetObjectItem(x1, "style_ref"), cJSON_GetObjectItem(b, "style_ref"), 1), "picked %d emph %d %s", ok2, d->emph_mode, d->emph_color);
                cJSON_Delete(x1); }
            cJSON_Delete(b);
            ok2 = pick(bb_t(g_sh, "ss.emphasis"), bb_t(g_sh, "ss.e_off"), 1, emph_idx(d), 5, NULL); settle(60);
            b = body();
            QSTEP("Q042.emphasis_off_select_is_null", ok2 > 0 && cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style"), "highlight")) && !strcmp(d->active_color, "#00e0a4ff"), "");
            cJSON_Delete(b); free(b0); free(b1); }

        /* G1 SS-06: inspector template tile, then SUB-03 card + "Use"; exact version + hash each time */
        {   int k = find_tpl(d, "bb.karaoke"), o = find_tpl(d, "bb.outline"); int ok;
            reveal(d->tpl[k].id);
            ok = tk_click(g_sh, d->tpl[k].id); settle(60);   /* the tile's accessible name is the template id */
            QSTEP("Q050.inspector_tile_pins_exact_template", ok && d->pin_index == k && !strcmp(d->pin_sha, d->tpl[k].sha) && !strcmp(d->pin_version, d->tpl[k].version) && d->preview_status == BBF_OK, "clicked %d pin %s", ok, d->pin_id);
            go(2); tk_frames(g_sh, 6);
            {   cui_rect r; ok = tk_find_ex(g_sh, bb_t(g_sh, "ss.details"), o, 0, &r) >= 0;   /* card o of the catalog grid */
                if (ok) { reveal(bb_t(g_sh, "ss.details")); tk_find_ex(g_sh, bb_t(g_sh, "ss.details"), o, 0, &r); tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2); tk_frames(g_sh, 4); }
                else dump_tree("ss.details"); }
            ok = ok && click("ss.use"); settle(60);
            QSTEP("Q051.sub03_use_in_project_pins_exact_template", ok && d->pin_index == o && !strcmp(d->pin_sha, d->tpl[o].sha) && d->preview_status == BBF_OK, "clicked %d pin %s", ok, d->pin_id);
            go(1); tk_frames(g_sh, 4);
            pick(bb_t(g_sh, "ss.active_word"), bb_t(g_sh, "ss.c_mint"), 2, accent_idx(d->active_color), 4, NULL); settle(60);
            QSTEP("Q052.active_word_reselected_after_template_change", !strcmp(d->active_color, "#00e0a4ff"), "active %s", d->active_color); }

        /* G2 narrow layout (1280x720, rail expanded): the inspector tab still edits */
        {   int i = 2; const char *t2 = "\xd8\xaa\xd8\xb3\xd8\xaa\xdb\xb2";   /* "تست۲" */
            bb_shell_resize(g_sh, 1280, 720, 1.0f); go(1); settle(30); tk_frames(g_sh, 4);
            bb_ss_select(i); settle(30);
            snap("Q060_narrow-transcript_fa-light_1280x720");
            {   int ok = click("ss.inspector"); cui_rect fr = { 0, 0, 0, 0 }; int fi; tk_frames(g_sh, 4);
                reveal_node(bb_t(g_sh, "ss.word_text"), CUI_A11Y_EDIT, NULL);   /* the inspector keeps its scroll offset across the tab switch */
                fi = find_edit(bb_t(g_sh, "ss.word_text"), 0, &fr);
                logf_("INFO narrow: inspector tab clicked %d, word field %d rect %.0f,%.0f %.0fx%.0f value '%s' sel %d\n", ok, fi, fr.x, fr.y, fr.w, fr.h, edit_value(bb_t(g_sh, "ss.word_text")), d->sel);
                snap("Q060_narrow-inspector_fa-light_1280x720");
                type_into(bb_t(g_sh, "ss.word_text"), t2); settle(60);
                logf_("INFO narrow: after typing value '%s' word '%s' timing_status %d\n", edit_value(bb_t(g_sh, "ss.word_text")), d->w[i].text, d->timing_status);
                snap("Q060_narrow-after-edit_fa-light_1280x720");
                QSTEP("Q060.narrow_inspector_tab_edits_word", ok && !strcmp(d->w[i].text, t2) && d->compose_status == BBF_OK, "tab %d text %s", ok, d->w[i].text); }
            {   int ok = tk_click(g_sh, bb_t(g_sh, "ss.undo")); settle(60);
                QSTEP("Q061.narrow_topbar_undo", ok && strcmp(d->w[i].text, t2), "text %s", d->w[i].text); }
            ctrl(CUI_KEY_Y); settle(60);
            bb_shell_resize(g_sh, 1600, 1000, 1.0f); go(1); settle(30); }

        /* G4 SS-08 export through the SUB-04 Outputs row (FA UI): SRT timings equal the composed cues */
        {   char dir[1200], nm[64]; long long a[64], b[64]; int n, k, okt = 1;
            snprintf(dir, sizeof dir, "%s/qa exports \xd8\xae\xd8\xb1\xd9\x88\xd8\xac\xdb\x8c", root);
            bb_ss_set_export_dir(dir);
            go(3); tk_frames(g_sh, 4);
            snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ss.export_as"), "SRT");
            reveal(nm); tk_click(g_sh, nm); settle(60);
            n = srt_times(d->exp_path[0], a, b, 64);
            for (k = 0; k < n && k < d->ncues; k++) if (llabs(a[k] - d->cue[k].start_us / 1000) > 1 || llabs(b[k] - d->cue[k].end_us / 1000) > 1) { okt = 0; logf_("INFO cue %d srt %lld-%lld doc %lld-%lld\n", k, a[k], b[k], d->cue[k].start_us / 1000, d->cue[k].end_us / 1000); }
            QSTEP("Q070.srt_export_timings_equal_composed_cues", d->exp_status[0] == BBF_OK && n == d->ncues && okt, "status %d srt cues %d doc cues %d", d->exp_status[0], n, d->ncues);
            QSTEP("Q071.srt_contains_edited_text", file_has(d->exp_path[0], "\xd9\x88\xdb\x8c\xd8\xb1\xd8\xa7\xdb\x8c\xd8\xb4"), "");
            go(1); tk_frames(g_sh, 4); }

        /* persistence: top-bar Save in FA, stored body == in-memory body, verified pins, then state for process 2 */
        {   char *mem, *st, ssha[65], msha[65], buf[4096]; long long rev = 0; int ok;
            bb_ss_select(6); settle(60);
            ok = click("ss.save"); settle(30);
            mem = bb_ss_body_json(); st = stored_body(ws, &scope, proj, &rev, ssha);
            QSTEP("Q080.topbar_save_stores_exact_body", ok && d->save_status == BBF_OK && !d->dirty && rev == d->doc_rev && !strcmp(ssha, d->doc_sha) && json_equal(mem, st),
                  "clicked %d save %d rev %lld/%lld equal %d", ok, d->save_status, rev, d->doc_rev, json_equal(mem, st));
            QSTEP("Q081.save_pins_template_and_font_verified", live_verified_pins(ws, &scope, content) == 2, "pins %d", live_verified_pins(ws, &scope, content));
            sha_of(mem, msha);
            snprintf(buf, sizeof buf, "{\"wsid\":\"%s\",\"brand\":\"%s\",\"proj\":\"%s\",\"content\":\"%s\",\"rev\":%lld,\"rev_sha\":\"%s\",\"pv_sha\":\"%s\",\"pv_at\":%lld,\"ncues\":%d,\"nwords\":%d}",
                     wsid, brand, proj, content, rev, ssha, d->pv_sha, d->pv_at_us, d->ncues, d->nwords);
            write_text(statep, buf);
            {   char bp[1200]; snprintf(bp, sizeof bp, "%s/qa_saved_body.json", EVID); write_text(bp, st ? st : ""); }
            logf_("INFO state %s\n", buf);
            free(mem); bbf_free(st); }
    } else {
        /* ---------------------------------------------------------------- REOPEN (process 2, fresh services) */
        char *sj = NULL, bp[1200], *saved = NULL; size_t n = 0; cJSON *s0;
        snprintf(bp, sizeof bp, "%s/qa_saved_body.json", EVID);
        CHECK(bbf_read_file(statep, &sj, &n) == BBF_OK);
        bbf_read_file(bp, &saved, &n);
        s0 = sj ? cJSON_Parse(sj) : NULL;
        bbf_strlcpy(wsid, jstr(s0, "wsid"), sizeof wsid); bbf_strlcpy(brand, jstr(s0, "brand"), sizeof brand);
        bbf_strlcpy(proj, jstr(s0, "proj"), sizeof proj); bbf_strlcpy(content, jstr(s0, "content"), sizeof content);
        settle(120); tk_frames(g_sh, 6);
        {   char v[64] = ""; QSTEP("Q100.restart_engine_resolved_from_installed_packages", bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0") && d->state == BB_SS_NO_WORKSPACE, "active %s state %d", v, d->state); }
        ws = bbf_store_open(&sc, wsid, &e);
        CHECK(ws != NULL);
        CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
        ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
        bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
        theme(0, 1); tk_frames(g_sh, 4); settle(60);
        QSTEP("Q101.restart_project_listed_at_saved_rev", d->state == BB_SS_LIST && d->nproj == 1 && d->proj[0].rev == (long long)cJSON_GetObjectItem(s0, "rev")->valuedouble, "state %d projects %d", d->state, d->nproj);
        tk_click(g_sh, d->proj[0].title); settle(120);
        {   char *mem = bb_ss_body_json();
            QSTEP("Q102.restart_reopen_body_equals_saved", d->state == BB_SS_READY && !d->dirty && d->doc_rev == (long long)cJSON_GetObjectItem(s0, "rev")->valuedouble && !strcmp(d->doc_sha, jstr(s0, "rev_sha")) && json_equal(mem, saved),
                  "state %d rev %lld sha %.12s equal %d", d->state, d->doc_rev, d->doc_sha, json_equal(mem, saved));
            free(mem); }
        QSTEP("Q103.restart_compose_accepts_stored_transcript_digest", d->compose_status == BBF_OK && d->ncues == (int)cJSON_GetObjectItem(s0, "ncues")->valuedouble && d->nwords == (int)cJSON_GetObjectItem(s0, "nwords")->valuedouble && d->pin_state == BB_PIN_OK,
              "compose %d cues %d words %d pin %d", d->compose_status, d->ncues, d->nwords, d->pin_state);
        bb_ss_seek((long long)cJSON_GetObjectItem(s0, "pv_at")->valuedouble); settle(60);
        QSTEP("Q104.restart_preview_frame_identical", d->preview_status == BBF_OK && !strcmp(d->pv_sha, jstr(s0, "pv_sha")), "pv %.16s vs %.16s", d->pv_sha, jstr(s0, "pv_sha"));
        QSTEP("Q105.restart_overrides_and_style_restored", d->noverrides >= 2 && !strcmp(d->active_color, "#00e0a4ff") && d->emph_mode == BB_EMPH_OFF && d->provider_rules, "ov %d active %s emph %d", d->noverrides, d->active_color, d->emph_mode);
        QSTEP("Q106.restart_pins_still_live", live_verified_pins(ws, &scope, content) == 2, "pins %d", live_verified_pins(ws, &scope, content));
        {   int u = d->can_undo; QSTEP("Q107.restart_has_no_stale_undo_history", !u, "can_undo %d", u); }
        cJSON_Delete(s0); bbf_free(sj); bbf_free(saved);
    }
    bb_shell_destroy(g_sh); g_sh = NULL;
    {   int st = bbf_host_unload(host, "bb.subtitle", 5000, &e);
        QSTEP("Q190.teardown_unloads_engine_no_leases", st == BBF_OK && bbf_pkg_lease_count(g_pm, NULL) == 0, "unload %s leases %d", bbf_status_name(st), bbf_pkg_lease_count(g_pm, NULL)); }
    bb_services_bind(NULL);
    if (ws) bbf_store_close(ws);
    bbf_host_free(host); bbf_pkg_close(g_pm); bbf_jobs_free(js);
    if (g_log) fclose(g_log);
    return CHECK_DONE("qa_ss_probe");
}
