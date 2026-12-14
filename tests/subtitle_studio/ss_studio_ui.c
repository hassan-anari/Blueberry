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
#include "bb_ss_tref.h"
#include "bb_services.h"
#include "bb_semantic_opt.h"        /* PH06-SEM-ACT01: optional Semantic FP32 module card */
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
#include "bb_stg_policy.h"          /* storage-private stage walk + approval (test fixture only, as tests/storage do) */
#include <cJSON.h>
#include <sqlite3.h>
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
static int sem_rt_active(void) { char v[64], d[1024]; return bbf_pkg_active(g_pm, "runtime.semantic-ort", v, sizeof v, d, sizeof d) == 1; }   /* PH06-SEM-ACT01 */
/* SS-INT-1 discriminating control: another thread owns the package manager (as a preview render or catalog read does
 * while it takes its template-pack lease). Package-private owner calls, test fixture only (as bb_stg_policy.h above). */
int pkg_owner_enter_wait(bbf_pkgmgr *pm, bbf_error *err);
void pkg_owner_leave(bbf_pkgmgr *pm);
static struct { bbf_mutex *mu; bbf_cond *cv; int held, release; } g_hold;
static void hold_owner(void *arg) {
    bbf_error e; int st;
    memset(&e, 0, sizeof e);
    st = pkg_owner_enter_wait((bbf_pkgmgr *)arg, &e);
    bbf_mutex_lock(g_hold.mu);
    g_hold.held = st == BBF_OK ? 1 : -1;
    bbf_cond_broadcast(g_hold.cv);
    while (!g_hold.release) bbf_cond_wait(g_hold.cv, g_hold.mu, 1000);
    bbf_mutex_unlock(g_hold.mu);
    if (st == BBF_OK) pkg_owner_leave((bbf_pkgmgr *)arg);
}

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
        /* the inspector's visible band ends above the full-width timeline (~200 px at the bottom of SUB-02) */
        if (r.y >= 80 && r.y + r.h <= vs.y - 230) return 1;
        cui_input_mouse_move(ui, r.x + r.w / 2 > 0 ? r.x + r.w / 2 : vs.x - 180, vs.y * 0.45f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y + r.h > vs.y - 230 ? -2.0f : 2.0f); tk_frames(g_sh, 4);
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
/* ---- real storage failure boundaries (I02 QF-3): a second SQLite connection to the workspace database installs a
 * trigger that makes the store's own INSERT/UPDATE fail inside its transaction (no product test hook exists) */
static int sql_exec(bbf_store *s, const char *sql) {
    sqlite3 *db = NULL; char *err = NULL; int rc = sqlite3_open(bbf_store_db_path(s), &db);
    if (rc == SQLITE_OK) { sqlite3_busy_timeout(db, 10000); rc = sqlite3_exec(db, sql, NULL, NULL, &err); }
    if (rc != SQLITE_OK) logf_("INFO sql %d %s (%s)\n", rc, err ? err : (db ? sqlite3_errmsg(db) : "open"), sql);
    sqlite3_free(err); sqlite3_close(db);
    return rc;
}
static long long sql_count(bbf_store *s, const char *sql) {
    sqlite3 *db = NULL; sqlite3_stmt *st = NULL; long long n = -1;
    if (sqlite3_open(bbf_store_db_path(s), &db) == SQLITE_OK && sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st); sqlite3_close(db);
    return n;
}
/* everything an import can write: entities (content items, documents), their revisions, assets, outbox operations */
static void footprint(bbf_store *s, long long f[5]) {
    f[0] = sql_count(s, "SELECT count(*) FROM entity_head WHERE kind='content_item'");
    f[1] = sql_count(s, "SELECT count(*) FROM entity_head WHERE kind='document'");
    f[2] = sql_count(s, "SELECT count(*) FROM entity_revision");
    f[3] = sql_count(s, "SELECT count(*) FROM asset");
    f[4] = sql_count(s, "SELECT count(*) FROM pending_operation");
}
static int same_footprint(const long long a[5], const long long b[5]) { int i; for (i = 0; i < 5; i++) if (a[i] != b[i] || a[i] < 0) return 0; return 1; }
#define FAULT_DROP "DROP TRIGGER IF EXISTS ss_fault"
static int word_by_text(const bb_ss *d, const char *t) { int i; for (i = 0; i < d->nwords; i++) if (!strcmp(d->w[i].text, t)) return i; return -1; }
static int find_tpl(const bb_ss *d, const char *id) { int i; for (i = 0; i < d->ntpl; i++) if (!strcmp(d->tpl[i].id, id)) return i; return -1; }

/* a valid blueberry.transcript.v1 of n words (10 per segment, Persian), absolute times from t0; written to path */
static int write_long_transcript(const char *path, int n, long long t0, const char *content_id) {
    static const char *const W[] = { "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85", "\xd8\xaf\xd9\x86\xdb\x8c\xd8\xa7", "\xd8\xb2\xdb\x8c\xd8\xb1\xd9\x86\xd9\x88\xdb\x8c\xd8\xb3",
                                     "\xd8\xb4\xd9\x87\xd8\xb1", "\xd8\xb1\xd9\x88\xd8\xb2", "Blueberry" };
    cJSON *t = cJSON_CreateObject(), *src, *eng, *segs, *words; int i; char id[16], sid[16], *txt; FILE *f; int ok;
    cJSON_AddStringToObject(t, "schema", "blueberry.transcript.v1");
    cJSON_AddStringToObject(t, "transcript_id", "7d1c2b3a-4e5f-4a6b-8c7d-9e0f1a2b3c4d");
    if (content_id) cJSON_AddStringToObject(t, "content_id", content_id); else cJSON_AddNullToObject(t, "content_id");
    src = cJSON_AddObjectToObject(t, "source");
    cJSON_AddStringToObject(src, "asset_id", "3f2e1d0c-9b8a-4765-8432-10fedcba9876");
    cJSON_AddStringToObject(src, "asset_sha256", "8d969eef6ecad3c29a3a629280e686cf0c3f5d5a86aff3ca12020c923adc6c92");
    cJSON_AddNumberToObject(src, "audio_stream", 0);
    {   cJSON *r = cJSON_AddObjectToObject(src, "range_us"); cJSON_AddNumberToObject(r, "start_us", (double)t0); cJSON_AddNumberToObject(r, "end_us", (double)(t0 + (long long)n * 400000)); }
    cJSON_AddStringToObject(t, "language", "fa"); cJSON_AddStringToObject(t, "direction", "rtl");
    eng = cJSON_AddObjectToObject(t, "engine");
    cJSON_AddStringToObject(eng, "id", "asr"); cJSON_AddStringToObject(eng, "version", "1.1.0");
    cJSON_AddStringToObject(eng, "package_id", "module.asr"); cJSON_AddStringToObject(eng, "package_version", "1.1.0"); cJSON_AddStringToObject(eng, "word_timing", "native");
    cJSON_AddNumberToObject(t, "low_confidence_threshold", 0.5);
    cJSON_AddStringToObject(t, "created_at", "2026-12-10T20:00:00Z");
    segs = cJSON_AddArrayToObject(t, "segments"); words = cJSON_AddArrayToObject(t, "words");
    for (i = 0; i < n; i += 10) {
        cJSON *sg = cJSON_CreateObject(); int k, m = n - i < 10 ? n - i : 10; char text[2000] = "";
        snprintf(sid, sizeof sid, "s%06d", i / 10 + 1);
        for (k = 0; k < m; k++) {
            cJSON *w = cJSON_CreateObject(); long long a = t0 + (long long)(i + k) * 400000;
            snprintf(id, sizeof id, "w%06d", i + k + 1);
            cJSON_AddStringToObject(w, "id", id); cJSON_AddStringToObject(w, "text", W[(i + k) % 6]);
            cJSON_AddNumberToObject(w, "start_us", (double)a); cJSON_AddNumberToObject(w, "end_us", (double)(a + 350000));
            cJSON_AddNullToObject(w, "confidence"); cJSON_AddStringToObject(w, "segment_id", sid);
            cJSON_AddItemToArray(words, w);
            if (k) strcat(text, " ");
            strcat(text, W[(i + k) % 6]);
        }
        cJSON_AddStringToObject(sg, "id", sid);
        cJSON_AddNumberToObject(sg, "start_us", (double)(t0 + (long long)i * 400000)); cJSON_AddNumberToObject(sg, "end_us", (double)(t0 + (long long)(i + m - 1) * 400000 + 350000));
        cJSON_AddStringToObject(sg, "text", text); cJSON_AddNullToObject(sg, "confidence");
        cJSON_AddItemToArray(segs, sg);
    }
    txt = cJSON_PrintUnformatted(t); cJSON_Delete(t);
    f = fopen(path, "wb"); ok = f && fwrite(txt, 1, strlen(txt), f) == strlen(txt); if (f) fclose(f);
    cJSON_free(txt);
    return ok;
}

/* ---- I03 A (QD-1) real interaction helpers: a control by accessible name AND role, revealed by real wheel input */
static int find_role(const char *name, int role, cui_rect *r, cui_id *id) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++)
        if ((role < 0 || (int)t->nodes[i].role == role) && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) {
            if (r) *r = t->nodes[i].rect;
            if (id) *id = t->nodes[i].id;
            return i;
        }
    return -1;
}
static int reveal_role(const char *name, int role, cui_rect *out, cui_id *id) {
    cui_rect r = { 0, 0, 0, 0 }; int k; cui_ctx *ui = tk_ui(g_sh); cui_vec2 vs = cui_viewport_size(ui); float lim = vs.y - 240.0f;
    for (k = 0; k < 80; k++) {
        if (find_role(name, role, &r, id) < 0) return 0;
        if (r.y >= 150 && r.y + r.h <= lim) { if (out) *out = r; return 1; }
        cui_input_mouse_move(ui, r.x + r.w / 2, vs.y * 0.45f); tk_frames(g_sh, 1);
        cui_input_scroll(ui, 0, r.y + r.h > lim ? -1.0f : 1.0f); tk_frames(g_sh, 4);
    }
    if (out) *out = r;
    return 0;
}
static const char *tpl_label(const bb_ss *d, int k) { return bb_rtl(g_sh) && d->tpl[k].name_fa[0] ? d->tpl[k].name_fa : d->tpl[k].name_en; }
/* the exact identity of the displayed tile k is pinned: id, version and content SHA-256 of the verified catalog */
static int pinned_exactly(const bb_ss *d, int k) {
    return k >= 0 && d->pin_index == k && !strcmp(d->pin_id, d->tpl[k].id) && !strcmp(d->pin_version, d->tpl[k].version) && !strcmp(d->pin_sha, d->tpl[k].sha) && d->pin_state == BB_PIN_OK;
}
/* QD-1 negative control: the I02 inspector tile STRUCTURE (a hoverable card whose sample frame is a cui_canvas_ex, which
 * CUI always makes interactive) and the I03 structure (the frame is a plain box + image), each in its own headless CUI
 * context, clicked by real pointer input at the frame's centre. The test that guards the product must fail on the I02
 * shape and pass on the I03 shape, otherwise it could not have caught QD-1. */
typedef struct nc_tile { int i02; bool clicked; } nc_tile;
static void nc_paint(cui_ctx *ui, cui_rect r, void *u) { (void)u; cui_draw_rect(ui, r, CUI_CORNERS(8), CUI_RGB(0x1d2026)); }
static void nc_build(cui_ctx *ui, nc_tile *t) {
    cui_column(ui, .width = CUI_PX(200), .pad = 0) {
        cui_id_scope(ui, "bb.karaoke") {
            bool hit = cui_card_begin(ui, &(cui_card_opts){ .id = "tile", .width = CUI_FILL, .pad = 6, .gap = 6, .hoverable = true });
            if (t->i02) cui_canvas_ex(ui, "frame", CUI_FILL, CUI_PX(118), nc_paint, NULL, 0, &(cui_canvas_opts){ 0 });
            else cui_box(ui, .width = CUI_FILL, .height = CUI_PX(118), .radius = 8, .clip = true, .bg = CUI_RGB(0x1d2026)) {}
            cui_text(ui, "Karaoke", .size = 12.5f, .width = CUI_FILL);
            cui_card_end(ui);
            if (hit) t->clicked = true;
        }
    }
}
static int nc_click(int i02) {
    cui_sw_renderer *sw = cui_sw_create(); cui_ctx *ui; nc_tile t; int f;
    memset(&t, 0, sizeof t); t.i02 = i02;
    ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    cui_set_viewport(ui, 400, 400, 1); cui_set_reduced_motion(ui, true);
    for (f = 0; f < 3; f++) { cui_begin_frame(ui, 1.0f / 60); nc_build(ui, &t); cui_end_frame(ui); }
    cui_input_mouse_move(ui, 100, 66);   /* the centre of the 118 px sample frame (card pad 6) */
    for (f = 0; f < 2; f++) { cui_begin_frame(ui, 1.0f / 60); nc_build(ui, &t); cui_end_frame(ui); }
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); cui_begin_frame(ui, 1.0f / 60); nc_build(ui, &t); cui_end_frame(ui);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); cui_begin_frame(ui, 1.0f / 60); nc_build(ui, &t); cui_end_frame(ui);
    cui_begin_frame(ui, 1.0f / 60); nc_build(ui, &t); cui_end_frame(ui);
    cui_destroy(ui); cui_sw_destroy(sw);
    return t.clicked;
}
static long long jll_(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(v) ? (long long)v->valuedouble : -1; }
/* word ids, texts and absolute times of two transcripts are identical */

static int retag_file(const char *path, const char *tid) {
    char *txt = NULL; size_t n = 0; cJSON *t; char *o; FILE *f; int ok;
    if (bbf_read_file(path, &txt, &n) != BBF_OK) return 0;
    t = cJSON_Parse(txt); bbf_free(txt);
    if (!t) return 0;
    cJSON_ReplaceItemInObject(t, "transcript_id", cJSON_CreateString(tid));
    o = cJSON_PrintUnformatted(t); cJSON_Delete(t);
    f = fopen(path, "wb"); ok = f && o && fwrite(o, 1, strlen(o), f) == strlen(o); if (f) fclose(f);
    cJSON_free(o);
    return ok;
}
/* ---- I03 B fixtures written through the test's own storage handle (a producer's documents, legacy records) */
static int make_content(bbf_store *s, const bbf_scope *sc, const char *title, char out[37]) {
    bbf_error e; bbf_rev_ref ref; char op[37], data[300];
    memset(&e, 0, sizeof e); BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    return bbf_entity_create(s, sc, "content_item", NULL, data, out, &ref, op, &e) == BBF_OK;
}
static int store_doc(bbf_store *s, const bbf_scope *sc, const char *cid, const char *kind, const char *schema, const char *title, const char *body_json, char out[37]) {
    bbf_error e; bbf_rev_ref ref; char op[37], *dt; cJSON *dd = cJSON_CreateObject(); int st;
    cJSON_AddStringToObject(dd, "content_id", cid); cJSON_AddStringToObject(dd, "doc_kind", kind); cJSON_AddStringToObject(dd, "schema", schema);
    cJSON_AddStringToObject(dd, "title", title); cJSON_AddItemToObject(dd, "body", cJSON_Parse(body_json));
    dt = cJSON_PrintUnformatted(dd); cJSON_Delete(dd);
    memset(&e, 0, sizeof e); BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    st = bbf_entity_create(s, sc, "document", NULL, dt, out, &ref, op, &e);
    cJSON_free(dt);
    return st == BBF_OK;
}
static int store_transcript(bbf_store *s, const bbf_scope *sc, const char *cid, const char *title, const cJSON *t, char out[37]) {
    char *b = cJSON_PrintUnformatted(t); int ok = store_doc(s, sc, cid, "transcript", "blueberry.transcript.v1", title, b, out);
    cJSON_free(b);
    return ok;
}
/* k contiguous range parts of whole segments (TRANSCRIPT_REF.md section 2 shape): same header, part ranges */
static int store_range_parts(bbf_store *s, const bbf_scope *sc, const char *cid, const cJSON *t, int k, char out[][37]) {
    const cJSON *segs = cJSON_GetObjectItem(t, "segments"), *words = cJSON_GetObjectItem(t, "words"), *x;
    int nseg = cJSON_GetArraySize(segs), i, ok = 1;
    long long end = jll_(cJSON_GetObjectItem(cJSON_GetObjectItem(t, "source"), "range_us"), "end_us");
    for (i = 0; i < k && ok; i++) {
        int s0 = nseg * i / k, s1 = nseg * (i + 1) / k, j; cJSON *p = cJSON_Duplicate(t, 1), *ps = cJSON_CreateArray(), *pw = cJSON_CreateArray(), *r;
        long long a = jll_(cJSON_GetArrayItem(segs, s0), "start_us"), b = s1 < nseg ? jll_(cJSON_GetArrayItem(segs, s1), "start_us") : end;
        char title[64];
        if (i == 0) a = jll_(cJSON_GetObjectItem(cJSON_GetObjectItem(t, "source"), "range_us"), "start_us");
        for (j = s0; j < s1; j++) {
            const char *sid = jstr(cJSON_GetArrayItem(segs, j), "id");
            cJSON_AddItemToArray(ps, cJSON_Duplicate(cJSON_GetArrayItem(segs, j), 1));
            cJSON_ArrayForEach(x, words) if (!strcmp(jstr(x, "segment_id"), sid)) cJSON_AddItemToArray(pw, cJSON_Duplicate(x, 1));
        }
        cJSON_ReplaceItemInObject(p, "segments", ps); cJSON_ReplaceItemInObject(p, "words", pw);
        r = cJSON_CreateObject(); cJSON_AddNumberToObject(r, "start_us", (double)a); cJSON_AddNumberToObject(r, "end_us", (double)b);
        cJSON_ReplaceItemInObject(cJSON_GetObjectItem(p, "source"), "range_us", r);
        snprintf(title, sizeof title, "Long recording (part %d of %d)", i + 1, k);
        ok = store_transcript(s, sc, cid, title, p, out[i]);
        cJSON_Delete(p);
    }
    return ok;
}
/* I04: a one-document transcript of the WHOLE source (source.range_us null), the shape Media writes for a whole-source
 * transcription that fits one document; its commitment {whole_source, null, 1} is then the truth without a guess */
static void whole_source(cJSON *t) { cJSON_ReplaceItemInObject(cJSON_GetObjectItem(t, "source"), "range_us", cJSON_CreateNull()); }
static char g_hproj[37];   /* the Media handoff project (I04 prefix-open case reuses its body shape) */
static int count_transcripts(bbf_store *s, const char *tid) {
    char q[300]; snprintf(q, sizeof q, "SELECT count(*) FROM entity_head WHERE kind='document' AND json_extract(data,'$.doc_kind')='transcript' AND json_extract(data,'$.body.transcript_id')='%s'", tid);
    return (int)sql_count(s, q);
}

/* ---- I03 C (C-1) stage-refusal fixtures: a project on its own content item; the content's stage walked by the
 * storage-private policy API (as tests/storage do) or, for server-only stages, set by the test's own SQL connection */
static int c1_project(bbf_store *s, const bbf_scope *sc, const char *title, const char *tid, char cid[37], char pid[37]) {
    char tpath[1200], *txt = NULL, tdoc[37]; size_t tn = 0; cJSON *t; const bb_ss *d = bb_ss_get(); int ok;
    if (!make_content(s, sc, title, cid)) return 0;
    snprintf(tpath, sizeof tpath, "%s/c1_%s.json", EVID, tid);
    if (!write_long_transcript(tpath, 20, 0, cid) || bbf_read_file(tpath, &txt, &tn) != BBF_OK) return 0;
    t = cJSON_Parse(txt); bbf_free(txt);
    cJSON_ReplaceItemInObject(t, "transcript_id", cJSON_CreateString(tid));
    whole_source(t);
    ok = store_transcript(s, sc, cid, title, t, tdoc);
    cJSON_Delete(t);
    bb_ss_close(); settle(30);
    ok = ok && bb_ss_import_transcript(cid, tdoc) == BBF_OK && settle(120) && d->state == BB_SS_READY;
    if (ok) bbf_strlcpy(pid, d->doc_id, 37);
    return ok;
}
static int c1_walk_approved(bbf_store *s, const bbf_scope *sc, const char *cid) {
    static const char *const TO_REVIEW[] = { "scripting", "pre_production", "filming", "editing", "review", NULL };
    bbf_error e; bb_rev_ref r; char appr[37], op[37], *j; cJSON *o; int k, ok = 1;
    memset(&e, 0, sizeof e); memset(&r, 0, sizeof r);
    for (k = 0; TO_REVIEW[k] && ok; k++) {
        j = bbf_entity_get_json(s, sc, "content_item", cid, &e); o = j ? cJSON_Parse(j) : NULL;
        r.rev = o ? (long long)cJSON_GetObjectItem(o, "rev")->valuedouble : 0; bbf_strlcpy(r.sha256, jstr(o, "sha256"), sizeof r.sha256);
        cJSON_Delete(o); bbf_free(j);
        ok = bb_content_stage_set(s, sc, cid, r.rev, r.sha256, TO_REVIEW[k], &r, NULL, &e) == BBF_OK;
    }
    return ok && bb_content_approve(s, sc, cid, r.rev, r.sha256, "owner", &r, appr, op, &e) == BBF_OK;
}
static int same_words(const cJSON *a, const cJSON *b) {
    const cJSON *wa = cJSON_GetObjectItem(a, "words"), *wb = cJSON_GetObjectItem(b, "words"); int i, n = cJSON_GetArraySize(wa);
    if (n != cJSON_GetArraySize(wb) || n == 0) return 0;
    for (i = 0; i < n; i++) {
        const cJSON *x = cJSON_GetArrayItem(wa, i), *y = cJSON_GetArrayItem(wb, i);
        if (strcmp(jstr(x, "id"), jstr(y, "id")) || strcmp(jstr(x, "text"), jstr(y, "text")) || jll_(x, "start_us") != jll_(y, "start_us") || jll_(x, "end_us") != jll_(y, "end_us")) return 0;
    }
    return 1;
}
int main(int argc, char **argv) {
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_jobs *js; bbf_host *host; bbf_store *ws; bbf_scope scope;
    char root[1024], wsid[37], brand[37], logp[1200], proj1[37] = "", content1[37] = "", imp[1200], kitpk[1200];
    const bb_ss *d;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 4) { fprintf(stderr, "usage: ss_studio_ui ROOT KIT EVIDENCE\n"); return 2; }
    KIT = ss_arg(argc, argv, 2); EVID = ss_arg(argc, argv, 3);
    if (!KIT || !EVID || !ss_arg(argc, argv, 1)) { fprintf(stderr, "ss_studio_ui: cannot read the command line as UTF-8\n"); return 2; }
    bbf_platform_init(NULL);
    bbf_mkdirs(EVID);
    snprintf(logp, sizeof logp, "%s/ss_studio_ui.log", EVID);
    g_log = fopen(logp, "w");
#ifdef _WIN32
    _putenv_s("BB_ENG_SUBTITLE_KIT", KIT);
#else
    setenv("BB_ENG_SUBTITLE_KIT", KIT, 1);
#endif
    snprintf(kitpk, sizeof kitpk, "%s/packages", KIT);
    snprintf(root, sizeof root, "%s", ss_arg(argc, argv, 1));
    bbf_mkdirs(root);
    memset(&e, 0, sizeof e);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    g_pm = bbf_pkg_open(&pc, &e);
    STEP("U000.real_package_manager", g_pm != NULL && bbf_pkg_bind_storage(g_pm, &sc, &e) == BBF_OK, "%s", e.message);
    STEP("U000b.registry_bound_to_storage", bbf_pkgreg_bind_storage(pc.packages_root, &e) == BBF_OK, "%s", e.message);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(g_pm, &gate, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = js; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    STEP("U001.real_native_host_with_1_5_trust_gate", host != NULL && gate.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE, "%s gate size %u", e.message, (unsigned)gate.size);
    if (!g_pm || !host) return CHECK_DONE("ss_studio_ui");

    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = js; svc.context = &ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    g_st.reduce_motion = 1; g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    STEP("U002.shipped_shell_headless", g_sh != NULL, "%s", e.message);
    if (!g_sh) return CHECK_DONE("ss_studio_ui");
    STEP("U003.semantic_fp32_nothing_created_at_launch", !bb_semopt_created(), "PH06-SEM-ACT01: no controller, no metadata query at launch");
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);
    d = bb_ss_get();

    /* ---- states before the engine */
    bb_router_navigate_id(&g_st.router, "SUB-01", NULL, 0, &e);
    tk_frames(g_sh, 4);
    STEP("U010.routes_available_in_engineering_build", g_st.router.state[bb_router_find_id("SUB-01")] == BBF_ROUTE_AVAILABLE && g_st.router.state[bb_router_find_id("SUB-02")] == BBF_ROUTE_AVAILABLE &&
         g_st.router.state[bb_router_find_id("SUB-04")] == BBF_ROUTE_AVAILABLE, "");
    STEP("U011.no_services_state", d->state == BB_SS_NO_HOST && found("ss.nohost.title"), "state %d", d->state);
    snap("SS00_no-services_en-dark_1600x1000");
    ctx.pkgmgr = g_pm; ctx.generation++;
    tk_frames(g_sh, 4);
    STEP("U012.engine_not_installed_state", d->state == BB_SS_NOT_INSTALLED && found("ss.install_kit"), "state %d", d->state);
    snap("SS01_engine-not-installed_en-dark_1600x1000");
    STEP("U013.install_action_clicked", click("ss.install_kit"), "");
    settle(180);
    tk_frames(g_sh, 6); settle(60);
    {   char v[64] = ""; int a = bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0);
        STEP("U014.canonical_packages_installed_engine_resolved_through_host", a == 1 && !strcmp(v, "1.1.0") && d->install_status == BBF_OK && d->state == BB_SS_NO_WORKSPACE && bbf_host_is_loaded(host, "bb.subtitle"),
             "active %d %s install %d state %d err %s", a, v, d->install_status, d->state, d->err); }
    snap("SS02_no-workspace_en-dark_1600x1000");

    /* ---- workspace (real C storage) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Workspace", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    CHECK_EQ_INT(bbf_brand_create(ws, "Kooch Travel", "fa", brand, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, brand, &scope, &e), BBF_OK);
    ctx.workspace = ws; ctx.scope = scope; ctx.generation++;
    bbf_strlcpy(ctx.project_id, wsid, sizeof ctx.project_id);
    tk_frames(g_sh, 4); settle(60);
    STEP("U020.empty_project_list", d->state == BB_SS_LIST && d->nproj == 0 && found("ss.projects_none"), "state %d projects %d", d->state, d->nproj);
    STEP("U021.template_catalog_from_verified_lease", d->catalog_status == BBF_OK && d->ntpl == 13 && find_tpl(d, "bb.outline") >= 0 && strlen(d->tpl[0].sha) == 64,
         "catalog %d templates %d pack %s", d->catalog_status, d->ntpl, d->tpl_pack_version);
    snap("SS03_projects-empty_en-dark_1600x1000");

    /* ---- refusal: a file that is not a transcript (nothing is stored) */
    {   char bad[1200]; snprintf(bad, sizeof bad, "%s/samples/not_a_transcript.json", KIT);
        bb_ss_import_file(bad); settle(60);
        STEP("U022.import_refuses_non_transcript_nothing_stored", d->import_status == BBF_E_FORMAT && d->nproj == 0 && found("ss.import_failed"), "import %d projects %d", d->import_status, d->nproj); }
    /* ---- PRV-R04 (PRV-022): differentiated refusals, before any engine or storage work; nothing stored, no Media/ASR */
    {   char p[1300]; long long f0[5], f1[5]; int rc;
        footprint(ws, f0);
        snprintf(p, sizeof p, "%s/samples/does_not_exist_prv022.srt", KIT);
        rc = bb_ss_import_file(p); settle(30);
        STEP("U022f.prv022_missing_path_file_missing", rc == BBF_E_NOT_FOUND && d->import_status == BBF_E_NOT_FOUND && !strcmp(d->import_reason_key, "ss.reason.file_missing"),
             "rc %s status %s reason %s", bbf_status_name(rc), bbf_status_name(d->import_status), d->import_reason_key);
        tk_frames(g_sh, 3);
        STEP("U022g.prv022_reason_shown_not_pinned_package", found("ss.import_failed") && found("ss.reason.file_missing") && !found("ss.st.not_found"), "%s", bb_t(g_sh, "ss.reason.file_missing"));
        snprintf(p, sizeof p, "%s/samples/clip.MP4", KIT);
        rc = bb_ss_import_file(p); settle(30);
        STEP("U022h.prv022_media_file_routed_to_import_video", rc == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.file_is_media"), "rc %s reason %s", bbf_status_name(rc), d->import_reason_key);
        rc = bb_ss_import_file("   "); settle(30);
        STEP("U022i.prv022_empty_path", rc == BBF_E_ARG && !strcmp(d->import_reason_key, "ss.reason.path_empty"), "rc %s reason %s", bbf_status_name(rc), d->import_reason_key);
        footprint(ws, f1);
        STEP("U022j.prv022_refusals_write_nothing", same_footprint(f0, f1) && d->nproj == 0, "footprint %d projects %d", same_footprint(f0, f1), d->nproj);
        STEP("U022l.prv022_sample_shipped_with_kit", bb_ss_sample_available() == 1, "sample %d", bb_ss_sample_available());
    }
    /* ---- PRV-R04 (PRV-006): SUB-01 Import video states the real reason: no Media workflow in this build, or (combined
     * build, no Media packages installed in this fixture) Media not installed/verified; never a fixed label */
    tk_frames(g_sh, 3);
    {   const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, shown = 0;
#ifdef BB_ENG_MEDIA_WORKFLOW
        const char *want = bb_t(g_sh, "ss.media_not_ready");
#else
        const char *want = bb_t(g_sh, "ss.media_not_in_build");
#endif
        for (i = 0; t && i < t->count; i++)
            if (t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(g_sh, "ss.import_video")) && t->nodes[i].value && !strcmp(t->nodes[i].value, want)) shown = 1;
        STEP("U022m.prv006_import_video_state_is_the_real_reason", shown, "want %s", want); }
    /* ---- QF-1/QF-3: a storage failure at every write of an import (registration, source transcript, project) rolls the
     * whole import back; the Studio reads the rollback back and nothing is left (entities, revisions, assets, outbox) */
    {   static const struct { const char *id, *trig; } F[] = {
            { "U022a.import_fails_at_asset_registration_nothing_left", "CREATE TRIGGER ss_fault BEFORE INSERT ON asset BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END" },
            { "U022b.import_fails_at_source_transcript_nothing_left", "CREATE TRIGGER ss_fault BEFORE INSERT ON entity_head WHEN NEW.kind='document' AND json_extract(NEW.data,'$.doc_kind')='transcript' BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END" },
            { "U022c.import_fails_at_project_document_nothing_left", "CREATE TRIGGER ss_fault BEFORE INSERT ON entity_head WHEN NEW.kind='document' AND json_extract(NEW.data,'$.doc_kind')='subtitle_doc' BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END" },
            { "U022d.import_fails_at_project_revision_nothing_left", "CREATE TRIGGER ss_fault BEFORE INSERT ON entity_revision WHEN NEW.kind='document' AND json_extract(NEW.data,'$.doc_kind')='subtitle_doc' BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END" } };
        size_t k;
        for (k = 0; k < sizeof F / sizeof F[0]; k++) {
            long long f0[5], f1[5]; int trig;
            footprint(ws, f0);
            trig = sql_exec(ws, F[k].trig) == SQLITE_OK;
            bb_ss_import_sample(); settle(120);
            footprint(ws, f1);
            sql_exec(ws, FAULT_DROP);
            STEP(F[k].id, trig && d->import_status != BBF_OK && d->import_rollback == 1 && same_footprint(f0, f1) && d->nproj == 0 && d->state != BB_SS_READY && d->import_reason_key[0],
                 "trigger %d import %s rollback %d entities %lld/%lld docs %lld/%lld revs %lld/%lld assets %lld/%lld ops %lld/%lld reason %s",
                 trig, bbf_status_name(d->import_status), d->import_rollback, f0[0], f1[0], f0[1], f1[1], f0[2], f1[2], f0[3], f1[3], f0[4], f1[4], d->import_reason_key);
        }
        tk_frames(g_sh, 3);
        STEP("U022e.failed_import_reason_shown_localized", found("ss.import_failed") && found(d->import_reason_key), "%s", d->import_reason_key);
        snap("SS03b_import-rolled-back_en-dark_1600x1000"); }
    /* ---- PH06-SEM-ACT02 (B1): the Optional card's state row is its own accessibility node and never renames one of
     * the Import card's controls. Run 49035165554: the row was annotated with id 0 (cui last_id = the "Import sample transcript"
     * button, the last control with an id before the card), so that button became a TEXT node named after the model
     * (SS_DEBUG run 49037203020) and U023 found no "Import sample transcript". Both nodes are located, they must be
     * different nodes and the model row a single line; their rects are logged (SS_DEBUG dumps the whole tree). */
    {   const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, mi = -1, ii = tk_find(g_sh, bb_t(g_sh, "ss.import_sample"), NULL);
        for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(g_sh, "ss.model_title"))) { mi = i; break; }
        if (getenv("SS_DEBUG")) dump_tree("U022f");
        if (mi >= 0) logf_("INFO U022f model row node %d rect %.0f,%.0f %.0fx%.0f; import sample node %d\n", mi, t->nodes[mi].rect.x, t->nodes[mi].rect.y, t->nodes[mi].rect.w, t->nodes[mi].rect.h, ii);
        STEP("U022f.optional_state_row_own_node_import_controls_reachable", mi >= 0 && ii >= 0 && ii != mi && t->nodes[mi].rect.h < 60,
             "model row node %d h %.0f, import sample node %d", mi, mi >= 0 ? t->nodes[mi].rect.h : -1.0f, ii); }
    /* ---- SS-01 import a real transcript.v1 fixture (mixed Persian / Latin) through the page's own action */
    STEP("U023.import_sample_clicked", click("ss.import_sample"), "");
    settle(120);
    STEP("U024.project_created_and_composed", d->state == BB_SS_READY && d->import_status == BBF_OK && d->compose_status == BBF_OK && d->nwords > 10 && d->ncues > 1 && d->rtl,
         "state %d import %d compose %d words %d cues %d err %s", d->state, d->import_status, d->compose_status, d->nwords, d->ncues, d->err);
    STEP("U024b.freshly_imported_project_is_clean", !d->dirty && d->undo_depth == 0 && d->doc_rev == 1, "dirty %d depth %d rev %lld", d->dirty, d->undo_depth, d->doc_rev);
    bbf_strlcpy(proj1, d->doc_id, sizeof proj1); bbf_strlcpy(content1, d->content_id, sizeof content1);
    {   char *j = entity(ws, &scope, proj1), *tj = entity(ws, &scope, d->transcript_doc_id); cJSON *o = j ? cJSON_Parse(j) : NULL, *t = tj ? cJSON_Parse(tj) : NULL;
        const cJSON *dat = cJSON_GetObjectItem(o, "data"), *tdat = cJSON_GetObjectItem(t, "data");
        const cJSON *pb = cJSON_GetObjectItem(dat, "body"), *pr = cJSON_GetObjectItem(pb, "transcript_ref"), *p0 = cJSON_GetArrayItem(cJSON_GetObjectItem(pr, "parts"), 0);
        STEP("U025.project_references_its_immutable_transcript_document", o && !strcmp(jstr(dat, "doc_kind"), "subtitle_doc") && !strcmp(jstr(dat, "schema"), "blueberry.subtitle_project.v1") &&
             !cJSON_GetObjectItem(pb, "transcript") && cJSON_GetArraySize(cJSON_GetObjectItem(pr, "parts")) == 1 && !strcmp(jstr(p0, "document_id"), d->transcript_doc_id) &&
             (long long)cJSON_GetObjectItem(p0, "rev")->valuedouble == 1 && !strcmp(jstr(p0, "revision_sha256"), jstr(t, "sha256")) &&
             t && !strcmp(jstr(tdat, "doc_kind"), "transcript") && !strcmp(jstr(tdat, "schema"), "blueberry.transcript.v1") && !strcmp(jstr(dat, "content_id"), content1) &&
             cJSON_GetArraySize(cJSON_GetObjectItem(pb, "edits")) == 0 && cJSON_IsArray(cJSON_GetObjectItem(pb, "overrides")),
             "project %s %s, ref %s rev 1 digest %s, transcript %s", jstr(dat, "doc_kind"), jstr(dat, "schema"), jstr(p0, "document_id"), !strcmp(jstr(p0, "revision_sha256"), jstr(t, "sha256")) ? "= stored" : "DIFFERS", jstr(tdat, "doc_kind"));
        cJSON_Delete(o); cJSON_Delete(t); bbf_free(j); bbf_free(tj); }
    STEP("U026.template_pinned_exactly_installed", d->pin_state == BB_PIN_OK && !strcmp(d->pin_id, "bb.outline") && d->pin_index >= 0 && !strcmp(d->pin_sha, d->tpl[d->pin_index].sha),
         "pin %s@%s %.12s state %d", d->pin_id, d->pin_version, d->pin_sha, d->pin_state);
    STEP("U027.real_preview_through_host", d->preview_status == BBF_OK && strlen(d->pv_sha) == 64 && d->previews >= 1, "preview %d sha %.16s", d->preview_status, d->pv_sha);
    snap("SS04_studio-imported_en-dark_1600x1000");
    /* M1 / O3 follow-up: every installed template has a sample frame drawn by the engine's own render_preview, cached by
     * template identity in the workspace (a second catalog read reuses the files, nothing is rendered again) */
    {   int k, ok = 0, st0 = 0; unsigned p0;
        settle(180);
        int unsup = 0;
        for (k = 0; k < d->ntpl; k++) { if (bb_ss_tpl_preview_status(k) == BBF_OK && bb_ss_tpl_preview(k)) ok++; else if (bb_ss_tpl_preview_status(k) == BBF_E_UNSUPPORTED) unsup++; else if (!st0) st0 = bb_ss_tpl_preview_status(k); }
        /* a template whose required capability the installed renderer lacks is reported UNSUPPORTED (truthfully, no frame) */
        STEP("U029.template_sample_frames_rendered", ok + unsup == d->ntpl && d->ntpl == 13 && ok >= 11, "%d rendered, %d unsupported by the renderer, of %d (other %s: %s)", ok, unsup, d->ntpl, bbf_status_name(st0), d->err);
        p0 = d->previews; bb_ss_refresh_catalog(); settle(60);
        {   int ok2 = 0; for (k = 0; k < d->ntpl; k++) ok2 += bb_ss_tpl_preview_status(k) == BBF_OK && bb_ss_tpl_preview(k);
            STEP("U029b.template_sample_frames_cached_by_identity", ok2 == ok && !bb_ss_pending(), "%d of %d previews %u->%u", ok2, ok, p0, d->previews); } }
    STEP("U028.mixed_direction_rtl_transcript_in_ltr_ui", !bb_rtl(g_sh) && d->rtl && d->ncues > 0 && d->cue[0].rtl, "ui rtl %d transcript rtl %d", bb_rtl(g_sh), d->rtl);

    /* PH06-SEM-ACT02 (B1): every case below edits the project imported by U023/U024. Without it (run 49035165554) the
     * suite read d->w[2] of an empty document and ended in an ASan SEGV that hid the real failure; it now stops with
     * the failure already recorded (U024 FAIL) and this explicit FAIL, never a pass. */
    if (d->state != BB_SS_READY || d->nwords < 3 || !d->w || d->ncues < 1 || !d->cue) {
        STEP("U029z.imported_project_required_by_the_remaining_cases", 0, "state %d words %d cues %d: stopping, nothing below can run", d->state, d->nwords, d->ncues);
        return CHECK_DONE("ss_studio_ui");
    }
    /* ---- SS-01 text edit through the word inspector keeps the word id and re-runs Rules */
    {   int i = 2; char wid[16], newt[64]; unsigned c0 = d->composes; cJSON *dc;
        bbf_strlcpy(wid, d->w[i].id, sizeof wid);
        tk_click(g_sh, d->w[i].text); settle(30);
        snprintf(newt, sizeof newt, "\xd8\xaa\xd8\xb3\xd8\xaa%s", "");   /* "تست" */
        STEP("U030a.word_selected_by_pointer", d->sel == i, "sel %d", d->sel);
        type_into(bb_t(g_sh, "ss.word_text"), newt);
        settle(60);
        dc = doc();
        STEP("U030.text_edit_keeps_word_id_and_reanalyses", !strcmp(d->w[i].id, wid) && !strcmp(d->w[i].text, newt) && d->composes > c0 && d->compose_status == BBF_OK && d->dirty &&
             doc_word(dc, wid) && !strcmp(jstr(doc_word(dc, wid), "text"), newt), "id %s text %s composes %u->%u", d->w[i].id, d->w[i].text, c0, d->composes);
        cJSON_Delete(dc);
        snap("SS05_text-edited_en-dark_1600x1000");
        STEP("U031.undo_restores_previous_text", bb_ss_undo() == BBF_OK && settle(60) && strcmp(d->w[i].text, newt) && !strcmp(d->w[i].id, wid), "text %s", d->w[i].text);
        STEP("U032.redo_reapplies", bb_ss_redo() == BBF_OK && settle(60) && !strcmp(d->w[i].text, newt), "text %s", d->w[i].text);
        STEP("U033.invalid_text_refused", bb_ss_set_text(i, "   ") == BBF_E_ARG && !strcmp(d->w[i].text, newt), "");
        /* keyboard undo (Ctrl Z) through the shell */
        tk_key(g_sh, CUI_KEY_Z, CUI_MOD_PRIMARY); cui_input_key(tk_ui(g_sh), CUI_KEY_NONE, false, 0); settle(60);
        STEP("U034.ctrl_z_undo", strcmp(d->w[i].text, newt) != 0, "text %s", d->w[i].text);
        bb_ss_redo(); settle(60); }
    /* ---- QF-4: one Apply = one undo step; all or nothing; no-op Apply records nothing */
    {   int i = 3, u0; char t0[256], wid[16]; long long a0 = d->w[i].start_us, b0 = d->w[i].end_us; char *body0;
        bbf_strlcpy(t0, d->w[i].text, sizeof t0); bbf_strlcpy(wid, d->w[i].id, sizeof wid);
        body0 = bb_ss_body_json(); u0 = d->undo_depth;
        STEP("U035.apply_text_and_timing_is_one_undo_step", bb_ss_apply_word(i, "\xd9\x86\xd9\x88", a0, b0 - 10000) == BBF_OK && settle(60) && d->undo_depth == u0 + 1 &&
             !strcmp(d->w[i].text, "\xd9\x86\xd9\x88") && d->w[i].end_us == b0 - 10000, "depth %d->%d", u0, d->undo_depth);
        {   char *b1; bb_ss_undo(); settle(60); b1 = bb_ss_body_json();
            STEP("U036.one_undo_restores_text_and_timing_together", b1 && body0 && !strcmp(b1, body0) && !strcmp(d->w[i].text, t0) && d->w[i].end_us == b0 && d->undo_depth == u0, "text %s end %lld", d->w[i].text, d->w[i].end_us);
            free(b1); }
        bb_ss_redo(); settle(60); bb_ss_undo(); settle(60);
        {   char *b2; int st = bb_ss_apply_word(i, "\xd8\xaa\xd8\xb3\xd8\xaa", d->w[i + 1].start_us - 1000, d->w[i + 1].end_us); b2 = bb_ss_body_json();
            STEP("U037.apply_with_refused_timing_changes_nothing", st == BBF_E_ARG && b2 && !strcmp(b2, body0) && d->undo_depth == u0 && !strcmp(d->w[i].text, t0), "st %d depth %d", st, d->undo_depth);
            free(b2); }
        STEP("U038.noop_apply_records_no_undo_step", bb_ss_apply_word(i, t0, a0, b0) == BBF_OK && d->undo_depth == u0, "depth %d", d->undo_depth);
        /* the word editor through the pointer: text and start in the fields, ONE Apply click -> one step */
        bb_ss_select(i); settle(30);
        {   char v[64]; int u1 = d->undo_depth; snprintf(v, sizeof v, "%.3f", (a0 + 5000) / 1e6);
            type_into(bb_t(g_sh, "ss.start"), v);
            {   cui_rect r; if (find_edit(bb_t(g_sh, "ss.word_text"), 0, &r) >= 0) { tk_click_at(g_sh, r.x + r.w * 0.35f, r.y + r.h / 2); cui_input_key(tk_ui(g_sh), CUI_KEY_A, true, CUI_MOD_PRIMARY); tk_frames(g_sh, 1);
                    cui_input_key(tk_ui(g_sh), CUI_KEY_A, false, CUI_MOD_PRIMARY); cui_input_key(tk_ui(g_sh), CUI_KEY_NONE, false, 0); tk_frames(g_sh, 1); cui_input_text(tk_ui(g_sh), "\xd9\x85\xd8\xa7"); tk_frames(g_sh, 2); } }
            reveal(bb_t(g_sh, "ss.apply_word")); click("ss.apply_word"); settle(60);
            STEP("U039.pointer_apply_is_one_undo_step", d->undo_depth == u1 + 1 && !strcmp(d->w[i].text, "\xd9\x85\xd8\xa7") && d->w[i].start_us == a0 + 5000, "depth %d->%d text %s start %lld", u1, d->undo_depth, d->w[i].text, d->w[i].start_us);
            bb_ss_undo(); settle(60);
            STEP("U039b.pointer_apply_single_undo_restores_both", !strcmp(d->w[i].text, t0) && d->w[i].start_us == a0 && d->undo_depth == u1, "text %s start %lld", d->w[i].text, d->w[i].start_us); }
        free(body0); }

    /* ---- SS-02 word timing: number fields, monotonic bounds, seek/preview at the edited time */
    {   int i = 4; long long a0 = d->w[i].start_us, b0 = d->w[i].end_us, gap_prev = d->w[i].start_us - d->w[i - 1].end_us; char v[64]; char wid[16]; cJSON *dc; const cJSON *dw;
        bbf_strlcpy(wid, d->w[i].id, sizeof wid);
        bb_ss_select(i); settle(30);
        snprintf(v, sizeof v, "%.3f", (a0 - (gap_prev > 20000 ? 20000 : gap_prev / 2)) / 1e6);
        type_into(bb_t(g_sh, "ss.start"), v);
        reveal(bb_t(g_sh, "ss.apply_word")); click("ss.apply_word"); settle(60);
        dc = doc(); dw = doc_word(dc, wid);
        STEP("U040.valid_timing_edit_applied_and_composed", d->timing_status == BBF_OK && d->w[i].start_us < a0 && dw && (long long)cJSON_GetObjectItem(dw, "start_us")->valuedouble == d->w[i].start_us,
             "start %lld -> %lld doc %lld status %d", a0, d->w[i].start_us, dw ? (long long)cJSON_GetObjectItem(dw, "start_us")->valuedouble : -1, d->timing_status);
        STEP("U041.seek_follows_edit_preview_at_edited_time", d->playhead_us == (d->w[i].start_us + d->w[i].end_us) / 2 && d->pv_at_us == d->playhead_us && d->preview_status == BBF_OK && d->pv_doc_seq == d->doc_seq,
             "playhead %lld preview at %lld seq %u/%u", d->playhead_us, d->pv_at_us, d->pv_doc_seq, d->doc_seq);
        cJSON_Delete(dc);
        {   long long sa = d->w[i].start_us;
            STEP("U042.overlap_with_previous_refused", bb_ss_set_timing(i, d->w[i - 1].start_us, d->w[i].end_us) == BBF_E_ARG && !strcmp(d->timing_msg_key, "ss.timing.overlaps_previous") && d->w[i].start_us == sa, "");
            STEP("U043.overlap_with_next_refused", bb_ss_set_timing(i, d->w[i].start_us, d->w[i + 1].end_us) == BBF_E_ARG && !strcmp(d->timing_msg_key, "ss.timing.overlaps_next"), "");
            STEP("U044.end_before_start_refused", bb_ss_set_timing(i, d->w[i].end_us, d->w[i].start_us) == BBF_E_ARG && !strcmp(d->timing_msg_key, "ss.timing.end_before_start"), "");
            tk_frames(g_sh, 3);
            STEP("U045.refusal_shown_with_reason", found("ss.timing.refused") && tk_find(g_sh, bb_t(g_sh, "ss.timing.end_before_start"), NULL) >= -1, "");
            snap("SS06_timing-refused_en-dark_1600x1000"); }
        (void)b0; }
    /* ---- seek: the timeline / next word controls move the playhead and the preview follows */
    {   int s0 = d->sel; unsigned p0 = d->previews;
        tk_click(g_sh, bb_t(g_sh, "ss.next_word")); settle(60);
        STEP("U046.navigation_next_word_seeks_and_previews", d->sel == s0 + 1 && d->previews > p0 && d->pv_at_us == d->playhead_us, "sel %d->%d previews %u->%u", s0, d->sel, p0, d->previews); }

    /* ---- SS-03 overrides: shown, win over Rules, survive re-analysis */
    {   int i, k = -1, kh = -1; cJSON *b;
        for (i = 0; i < d->nwords; i++) { if (k < 0 && !d->w[i].highlight && i > 5) k = i; if (kh < 0 && d->w[i].highlight) kh = i; }
        logf_("INFO rules-emphasised word %d, plain word %d\n", kh, k);
        bb_ss_select(k); settle(30);
        reveal(bb_t(g_sh, "ss.ov_emphasise")); click("ss.ov_emphasise"); settle(60);
        STEP("U050.manual_emphasis_wins_over_rules", d->w[k].ov_highlight && d->w[k].ov_highlight_v && d->w[k].highlight && !d->w[k].rules_highlight && found("ss.manual_override"),
             "word %s ov %d hl %d rules %d", d->w[k].id, d->w[k].ov_highlight, d->w[k].highlight, d->w[k].rules_highlight);
        if (kh >= 0) { bb_ss_set_override_highlight(kh, 0); settle(60);
            STEP("U051.manual_no_emphasis_wins_over_rules", !d->w[kh].highlight && d->w[kh].rules_highlight && d->w[kh].ov_highlight, "word %s hl %d rules %d", d->w[kh].id, d->w[kh].highlight, d->w[kh].rules_highlight); }
        snap("SS07_overrides_en-dark_1600x1000");
        bb_ss_set_provider_rules(0); settle(60);
        STEP("U052.provider_off_keeps_manual_decisions", d->w[k].highlight && d->noverrides >= 2, "hl %d", d->w[k].highlight);
        bb_ss_set_provider_rules(1); settle(60);
        click("ss.reanalyse"); settle(60);
        STEP("U053.overrides_survive_reanalysis", d->w[k].highlight && d->w[k].ov_highlight && d->engine_applied >= 2 && d->engine_orphans == 0, "applied %d orphans %d", d->engine_applied, d->engine_orphans);
        b = body();
        STEP("U054.overrides_are_semantic_options_in_the_document", b && cJSON_GetArraySize(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "semantic"), "overrides")) == d->noverrides &&
             !strcmp(jstr(cJSON_GetObjectItem(b, "semantic"), "provider"), "rules"), "overrides %d", d->noverrides);
        cJSON_Delete(b);
        /* orphan: delete the overridden word */
        {   char wid[16]; int n0 = d->nwords; bbf_strlcpy(wid, d->w[k].id, sizeof wid);
            bb_ss_delete_word(k); settle(60);
            STEP("U055.deleted_word_orphans_reported_non_blocking", d->nwords == n0 - 1 && d->norphans == 1 && !strcmp(d->orphan[0].word_id, wid) && d->compose_status == BBF_OK && d->engine_orphans >= 1 && found("ss.orphans_title"),
                 "words %d orphans %d engine orphans %d compose %d", d->nwords, d->norphans, d->engine_orphans, d->compose_status);
            snap("SS08_orphan-reported_en-dark_1600x1000");
            STEP("U056.undo_restores_word_and_override", bb_ss_undo() == BBF_OK && settle(60) && d->nwords == n0 && d->norphans == 0 && word_by_text(d, d->w[k].text) >= 0 && d->w[k].ov_highlight, "orphans %d", d->norphans);
            bb_ss_redo(); settle(60);
            {   int d0 = d->undo_depth, rv = reveal(bb_t(g_sh, "ss.drop_orphans")), ck; cui_rect rr; tk_find(g_sh, bb_t(g_sh, "ss.drop_orphans"), &rr); ck = click("ss.drop_orphans"); settle(60);
                logf_("INFO drop orphans reveal %d click %d depth %d->%d rect %.0f,%.0f %.0fx%.0f\n", rv, ck, d0, d->undo_depth, rr.x, rr.y, rr.w, rr.h);
            }
            STEP("U057.orphans_removed_on_request", d->norphans == 0 && d->compose_status == BBF_OK, "orphans %d", d->norphans); } }

    /* ---- SS-04 Active Word (template states.active) and SS-05 Emphasis (Style.highlight): independent */
    {   char *d0, *d1, *d2; char pv0[65], pv1[65], pv2[65]; cJSON *b; int ok_doc;
        /* precondition: an emphasised word next to the active one is on screen (the manually emphasised word of the
         * override cases was deleted by U055), so an emphasis-style change is visible in the frame */
        if (d->sel > 0) { bb_ss_set_override_highlight(d->sel - 1, 1); settle(60); }
        d0 = bb_ss_document_json(); bbf_strlcpy(pv0, d->pv_sha, sizeof pv0);
        STEP("U060.active_param_bound_to_states_active", d->pin_index >= 0 && !strcmp(d->tpl[d->pin_index].active_param, "accent") && !d->tpl[d->pin_index].active_shared, "param %s", d->tpl[d->pin_index].active_param);
        STEP("U061.active_colour_set", bb_ss_set_active_color("#00e0a4ff") == BBF_OK && settle(60), "");
        d1 = bb_ss_document_json(); bbf_strlcpy(pv1, d->pv_sha, sizeof pv1);
        {   cJSON *x0 = cJSON_Parse(d0), *x1 = cJSON_Parse(d1);
            cJSON_DeleteItemFromObject(x0, "style_ref"); cJSON_DeleteItemFromObject(x1, "style_ref");
            ok_doc = cJSON_Compare(cJSON_GetObjectItem(x0, "cues"), cJSON_GetObjectItem(x1, "cues"), 1) && cJSON_Compare(cJSON_GetObjectItem(x0, "style"), cJSON_GetObjectItem(x1, "style"), 1);
            cJSON_Delete(x0); cJSON_Delete(x1); }
        b = body();
        STEP("U062.active_word_change_never_changes_emphasis", ok_doc && !strcmp(jstr(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style_ref"), "params"), "accent"), "#00e0a4ff") &&
             !cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style"), "highlight") && strcmp(pv0, pv1) != 0,
             "cues+style identical %d preview %.8s -> %.8s playhead %lld sel %d", ok_doc, pv0, pv1, d->playhead_us, d->sel);
        cJSON_Delete(b);
        snap("SS09_active-word_en-dark_1600x1000");
        STEP("U063.emphasis_off_is_null", bb_ss_set_emphasis(BB_EMPH_OFF, NULL) == BBF_OK && settle(60), "");
        d2 = bb_ss_document_json(); bbf_strlcpy(pv2, d->pv_sha, sizeof pv2);
        b = body();
        {   cJSON *x1 = cJSON_Parse(d1), *x2 = cJSON_Parse(d2); int same_ref = cJSON_Compare(cJSON_GetObjectItem(x1, "style_ref"), cJSON_GetObjectItem(x2, "style_ref"), 1),
                same_cues = cJSON_Compare(cJSON_GetObjectItem(x1, "cues"), cJSON_GetObjectItem(x2, "cues"), 1);
            /* bb.outline defines no states.highlight: "template" (absent) and "off" (null) draw the same frame, truthfully;
             * the visible emphasis change is asserted on off -> colour value (U065) */
            STEP("U064.emphasis_change_never_changes_active_word", same_ref && same_cues && cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style"), "highlight")),
                 "style_ref same %d cues same %d highlight null %d", same_ref, same_cues, cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "style"), "highlight")));
            cJSON_Delete(x1); cJSON_Delete(x2); }
        cJSON_Delete(b);
        STEP("U065.emphasis_colour_value", bb_ss_set_emphasis(BB_EMPH_COLOR, "#FFD54FFF") == BBF_OK && settle(60) && d->emph_mode == BB_EMPH_COLOR && !strcmp(d->emph_color, "#ffd54fff") &&
             strcmp(pv2, d->pv_sha) != 0, "preview %.8s -> %.8s", pv2, d->pv_sha);
        snap("SS10_emphasis-colour_en-dark_1600x1000");
        STEP("U066.emphasis_template_is_absent", bb_ss_set_emphasis(BB_EMPH_TEMPLATE, NULL) == BBF_OK && settle(60) && d->emph_mode == BB_EMPH_TEMPLATE, "");
        free(d0); free(d1); free(d2);
        {   int vb = find_tpl(d, "bb.viral-bold");
            bb_ss_set_template(vb); settle(60);
            STEP("U067.shared_accent_template_offers_no_independent_active_control", d->pin_index == vb && d->tpl[vb].active_shared && bb_ss_set_active_color("#ff4d6dff") == BBF_E_UNSUPPORTED && found("ss.active_word"),
                 "shared %d", d->tpl[vb].active_shared);
            snap("SS11_template-shared-accent_en-dark_1600x1000");
            bb_ss_set_template(find_tpl(d, "bb.outline")); settle(60);
            bb_ss_set_active_color("#00e0a4ff"); settle(60); } }

    /* ---- SS-06 template selection, exact pins; persistence */
    {   int k = find_tpl(d, "bb.karaoke");
        bb_ss_set_template(k); settle(60);
        STEP("U070.template_selected_by_exact_version_and_hash", d->pin_index == k && !strcmp(d->pin_version, d->tpl[k].version) && !strcmp(d->pin_sha, d->tpl[k].sha) && d->preview_status == BBF_OK,
             "%s@%s %.12s", d->pin_id, d->pin_version, d->pin_sha);
        bb_ss_set_template(find_tpl(d, "bb.outline")); settle(60); bb_ss_set_active_color("#00e0a4ff"); settle(60); }

    /* ---- I03 A (QD-1, QA02 Q050/Q051): template selection by REAL pointer and keyboard input on the shipped page, never
     * through bb_ss_set_template; the exact displayed identity (id + version + SHA-256) is what gets pinned */
    {   int k = -1, i, seen = 0, o = find_tpl(d, "bb.outline"), nc_old, nc_new; cui_rect tr = { 0, 0, 0, 0 }; cui_id tid = 0;
        go(1); settle(60); tk_frames(g_sh, 4);
        bb_ss_set_template(o); settle(60);
        for (i = 0; i < d->ntpl && seen < 3; i++) if (i != d->pin_index) { seen++; if (k < 0 && bb_ss_tpl_preview_status(i) != BBF_E_UNSUPPORTED) k = i; }
        nc_old = nc_click(1); nc_new = nc_click(0);
        STEP("U200.negative_control_i02_tile_shape_swallows_the_pointer", !nc_old && nc_new, "i02 frame-centre click reached the card %d, i03 %d", nc_old, nc_new);
        {   int rv = k >= 0 ? reveal_role(tpl_label(d, k), CUI_A11Y_BUTTON, &tr, &tid) : 0;
            if (rv) { tk_click_at(g_sh, tr.x + tr.w / 2, tr.y + tr.h / 2); settle(60); }
            STEP("U201.inspector_tile_pointer_click_pins_the_displayed_template", rv && pinned_exactly(d, k) && d->preview_status == BBF_OK, "tile %s revealed %d rect %.0f,%.0f %.0fx%.0f pin %s@%s",
                 k >= 0 ? d->tpl[k].id : "-", rv, tr.x, tr.y, tr.w, tr.h, d->pin_id, d->pin_version);
            if (!pinned_exactly(d, k)) { snap("U201_tile-click_en-dark_1600x1000"); dump_tree("U201"); } }
        /* the frame centre specifically (where the I02 canvas swallowed the click), on another displayed tile */
        {   int k2 = -1, j, sn = 0, rv = 0; cui_rect orr;
            for (j = 0; j < d->ntpl && sn < 3; j++) if (j != d->pin_index) { sn++; if (k2 < 0 && j != k && bb_ss_tpl_preview_status(j) != BBF_E_UNSUPPORTED) k2 = j; }
            rv = k2 >= 0 && reveal_role(tpl_label(d, k2), CUI_A11Y_BUTTON, &orr, NULL);
            if (rv) { tk_click_at(g_sh, orr.x + orr.w / 2, orr.y + 6 + 59); settle(60); }
            STEP("U202.inspector_tile_click_on_the_sample_frame_pins_it", rv && pinned_exactly(d, k2), "tile %s revealed %d pin %s", k2 >= 0 ? d->tpl[k2].id : "-", rv, d->pin_id); }
        /* keyboard: Tab to the tile (focus ring), Enter selects it */
        {   int n, hit = 0; cui_id fid = 0; cui_rect kr;
            if (k >= 0 && reveal(bb_t(g_sh, "ss.word_text")) && find_edit(bb_t(g_sh, "ss.word_text"), 0, &kr) >= 0) {
                tk_click_at(g_sh, kr.x + 10, kr.y + kr.h / 2);   /* focus starts in the word editor; Tab walks forward to the tiles */
                find_role(tpl_label(d, k), CUI_A11Y_BUTTON, NULL, &tid);
                for (n = 0; n < 250 && !hit; n++) { tk_key(g_sh, CUI_KEY_TAB, 0); fid = cui_focused_id(tk_ui(g_sh)); hit = fid && fid == tid; }
                if (hit) { tk_key(g_sh, CUI_KEY_ENTER, 0); settle(60); }
            }
            STEP("U203.inspector_tile_keyboard_tab_enter_pins_the_displayed_template", hit && pinned_exactly(d, k), "focused %d after %d tabs, pin %s", hit, n, d->pin_id); }
        /* SUB-03 (Templates): a pointer click on a non-pinned tile opens ITS detail pane; Use pins exactly that template */
        go(2); tk_frames(g_sh, 6);
        {   int rv = reveal_role(tpl_label(d, o), CUI_A11Y_BUTTON, &tr, NULL), use = 0;
            if (rv) { tk_click_at(g_sh, tr.x + tr.w / 2, tr.y + tr.h / 2); tk_frames(g_sh, 6); }
            STEP("U204.sub03_tile_click_opens_its_detail", rv && found("ss.use") && tk_find(g_sh, tpl_label(d, o), NULL) >= 0 && d->pin_index != o, "revealed %d use %d", rv, found("ss.use"));
            if (found("ss.use")) { reveal(bb_t(g_sh, "ss.use")); use = click("ss.use"); settle(60); }
            STEP("U205.sub03_use_pins_the_displayed_template_exactly", use && pinned_exactly(d, o) && d->preview_status == BBF_OK && found("ss.in_use"), "pin %s@%s %.12s", d->pin_id, d->pin_version, d->pin_sha);
            snap("SS12b_sub03-use_en-dark_1600x1000"); }
        go(1); tk_frames(g_sh, 4);
        bb_ss_set_active_color("#00e0a4ff"); settle(60); }

    /* ---- I03 C (C-2): the same real interactions in EN-Light and FA-Dark (QA02 covered FA-Light): template tile by
     * pointer, word edit by keyboard (type + Enter = one Apply) */
    {   static const struct { int light, fa; const char *id1, *id2; } V[2] = {
            { 1, 0, "U206.en_light_tile_pointer_and_word_keyboard_apply", "U206b.en_light_word_apply_one_undo_step" },
            { 0, 1, "U207.fa_dark_tile_pointer_and_word_keyboard_apply", "U207b.fa_dark_word_apply_one_undo_step" } };
        int v;
        for (v = 0; v < 2; v++) {
            int k = -1, i, seen = 0, rv, u0; cui_rect tr; char wid[16], t0[64];
            theme(V[v].light, V[v].fa); go(1); settle(60); tk_frames(g_sh, 4);
            for (i = 0; i < d->ntpl && seen < 3; i++) if (i != d->pin_index) { seen++; if (k < 0 && bb_ss_tpl_preview_status(i) != BBF_E_UNSUPPORTED) k = i; }
            rv = k >= 0 && reveal_role(tpl_label(d, k), CUI_A11Y_BUTTON, &tr, NULL);
            if (rv) { tk_click_at(g_sh, tr.x + tr.w / 2, tr.y + tr.h / 2); settle(60); }
            STEP(V[v].id1, rv && pinned_exactly(d, k), "tile %s pin %s", k >= 0 ? d->tpl[k].id : "-", d->pin_id);
            bb_ss_select(2); settle(30); tk_frames(g_sh, 3);
            bbf_strlcpy(wid, d->w[2].id, sizeof wid); bbf_strlcpy(t0, d->w[2].text, sizeof t0); u0 = d->undo_depth;
            {   const char *nt = V[v].fa ? "\xd8\xa2\xd8\xb2\xd9\x85\xd9\x88\xd9\x86" : "alpha";   /* "آزمون" / "alpha": never the word's current text */
                int fnd = reveal(bb_t(g_sh, "ss.word_text")) && type_into(bb_t(g_sh, "ss.word_text"), nt); settle(60);
                STEP(V[v].id2, fnd && strcmp(t0, nt) && !strcmp(d->w[2].id, wid) && !strcmp(d->w[2].text, nt) && d->undo_depth == u0 + 1, "field %d text %s -> %s depth %d->%d", fnd, t0, d->w[2].text, u0, d->undo_depth); }
            snap(V[v].fa ? "SS12c_interaction_fa-dark_1600x1000" : "SS12c_interaction_en-light_1600x1000");
            bb_ss_undo(); settle(60);
        }
        theme(0, 0); go(1); settle(60);
        bb_ss_set_template(find_tpl(d, "bb.outline")); settle(60); bb_ss_set_active_color("#00e0a4ff"); settle(60); }
    /* ---- QF-5: one style property changes only itself; no-op changes record nothing */
    {   cJSON *b0 = body(), *b1; cJSON *s0, *s1; int u0 = d->undo_depth, same_rest;
        bb_ss_set_font_size(d->font_size_px + 6); settle(60);
        b1 = body(); s0 = cJSON_Duplicate(cJSON_GetObjectItem(b0, "style"), 1); s1 = cJSON_Duplicate(cJSON_GetObjectItem(b1, "style"), 1);
        cJSON_DeleteItemFromObject(s0, "font_size_px"); cJSON_DeleteItemFromObject(s1, "font_size_px");
        same_rest = cJSON_Compare(s0, s1, 1) && cJSON_Compare(cJSON_GetObjectItem(b0, "style_ref"), cJSON_GetObjectItem(b1, "style_ref"), 1);
        STEP("U072.size_change_keeps_every_other_style_member", same_rest && d->undo_depth == u0 + 1, "rest same %d depth %d", same_rest, d->undo_depth);
        cJSON_Delete(s0); cJSON_Delete(s1); cJSON_Delete(b1);
        {   int u1 = d->undo_depth;
            STEP("U073.noop_style_and_template_changes_record_nothing", bb_ss_set_font_size(d->font_size_px) == BBF_OK && bb_ss_set_anchor(d->anchor) == BBF_OK && bb_ss_set_fill(d->fill) == BBF_OK &&
                 bb_ss_set_template(d->pin_index) == BBF_OK && bb_ss_set_active_color(d->active_color) == BBF_OK && (d->w[0].ov_highlight ? bb_ss_set_override_highlight(0, d->w[0].ov_highlight_v) : bb_ss_set_override_highlight(0, -1)) == BBF_OK && d->undo_depth == u1 && d->redo_depth == 0, "depth %d", d->undo_depth); }
        /* a custom outline survives unrelated changes and an off -> on toggle */
        {   cJSON *o0, *o1, *bx; int k = find_tpl(d, "bb.karaoke");
            bb_ss_set_template(k); settle(60);
            bb_ss_set_style(d->font_size_px, NULL, 1, NULL); settle(60);   /* an explicit outline object */
            bx = body(); o0 = cJSON_Duplicate(cJSON_GetObjectItem(cJSON_GetObjectItem(bx, "style"), "outline"), 1); cJSON_Delete(bx);
            bb_ss_set_fill("#ffe27aff"); settle(60); bb_ss_set_anchor("center"); settle(60);
            bb_ss_set_outline(0); settle(60);
            bx = body(); STEP("U074.outline_off_is_null", cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(bx, "style"), "outline")) && !strcmp(jstr(cJSON_GetObjectItem(bx, "style"), "fill"), "#ffe27aff"), ""); cJSON_Delete(bx);
            bb_ss_set_outline(1); settle(60);
            bx = body(); o1 = cJSON_GetObjectItem(cJSON_GetObjectItem(bx, "style"), "outline");
            STEP("U075.outline_on_restores_the_same_outline_and_keeps_fill_anchor", (o0 ? cJSON_Compare(o0, o1, 1) : !o1) && !strcmp(jstr(cJSON_GetObjectItem(bx, "style"), "fill"), "#ffe27aff") &&
                 !strcmp(jstr(cJSON_GetObjectItem(bx, "style"), "anchor"), "center"), "");
            cJSON_Delete(bx); cJSON_Delete(o0);
            {   cJSON *p, *bb2, *s0b, *s1b; int ko = find_tpl(d, "bb.outline");
                bb_ss_set_template(ko); settle(60);
                bb2 = body(); s0b = cJSON_Duplicate(cJSON_GetObjectItem(bb2, "style"), 1); cJSON_Delete(bb2);
                bb_ss_set_active_color("#ff4d6dff"); settle(60);
                bb2 = body(); p = cJSON_GetObjectItem(cJSON_GetObjectItem(bb2, "style_ref"), "params"); s1b = cJSON_GetObjectItem(bb2, "style");
                STEP("U076.active_colour_changes_only_its_parameter", cJSON_GetArraySize(p) == 1 && !strcmp(jstr(p, d->tpl[ko].active_param), "#ff4d6dff") && cJSON_Compare(s0b, s1b, 1), "params %d", cJSON_GetArraySize(p));
                cJSON_Delete(bb2); cJSON_Delete(s0b); }
            /* back to the state the persistence cases expect (one more Undo for each of the steps above) */
            while (d->undo_depth > u0) { bb_ss_undo(); settle(60); } }
        STEP("U077.undo_returns_to_the_style_before", d->undo_depth == u0 && (b1 = body()) != NULL && cJSON_Compare(cJSON_GetObjectItem(b0, "style"), cJSON_GetObjectItem(b1, "style"), 1) &&
             cJSON_Compare(cJSON_GetObjectItem(b0, "style_ref"), cJSON_GetObjectItem(b1, "style_ref"), 1), "depth %d", d->undo_depth);
        cJSON_Delete(b1); cJSON_Delete(b0);
        bb_ss_set_template(find_tpl(d, "bb.outline")); settle(60); bb_ss_set_active_color("#00e0a4ff"); settle(60); }
    /* ---- M5: a new project starts from the template's own look (no fixed outline drawn over the template) */
    {   cJSON *b = body(); const cJSON *st = cJSON_GetObjectItem(b, "style"); int k = find_tpl(d, "bb.outline");
        STEP("U078.style_follows_the_template_look", k >= 0 && !strcmp(jstr(st, "fill"), d->tpl[k].def_fill) && !cJSON_GetObjectItem(st, "outline") && !cJSON_GetObjectItem(st, "shadow") && !cJSON_GetObjectItem(st, "background"),
             "fill %s def %s", jstr(st, "fill"), k >= 0 ? d->tpl[k].def_fill : "");
        cJSON_Delete(b); }
    /* the template browse surface */
    go(2); tk_frames(g_sh, 4);
    STEP("U071.templates_tab_lists_installed_versions", found("ss.catalog") && found("ss.reload_catalog"), "");
    snap("SS12_templates_en-dark_1600x1000");
    go(1); tk_frames(g_sh, 4);

    /* ---- persistence: failure atomicity, save, verified pins, reopen, stale base */
    {   long long f0[5], f1[5]; int trig;
        footprint(ws, f0);
        trig = sql_exec(ws, "CREATE TRIGGER ss_fault BEFORE UPDATE ON entity_head WHEN NEW.kind='document' AND json_extract(NEW.data,'$.doc_kind')='subtitle_doc' BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END") == SQLITE_OK;
        click("ss.save"); settle(30);
        footprint(ws, f1);
        sql_exec(ws, FAULT_DROP);
        STEP("U080.save_storage_failure_nothing_written_pins_released", trig && d->save_status != BBF_OK && d->dirty && stored_rev(ws, &scope, proj1) == 1 && live_verified_pins(ws, &scope, content1) == 0 &&
             d->pins_released_verified == 1 && same_footprint(f0, f1) && d->save_reason_key[0],
             "save %s rev %lld pins %d released %d footprint %d reason %s", bbf_status_name(d->save_status), stored_rev(ws, &scope, proj1), live_verified_pins(ws, &scope, content1), d->pins_released_verified, same_footprint(f0, f1), d->save_reason_key);
        tk_frames(g_sh, 3);
        STEP("U080b.refused_save_reason_shown_localized", found(d->save_reason_key), "%s", d->save_reason_key); }
    click("ss.save"); settle(30);
    STEP("U081.saved_against_exact_base_with_verified_pins", d->save_status == BBF_OK && !d->dirty && d->doc_rev == 2 && stored_rev(ws, &scope, proj1) == 2 && live_verified_pins(ws, &scope, content1) == 2,
         "save %d rev %lld pins %d", d->save_status, d->doc_rev, live_verified_pins(ws, &scope, content1));
    {   char impact[256]; bbf_error e3; int st; memset(&e3, 0, sizeof e3);
        st = bbf_pkg_remove(g_pm, "bb.tpl.core", "1.0.0", 0, impact, sizeof impact, &e3);
        STEP("U082.pinned_template_pack_cannot_be_removed", st != BBF_OK, "remove -> %s (%s)", bbf_status_name(st), e3.message); }
    snap("SS13_saved_en-dark_1600x1000");
    {   char *b0 = bb_ss_body_json();
        click("ss.tab.projects"); tk_frames(g_sh, 3);
        bb_ss_close(); settle(30);
        STEP("U083.project_listed", d->state == BB_SS_LIST && d->nproj == 1 && d->proj[0].rev == 2, "projects %d", d->nproj);
        snap("SS14_projects-list_en-dark_1600x1000");
        tk_click(g_sh, d->proj[0].title); settle(120);
        {   char *b1 = bb_ss_body_json();
            STEP("U084.reopen_restores_exact_saved_body", d->state == BB_SS_READY && b0 && b1 && !strcmp(b0, b1) && d->noverrides >= 2 && !strcmp(d->active_color, "#00e0a4ff") && !d->dirty,
                 "equal %d overrides %d", b0 && b1 && !strcmp(b0, b1), d->noverrides);
            free(b1); }
        free(b0); }
    {   unsigned dummy; (void)dummy;
        CHECK_EQ_INT(other_writer_pin(ws, &scope, proj1, NULL, NULL), BBF_OK);   /* another writer stores the next revision */
        bb_ss_set_style(70, "#ffffffff", 1, "bottom_center"); settle(60);
        click("ss.save"); settle(30);
        STEP("U085.stale_base_refused_nothing_overwritten", d->save_status == BBF_E_CONFLICT && d->dirty && stored_rev(ws, &scope, proj1) == 3, "save %d stored %lld", d->save_status, stored_rev(ws, &scope, proj1));
        snap("SS15_conflict_en-dark_1600x1000");
        bb_ss_reopen(); settle(120);
        STEP("U086.reopen_takes_the_stored_head", d->doc_rev == 3 && !d->dirty, "rev %lld", d->doc_rev); }
    /* ---- Content Domain stage policy: approved content is demoted to review by a deliverable edit (reason shown); a
     * deleted content item refuses the save with its reason; nothing is written */
    {   static const char *const TO_REVIEW[] = { "scripting", "pre_production", "filming", "editing", "review", NULL };
        bbf_error e4; bb_rev_ref r; char appr[37], op[37]; int k, ok = 1; char *j; cJSON *o;
        memset(&e4, 0, sizeof e4);
        for (k = 0; TO_REVIEW[k] && ok; k++) {
            j = bbf_entity_get_json(ws, &scope, "content_item", content1, &e4); o = j ? cJSON_Parse(j) : NULL;
            r.rev = o ? (long long)cJSON_GetObjectItem(o, "rev")->valuedouble : 0; bbf_strlcpy(r.sha256, jstr(o, "sha256"), sizeof r.sha256);
            cJSON_Delete(o); bbf_free(j);
            ok = bb_content_stage_set(ws, &scope, content1, r.rev, r.sha256, TO_REVIEW[k], &r, NULL, &e4) == BBF_OK;
        }
        ok = ok && bb_content_approve(ws, &scope, content1, r.rev, r.sha256, "owner", &r, appr, op, &e4) == BBF_OK;
        bb_ss_set_font_size(d->font_size_px + 2); settle(60);
        SLEEP_MS(700); tk_frames(g_sh, 3);   /* the Studio re-reads the stage about twice a second */
        STEP("U087.approved_content_save_warns_demotion_before", ok && !strcmp(d->content_stage, "approved") && found("ss.stage.approved_warning"), "fixture %d stage %s (%s)", ok, d->content_stage, e4.message);
        click("ss.save"); settle(30);
        tk_frames(g_sh, 3);
        STEP("U088.save_demotes_approved_to_review_reason_shown", d->save_status == BBF_OK && d->save_demoted && !strcmp(d->content_stage, "review") && found("ss.stage.demoted"),
             "save %s demoted %d stage %s", bbf_status_name(d->save_status), d->save_demoted, d->content_stage);
        snap("SS15b_demoted_en-dark_1600x1000"); }

    /* ---- SS-08 export SRT / ASS / VTT through the host, and SRT import */
    {   char dir[1200]; int f; snprintf(dir, sizeof dir, "%s/exports \xd8\xae\xd8\xb1\xd9\x88\xd8\xac\xdb\x8c", root);   /* "exports خروجی" */
        bb_ss_set_export_dir(dir);
        go(3); tk_frames(g_sh, 4);
        STEP("U090.l1_notice_in_export_en", found("ss.l1.title") && tk_find(g_sh, bb_t(g_sh, "ss.l1.text"), NULL) >= -1, "");
        for (f = 0; f < 3; f++) { char nm[64]; static const char *const N[3] = { "SRT", "ASS", "VTT" }; snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ss.export_as"), N[f]); tk_click(g_sh, nm); settle(60); }
        STEP("U091.export_srt_ass_vtt", d->exp_status[0] == BBF_OK && d->exp_status[1] == BBF_OK && d->exp_status[2] == BBF_OK && d->exp_cues[0] == d->ncues && d->exp_cues[1] == d->ncues && d->exp_cues[2] == d->ncues &&
             file_has(d->exp_path[0], " --> ") && file_has(d->exp_path[1], "[Script Info]") && file_has(d->exp_path[2], "WEBVTT"),
             "srt %d ass %d vtt %d cues %d/%d/%d of %d", d->exp_status[0], d->exp_status[1], d->exp_status[2], d->exp_cues[0], d->exp_cues[1], d->exp_cues[2], d->ncues);
        snap("SS16_export_en-dark_1600x1000");
        theme(1, 1); snap("SS16_export_fa-light_1600x1000");
        STEP("U092.l1_notice_in_export_fa", found("ss.l1.title"), "%s", bb_t(g_sh, "ss.l1.title"));
        theme(0, 0);
        bbf_strlcpy(imp, d->exp_path[0], sizeof imp);
        {   int nc = d->ncues;
            bb_ss_import_file(imp); settle(120);
            STEP("U093.import_of_exported_srt_new_project", d->state == BB_SS_READY && d->import_status == BBF_OK && d->import_cues == nc && strcmp(d->doc_id, proj1) && d->ncues >= 1,
                 "import %d cues %d/%d project %s state %d ncues %d compose %d err %s", d->import_status, d->import_cues, nc, d->doc_id, d->state, d->ncues, d->compose_status, d->err); }
        /* PRV-R04 (PRV-022): pasted exactly as Explorer's "Copy as path" gives it (quotes, surrounding whitespace) */
        snprintf(imp, sizeof imp, "  \"%s/samples/markup_l1.srt\"\r\n", KIT);
        bb_ss_import_file(imp); settle(120);
        {   int i, tags = 0; for (i = 0; i < d->nwords; i++) if (strchr(d->w[i].text, '<')) tags++;
            STEP("U094.srt_import_drops_markup_l1_disclosed_in_editor", d->import_status == BBF_OK && d->nwords > 0 && tags == 0 && (go(1), tk_frames(g_sh, 4), found("ss.l1.title")),
                 "import %d words %d tags %d", d->import_status, d->nwords, tags); }
        snap("SS17_srt-imported_en-dark_1600x1000"); }

    /* ---- English transcript in the Persian UI (mixed direction the other way) */
    snprintf(imp, sizeof imp, "%s/samples/transcript_english_en.json", KIT);
    bb_ss_import_file(imp); settle(120);
    theme(0, 1); settle(60);
    STEP("U095.ltr_transcript_in_rtl_ui", d->import_status == BBF_OK && !d->rtl && bb_rtl(g_sh), "rtl transcript %d ui %d", d->rtl, bb_rtl(g_sh));
    snap("SS18_en-transcript_fa-dark_1600x1000");
    theme(0, 0);

    /* ---- the populated Persian project in every configuration (headless renderer) */
    /* 1600x1000 = the approved references; 1280x800 with the rail collapsed = the approved minimum-size renders;
     * 1280x720 = the engineering target (rail expanded: the spec's narrow behaviour) */
    {   static const struct { int light, fa, w, h, collapsed; } V[] = { { 0, 0, 1600, 1000, 0 }, { 1, 0, 1600, 1000, 0 }, { 0, 1, 1600, 1000, 0 }, { 1, 1, 1600, 1000, 0 },
                                                              { 0, 0, 1280, 720, 0 }, { 1, 0, 1280, 720, 0 }, { 0, 1, 1280, 720, 0 }, { 1, 1, 1280, 720, 0 },
                                                              { 0, 0, 1280, 800, 1 }, { 1, 0, 1280, 800, 1 }, { 0, 1, 1280, 800, 1 }, { 1, 1, 1280, 800, 1 } };
        char nm[160]; size_t k;
        bb_ss_open(proj1); settle(120);
        bb_ss_select(6); settle(60);
        for (k = 0; k < sizeof V / sizeof V[0]; k++) {
            g_st.sidebar_collapsed = V[k].collapsed;
            bb_shell_resize(g_sh, V[k].w, V[k].h, 1.0f);
            theme(V[k].light, V[k].fa);
            go(1); settle(60); tk_frames(g_sh, 4);
            snprintf(nm, sizeof nm, "SS20_studio_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_rail-collapsed" : "");
            snap(nm);
            STEP(k == 0 ? "U100.studio_variant_rendered" : "U10x.studio_variant_rendered", d->state == BB_SS_READY && d->preview_status == BBF_OK && found("ss.l1.title") && found("ss.active_word") >= 0, "%s", nm);
            STEP("U10y.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
            go(3); tk_frames(g_sh, 4);
            settle(60); tk_frames(g_sh, 4);   /* the spot check frames */
            snprintf(nm, sizeof nm, "SS21_export_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_rail-collapsed" : "");
            snap(nm);
            STEP("U10z.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
            go(2); tk_frames(g_sh, 4);
            snprintf(nm, sizeof nm, "SS26_templates_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_rail-collapsed" : "");
            snap(nm);
            STEP("U10z.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
            go(0); tk_frames(g_sh, 4);
            snprintf(nm, sizeof nm, "SS22_projects_%s-%s_%dx%d%s", V[k].fa ? "fa" : "en", V[k].light ? "light" : "dark", V[k].w, V[k].h, V[k].collapsed ? "_rail-collapsed" : "");
            snap(nm);
            STEP("U10z.no_text_escapes_the_window", text_escapes(nm) == 0, "%s", nm);
        }
        g_st.sidebar_collapsed = 0;
        /* renderer scale 1.25 / 1.5 (headless; NOT a physical-DPI result: the Win32 captures below run at the runner's DPI) */
        {   static const float SC[] = { 1.25f, 1.5f }; size_t q;
            for (q = 0; q < 2; q++) {
                int fa = (int)q;
                bb_shell_resize(g_sh, 1280, 720, SC[q]);
                theme(fa, fa);
                go(1); settle(60); tk_frames(g_sh, 4);
                snprintf(nm, sizeof nm, "SS23_studio_%s-%s_1280x720_renderer-scale%03d", fa ? "fa" : "en", fa ? "light" : "dark", (int)(SC[q] * 100 + 0.5f));
                snap(nm);
                STEP("U105.renderer_scale_no_text_escapes", text_escapes(nm) == 0 && d->preview_status == BBF_OK, "%s", nm);
            }
        }
        bb_shell_resize(g_sh, 1600, 1000, 1.0f); theme(0, 0); go(1); settle(60);
        /* keyboard focus: Tab moves focus into the inspector fields; the focused control is drawn with its ring */
        {   cui_rect r; find_edit(bb_t(g_sh, "ss.word_text"), 0, &r); tk_click_at(g_sh, r.x + 10, r.y + r.h / 2); tk_key(g_sh, CUI_KEY_TAB, 0); tk_frames(g_sh, 3);
            STEP("U106.keyboard_focus_moves", cui_focused_id(tk_ui(g_sh)) != 0, "focus %llx", (unsigned long long)cui_focused_id(tk_ui(g_sh)));
            snap("SS24_focus_en-dark_1600x1000"); } }

    /* ---- refusals on the host path: BUSY, UNAVAILABLE, NOT_FOUND, VERIFY (each distinct, never a substitute) */
    {   char m[512]; bbf_error e2; int st, k; char pv_ok[65];
        /* a fresh unsaved-pin project so the package manager may remove packages (pins of project 1 released first) */
        bbf_strlcpy(pv_ok, d->pv_sha, sizeof pv_ok);
        {   char *j = bbf_pin_list_json(ws, &scope, &e2); cJSON *a = j ? cJSON_Parse(j) : NULL, *x;
            cJSON_ArrayForEach(x, a) { const cJSON *rel = cJSON_GetObjectItem(x, "released_ms"); if (!rel || cJSON_IsNull(rel)) bbf_pin_release(ws, &scope, jstr(x, "id"), &e2); }
            cJSON_Delete(a); bbf_free(j); }
        /* BUSY: a removal while the Studio's preview holds the font lease is refused; the preview completes */
        bb_ss_preview_size(2160, 3840);
        {   int busy_seen = 0, tries;
            for (tries = 0; tries < 20 && !busy_seen; tries++) {
                bb_ss_preview(); tk_frames(g_sh, 1);
                for (k = 0; k < 200 && bb_ss_pending(); k++) {
                    memset(&e2, 0, sizeof e2);
                    st = bbf_pkg_remove(g_pm, "font.base", "1.0.0", 0, m, sizeof m, &e2);
                    if (st == BBF_E_BUSY) { busy_seen = 1; break; }
                    if (st == BBF_OK) { bbf_pkg_import(g_pm, kitpk, "font.base", "1.0.0", NULL, &e2); break; }
                    SLEEP_MS(2);
                }
                settle(60);
            }
            STEP("U110.removal_during_preview_BUSY_preview_completes", busy_seen && d->preview_status == BBF_OK, "busy %d preview %d", busy_seen, d->preview_status); }
        bb_ss_preview_size(540, 960);
        /* UNAVAILABLE: font package removed */
        memset(&e2, 0, sizeof e2);
        st = bbf_pkg_remove(g_pm, "font.base", "1.0.0", 0, m, sizeof m, &e2);
        bb_ss_preview(); settle(60);
        STEP("U111.font_removed_preview_UNAVAILABLE_shown", st == BBF_OK && d->preview_status == BBF_E_UNAVAILABLE && found("ss.pv.unavailable"), "remove %s preview %s", bbf_status_name(st), bbf_status_name(d->preview_status));
        snap("SS30_unavailable_en-dark_1600x1000");
        st = bbf_pkg_import(g_pm, kitpk, "font.base", "1.0.0", NULL, &e2);
        bb_ss_preview(); settle(60);
        STEP("U112.font_reimported_identical_frame", st == BBF_OK && d->preview_status == BBF_OK && !strcmp(d->pv_sha, pv_ok), "preview %.12s vs %.12s", d->pv_sha, pv_ok);
        /* NOT_FOUND: the template pack removed */
        st = bbf_pkg_remove(g_pm, "bb.tpl.core", "1.0.0", 0, m, sizeof m, &e2);
        bb_ss_refresh_catalog(); bb_ss_preview(); settle(60);
        {   cJSON *b = body();
            STEP("U113.template_pack_missing_NOT_FOUND_no_substitute", st == BBF_OK && d->preview_status == BBF_E_NOT_FOUND && d->pin_state == BB_PIN_NOT_FOUND && found("ss.tpl.not_installed") &&
                 !strcmp(jstr(cJSON_GetObjectItem(b, "style_ref"), "template_id"), "bb.outline"), "remove %s preview %s pin %d", bbf_status_name(st), bbf_status_name(d->preview_status), d->pin_state);
            cJSON_Delete(b); }
        go(1); tk_frames(g_sh, 4); snap("SS31_not-found_en-dark_1600x1000"); theme(1, 1); snap("SS31_not-found_fa-light_1600x1000"); theme(0, 0);
        STEP("U114.save_refused_while_pin_not_found", bb_ss_save() == BBF_E_NOT_FOUND, "");
        st = bbf_pkg_import(g_pm, kitpk, "bb.tpl.core", "1.0.0", NULL, &e2);
        bb_ss_refresh_catalog(); bb_ss_preview(); settle(60);
        STEP("U115.template_pack_reimported_identical_frame", st == BBF_OK && d->pin_state == BB_PIN_OK && d->preview_status == BBF_OK && !strcmp(d->pv_sha, pv_ok), "");
        /* VERIFY: a pin whose content hash is not the installed bytes (stored by another writer) */
        bb_ss_close(); settle(30);
        CHECK_EQ_INT(other_writer_pin(ws, &scope, proj1, NULL, "0000000000000000000000000000000000000000000000000000000000000000"), BBF_OK);
        bb_ss_open(proj1); settle(120);
        STEP("U116.pinned_hash_mismatch_VERIFY_no_substitute", d->pin_state == BB_PIN_VERIFY && d->preview_status == BBF_E_VERIFY && found("ss.tpl.verify"), "pin %d preview %s", d->pin_state, bbf_status_name(d->preview_status));
        snap("SS32_verify_en-dark_1600x1000"); theme(1, 1); snap("SS32_verify_fa-light_1600x1000"); theme(0, 0);
        {   long long r0 = stored_rev(ws, &scope, proj1);
            bb_ss_set_font_size(d->font_size_px + 2); settle(60);
            STEP("U116b.save_refused_when_template_identity_unverified_nothing_written", bb_ss_save() == BBF_E_VERIFY && stored_rev(ws, &scope, proj1) == r0 && !strcmp(d->save_reason_key, "ss.reason.template_changed"),
                 "rev %lld reason %s", stored_rev(ws, &scope, proj1), d->save_reason_key); }
        /* NOT_FOUND by version: a pinned version that is not installed */
        bb_ss_close(); settle(30);
        CHECK_EQ_INT(other_writer_pin(ws, &scope, proj1, "9.9.9", NULL), BBF_OK);
        bb_ss_open(proj1); settle(120);
        STEP("U117.pinned_version_missing_NOT_FOUND", d->pin_state == BB_PIN_NOT_FOUND && d->preview_status == BBF_E_NOT_FOUND, "pin %d preview %s", d->pin_state, bbf_status_name(d->preview_status));
        STEP("U118.not_found_and_verify_messages_distinct", strcmp(bb_t(g_sh, "ss.tpl.not_installed"), bb_t(g_sh, "ss.tpl.verify")) && strcmp(bb_t(g_sh, "ss.pv.busy"), bb_t(g_sh, "ss.pv.unavailable")), ""); }
    /* ---- PH06-SEM-ACT01: the optional Semantic FP32 module (not installed here): truthful state, lazy controller,
     * no FP32 provider offered, no job, no download; a folder without the pinned packages is refused, nothing installed */
    {   int created_before = bb_semopt_created();
        /* ACT02: the Optional card is drawn on the Projects page (SUB-01, beside the Import card), not on the Studio
         * page; U119 looked for it on SUB-02 (run 49037819508). The Studio page's own model row is checked by U119d. */
        go(0); tk_frames(g_sh, 4);
        {   const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, shown = 0;   /* the model row: named, value = state */
            for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(g_sh, "ss.model_title")) && t->nodes[i].value && !strcmp(t->nodes[i].value, "NOT_INSTALLED")) shown = 1;
            STEP("U119.semantic_model_state_not_installed_fp32_not_offered", shown && !bb_semopt_fp32_selectable(), "token %s", bb_semopt_state_token()); }
        {   bbf_job_info in[40]; int n, i, sem_jobs = 0; memset(in, 0, sizeof in); in[0].abi = 1; in[0].size = sizeof in[0];
            n = bbf_jobs_list(js, in, 40);
            for (i = 0; i < n && i < 40; i++) if (!strcmp(in[i].owner, "bb.semantic")) sem_jobs++;
            STEP("U119b.semantic_controller_lazy_metadata_only_no_job", bb_semopt_created() && sem_jobs == 0 && !sem_rt_active(),
                 "created before the card %d, after %d, semantic jobs %d", created_before, bb_semopt_created(), sem_jobs); }
        STEP("U119c.fp32_request_refused_without_opt_in_never_rules", bb_semopt_request_fp32(g_sh) == BBF_E_STATE, "%s", bb_semopt_state_token());
        go(1); tk_frames(g_sh, 4);   /* existing Studio behaviour kept: the inspector's model row is shown, never enabled */
        {   const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i, shown = 0;
            for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(g_sh, "ss.model_title")) && t->nodes[i].value && !strcmp(t->nodes[i].value, "UNAVAILABLE")) shown = 1;
            STEP("U119d.studio_inspector_model_row_shown_unavailable_never_enabled", shown && !bb_semopt_fp32_selectable(), "token %s", bb_semopt_state_token()); } }
    {   char *b = bb_ss_body_json(); STEP("U120.requests_name_rules_only", b && !strstr(b, "\"model\""), ""); free(b); }
#if defined(BB_ENG_SUBTITLE_STUDIO)
    /* ---- PH06-SEM-ACT03 (Option A, the real path in the shipped Studio): an FP32 choice is the Studio's compose with
     * provider "model", handed to the activation controller: opt-in and installed checks, shared Resource Admission
     * (BB-CORE-RA02, reserve before any heavy step), lazy bb.subtitle, ONE admitted job, then the host's signed-feature
     * gate. With the accepted bb.subtitle 1.1.0 (no semantic_model) the gate refuses truthfully: no Rules result, the
     * previous document stays. Package presence is simulated with the kit's own installed packages as the pins (TEST-
     * trust seam); the real FP32 variant's path is proven by sem_act_probe optiona. */
    {   static const bbsem_install_pins KITPINS = { "font.base", "1.0.0", "", "bb.tpl.core", "1.0.0", "", "", "" };
        const bb_ss *d = bb_ss_get(); unsigned seq0 = d->doc_seq, c0 = d->composes; int rs0 = 0, rs1 = 0, sb1 = 0, rl1 = 0, li1 = 0, ok;
        bb_semopt__ra_stats(&rs0, NULL, NULL, NULL);
        bb_ss_set_provider("model"); settle(30);
        STEP("U121.fp32_compose_not_opted_in_refused_before_admission_no_rules_result", d->composes > c0 && d->compose_status == BBF_E_STATE && d->doc_seq == seq0 &&
             bb_semopt__ra_stats(&rs1, NULL, NULL, NULL) == BBF_OK && rs1 == rs0, "compose %s (%s), doc seq %u->%u, reserves %d->%d",
             bbf_status_name(d->compose_status), d->compose_msg, seq0, d->doc_seq, rs0, rs1);
        bb_semopt__test_pins(&KITPINS); bb_semopt__test_memory_settings(1);   /* this headless shell has no settings store */
        {   int orc = bb_semopt__test_opt_in(1); if (orc != BBF_OK) logf_("INFO U122 opt-in write: %s\n", bbf_status_name(orc)); }
        c0 = d->composes; seq0 = d->doc_seq;
        { int rq = bb_semopt_request_fp32(g_sh); ok = rq == BBF_OK; if (!ok) logf_("INFO U122 request: %s (opted %d)\n", bbf_status_name(rq), bb_semopt_fp32_selectable()); }
        settle(60); tk_frames(g_sh, 4);
        bb_semopt__ra_stats(&rs1, &sb1, &rl1, &li1);
        STEP("U122.fp32_request_admitted_job_then_signed_feature_gate_refuses_1_1_0_truthfully", ok && d->composes > c0 && d->compose_status != BBF_OK &&
             strstr(d->compose_msg, "semantic_model") && d->doc_seq == seq0 && rs1 == rs0 + 1 && sb1 >= 1 && !strcmp(bb_semopt_state_token(), "ERROR"),
             "queued %d, compose %s (%s), doc seq %u->%u, reserves %d->%d submits %d releases %d, state %s", ok, bbf_status_name(d->compose_status), d->compose_msg,
             seq0, d->doc_seq, rs0, rs1, sb1, rl1, bb_semopt_state_token());
        c0 = d->composes; seq0 = d->doc_seq;
        bb_ss_set_provider("rules"); settle(30);
        STEP("U123.back_to_rules_composes_normally_without_admission", d->composes > c0 && d->compose_status == BBF_OK && d->doc_seq > seq0 &&
             bb_semopt__ra_stats(&rs0, NULL, NULL, NULL) == BBF_OK && rs0 == rs1, "compose %s, doc seq %u->%u, reserves %d", bbf_status_name(d->compose_status), seq0, d->doc_seq, rs0);
        bb_semopt__test_opt_in(0); bb_semopt__test_pins(NULL); bb_semopt__test_memory_settings(0);
    }
#endif


    /* ---- I03 B: Media handoff (MA-06) on the transcript_ref representation (PR #115 candidate). The Media document is
     * REFERENCED (never copied, IB-1), the same handoff again reopens the same project (IB-2), a range part of a longer
     * transcript is never opened as a project (IB-3), every refusal writes nothing. */
    {   bbf_error e5; char hcid[37] = "", hdoc[37] = "", hproj[37] = "", *before0, *after0, *mdoc0 = NULL, tpath[1200], *txt = NULL; size_t tn = 0; long long f0[5], f1[5];
        cJSON *tr0 = NULL; int st;
        memset(&e5, 0, sizeof e5);
        bb_ss_close(); settle(30);
        before0 = entity(ws, &scope, proj1);
        hcid[0] = 0; CHECK(make_content(ws, &scope, "Media handoff", hcid));
        snprintf(tpath, sizeof tpath, "%s/handoff_transcript.json", EVID);
        CHECK(write_long_transcript(tpath, 60, 3600000000LL, hcid));   /* one hour into the recording: absolute times */
        CHECK(bbf_read_file(tpath, &txt, &tn) == BBF_OK);
        tr0 = cJSON_Parse(txt);
        bbf_free(txt);
        whole_source(tr0);   /* whole-source transcription, absolute times one hour in (I04: commitment {whole_source, null, 1}) */
        CHECK(store_transcript(ws, &scope, hcid, "Interview", tr0, hdoc));
        mdoc0 = entity(ws, &scope, hdoc);
        footprint(ws, f0);
        st = bb_ss_import_transcript(hcid, hdoc); settle(120);
        footprint(ws, f1);
        bbf_strlcpy(hproj, d->doc_id, sizeof hproj); bbf_strlcpy(g_hproj, d->doc_id, sizeof g_hproj);
        {   cJSON *b = body(); char *tj = entity(ws, &scope, hdoc), *pj = entity(ws, &scope, hproj); cJSON *to = tj ? cJSON_Parse(tj) : NULL, *po = pj ? cJSON_Parse(pj) : NULL;
            const cJSON *bt = cJSON_GetObjectItem(b, "transcript"), *pb = cJSON_GetObjectItem(cJSON_GetObjectItem(po, "data"), "body");
            const cJSON *p0 = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(pb, "transcript_ref"), "parts"), 0);
            STEP("U150.media_handoff_opens_on_the_same_content_item", st == BBF_OK && d->import_status == BBF_OK && d->state == BB_SS_READY && !strcmp(d->content_id, hcid) &&
                 !strcmp(jstr(b, "content_id"), hcid) && !strcmp(jstr(bt, "content_id"), hcid) && f1[0] == f0[0], "import %s content %s/%s items %lld->%lld",
                 bbf_status_name(d->import_status), d->content_id, hcid, f0[0], f1[0]);
            STEP("U151.handoff_keeps_word_ids_text_absolute_times", same_words(tr0, bt) && d->w[0].start_us == 3600000000LL, "first %lld", d->nwords ? d->w[0].start_us : -1);
            STEP("U152.handoff_keeps_source_and_engine_provenance", cJSON_Compare(cJSON_GetObjectItem(tr0, "source"), cJSON_GetObjectItem(bt, "source"), 1) &&
                 cJSON_Compare(cJSON_GetObjectItem(tr0, "engine"), cJSON_GetObjectItem(bt, "engine"), 1) && !strcmp(jstr(tr0, "transcript_id"), jstr(bt, "transcript_id")) &&
                 !strcmp(jstr(cJSON_GetObjectItem(b, "media"), "asset_id"), jstr(cJSON_GetObjectItem(tr0, "source"), "asset_id")), "");
            STEP("U153.handoff_registers_nothing_and_leaves_the_media_document_unchanged", f1[3] == f0[3] && to && (long long)cJSON_GetObjectItem(to, "rev")->valuedouble == 1 &&
                 cJSON_Compare(cJSON_GetObjectItem(cJSON_GetObjectItem(to, "data"), "body"), tr0, 1) && mdoc0 && tj && !strcmp(mdoc0, tj), "assets %lld->%lld", f0[3], f1[3]);
            STEP("U156.handoff_references_the_media_document_no_copy", f1[1] == f0[1] + 1 && !strcmp(d->transcript_doc_id, hdoc) && !strcmp(jstr(p0, "document_id"), hdoc) &&
                 !strcmp(jstr(p0, "revision_sha256"), jstr(to, "sha256")) && !cJSON_GetObjectItem(pb, "transcript") &&
                 count_transcripts(ws, jstr(tr0, "transcript_id")) == 1, "documents %lld->%lld, ref %s, transcript documents with the id %d",
                 f0[1], f1[1], jstr(p0, "document_id"), count_transcripts(ws, jstr(tr0, "transcript_id")));
            cJSON_Delete(b); cJSON_Delete(to); cJSON_Delete(po); bbf_free(tj); bbf_free(pj); }
        after0 = entity(ws, &scope, proj1);
        STEP("U154.existing_project_and_overrides_unchanged_by_handoff", before0 && after0 && !strcmp(before0, after0), "");
        bbf_free(before0); bbf_free(after0);
        /* overrides AND a word edit on the handed-off project survive save + reopen; they live in the project only */
        bb_ss_set_override_highlight(3, 1); settle(60);
        bb_ss_apply_word(5, "\xd9\x88\xdb\x8c\xd8\xb1\xd8\xa7\xdb\x8c\xd8\xb4", d->w[5].start_us, d->w[5].end_us); settle(60);   /* "ویرایش" */
        STEP("U155.handoff_project_saved_and_reopened_with_override", bb_ss_save() == BBF_OK && bb_ss_reopen() == BBF_OK && settle(120) && d->w[3].ov_highlight && d->w[3].start_us == 3600000000LL + 3 * 400000LL,
             "save %s", bbf_status_name(d->save_status));
        {   char *tj = entity(ws, &scope, hdoc), *pj = entity(ws, &scope, hproj); cJSON *po = pj ? cJSON_Parse(pj) : NULL;
            const cJSON *pb = cJSON_GetObjectItem(cJSON_GetObjectItem(po, "data"), "body"), *e0 = cJSON_GetArrayItem(cJSON_GetObjectItem(pb, "edits"), 0);
            STEP("U157.edits_and_overrides_persist_in_the_project_source_immutable", mdoc0 && tj && !strcmp(mdoc0, tj) && cJSON_GetArraySize(cJSON_GetObjectItem(pb, "edits")) == 1 &&
                 !strcmp(jstr(e0, "word_id"), "w000006") && !strcmp(jstr(e0, "text"), "\xd9\x88\xdb\x8c\xd8\xb1\xd8\xa7\xdb\x8c\xd8\xb4") && cJSON_GetArraySize(cJSON_GetObjectItem(pb, "overrides")) >= 1 &&
                 !strcmp(d->w[5].text, "\xd9\x88\xdb\x8c\xd8\xb1\xd8\xa7\xdb\x8c\xd8\xb4") && d->nedits == 1,
                 "media document unchanged %d, edits %d, overrides %d, reopened text %s", mdoc0 && tj && !strcmp(mdoc0, tj), cJSON_GetArraySize(cJSON_GetObjectItem(pb, "edits")),
                 cJSON_GetArraySize(cJSON_GetObjectItem(pb, "overrides")), d->w[5].text);
            cJSON_Delete(po); bbf_free(tj); bbf_free(pj); }
        /* IB-2: the same transcript handed off again reopens that project; nothing is written; overrides and edits kept */
        {   char *pj0 = entity(ws, &scope, hproj), *pj1; int ov;
            bb_ss_close(); settle(30);
            footprint(ws, f0);
            st = bb_ss_import_transcript(hcid, hdoc); settle(120);
            footprint(ws, f1);
            pj1 = entity(ws, &scope, hproj); ov = d->noverrides;
            STEP("U158.repeated_handoff_reopens_the_same_project_nothing_written", st == BBF_OK && d->import_reopened && d->state == BB_SS_READY && !strcmp(d->doc_id, hproj) &&
                 same_footprint(f0, f1) && pj0 && pj1 && !strcmp(pj0, pj1) && ov >= 1 && d->w[3].ov_highlight && d->nedits == 1,
                 "import %s reopened %d project %s/%s footprint %d overrides %d", bbf_status_name(st), d->import_reopened, d->doc_id, hproj, same_footprint(f0, f1), ov);
            bbf_free(pj0); bbf_free(pj1); }
        /* IB-1/IB-3 refusals, each with nothing written: a tampered Media document (stored digest no longer matches) and
         * its exact restoration; then (I04: last, since it is permanent) a different transcript under the same
         * transcript_id on the same content item (ambiguous source; R14 for the existing project) */
        {   cJSON *alt = cJSON_Duplicate(tr0, 1); char adoc[37], q[700]; int rs;
            bb_ss_close(); settle(30);
            snprintf(q, sizeof q, "UPDATE entity_head SET data=json_set(data,'$.body.words[2].text','tampered') WHERE kind='document' AND id='%s'", hdoc);
            sql_exec(ws, q);
            footprint(ws, f0);
            rs = bb_ss_open(hproj); settle(60);
            footprint(ws, f1);
            STEP("U159b.tampered_media_document_refused_VERIFY_nothing_opened", rs == BBF_E_VERIFY && !strcmp(d->ref_reason, "revision_tampered") && d->state != BB_SS_READY &&
                 !strcmp(d->open_reason_key, "ss.reason.source_tampered") && same_footprint(f0, f1), "open %s reason %s", bbf_status_name(rs), d->ref_reason);
            go(0); tk_frames(g_sh, 4);
            STEP("U159c.refused_open_reason_shown_localized", found("ss.open_refused") && found(d->open_reason_key), "%s", d->open_reason_key);
            snap("SS40_source-tampered_en-dark_1600x1000");
            {   cJSON *m0 = cJSON_Parse(mdoc0); char *src = cJSON_PrintUnformatted(cJSON_GetObjectItem(m0, "data")); char *qq = (char *)malloc(strlen(src ? src : "") * 2 + 300); size_t qi = 0; const char *c;
                /* put the exact original bytes back (the test's own connection; the product never writes a transcript) */
                qi += (size_t)sprintf(qq, "UPDATE entity_head SET data='");
                for (c = src ? src : ""; *c; c++) { if (*c == '\'') qq[qi++] = '\''; qq[qi++] = *c; }
                sprintf(qq + qi, "' WHERE kind='document' AND id='%s'", hdoc);
                sql_exec(ws, qq); free(qq); cJSON_free(src); cJSON_Delete(m0); }
            rs = bb_ss_open(hproj); settle(60);
            STEP("U159d.restored_document_opens_again", rs == BBF_OK && d->state == BB_SS_READY, "open %s %s", bbf_status_name(rs), d->ref_reason);
            bb_ss_close(); settle(30);
            cJSON_ReplaceItemInObject(cJSON_GetArrayItem(cJSON_GetObjectItem(alt, "words"), 0), "text", cJSON_CreateString("alt"));
            CHECK(store_transcript(ws, &scope, hcid, "Interview (other take)", alt, adoc));
            bb_ss_close(); settle(30);
            footprint(ws, f0);
            st = bb_ss_import_transcript(hcid, hdoc); settle(60);
            footprint(ws, f1);
            STEP("U159.ambiguous_source_refused_nothing_written", st == BBF_E_CONFLICT && !strcmp(d->import_reason_key, "ss.reason.source_ambiguous") && d->state != BB_SS_READY && same_footprint(f0, f1),
                 "import %s %s footprint %d", bbf_status_name(st), d->import_reason_key, same_footprint(f0, f1));
            /* I04 (R14): a second stored document under the same (content_id, transcript_id) is a part the reference does
             * not name, so the existing project is refused (unreferenced_part) from now on: storage never deletes a
             * document (a revision is immutable evidence, an entity is only tombstoned and still counts), so the
             * foreign copy makes every reference to that transcript fail - nothing opened, nothing written */
            footprint(ws, f0);
            rs = bb_ss_open(hproj); settle(60);
            footprint(ws, f1);
            STEP("U159a.foreign_copy_under_the_transcript_id_refuses_the_project_R14", rs == BBF_E_VERIFY && !strcmp(d->ref_reason, "unreferenced_part") && !strcmp(d->ref_rule, "R14") &&
                 d->state != BB_SS_READY && !strcmp(d->open_reason_key, "ss.reason.source_incomplete") && same_footprint(f0, f1), "open %s %s %s", bbf_status_name(rs), d->ref_reason, d->ref_rule);
            bb_ss_close(); settle(30);
            cJSON_Delete(alt); }
        bbf_free(mdoc0);
        cJSON_Delete(tr0); }

    /* ---- I03 B storage fault injection on the handoff: the project write fails -> nothing is left, reason shown */
    {   char fcid[37] = "", fdoc[37] = "", tpath[1200], *txt = NULL; size_t tn = 0; cJSON *t; long long f0[5], f1[5]; int st, trig;
        CHECK(make_content(ws, &scope, "Handoff fault", fcid));
        snprintf(tpath, sizeof tpath, "%s/handoff_fault.json", EVID);
        CHECK(write_long_transcript(tpath, 30, 0, fcid));
        CHECK(bbf_read_file(tpath, &txt, &tn) == BBF_OK); t = cJSON_Parse(txt); bbf_free(txt);
        cJSON_ReplaceItemInObject(t, "transcript_id", cJSON_CreateString("9a1b2c3d-4e5f-4a6b-8c7d-0e1f2a3b4c5d"));
        whole_source(t);
        CHECK(store_transcript(ws, &scope, fcid, "Fault", t, fdoc));
        footprint(ws, f0);
        trig = sql_exec(ws, "CREATE TRIGGER ss_fault BEFORE INSERT ON entity_revision WHEN NEW.kind='document' AND json_extract(NEW.data,'$.doc_kind')='subtitle_doc' BEGIN SELECT RAISE(ABORT,'ss_fault: injected storage failure'); END") == SQLITE_OK;
        st = bb_ss_import_transcript(fcid, fdoc); settle(120);
        sql_exec(ws, FAULT_DROP);
        footprint(ws, f1);
        STEP("U166.handoff_project_write_failure_nothing_left", trig && st == BBF_OK && d->import_status != BBF_OK && d->import_rollback == 1 && same_footprint(f0, f1) && d->state != BB_SS_READY,
             "import %s rollback %d footprint %d", bbf_status_name(d->import_status), d->import_rollback, same_footprint(f0, f1));
        cJSON_Delete(t); }

    /* ---- I03 B long transcripts stay GATED (no editing before combined acceptance); completeness is still verified */
    {   char lpath[1200], lcid[37] = "", pdoc[6][37], *txt = NULL, *refj, reason[40] = "", tsha[65] = ""; size_t tn = 0; long long f0[5], f1[5]; cJSON *t; int n = 6000, st, words = 0, segs = 0;
        snprintf(lpath, sizeof lpath, "%s/long_transcript.json", EVID);
        CHECK(write_long_transcript(lpath, n, 0, NULL));
        CHECK(retag_file(lpath, "5b6c7d8e-9f01-4a2b-8c3d-4e5f6a7b8c9d"));   /* its own transcript identity */
        bb_ss_close(); settle(30);
        footprint(ws, f0);
        bb_ss_import_file(lpath); settle(600);
        footprint(ws, f1);
        STEP("U160.long_file_import_refused_gated_nothing_written", d->import_status == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.long_gated") && d->state != BB_SS_READY &&
             same_footprint(f0, f1) && d->import_rollback == 1, "import %s %s footprint %d rollback %d", bbf_status_name(d->import_status), d->import_reason_key, same_footprint(f0, f1), d->import_rollback);
        go(0); tk_frames(g_sh, 4);
        STEP("U161.long_gate_reason_shown_localized", found("ss.import_failed") && found("ss.reason.long_gated"), "");
        /* the same transcript stored by a producer as three contiguous range parts (Media shape, CD-1 candidate) */
        CHECK(make_content(ws, &scope, "Long recording", lcid));
        CHECK(bbf_read_file(lpath, &txt, &tn) == BBF_OK); t = cJSON_Parse(txt); bbf_free(txt);
        cJSON_ReplaceItemInObject(t, "content_id", cJSON_CreateString(lcid));
        CHECK(store_range_parts(ws, &scope, lcid, t, 6, pdoc));
        footprint(ws, f0);
        st = bb_ss_import_transcript(lcid, pdoc[0]); settle(120);
        footprint(ws, f1);
        STEP("U162.range_part_handoff_refused_gated_never_a_prefix_project", st == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.long_gated") && d->state != BB_SS_READY && same_footprint(f0, f1),
             "handoff of part 1 of 6: %s %s footprint %d", bbf_status_name(st), d->import_reason_key, same_footprint(f0, f1));
        {   const char *ids[6] = { pdoc[0], pdoc[1], pdoc[2], pdoc[3], pdoc[4], pdoc[5] }, *two[2] = { pdoc[0], pdoc[2] };
            refj = bb_ss_ref_from_documents(ids, 6);
            st = bb_ss_verify_ref(refj, lcid, &words, &segs, tsha, reason);
            {   char ws2[65] = ""; cJSON *whole = cJSON_Duplicate(t, 1); char *wt;
                cJSON_DeleteItemFromObject(cJSON_GetObjectItem(whole, "source"), "range_us");
                cJSON_AddItemToObject(cJSON_GetObjectItem(whole, "source"), "range_us", cJSON_CreateObject());
                cJSON_AddNumberToObject(cJSON_GetObjectItem(cJSON_GetObjectItem(whole, "source"), "range_us"), "start_us", 0);
                cJSON_AddNumberToObject(cJSON_GetObjectItem(cJSON_GetObjectItem(whole, "source"), "range_us"), "end_us", (double)((long long)n * 400000));
                wt = cJSON_PrintUnformatted(whole); bb_ss_jcs_member(wt, NULL, ws2, NULL); cJSON_free(wt); cJSON_Delete(whole);
                STEP("U163.long_transcript_parts_verified_complete", st == BBF_OK && words == n && segs == n / 10 && !strcmp(tsha, ws2), "verify %s words %d/%d segments %d digest %s",
                     bbf_status_name(st), words, n, segs, !strcmp(tsha, ws2) ? "= whole" : "DIFFERS"); }
            footprint(ws, f0);
            st = bb_ss_import_ref(refj); settle(60);
            footprint(ws, f1);
            STEP("U164.verified_long_reference_import_refused_gated_nothing_written", st == BBF_E_UNSUPPORTED && d->ref_words == n && d->ref_parts == 6 && same_footprint(f0, f1) && d->state != BB_SS_READY,
                 "import_ref %s words %d parts %d footprint %d", bbf_status_name(st), d->ref_words, d->ref_parts, same_footprint(f0, f1));
            free(refj);
            refj = bb_ss_ref_from_documents(two, 2);
            st = bb_ss_verify_ref(refj, lcid, &words, NULL, NULL, reason);
            STEP("U165.incomplete_reference_refused_range_gap", st == BBF_E_VERIFY && !strcmp(reason, "range_gap"), "verify %s %s", bbf_status_name(st), reason);
            free(refj);
            /* I04 R13 / R14 on REAL storage: a contiguous prefix is never a valid reference, whichever commitment it carries */
            {   char *ref6 = bb_ss_ref_from_documents(ids, 6), *pre, *ref4; cJSON *o = ref6 ? cJSON_Parse(ref6) : NULL; char pid[37] = "";
                cJSON_DeleteItemFromArray(cJSON_GetObjectItem(o, "parts"), 5); cJSON_DeleteItemFromArray(cJSON_GetObjectItem(o, "parts"), 4);
                pre = cJSON_PrintUnformatted(o);
                st = bb_ss_verify_ref(pre, lcid, &words, NULL, NULL, reason);
                STEP("U176.prefix_with_the_producer_commitment_refused_incomplete_set_R13a", st == BBF_E_VERIFY && !strcmp(reason, "incomplete_set") && !strcmp(d->ref_rule, "R13a"),
                     "verify %s %s %s", bbf_status_name(st), reason, d->ref_rule);
                footprint(ws, f0);
                st = bb_ss_import_ref(pre); settle(30);
                footprint(ws, f1);
                STEP("U176b.prefix_import_refused_nothing_written", st == BBF_E_VERIFY && !strcmp(d->import_reason_key, "ss.reason.source_incomplete") && same_footprint(f0, f1) && d->state != BB_SS_READY,
                     "import_ref %s %s footprint %d", bbf_status_name(st), d->import_reason_key, same_footprint(f0, f1));
                ref4 = bb_ss_ref_from_documents(ids, 4);   /* the same prefix re-committed as if it were complete */
                st = bb_ss_verify_ref(ref4, lcid, &words, NULL, NULL, reason);
                STEP("U177.recommitted_prefix_refused_unreferenced_part_R14", st == BBF_E_VERIFY && !strcmp(reason, "unreferenced_part") && !strcmp(d->ref_rule, "R14"),
                     "verify %s %s %s", bbf_status_name(st), reason, d->ref_rule);
                footprint(ws, f0);
                st = bb_ss_import_ref(ref4); settle(30);
                footprint(ws, f1);
                STEP("U177b.recommitted_prefix_import_refused_nothing_written", st == BBF_E_VERIFY && same_footprint(f0, f1) && d->state != BB_SS_READY, "import_ref %s footprint %d", bbf_status_name(st), same_footprint(f0, f1));
                /* a stored project whose reference is that prefix: refused on open with its reason shown, nothing written */
                {   char *hp = entity(ws, &scope, g_hproj); cJSON *ho = hp ? cJSON_Parse(hp) : NULL, *pb = cJSON_Duplicate(cJSON_GetObjectItem(cJSON_GetObjectItem(ho, "data"), "body"), 1); char *pbt; int rs;
                    cJSON_ReplaceItemInObject(pb, "content_id", cJSON_CreateString(lcid));
                    cJSON_ReplaceItemInObject(pb, "transcript_ref", cJSON_Parse(pre));
                    cJSON_ReplaceItemInObject(pb, "edits", cJSON_CreateArray());
                    pbt = cJSON_PrintUnformatted(pb);
                    CHECK(pbt && store_doc(ws, &scope, lcid, "subtitle_doc", "blueberry.subtitle_project.v1", "Prefix project", pbt, pid));
                    bb_ss_close(); settle(30);
                    footprint(ws, f0);
                    rs = bb_ss_open(pid); settle(60);
                    footprint(ws, f1);
                    go(0); tk_frames(g_sh, 4);
                    STEP("U178.stored_prefix_project_refused_on_open_reason_shown_nothing_written", rs == BBF_E_VERIFY && !strcmp(d->ref_reason, "incomplete_set") && d->state != BB_SS_READY &&
                         !strcmp(d->open_reason_key, "ss.reason.source_incomplete") && found("ss.reason.source_incomplete") && same_footprint(f0, f1),
                         "open %s %s %s footprint %d", bbf_status_name(rs), d->ref_reason, d->ref_rule, same_footprint(f0, f1));
                    cJSON_free(pbt); cJSON_Delete(pb); cJSON_Delete(ho); bbf_free(hp); }
                /* the complete reference again, after the producer's final part disappears (tombstoned): R3 missing_part */
                {   bbf_error e7; char *j7 = bbf_entity_get_json(ws, &scope, "document", pdoc[5], &e7); cJSON *o7 = j7 ? cJSON_Parse(j7) : NULL; char op[37];
                    memset(&e7, 0, sizeof e7);
                    CHECK(o7 && bbf_entity_delete(ws, &scope, "document", pdoc[5], (long long)cJSON_GetObjectItem(o7, "rev")->valuedouble, jstr(o7, "sha256"), op, &e7) == BBF_OK);
                    cJSON_Delete(o7); bbf_free(j7);
                    st = bb_ss_verify_ref(ref6, lcid, &words, NULL, NULL, reason);
                    STEP("U179.missing_final_part_refused_missing_part_R3", st == BBF_E_NOT_FOUND && !strcmp(reason, "missing_part") && !strcmp(d->ref_rule, "R3"), "verify %s %s %s", bbf_status_name(st), reason, d->ref_rule); }
                cJSON_free(pre); cJSON_Delete(o); free(ref6); free(ref4); }
        }
        cJSON_Delete(t); }

    /* ---- I04 whole-source vs requested-range identity, unknown confidence, truthful timing (section 4a, P1-P3) */
    {   char rcid[37] = "", rdoc[37] = "", rproj[37] = "", tpath[1200], *txt = NULL, *refj, *m0, *m1; size_t tn = 0; long long f0[5], f1[5]; cJSON *t, *w; int st, k;
        const char *ids1[1];
        CHECK(make_content(ws, &scope, "Requested range", rcid));
        snprintf(tpath, sizeof tpath, "%s/requested_range.json", EVID);
        CHECK(write_long_transcript(tpath, 30, 5000000, rcid));   /* the user asked for 5.0 s .. 17.0 s of the recording */
        CHECK(bbf_read_file(tpath, &txt, &tn) == BBF_OK); t = cJSON_Parse(txt); bbf_free(txt);
        cJSON_ReplaceItemInObject(t, "transcript_id", cJSON_CreateString("4c3b2a19-0f8e-4d7c-9b6a-5f4e3d2c1b0a"));
        cJSON_ReplaceItemInObject(cJSON_GetObjectItem(t, "engine"), "word_timing", cJSON_CreateString("none"));   /* the source has no word timing */
        k = 0; cJSON_ArrayForEach(w, cJSON_GetObjectItem(t, "words")) { if (k == 0) cJSON_ReplaceItemInObject(w, "confidence", cJSON_CreateNumber(0.9)); if (k == 1) cJSON_ReplaceItemInObject(w, "confidence", cJSON_CreateNumber(0.3)); k++; }
        CHECK(store_transcript(ws, &scope, rcid, "Requested range", t, rdoc));
        m0 = entity(ws, &scope, rdoc);
        bb_ss_close(); settle(30);
        footprint(ws, f0);
        st = bb_ss_import_transcript(rcid, rdoc); settle(60);
        footprint(ws, f1);
        STEP("U180.ranged_document_without_the_producer_reference_refused_never_guessed", st == BBF_E_UNSUPPORTED && !strcmp(d->import_reason_key, "ss.reason.ref_required") && same_footprint(f0, f1) && d->state != BB_SS_READY,
             "handoff %s %s footprint %d", bbf_status_name(st), d->import_reason_key, same_footprint(f0, f1));
        ids1[0] = rdoc;
        refj = bb_ss_ref_from_documents(ids1, 1);   /* the producer's reference: {requested_range, 5.0 s .. 17.0 s, 1} */
        footprint(ws, f0);
        st = bb_ss_import_ref(refj); settle(120);
        footprint(ws, f1);
        bbf_strlcpy(rproj, d->doc_id, sizeof rproj);
        {   char *pj = entity(ws, &scope, rproj); cJSON *po = pj ? cJSON_Parse(pj) : NULL, *ro = cJSON_Parse(refj);
            const cJSON *pr = cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(po, "data"), "body"), "transcript_ref");
            STEP("U181.requested_range_opens_from_the_producer_reference", st == BBF_OK && d->import_status == BBF_OK && d->state == BB_SS_READY && !strcmp(d->src_scope, "requested_range") &&
                 d->src_extent_start_us == 5000000 && d->src_extent_end_us == 17000000 && d->src_part_count == 1 && f1[1] == f0[1] + 1,
                 "import %s scope %s extent %lld..%lld documents %lld->%lld", bbf_status_name(d->import_status), d->src_scope, d->src_extent_start_us, d->src_extent_end_us, f0[1], f1[1]);
            STEP("U182.project_keeps_the_producer_commitment_verbatim", pr && cJSON_Compare(cJSON_GetObjectItem(pr, "commitment"), cJSON_GetObjectItem(ro, "commitment"), 1) &&
                 cJSON_Compare(cJSON_GetObjectItem(pr, "parts"), cJSON_GetObjectItem(ro, "parts"), 1), "");
            cJSON_Delete(po); cJSON_Delete(ro); bbf_free(pj); }
        go(1); tk_frames(g_sh, 4);
        STEP("U183.unknown_confidence_is_never_low", d->conf_unknown == 28 && d->conf_low == 1 && d->low_threshold == 0.5 && d->w[0].has_conf && !d->w[0].low && d->w[1].low && !d->w[2].has_conf && !d->w[2].low,
             "unknown %d low %d threshold %.2f", d->conf_unknown, d->conf_low, d->low_threshold);
        bb_ss_select(2); tk_frames(g_sh, 4);
        STEP("U183b.unknown_confidence_shown_as_unknown", found("ss.conf_unknown") && !d->w[2].low, "");
        STEP("U184.timing_quality_shown_as_the_source_states_it", !strcmp(d->word_timing, "none") && found("ss.timing_estimated") && !d->timing_edited, "word_timing %s", d->word_timing);
        {   long long a = d->w[4].start_us + 12345, b = d->w[4].end_us + 12345; char *pj; cJSON *po; const cJSON *e0;
            bb_ss_set_override_highlight(3, 1); settle(60);
            bb_ss_apply_word(4, d->w[4].text, a, b); settle(60);
            bb_ss_select(4); tk_frames(g_sh, 4);
            STEP("U185.user_timing_edit_marked_as_edited", d->w[4].timing_edited && d->timing_edited == 1 && found("ss.timing_edited"), "edited %d", d->timing_edited);
            {   /* SS-INT-1: a save while another thread owns the package manager is BUSY (the template is not verified now),
                 * never "template missing"; nothing is written, the pin state and the edit are kept. Before the fix this
                 * case reported BBF_E_NOT_FOUND ss.reason.template_missing and set the pin state to NOT_FOUND. */
                bbf_thread *th; int sv, pin0 = d->pin_state, held;
                settle(60);   /* the preview the selection queued has finished: the owner below is the only one */
                g_hold.mu = bbf_mutex_new(); g_hold.cv = bbf_cond_new(); g_hold.held = 0; g_hold.release = 0;
                th = bbf_thread_start(hold_owner, g_pm);
                bbf_mutex_lock(g_hold.mu);
                while (th && !g_hold.held) bbf_cond_wait(g_hold.cv, g_hold.mu, 1000);
                held = g_hold.held;
                bbf_mutex_unlock(g_hold.mu);
                footprint(ws, f0);
                sv = bb_ss_save();
                footprint(ws, f1);
                STEP("U185c.save_while_packages_busy_refused_busy_not_template_missing_nothing_written",
                     held == 1 && sv == BBF_E_BUSY && !strcmp(d->save_reason_key, "ss.reason.packages_busy") && d->pin_state == pin0 &&
                     d->pin_state != BB_PIN_NOT_FOUND && d->dirty && d->w[4].timing_edited && same_footprint(f0, f1),
                     "held %d save %s reason %s pin %d->%d dirty %d footprint %d", held, bbf_status_name(sv), d->save_reason_key, pin0,
                     d->pin_state, d->dirty, same_footprint(f0, f1));
                bbf_mutex_lock(g_hold.mu); g_hold.release = 1; bbf_cond_broadcast(g_hold.cv); bbf_mutex_unlock(g_hold.mu);
                if (th) bbf_thread_join(th);
                bbf_cond_free(g_hold.cv); bbf_mutex_free(g_hold.mu); }
            {   int sv = bb_ss_save(); settle(30);
                if (sv != BBF_OK) logf_("INFO U186 save %s reason %s err %s stage %s pins %s\n", bbf_status_name(sv), d->save_reason_key, d->err, d->content_stage, bbf_status_name(d->pins_status));
                STEP("U185b.edited_project_saved", sv == BBF_OK, "save %s reason %s", bbf_status_name(sv), d->save_reason_key); }
            bb_ss_reopen(); settle(120);
            pj = entity(ws, &scope, rproj); po = pj ? cJSON_Parse(pj) : NULL;
            e0 = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(po, "data"), "body"), "edits"), 0);
            m1 = entity(ws, &scope, rdoc);
            STEP("U186.exact_timing_and_override_persist_source_unchanged", d->w[4].start_us == a && d->w[4].end_us == b && d->w[4].timing_edited && d->w[3].ov_highlight &&
                 jll_(e0, "start_us") == a && jll_(e0, "end_us") == b && !strcmp(jstr(e0, "word_id"), d->w[4].id) && m0 && m1 && !strcmp(m0, m1) && d->w[5].start_us == 5000000 + 5 * 400000LL,
                 "reopened %lld..%lld stored %lld..%lld source unchanged %d", d->w[4].start_us, d->w[4].end_us, jll_(e0, "start_us"), jll_(e0, "end_us"), m0 && m1 && !strcmp(m0, m1));
            cJSON_Delete(po); bbf_free(pj); bbf_free(m1); }
        {   char *p0 = entity(ws, &scope, rproj), *p1;
            bb_ss_close(); settle(30);
            footprint(ws, f0);
            st = bb_ss_import_ref(refj); settle(60);
            footprint(ws, f1); p1 = entity(ws, &scope, rproj);
            STEP("U187.repeated_requested_range_import_reopens_nothing_written", st == BBF_OK && d->import_reopened && !strcmp(d->doc_id, rproj) && same_footprint(f0, f1) && p0 && p1 && !strcmp(p0, p1) && d->w[3].ov_highlight,
                 "import %s reopened %d footprint %d", bbf_status_name(st), d->import_reopened, same_footprint(f0, f1));
            bb_ss_close(); settle(30);
            footprint(ws, f0);
            st = bb_ss_import_transcript(rcid, rdoc); settle(60);
            footprint(ws, f1);
            STEP("U187b.document_handoff_reopens_with_the_projects_own_reference", st == BBF_OK && d->import_reopened && !strcmp(d->doc_id, rproj) && same_footprint(f0, f1) && !strcmp(d->src_scope, "requested_range"),
                 "handoff %s %s reopened %d", bbf_status_name(st), d->import_reason_key, d->import_reopened);
            bbf_free(p0); bbf_free(p1); }
        bb_ss_close(); settle(30);
        free(refj); bbf_free(m0); cJSON_Delete(t); }

    /* ---- I03 B idempotent file re-import: the same transcript file again reopens its project; nothing written */
    {   long long f0[5], f1[5]; char *p0, *p1;
        bb_ss_close(); settle(30);
        p0 = entity(ws, &scope, proj1);
        footprint(ws, f0);
        bb_ss_import_sample(); settle(120);
        footprint(ws, f1);
        p1 = entity(ws, &scope, proj1);
        STEP("U167.file_reimport_reopens_the_existing_project_nothing_written", d->import_status == BBF_OK && d->import_reopened && !strcmp(d->doc_id, proj1) && same_footprint(f0, f1) && p0 && p1 && !strcmp(p0, p1),
             "import %s reopened %d project %s footprint %d", bbf_status_name(d->import_status), d->import_reopened, d->doc_id, same_footprint(f0, f1));
        bbf_free(p0); bbf_free(p1); }

    /* ---- I03 B previous engineering records (D-SS-01 A compose request) stay readable and read-only, never migrated */
    {   char lid[37] = "", *b, *l0, *l1 = NULL; long long f0[5], f1[5]; int st;
        bb_ss_close(); settle(30); bb_ss_open(proj1); settle(120);
        b = bb_ss_body_json();
        CHECK(b && store_doc(ws, &scope, content1, "subtitle_doc", "blueberry.subtitle_compose_request.v1", "Earlier engineering project", b, lid));
        free(b);
        bb_ss_close(); settle(30);
        l0 = entity(ws, &scope, lid);
        {   int k, idx = -1; for (k = 0; k < d->nproj; k++) if (!strcmp(d->proj[k].id, lid)) idx = k;
            STEP("U168.legacy_record_listed_read_only", idx >= 0 && d->proj[idx].legacy == 1, "listed %d", idx); }
        st = bb_ss_open(lid); settle(120);
        bb_ss_set_override_highlight(1, 1); settle(60);
        footprint(ws, f0);
        STEP("U169.legacy_record_opens_read_only_save_refused_nothing_written", st == BBF_OK && d->legacy == 1 && bb_ss_save() == BBF_E_STATE && !strcmp(d->save_reason_key, "ss.reason.legacy_record") &&
             (footprint(ws, f1), same_footprint(f0, f1)) && (l1 = entity(ws, &scope, lid)) != NULL && !strcmp(l0, l1), "open %s legacy %d save %s", bbf_status_name(st), d->legacy, bbf_status_name(d->save_status));
        go(1); tk_frames(g_sh, 4);
        STEP("U169b.legacy_notice_shown", found("ss.legacy_note"), "");
        bbf_free(l0); bbf_free(l1);
        bb_ss_reopen(); settle(60); bb_ss_close(); settle(30); }
    /* ---- I03 C (C-1): every Content Domain stage refusal EXECUTED on the shipped Studio: the save is refused with its
     * localized reason, the reason is on screen, and nothing (document, revision, pins, outbox) is written */
    {   char c_cid[37], c_pid[37], q[600], *p0, *p1; long long f0[5], f1[5]; int st;
        static const struct { const char *stage, *key, *id; } SRV[2] = {
            { "scheduled", "ss.reason.publication_active", "U170.scheduled_content_save_refused_reason_nothing_written" },
            { "published", "ss.reason.published_content_protected", "U171.published_content_save_refused_reason_nothing_written" } };
        int k;
        for (k = 0; k < 2; k++) {
            char tid[40]; snprintf(tid, sizeof tid, "c1000000-0000-4000-8000-00000000000%d", k + 1);
            CHECK(c1_project(ws, &scope, SRV[k].stage, tid, c_cid, c_pid));
            /* a server-only stage (event_not_client for every client path): set through the test's own SQL connection */
            snprintf(q, sizeof q, "UPDATE entity_head SET data=json_set(data,'$.stage','%s') WHERE kind='content_item' AND id='%s'", SRV[k].stage, c_cid);
            CHECK(sql_exec(ws, q) == SQLITE_OK);
            bb_ss_set_font_size(d->font_size_px + 2); settle(60);
            SLEEP_MS(700); go(1); tk_frames(g_sh, 3);
            p0 = entity(ws, &scope, c_pid); footprint(ws, f0);
            st = bb_ss_save(); settle(30); tk_frames(g_sh, 3);
            footprint(ws, f1); p1 = entity(ws, &scope, c_pid);
            STEP(SRV[k].id, st == BBF_E_STATE && !strcmp(d->save_reason_key, SRV[k].key) && found(SRV[k].key) && same_footprint(f0, f1) && p0 && p1 && !strcmp(p0, p1) && d->dirty,
                 "stage %s save %s reason %s shown %d footprint %d", d->content_stage, bbf_status_name(st), d->save_reason_key, found(SRV[k].key), same_footprint(f0, f1));
            bbf_free(p0); bbf_free(p1);
        }
        /* deleted (tombstoned) content */
        CHECK(c1_project(ws, &scope, "deleted", "c1000000-0000-4000-8000-000000000003", c_cid, c_pid));
        {   bbf_error e6; char *j = bbf_entity_get_json(ws, &scope, "content_item", c_cid, &e6); cJSON *o = j ? cJSON_Parse(j) : NULL; char op[37];
            memset(&e6, 0, sizeof e6);
            CHECK(bbf_entity_delete(ws, &scope, "content_item", c_cid, (long long)cJSON_GetObjectItem(o, "rev")->valuedouble, jstr(o, "sha256"), op, &e6) == BBF_OK);
            cJSON_Delete(o); bbf_free(j); }
        bb_ss_set_font_size(d->font_size_px + 2); settle(60);
        SLEEP_MS(700); tk_frames(g_sh, 3);
        p0 = entity(ws, &scope, c_pid); footprint(ws, f0);
        st = bb_ss_save(); settle(30); tk_frames(g_sh, 3);
        footprint(ws, f1); p1 = entity(ws, &scope, c_pid);
        STEP("U172.deleted_content_save_refused_reason_nothing_written", st == BBF_E_STATE && !strcmp(d->save_reason_key, "ss.reason.tombstoned") && found("ss.reason.tombstoned") && same_footprint(f0, f1) && p0 && p1 && !strcmp(p0, p1),
             "save %s reason %s footprint %d", bbf_status_name(st), d->save_reason_key, same_footprint(f0, f1));
        bbf_free(p0); bbf_free(p1);
        bb_ss_close(); settle(30); bb_ss_open(proj1); settle(120); go(1); settle(60); }
#ifdef BB_UI_WIN32
    /* ---- the same Studio in a REAL Win32 window: populated Persian project, EN/FA x Light/Dark x sizes, UIA walk */
    {   /* run 1: SUB-02 / SUB-04 / SUB-01 in every theme x locale at the reference size, the minimum-size render (1280x800,
         * rail collapsed) and the 1280x720 engineering target; run 2: the template catalog (SUB-03) */
        static bb_selftest_shot shots[] = {
            { "SUB-02", 0, 0, 1600, 1000, 0, 0, 1, "SS-WIN_studio" }, { "SUB-02", 1, 0, 1600, 1000, 0, 0, 1, "SS-WIN_studio" },
            { "SUB-02", 0, 1, 1600, 1000, 0, 0, 1, "SS-WIN_studio" }, { "SUB-02", 1, 1, 1600, 1000, 0, 0, 1, "SS-WIN_studio" },
            { "SUB-02", 0, 0, 1280, 800, 1, 0, 0, "SS-WIN_studio" }, { "SUB-02", 1, 0, 1280, 800, 1, 0, 0, "SS-WIN_studio" },
            { "SUB-02", 0, 1, 1280, 800, 1, 0, 0, "SS-WIN_studio" }, { "SUB-02", 1, 1, 1280, 800, 1, 0, 0, "SS-WIN_studio" },
            { "SUB-02", 0, 0, 1280, 720, 0, 0, 0, "SS-WIN_studio" },  { "SUB-02", 1, 0, 1280, 720, 0, 0, 0, "SS-WIN_studio" },
            { "SUB-02", 0, 1, 1280, 720, 0, 0, 0, "SS-WIN_studio" },  { "SUB-02", 1, 1, 1280, 720, 0, 0, 0, "SS-WIN_studio" },
            { "SUB-04", 0, 0, 1600, 1000, 0, 0, 0, "SS-WIN_export" }, { "SUB-04", 1, 0, 1600, 1000, 0, 0, 0, "SS-WIN_export" },
            { "SUB-04", 0, 1, 1600, 1000, 0, 0, 0, "SS-WIN_export" }, { "SUB-04", 1, 1, 1600, 1000, 0, 0, 0, "SS-WIN_export" },
            { "SUB-04", 0, 1, 1280, 720, 0, 0, 0, "SS-WIN_export" },  { "SUB-04", 1, 0, 1280, 720, 0, 0, 0, "SS-WIN_export" },
            { "SUB-01", 0, 0, 1600, 1000, 0, 0, 0, "SS-WIN_projects" }, { "SUB-01", 1, 0, 1600, 1000, 0, 0, 0, "SS-WIN_projects" },
            { "SUB-01", 0, 1, 1600, 1000, 0, 0, 0, "SS-WIN_projects" }, { "SUB-01", 1, 1, 1600, 1000, 0, 0, 0, "SS-WIN_projects" } };
        static bb_selftest_shot shots2[] = {
            { "SUB-02", 0, 0, 1600, 1000, 0, 0, 0, "SS-WIN_templates" }, { "SUB-02", 1, 0, 1600, 1000, 0, 0, 0, "SS-WIN_templates" },
            { "SUB-02", 0, 1, 1600, 1000, 0, 0, 0, "SS-WIN_templates" }, { "SUB-02", 1, 1, 1600, 1000, 0, 0, 0, "SS-WIN_templates" } };
        char dir[1200]; bb_shell *wsh; int rc;
        /* restore a valid pin (the stored head names 9.9.9 after the refusal cases) */
        bb_ss_close();
        CHECK_EQ_INT(other_writer_pin(ws, &scope, proj1, "1.0.0", NULL), BBF_OK);
        bb_ss_refresh_catalog();
        bb_shell_destroy(g_sh); g_sh = NULL;
        bb_ss_wait_idle(NULL, 60000);
        {   int k = 0; bb_ss_open(proj1); bb_ss_wait_idle(NULL, 60000);
            for (k = 0; k < bb_ss_get()->ntpl; k++) if (!strcmp(bb_ss_get()->tpl[k].id, "bb.outline")) bb_ss_set_template(k);
            bb_ss_wait_idle(NULL, 60000); bb_ss_set_active_color("#00e0a4ff"); bb_ss_select(6); bb_ss_wait_idle(NULL, 60000); }
        snprintf(dir, sizeof dir, "%s/window", EVID); bbf_mkdirs(dir);
        _putenv_s("BB_UI_SELFTEST", "1"); _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        wsh = bb_shell_create(&g_st, &e);
        STEP("U130.real_window_created", wsh != NULL, "%s", e.message);
        if (wsh) {
            rc = bb_shell_run(wsh, &e);
            STEP("U131.real_window_selftest", rc == BBF_OK && bb_ss_get()->state == BB_SS_READY && bb_ss_get()->preview_status == BBF_OK && bb_ss_get()->pv_tex != 0, "rc %s %s preview %d texture %d dir %s", bbf_status_name(rc), e.message, bb_ss_get()->preview_status, bb_ss_get()->pv_tex != 0, dir);
            bb_shell_destroy(wsh);
        }
        /* run 2: the template catalog opened from the Studio (Templates tab) */
        bb_ss_view_set_tab(2);
        bb_shell_selftest_shots(shots2, (int)(sizeof shots2 / sizeof shots2[0]));
        wsh = bb_shell_create(&g_st, &e);
        if (wsh) {
            rc = bb_shell_run(wsh, &e);
            STEP("U133.real_window_template_catalog", rc == BBF_OK && bb_ss_view_tab() == 2 && bb_ss_get()->catalog_status == BBF_OK, "rc %s tab %d", bbf_status_name(rc), bb_ss_view_tab());
            bb_shell_destroy(wsh);
        }
        bb_ss_view_set_tab(1);
        bb_shell_selftest_shots(NULL, 0);
        STEP("U132.window_teardown_released_everything", bbf_pkg_lease_count(g_pm, NULL) == 0, "leases %d", bbf_pkg_lease_count(g_pm, NULL));
    }
#else
    /* ---- I03 C (C-1, linked workspace; headless run only: the link is permanent and would change the Win32 captures) */
    {   char *p0, *p1; long long f0[5], f1[5], approvals0 = 0; int st;
        /* a LINKED workspace (last: the link is not undone): a viewer role is refused (forbidden), an unconfirmed role is
         * refused (permission_unknown), approved shared content cannot be demoted by the client (linked_approval_unavailable) */
        {   bbf_error e7; char a_cid[37], a_pid[37], v_cid[37], v_pid[37];
            static const char ACC[] = "a1b2c3d4-0000-4000-8000-00000000c101", TEN[] = "a1b2c3d4-0000-4000-8000-00000000c102", DEV[] = "a1b2c3d4-0000-4000-8000-00000000c103";
            memset(&e7, 0, sizeof e7);
            CHECK(c1_project(ws, &scope, "approved shared", "c1000000-0000-4000-8000-000000000004", a_cid, a_pid));
            CHECK(c1_walk_approved(ws, &scope, a_cid));
            CHECK(c1_project(ws, &scope, "viewer", "c1000000-0000-4000-8000-000000000005", v_cid, v_pid));
            CHECK(bbf_sync_link(ws, ACC, TEN, DEV, &e7) == BBF_OK);
            CHECK(bb_store_set_authority(ws, "viewer", 1, ACC, 0, &e7) == BBF_OK);
            bb_ss_set_font_size(d->font_size_px + 2); settle(60);
            p0 = entity(ws, &scope, v_pid); footprint(ws, f0);
            st = bb_ss_save(); settle(30); go(1); tk_frames(g_sh, 3);
            footprint(ws, f1); p1 = entity(ws, &scope, v_pid);
            STEP("U173.viewer_role_save_refused_forbidden_nothing_written", st == BBF_E_FORBIDDEN && !strcmp(d->save_reason_key, "ss.reason.forbidden") && found("ss.reason.forbidden") && p0 && p1 && !strcmp(p0, p1) && d->pins_released_verified == 1,
                 "save %s reason %s (%s) released %d", bbf_status_name(st), d->save_reason_key, d->err, d->pins_released_verified);
            bbf_free(p0); bbf_free(p1);
            CHECK(bb_store_set_authority(ws, NULL, 0, ACC, 0, &e7) == BBF_OK);   /* role unknown: fail closed */
            p0 = entity(ws, &scope, v_pid);
            st = bb_ss_save(); settle(30); tk_frames(g_sh, 3);
            p1 = entity(ws, &scope, v_pid);
            STEP("U174.unconfirmed_role_save_refused_permission_unknown_nothing_written", st == BBF_E_FORBIDDEN && !strcmp(d->save_reason_key, "ss.reason.permission_unknown") && found("ss.reason.permission_unknown") && p0 && p1 && !strcmp(p0, p1),
                 "save %s reason %s (%s)", bbf_status_name(st), d->save_reason_key, d->err);
            bbf_free(p0); bbf_free(p1);
            CHECK(bb_store_set_authority(ws, "admin", 1, ACC, 0, &e7) == BBF_OK);
            bb_ss_close(); settle(30);
            CHECK(bb_ss_open(a_pid) == BBF_OK); settle(120);
            bb_ss_set_font_size(d->font_size_px + 2); settle(60);
            SLEEP_MS(700); go(1); tk_frames(g_sh, 3);
            p0 = entity(ws, &scope, a_pid); footprint(ws, f0); approvals0 = sql_count(ws, "SELECT count(*) FROM entity_head WHERE kind='approval'");
            st = bb_ss_save(); settle(30); tk_frames(g_sh, 3);
            footprint(ws, f1); p1 = entity(ws, &scope, a_pid);
            /* linked_approval_unavailable is the storage's answer to a client APPROVAL on a linked store (bb_stg_policy.c);
             * the Studio never approves: its deliverable edit of approved shared content is a demotion, which the
             * policy allows (approval_revoked_or_edited), and no approval entity is written by the client */
            STEP("U175.linked_approved_content_edit_demotes_to_review_no_client_approval", st == BBF_OK && d->save_demoted && !strcmp(d->content_stage, "review") &&
                 sql_count(ws, "SELECT count(*) FROM entity_head WHERE kind='approval'") == approvals0 && found("ss.stage.demoted"),
                 "save %s demoted %d stage %s approvals %lld->%lld", bbf_status_name(st), d->save_demoted, d->content_stage, approvals0, sql_count(ws, "SELECT count(*) FROM entity_head WHERE kind='approval'"));
            snap("SS41_linked-approval_en-dark_1600x1000");
            bbf_free(p0); bbf_free(p1); }
        bb_ss_close(); settle(30); }
    bb_shell_destroy(g_sh); g_sh = NULL;
#endif
    {   int st = bbf_host_unload(host, "bb.subtitle", 5000, &e);
        STEP("U140.host_unloads_engine_after_studio", st == BBF_OK && bbf_pkg_lease_count(g_pm, NULL) == 0, "unload %s leases %d", bbf_status_name(st), bbf_pkg_lease_count(g_pm, NULL)); }
    bb_services_bind(NULL);
    bbf_store_close(ws);
    bbf_host_free(host);
    bbf_pkg_close(g_pm);
    bbf_jobs_free(js);
    if (g_log) fclose(g_log);

    return CHECK_DONE("ss_studio_ui");
}
