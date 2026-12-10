/* Subtitle Studio model and host binding (PH06-SS-I01). See bb_subtitle.h. */
#include "bb_subtitle.h"
#include "bb_services.h"
#include "bb_content.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_ui.h"
#include "../core/bbf_jcs.h"        /* the core's RFC 8785 canonicaliser: transcript_sha256 = SHA-256(JCS(transcript)) */
#include <cui/cui.h>
#include <cJSON.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SS_MODULE "bb.subtitle"
#define SS_CAP "subtitle@1"
#define SS_TPL_PACK "bb.tpl.core"
#define SS_FONT_PACK "font.base"
#define SS_DOC_KIND "subtitle_doc"
#define SS_DOC_SCHEMA "blueberry.subtitle_compose_request.v1"
#define SS_TR_KIND "transcript"
#define SS_TR_SCHEMA "blueberry.transcript.v1"
#define SS_MAX_FILE (32u * 1024u * 1024u)

static bb_ss g;
static int g_init;
static bb_ss_word g_words[BB_SS_MAX_WORDS];
static bb_ss_cue g_cues[BB_SS_MAX_CUES];

static bbf_host *g_host;
static bbf_jobs *g_jobs;
static int g_engine_ok;                  /* subtitle@1 resolved through the host (provider loaded) */
static int g_engine_checked;
static int g_loads;
static uint64_t g_ctx_gen;
static int g_ctx_have;
static char g_ws[37], g_brand[37];
static int g_fail_next;

static cJSON *g_body;                    /* the open project: SubtitleComposeInput (owned) */
static cJSON *g_doc;                     /* the last composed SubtitleDocument (owned) */
static char *g_undo[BB_SS_UNDO], *g_redo[BB_SS_UNDO];
static int g_nundo, g_nredo;
static char g_pv_path[1200];
static int g_pv_reload_failed;           /* the last frame could not be reloaded into a new UI context: do not retry every frame */

/* queued requests (each runs as one host job, one at a time) */
static int q_compose, q_preview, q_catalog, q_install, q_export = -1;
static int q_spot = -1;                 /* SUB-04 spot check: next frame index (0 beginning, 1 middle, 2 end), -1 none */
static char g_spot_path[3][1200];
static char *q_import_path;              /* owned */
static int pv_want_w = 540, pv_want_h = 960;

enum { J_NONE = 0, J_COMPOSE, J_PREVIEW, J_EXPORT, J_IMPORT, J_CATALOG, J_INSTALL, J_SPOT };
typedef struct ss_job {
    int op;
    bbf_job *j;
    bbf_host *host;
    bbf_pkgmgr *pm;
    int st, st2;
    char err[480], msg[480];
    char *req, *req2;                    /* requests (owned) */
    char *res, *res2;                    /* results (owned, bbf_free) */
    char path[1200], path2[1200];
    int fmt, kind;
    unsigned seq;
    long long at_us;
    char kit[1024];
    char *out;                           /* worker output (owned, malloc) */
    char *in_text;                       /* file bytes read by the worker (owned) */
    char file_sha[65];
    char lang[16];
} ss_job;
static ss_job J;

/* ------------------------------------------------------------------ helpers */
static void ss_init(void) {
    if (g_init) return;
    memset(&g, 0, sizeof g);
    g.w = g_words; g.cue = g_cues;
    g.sel = -1; g.pin_index = -1;
    g.provider_rules = 1;
    g_init = 1;
}
const bb_ss *bb_ss_get(void) { ss_init(); return &g; }
/* bounded copy; a truncated value never ends inside a UTF-8 sequence */
static void cpy(char *d, size_t cap, const char *s) {
    size_t n;
    if (!cap) return;
    if (!s) s = "";
    n = strlen(s);
    if (n >= cap) { n = cap - 1; while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--; }
    memmove(d, s, n);
    d[n] = 0;
}
static char *dup(const char *s) { size_t n = s ? strlen(s) + 1 : 1; char *d = (char *)malloc(n); if (d) memcpy(d, s ? s : "", n); return d; }
static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static double jn(const cJSON *o, const char *k, double def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : def; }
static long long jll(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0; }
static char *print(const cJSON *o) { char *t = cJSON_PrintUnformatted(o), *r = t ? dup(t) : NULL; cJSON_free(t); return r; }
static void set_str(cJSON *o, const char *k, const char *v) {
    if (cJSON_GetObjectItemCaseSensitive(o, k)) cJSON_ReplaceItemInObjectCaseSensitive(o, k, cJSON_CreateString(v));
    else cJSON_AddStringToObject(o, k, v);
}
static void set_num(cJSON *o, const char *k, double v) {
    if (cJSON_GetObjectItemCaseSensitive(o, k)) cJSON_ReplaceItemInObjectCaseSensitive(o, k, cJSON_CreateNumber(v));
    else cJSON_AddNumberToObject(o, k, v);
}
static void set_item(cJSON *o, const char *k, cJSON *v) {
    if (cJSON_GetObjectItemCaseSensitive(o, k)) cJSON_ReplaceItemInObjectCaseSensitive(o, k, v);
    else cJSON_AddItemToObject(o, k, v);
}
static int color_ok(const char *s) {   /* subtitle.v1 colour: ^#[0-9a-f]{8}$ */
    int i;
    if (!s || strlen(s) != 9 || s[0] != '#') return 0;
    for (i = 1; i < 9; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}
static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a'); }

const char *bb_ss_status_key(int st) {
    switch (st) {
    case BBF_OK: return "ss.st.ok";
    case BBF_E_NOT_FOUND: return "ss.st.not_found";
    case BBF_E_VERIFY: return "ss.st.verify";
    case BBF_E_UNAVAILABLE: return "ss.st.unavailable";
    case BBF_E_BUSY: return "ss.st.busy";
    case BBF_E_CONFLICT: return "ss.st.conflict";
    case BBF_E_FORMAT: return "ss.st.format";
    case BBF_E_ARG: return "ss.st.arg";
    case BBF_E_UNSUPPORTED: return "ss.st.unsupported";
    case BBF_E_IO: return "ss.st.io";
    case BBF_CANCELLED: return "ss.st.cancelled";
    case BBF_E_STATE: return "ss.st.state";
    default: return "ss.st.other";
    }
}

/* ------------------------------------------------------------------ context */
static const bbf_ui_context *ctx(void) { return bb_services_context(); }
static bbf_pkgmgr *pm(void) { const bbf_ui_context *c = ctx(); return c ? c->pkgmgr : NULL; }
static int scope(bbf_scope *sc) {
    const bbf_ui_context *c = ctx();
    memset(sc, 0, sizeof *sc);
    if (!c || !c->workspace || !c->scope.brand_id[0]) return -1;
    *sc = c->scope;
    return 0;
}
static bbf_store *store(void) { const bbf_ui_context *c = ctx(); return c ? c->workspace : NULL; }
/* the open workspace's own directory (exports and preview frames are written next to its database, local paths only) */
static int ws_dir(char *out, size_t cap, const char *sub) {
    const char *db = store() ? bbf_store_db_path(store()) : NULL; char d[1100]; size_t n;
    out[0] = 0;
    if (!db || !db[0]) return -1;
    cpy(d, sizeof d, db);
    n = strlen(d);
    while (n > 0 && d[n - 1] != '/' && d[n - 1] != '\\') n--;
    if (n == 0) return -1;
    d[n - 1] = 0;
    snprintf(out, cap, "%s/subtitle-studio%s%s", d, sub && sub[0] ? "/" : "", sub ? sub : "");
    bbf_mkdirs(out);
    return 0;
}

/* SHA-256(JCS(v)) with the core canonicaliser (the same digest the host checks: CONTRACT_DELTA §12.8) */
static int jcs_sha(const cJSON *v, char out[65]) {
    char *t = cJSON_PrintUnformatted(v); bbf_error e; bj_doc *d; int st;
    out[0] = 0;
    if (!t) return BBF_E_INTERNAL;
    memset(&e, 0, sizeof e);
    d = bj_parse(t, strlen(t), 64, &e);
    /* the parsed values reference the text (bj_parse does not copy): keep it alive until the digest is taken */
    st = d ? bbf_jcs_sha256(bj_root(d), out) : BBF_E_FORMAT;
    bj_free(d);
    cJSON_free(t);
    return st;
}

/* ------------------------------------------------------------------ mirror of the open project */
static cJSON *tr(void) { return cJSON_GetObjectItemCaseSensitive(g_body, "transcript"); }
static cJSON *words_arr(void) { return cJSON_GetObjectItemCaseSensitive(tr(), "words"); }
static cJSON *sem(void) { return cJSON_GetObjectItemCaseSensitive(g_body, "semantic"); }
static cJSON *style(void) { return cJSON_GetObjectItemCaseSensitive(g_body, "style"); }
static cJSON *style_ref(void) { return cJSON_GetObjectItemCaseSensitive(g_body, "style_ref"); }

static int word_index(const char *id) {
    int i;
    for (i = 0; id && i < g.nwords; i++) if (!strcmp(g.w[i].id, id)) return i;
    return -1;
}
static void pin_refresh(void);
static void mirror_load(void) {
    const cJSON *x, *ovs, *st, *sr;
    int i;
    g.nwords = 0; g.ncues = 0; g.noverrides = 0; g.norphans = 0;
    if (!g_body) return;
    cJSON_ArrayForEach(x, words_arr()) {
        bb_ss_word *w;
        const cJSON *c;
        if (g.nwords >= BB_SS_MAX_WORDS) break;
        w = &g.w[g.nwords++];
        memset(w, 0, sizeof *w);
        cpy(w->id, sizeof w->id, js(x, "id")); cpy(w->seg, sizeof w->seg, js(x, "segment_id")); cpy(w->text, sizeof w->text, js(x, "text"));
        w->start_us = jll(x, "start_us"); w->end_us = jll(x, "end_us");
        c = cJSON_GetObjectItemCaseSensitive(x, "confidence");
        w->has_conf = cJSON_IsNumber(c); w->conf = w->has_conf ? c->valuedouble : 0;
        w->cue = -1;
    }
    g.duration_us = g.nwords ? g.w[g.nwords - 1].end_us : 0;
    cpy(g.language, sizeof g.language, js(g_body, "language"));
    g.rtl = js(tr(), "direction") && !strcmp(js(tr(), "direction"), "rtl");
    g.media_w = (int)jn(cJSON_GetObjectItemCaseSensitive(g_body, "media"), "width", 1080);
    g.media_h = (int)jn(cJSON_GetObjectItemCaseSensitive(g_body, "media"), "height", 1920);
    g.provider_rules = !(js(sem(), "provider") && !strcmp(js(sem(), "provider"), "off"));
    ovs = cJSON_GetObjectItemCaseSensitive(sem(), "overrides");
    cJSON_ArrayForEach(x, ovs) {
        const char *wid = js(x, "word_id"), *f = js(x, "field");
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(x, "value");
        int k = word_index(wid);
        g.noverrides++;
        if (k < 0) {   /* the word was removed: the override is orphaned (reported, non-blocking) */
            int seen = 0, o;
            for (o = 0; o < g.norphans; o++) if (!strcmp(g.orphan[o].word_id, wid ? wid : "")) seen = 1;
            if (!seen && g.norphans < BB_SS_MAX_ORPHANS) { cpy(g.orphan[g.norphans].word_id, 16, wid); cpy(g.orphan[g.norphans].field, 16, f); g.norphans++; }
            continue;
        }
        if (f && !strcmp(f, "highlight")) { g.w[k].ov_highlight = 1; g.w[k].ov_highlight_v = cJSON_IsTrue(v); }
        else if (f && !strcmp(f, "break_after")) { g.w[k].ov_break = 1; g.w[k].ov_break_v = cJSON_IsTrue(v) || (cJSON_IsNumber(v) && v->valuedouble > 0); }
    }
    st = style();
    g.font_size_px = jn(st, "font_size_px", 64); g.weight = (int)jn(st, "weight", 700);
    cpy(g.fill, sizeof g.fill, js(st, "fill"));
    x = cJSON_GetObjectItemCaseSensitive(st, "outline");
    g.outline_on = cJSON_IsObject(x); g.outline_px = g.outline_on ? jn(x, "width_px", 4) : 0;
    cpy(g.anchor, sizeof g.anchor, js(st, "anchor"));
    x = cJSON_GetObjectItemCaseSensitive(st, "highlight");
    if (!x) { g.emph_mode = BB_EMPH_TEMPLATE; g.emph_color[0] = 0; }
    else if (cJSON_IsNull(x)) { g.emph_mode = BB_EMPH_OFF; g.emph_color[0] = 0; }
    else { g.emph_mode = BB_EMPH_COLOR; cpy(g.emph_color, sizeof g.emph_color, cJSON_IsString(x) ? x->valuestring : ""); }
    sr = style_ref();
    cpy(g.pin_id, sizeof g.pin_id, js(sr, "template_id")); cpy(g.pin_version, sizeof g.pin_version, js(sr, "template_version"));
    cpy(g.pin_sha, sizeof g.pin_sha, js(sr, "template_sha256"));
    g.active_color[0] = 0;
    {   const cJSON *p = cJSON_GetObjectItemCaseSensitive(sr, "params"), *v;
        cJSON_ArrayForEach(v, p) if (cJSON_IsString(v)) { cpy(g.active_color, sizeof g.active_color, v->valuestring); break; } }
    if (g.sel >= g.nwords) g.sel = g.nwords - 1;
    (void)i;
    pin_refresh();
    g.can_undo = g_nundo > 0; g.can_redo = g_nredo > 0;
}
/* the composed document -> cues and per-word emphasis */
static void doc_mirror(const cJSON *doc, int rules_only) {
    const cJSON *c, *w;
    int ci = 0;
    if (!rules_only) g.ncues = 0;
    if (!rules_only) { int i; for (i = 0; i < g.nwords; i++) { g.w[i].cue = -1; g.w[i].emphasis = 0; g.w[i].highlight = 0; } }
    else { int i; for (i = 0; i < g.nwords; i++) { g.w[i].rules_emphasis = 0; g.w[i].rules_highlight = 0; } }
    cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(doc, "cues")) {
        bb_ss_cue *q = NULL;
        if (!rules_only && g.ncues < BB_SS_MAX_CUES) {
            q = &g.cue[g.ncues++];
            memset(q, 0, sizeof *q);
            cpy(q->id, sizeof q->id, js(c, "id"));
            q->start_us = jll(c, "start_us"); q->end_us = jll(c, "end_us");
            q->rtl = js(c, "direction") && !strcmp(js(c, "direction"), "rtl");
            q->first = -1;
        }
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(c, "words")) {
            int k = word_index(js(w, "word_id"));
            if (k < 0) continue;
            if (rules_only) { g.w[k].rules_emphasis = jn(w, "emphasis", 0); g.w[k].rules_highlight = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(w, "highlight")); continue; }
            g.w[k].cue = ci; g.w[k].emphasis = jn(w, "emphasis", 0); g.w[k].highlight = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(w, "highlight"));
            if (q) { if (q->first < 0) q->first = k; q->n++; }
        }
        ci++;
    }
}

/* ------------------------------------------------------------------ template catalog + pin state */
static void pin_refresh(void) {
    int i, idv = -1, id_only = -1;
    g.pin_index = -1;
    if (!g_body || !g.pin_id[0]) { g.pin_state = BB_PIN_UNKNOWN; return; }
    if (g.catalog_status == BBF_E_VERIFY) { g.pin_state = BB_PIN_VERIFY; return; }
    if (g.catalog_status != BBF_OK) { g.pin_state = g.catalog_status == BBF_E_NOT_FOUND ? BB_PIN_NOT_FOUND : BB_PIN_UNKNOWN; return; }
    for (i = 0; i < g.ntpl; i++) {
        if (strcmp(g.tpl[i].id, g.pin_id)) continue;
        id_only = i;
        if (!strcmp(g.tpl[i].version, g.pin_version)) idv = i;
    }
    (void)id_only;
    if (idv < 0) { g.pin_state = BB_PIN_NOT_FOUND; return; }
    g.pin_index = idv;
    g.pin_state = !strcmp(g.tpl[idv].sha, g.pin_sha) ? BB_PIN_OK : BB_PIN_VERIFY;
}
static int catalog_parse(const char *json) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *x;
    g.ntpl = 0;
    if (!cJSON_IsObject(a)) { cJSON_Delete(a); return BBF_E_FORMAT; }
    cpy(g.tpl_pack_version, sizeof g.tpl_pack_version, js(a, "pack_version"));
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(a, "templates")) {
        bb_ss_tpl *t;
        if (g.ntpl >= BB_SS_MAX_TPL) break;
        t = &g.tpl[g.ntpl++];
        memset(t, 0, sizeof *t);
        cpy(t->id, sizeof t->id, js(x, "id")); cpy(t->version, sizeof t->version, js(x, "version")); cpy(t->sha, sizeof t->sha, js(x, "sha256"));
        cpy(t->name_en, sizeof t->name_en, js(x, "name_en")); cpy(t->name_fa, sizeof t->name_fa, js(x, "name_fa"));
        t->has_active = (int)jn(x, "has_active", 0);
        cpy(t->active_param, sizeof t->active_param, js(x, "active_param"));
        t->active_shared = (int)jn(x, "active_shared", 0);
        cpy(t->active_default, sizeof t->active_default, js(x, "active_default"));
    }
    cJSON_Delete(a);
    return BBF_OK;
}
/* worker: verified lease of the installed template pack; every template.json through a held, hash-checked handle */
static int read_leased(bbf_pkgmgr *p, bbf_pkg_lease *l, const char *rel, char **out, char sha[65], bbf_error *e) {
    bbf_file *f = NULL; uint64_t n = 0; size_t got = 0; char *b; int st;
    *out = NULL;
    st = bbf_pkg_lease_file(p, l, rel, &f, sha, &n, e);
    if (st != BBF_OK) return st;
    if (n > 1024 * 1024) { bbf_file_close(f); return bbf_err(e, BBF_E_FORMAT, "studio", "template too large"); }
    b = (char *)malloc((size_t)n + 1);
    if (!b) { bbf_file_close(f); return BBF_E_INTERNAL; }
    st = bbf_file_read(f, b, (size_t)n, &got, e);
    bbf_file_close(f);
    if (st != BBF_OK || got != (size_t)n) { free(b); return st != BBF_OK ? st : BBF_E_IO; }
    b[n] = 0;
    {   char chk[65]; bbf_sha256_hex(b, (size_t)n, chk);   /* the bytes we parse are the bytes that were verified */
        if (strcmp(chk, sha)) { free(b); return bbf_err(e, BBF_E_VERIFY, "studio", "%s changed while it was read", rel); } }
    *out = b;
    return BBF_OK;
}
static int path_is(const char *p, const char *prefix) { return p && !strncmp(p, prefix, strlen(prefix)); }
static int catalog_job(ss_job *jb) {
    bbf_pkg_lease *l = NULL; char *info = NULL, *inv; bbf_error e; cJSON *io, *f, *out, *arr; int st;
    memset(&e, 0, sizeof e);
    st = bbf_pkg_lease_asset(jb->pm, SS_MODULE, SS_TPL_PACK, NULL, NULL, &l, &info, &e);
    if (st != BBF_OK) { snprintf(jb->err, sizeof jb->err, "%s", e.message); return st; }
    inv = bbf_pkg_lease_inventory_json(jb->pm, l, &e);
    io = inv ? cJSON_Parse(inv) : NULL;
    out = cJSON_CreateObject(); arr = cJSON_AddArrayToObject(out, "templates");
    {   cJSON *ij = info ? cJSON_Parse(info) : NULL; cJSON_AddStringToObject(out, "pack_version", js(ij, "version") ? js(ij, "version") : ""); cJSON_Delete(ij); }
    st = BBF_OK;
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(io, "files")) {
        const char *p = js(f, "path"); char *txt = NULL, sha[65] = ""; cJSON *t, *x, *row, *states, *bg;
        size_t n = p ? strlen(p) : 0;
        if (!path_is(p, "templates/") || n < 14 || strcmp(p + n - 13, "template.json")) continue;
        memset(&e, 0, sizeof e);
        st = read_leased(jb->pm, l, p, &txt, sha, &e);
        if (st != BBF_OK) { snprintf(jb->err, sizeof jb->err, "%s", e.message); break; }
        t = cJSON_Parse(txt); free(txt);
        if (!cJSON_IsObject(t)) { cJSON_Delete(t); continue; }
        row = cJSON_CreateObject();
        cJSON_AddStringToObject(row, "id", js(t, "id") ? js(t, "id") : "");
        cJSON_AddStringToObject(row, "version", js(t, "version") ? js(t, "version") : "");
        cJSON_AddStringToObject(row, "sha256", sha);
        x = cJSON_GetObjectItemCaseSensitive(t, "name");
        cJSON_AddStringToObject(row, "name_en", js(x, "en") ? js(x, "en") : (js(t, "id") ? js(t, "id") : ""));
        cJSON_AddStringToObject(row, "name_fa", js(x, "fa") ? js(x, "fa") : (js(x, "en") ? js(x, "en") : ""));
        states = cJSON_GetObjectItemCaseSensitive(t, "states");
        bg = cJSON_GetObjectItemCaseSensitive(t, "background");
        cJSON_AddNumberToObject(row, "has_active", cJSON_GetObjectItemCaseSensitive(states, "active") || js(bg, "active_color") ? 1 : 0);
        /* the Active Word colour control binds to a colour parameter whose every binding is the active-word state; a
         * parameter that also drives states.highlight is NOT independent of emphasis (D1) and is not offered */
        cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(t, "params")) {
            const cJSON *b; int act = 0, other = 0, hl = 0;
            if (!js(x, "type") || strcmp(js(x, "type"), "color")) continue;
            cJSON_ArrayForEach(b, cJSON_GetObjectItemCaseSensitive(x, "bind")) {
                const char *bp = js(b, "path");
                if (path_is(bp, "states.active.") || (bp && !strcmp(bp, "background.active_color"))) act = 1;
                else { other = 1; if (path_is(bp, "states.highlight.")) hl = 1; }
            }
            if (act && !other && !js(row, "active_param")) {
                cJSON_AddStringToObject(row, "active_param", js(x, "id") ? js(x, "id") : "");
                cJSON_AddStringToObject(row, "active_default", js(x, "default") ? js(x, "default") : "");
            } else if (act && hl) cJSON_AddNumberToObject(row, "active_shared", 1);
        }
        cJSON_AddItemToArray(arr, row);
        cJSON_Delete(t);
    }
    cJSON_Delete(io); bbf_free(inv); bbf_free(info);
    bbf_pkg_lease_release(jb->pm, l);
    if (st == BBF_OK) jb->out = print(out);
    cJSON_Delete(out);
    return st;
}

/* ------------------------------------------------------------------ engine calls (worker side) */
static char *envelope(const char *op, cJSON *input /* consumed */) {
    cJSON *r = cJSON_CreateObject(); char id[37]; char *t;
    bbf_uuid_v4(id);
    cJSON_AddStringToObject(r, "schema", "blueberry.engine_request.v1");
    cJSON_AddStringToObject(r, "request_id", id);
    cJSON_AddStringToObject(r, "capability", SS_CAP);
    cJSON_AddStringToObject(r, "operation", op);
    cJSON_AddItemToObject(r, "input", input);
    cJSON_AddNumberToObject(r, "deadline_ms", 600000);
    t = print(r);
    cJSON_Delete(r);
    return t;
}
static int engine_call(bbf_host *h, const char *req, const char *path, char **res, char *msg, size_t mcap) {
    bbf_engine_call c; bbf_error e; char *r = NULL; int st; const char *pp[1];
    memset(&c, 0, sizeof c); memset(&e, 0, sizeof e);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = SS_CAP; c.request_json = req;
    pp[0] = path;
    c.local_paths = path ? pp : NULL; c.local_path_count = path ? 1 : 0;
    st = bbf_host_engine_call(h, &c, &r, &e);
    if (msg) {
        msg[0] = 0;
        if (r) { cJSON *j = cJSON_Parse(r); if (js(j, "message")) cpy(msg, mcap, js(j, "message")); cJSON_Delete(j); }
        if (!msg[0]) cpy(msg, mcap, e.message);
    }
    if (res) *res = r; else bbf_free(r);
    return st;
}
static int install_kit(ss_job *jb) {
    char p[1200], *txt = NULL; size_t n = 0; cJSON *d, *k; bbf_error e; int st = BBF_OK, i;
    static const char *const order[] = { SS_FONT_PACK, SS_TPL_PACK, SS_MODULE };
    static const char *const vers[] = { "1.0.0", "1.0.0", "1.1.0" };
    snprintf(p, sizeof p, "%s/test_key.json", jb->kit);
    if (bbf_read_file(p, &txt, &n) != BBF_OK) { snprintf(jb->err, sizeof jb->err, "engineering kit not found (%.300s)", p); return BBF_E_NOT_FOUND; }
    d = cJSON_Parse(txt); bbf_free(txt);
    memset(&e, 0, sizeof e);
    st = bbf_pkg_trust_add(jb->pm, js(d, "key_id"), js(d, "public_key"), "native,data", &e);
    cJSON_Delete(d);
    if (st != BBF_OK && st != BBF_E_CONFLICT) { snprintf(jb->err, sizeof jb->err, "trust: %.300s", e.message); return st; }
    st = BBF_OK;
    snprintf(p, sizeof p, "%s/packages", jb->kit);
    for (i = 0; i < 3 && st == BBF_OK; i++) {
        char have[64] = "";
        if (bbf_pkg_active(jb->pm, order[i], have, sizeof have, NULL, 0) == 1 && !strcmp(have, vers[i])) continue;
        memset(&e, 0, sizeof e);
        st = bbf_pkg_import(jb->pm, p, order[i], vers[i], NULL, &e);
        if (st != BBF_OK) snprintf(jb->err, sizeof jb->err, "import %s %s: %.300s", order[i], vers[i], e.message);
    }
    (void)k;
    return st;
}
/* SRT cues -> a blueberry.transcript.v1 (words split on white space, timing spread over the cue by length: the file
 * carries no per-word timing, so engine.word_timing is "none") */
static char *srt_transcript(const char *import_result, const char *asset_id, const char *asset_sha, const char *lang, const char *engine_ver) {
    cJSON *r = cJSON_Parse(import_result), *o = cJSON_GetObjectItemCaseSensitive(r, "output"), *c, *t, *segs, *words, *eng, *src;
    int ns = 0, nw = 0; char tid[37]; char *txt;
    bbf_uuid_v4(tid);
    t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "schema", SS_TR_SCHEMA);
    cJSON_AddStringToObject(t, "transcript_id", tid);
    cJSON_AddNullToObject(t, "content_id");
    src = cJSON_AddObjectToObject(t, "source");
    cJSON_AddStringToObject(src, "asset_id", asset_id); cJSON_AddStringToObject(src, "asset_sha256", asset_sha);
    cJSON_AddNumberToObject(src, "audio_stream", 0); cJSON_AddNullToObject(src, "range_us");
    cJSON_AddStringToObject(t, "language", lang);
    cJSON_AddStringToObject(t, "direction", !strcmp(lang, "fa") ? "rtl" : "ltr");
    eng = cJSON_AddObjectToObject(t, "engine");
    cJSON_AddStringToObject(eng, "id", "srt-import"); cJSON_AddStringToObject(eng, "version", "1");
    cJSON_AddStringToObject(eng, "package_id", SS_MODULE); cJSON_AddStringToObject(eng, "package_version", engine_ver && engine_ver[0] ? engine_ver : "1.1.0");
    cJSON_AddStringToObject(eng, "word_timing", "none");
    cJSON_AddNumberToObject(t, "low_confidence_threshold", 0.5);
    {   /* transcript.v1 requires created_at (UtcTimestamp, RFC 3339 UTC "Z") */
        char ts[32] = "1970-01-01T00:00:00Z"; time_t now = time(NULL); const struct tm *u = gmtime(&now);
        if (u) strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", u);
        cJSON_AddStringToObject(t, "created_at", ts); }
    segs = cJSON_AddArrayToObject(t, "segments");
    words = cJSON_AddArrayToObject(t, "words");
    cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(o, "cues")) {
        long long a = jll(c, "start_us"), b = jll(c, "end_us"), total = 0, acc = 0;
        const cJSON *ln; char sid[16], joined[4096] = ""; int k, nwc = 0;
        char tok[256][208]; int ntok = 0;
        cJSON_ArrayForEach(ln, cJSON_GetObjectItemCaseSensitive(c, "lines")) {
            const char *s = cJSON_IsString(ln) ? ln->valuestring : "";
            while (*s && ntok < 256) {
                size_t l;
                while (*s == ' ' || *s == '\t') s++;
                l = strcspn(s, " \t");
                if (l == 0) break;
                if (l > 200) l = 200;
                memcpy(tok[ntok], s, l); tok[ntok][l] = 0; ntok++;
                s += strcspn(s, " \t");
            }
        }
        if (!ntok) continue;
        snprintf(sid, sizeof sid, "s%06d", ++ns);
        for (k = 0; k < ntok; k++) total += (long long)strlen(tok[k]) + 1;
        for (k = 0; k < ntok; k++) {
            cJSON *w = cJSON_CreateObject(); char wid[16];
            long long ws = a + (b - a) * acc / (total ? total : 1), we;
            acc += (long long)strlen(tok[k]) + 1;
            we = a + (b - a) * acc / (total ? total : 1);
            if (k == ntok - 1) we = b;
            snprintf(wid, sizeof wid, "w%06d", ++nw);
            cJSON_AddStringToObject(w, "id", wid); cJSON_AddStringToObject(w, "text", tok[k]);
            cJSON_AddNumberToObject(w, "start_us", (double)ws); cJSON_AddNumberToObject(w, "end_us", (double)we);
            cJSON_AddNullToObject(w, "confidence"); cJSON_AddStringToObject(w, "segment_id", sid);
            cJSON_AddItemToArray(words, w);
            if (nwc++) strncat(joined, " ", sizeof joined - strlen(joined) - 1);
            strncat(joined, tok[k], sizeof joined - strlen(joined) - 1);
        }
        {   cJSON *sg = cJSON_CreateObject();
            cJSON_AddStringToObject(sg, "id", sid); cJSON_AddNumberToObject(sg, "start_us", (double)a); cJSON_AddNumberToObject(sg, "end_us", (double)b);
            cJSON_AddStringToObject(sg, "text", joined); cJSON_AddNullToObject(sg, "confidence");
            cJSON_AddItemToArray(segs, sg); }
    }
    txt = nw > 0 ? print(t) : NULL;
    cJSON_Delete(t); cJSON_Delete(r);
    return txt;
}
static int job_fn(bbf_job *bj, void *arg) {
    ss_job *jb = (ss_job *)arg;
    (void)bj;
    switch (jb->op) {
    case J_COMPOSE:
        jb->st = engine_call(jb->host, jb->req, NULL, &jb->res, jb->msg, sizeof jb->msg);
        if (jb->st == BBF_OK && jb->req2) jb->st2 = engine_call(jb->host, jb->req2, NULL, &jb->res2, NULL, 0);
        break;
    case J_PREVIEW:
    case J_SPOT:
    case J_EXPORT:
        remove(jb->path);
        jb->st = engine_call(jb->host, jb->req, jb->path, &jb->res, jb->msg, sizeof jb->msg);
        if (jb->st == BBF_OK) { uint64_t n = 0; if (bbf_sha256_file(jb->path, jb->file_sha, &n) != BBF_OK) jb->file_sha[0] = 0; }
        break;
    case J_IMPORT:
        jb->st = engine_call(jb->host, jb->req, jb->kind == 2 ? jb->path : NULL, &jb->res, jb->msg, sizeof jb->msg);
        break;
    case J_CATALOG: jb->st = catalog_job(jb); break;
    case J_INSTALL: jb->st = install_kit(jb); break;
    default: jb->st = BBF_E_ARG;
    }
    return BBF_OK;
}
static int submit(int op, const char *title, const char *busy_key) {
    bbf_error e; memset(&e, 0, sizeof e);
    J.op = op; J.st = J.st2 = -999; J.res = J.res2 = NULL; J.err[0] = J.msg[0] = 0; J.out = NULL;
    J.host = g_host;
    if (op == J_INSTALL || op == J_CATALOG) J.j = g_jobs ? bbf_job_submit(g_jobs, "subtitle-studio", title, job_fn, &J, &e) : NULL;
    else J.j = g_host ? bbf_host_submit(g_host, SS_MODULE, title, job_fn, &J, &e) : NULL;
    if (!J.j) {
        g.last_status = e.code ? e.code : BBF_E_STATE;
        cpy(g.err, sizeof g.err, e.message);
        free(J.req); free(J.req2); J.req = J.req2 = NULL; free(J.in_text); J.in_text = NULL;
        J.op = J_NONE;
        return g.last_status;
    }
    g.busy = 1; g.busy_what = busy_key;
    return BBF_OK;
}

/* ------------------------------------------------------------------ requests (UI side) */
static int sha_of_transcript(void) {
    char d[65]; int st = jcs_sha(tr(), d);
    if (st == BBF_OK) set_str(g_body, "transcript_sha256", d);
    return st;
}
static char *compose_request(int with_overrides) {
    cJSON *in = cJSON_Duplicate(g_body, 1);
    if (!in) return NULL;
    if (!with_overrides) {
        cJSON *s = cJSON_GetObjectItemCaseSensitive(in, "semantic");
        if (s) cJSON_ReplaceItemInObjectCaseSensitive(s, "overrides", cJSON_CreateArray());
    }
    return envelope("compose", in);
}
static void queue_compose(void) { q_compose = 1; }

/* ------------------------------------------------------------------ storage (admitted document entity) */
static char *doc_data(const cJSON *body, const char *kind, const char *schema, const char *content_id, const char *title) {
    cJSON *d = cJSON_CreateObject(); char *r;
    cJSON_AddStringToObject(d, "content_id", content_id);
    cJSON_AddStringToObject(d, "doc_kind", kind);
    cJSON_AddStringToObject(d, "schema", schema);
    if (title && title[0]) cJSON_AddStringToObject(d, "title", title); else cJSON_AddNullToObject(d, "title");
    cJSON_AddItemToObject(d, "body", cJSON_Duplicate(body, 1));
    r = print(d);
    cJSON_Delete(d);
    return r;
}
int bb_ss_refresh_projects(void) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a, *o;
    ss_init();
    g.nproj = 0;
    memset(&e, 0, sizeof e);
    if (scope(&sc)) return g.proj_status = BBF_E_UNAVAILABLE;
    j = bbf_entity_list_json(store(), &sc, "document", 0, &e);
    if (!j) return g.proj_status = e.code ? e.code : BBF_E_DB;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b;
        bb_ss_proj *r;
        if (g.nproj >= BB_SS_MAX_PROJ) break;
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_DOC_SCHEMA)) continue;
        r = &g.proj[g.nproj++];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, js(o, "id")); cpy(r->content_id, sizeof r->content_id, js(d, "content_id"));
        cpy(r->title, sizeof r->title, js(d, "title"));
        r->rev = jll(o, "rev");
        b = cJSON_GetObjectItemCaseSensitive(d, "body");
        r->words = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(b, "transcript"), "words"));
        cpy(r->tpl, sizeof r->tpl, js(cJSON_GetObjectItemCaseSensitive(b, "style_ref"), "template_id"));
    }
    cJSON_Delete(a);
    return g.proj_status = BBF_OK;
}
static void undo_clear(void) {
    int i;
    for (i = 0; i < g_nundo; i++) free(g_undo[i]);
    for (i = 0; i < g_nredo; i++) free(g_redo[i]);
    g_nundo = g_nredo = 0;
    g.can_undo = g.can_redo = 0;
}
static void project_clear(void) {
    cJSON_Delete(g_body); g_body = NULL;
    cJSON_Delete(g_doc); g_doc = NULL;
    undo_clear();
    g.doc_id[0] = g.content_id[0] = g.title[0] = g.transcript_doc_id[0] = 0;
    g.doc_rev = 0; g.doc_sha[0] = 0; g.dirty = 0; g.save_status = 0; g.saved_rev = 0; g.pins_status = 0; g.pins_added = 0;
    g.nwords = g.ncues = g.noverrides = g.norphans = 0;
    g.sel = -1; g.playhead_us = 0; g.duration_us = 0;
    g.compose_status = 0; g.compose_msg[0] = 0; g.engine_orphans = g.engine_applied = 0;
    g.pv_w = g.pv_h = 0; g.preview_status = 0; g.pv_sha[0] = 0; g.pv_doc_seq = 0;
    g.pin_id[0] = g.pin_version[0] = g.pin_sha[0] = 0; g.pin_state = BB_PIN_UNKNOWN; g.pin_index = -1;
    g.timing_status = 0; g.timing_msg_key[0] = 0;
    memset(g.exp_status, 0, sizeof g.exp_status); memset(g.exp_cues, 0, sizeof g.exp_cues);
    memset(g.exp_path, 0, sizeof g.exp_path); memset(g.exp_sha, 0, sizeof g.exp_sha);
    q_compose = q_preview = 0; q_export = -1; q_spot = -1;
    memset(g.spot_status, 0, sizeof g.spot_status); memset(g.spot_seq, 0, sizeof g.spot_seq); g.spot_running = 0;
}
static int open_body(const char *doc_id, cJSON *body /* consumed */, long long rev, const char *sha, const char *content_id, const char *title) {
    project_clear();
    g_body = body;
    cpy(g.doc_id, sizeof g.doc_id, doc_id); cpy(g.content_id, sizeof g.content_id, content_id); cpy(g.title, sizeof g.title, title);
    g.doc_rev = rev; cpy(g.doc_sha, sizeof g.doc_sha, sha);
    mirror_load();
    g.state = BB_SS_READY;
    if (g.nwords) { g.sel = 0; g.playhead_us = (g.w[0].start_us + g.w[0].end_us) / 2; }
    queue_compose();
    q_preview = 1;
    return BBF_OK;
}
int bb_ss_open(const char *id) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o, *d, *b;
    ss_init();
    memset(&e, 0, sizeof e);
    if (!g_engine_ok) return BBF_E_UNAVAILABLE;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    if (J.op != J_NONE) return BBF_E_BUSY;
    j = bbf_entity_get_json(store(), &sc, "document", id, &e);
    if (!j) { cpy(g.err, sizeof g.err, e.message); return g.last_status = e.code ? e.code : BBF_E_NOT_FOUND; }
    o = cJSON_Parse(j); bbf_free(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_DOC_SCHEMA)) {
        cJSON_Delete(o); return g.last_status = BBF_E_FORMAT;
    }
    b = cJSON_DetachItemFromObjectCaseSensitive(d, "body");
    open_body(id, b, jll(o, "rev"), js(o, "sha256"), js(d, "content_id"), js(d, "title"));
    cJSON_Delete(o);
    return BBF_OK;
}
int bb_ss_close(void) { ss_init(); project_clear(); if (g.state == BB_SS_READY) g.state = BB_SS_LIST; bb_ss_refresh_projects(); return BBF_OK; }
int bb_ss_reopen(void) { char id[37]; ss_init(); if (!g.doc_id[0] || g.doc_rev <= 0) return BBF_E_STATE; cpy(id, sizeof id, g.doc_id); return bb_ss_open(id); }

/* verified pins of the template pack and the font package for the project's content item (kept when already live) */
static int pin_packages(char added[][37], int cap, int *nadded) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a = NULL, *o; int i, st = BBF_OK;
    const char *ids[2] = { SS_TPL_PACK, SS_FONT_PACK };
    char vers[2][64] = { "", "" };
    *nadded = 0; g.pins_added = 0;
    if (scope(&sc) || !pm()) return BBF_E_UNAVAILABLE;
    for (i = 0; i < 2; i++) if (bbf_pkg_active(pm(), ids[i], vers[i], sizeof vers[i], NULL, 0) != 1) return bbf_err(NULL, BBF_E_NOT_FOUND, "studio", "not installed");
    memset(&e, 0, sizeof e);
    j = bbf_pin_list_json(store(), &sc, &e);
    if (j) { a = cJSON_Parse(j); bbf_free(j); }
    for (i = 0; i < 2; i++) {
        int have = 0; char pin[37];
        cJSON_ArrayForEach(o, a) {
            const cJSON *rel = cJSON_GetObjectItemCaseSensitive(o, "released_ms");
            if (js(o, "holder_kind") && !strcmp(js(o, "holder_kind"), "content") && js(o, "holder_id") && !strcmp(js(o, "holder_id"), g.content_id) &&
                js(o, "package_id") && !strcmp(js(o, "package_id"), ids[i]) && js(o, "version") && !strcmp(js(o, "version"), vers[i]) && (!rel || cJSON_IsNull(rel))) have = 1;
        }
        if (have) continue;
        memset(&e, 0, sizeof e);
        if (bbf_pin_add_verified(store(), &sc, "content", g.content_id, ids[i], vers[i], pin, &e) == BBF_OK) {
            g.pins_added++;
            if (*nadded < cap) cpy(added[(*nadded)++], 37, pin);
        } else { st = e.code ? e.code : BBF_E_STATE; cpy(g.err, sizeof g.err, e.message); break; }
    }
    cJSON_Delete(a);
    return st;
}
static void release_pins(char ids[][37], int n) {
    bbf_scope sc; bbf_error e; int i;
    if (scope(&sc)) return;
    for (i = 0; i < n; i++) { memset(&e, 0, sizeof e); bbf_pin_release(store(), &sc, ids[i], &e); }
}
/* the project body -> the document entity against the exact base it was opened from; pins first, all or nothing */
int bb_ss_save(void) {
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char op[37], outid[37], *data, added[2][37]; int st, nadded = 0;
    ss_init();
    memset(&e, 0, sizeof e);
    if (!g_body || g.state != BB_SS_READY) return BBF_E_STATE;
    if (scope(&sc)) return g.save_status = BBF_E_UNAVAILABLE;
    if (g.pin_state == BB_PIN_NOT_FOUND || g.pin_state == BB_PIN_VERIFY) return g.save_status = g.pin_state == BB_PIN_NOT_FOUND ? BBF_E_NOT_FOUND : BBF_E_VERIFY;
    if ((st = sha_of_transcript()) != BBF_OK) return g.save_status = st;
    st = pin_packages(added, 2, &nadded);
    g.pins_status = st;
    if (st != BBF_OK) { release_pins(added, nadded); g.pins_added = 0; return g.save_status = st; }
    data = doc_data(g_body, SS_DOC_KIND, SS_DOC_SCHEMA, g.content_id, g.title);
    if (!data) { release_pins(added, nadded); return g.save_status = BBF_E_FORMAT; }
    if (g_fail_next == 1) { g_fail_next = 0; free(data); release_pins(added, nadded); g.pins_added = 0; cpy(g.err, sizeof g.err, "test: storage write failed"); return g.save_status = BBF_E_IO; }
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    if (g.doc_rev == 0) st = bbf_entity_create(store(), &sc, "document", g.doc_id, data, outid, &ref, op, &e);
    else st = bbf_entity_update(store(), &sc, "document", g.doc_id, g.doc_rev, g.doc_sha, data, &ref, op, &e);
    free(data);
    if (st != BBF_OK) { release_pins(added, nadded); g.pins_added = 0; cpy(g.err, sizeof g.err, e.message); return g.save_status = st; }
    g.doc_rev = ref.rev; cpy(g.doc_sha, sizeof g.doc_sha, ref.sha256); g.saved_rev = ref.rev;
    g.dirty = 0;
    bb_ss_refresh_projects();
    return g.save_status = BBF_OK;
}
void bb_ss_test_fail_next(int what) { g_fail_next = what; }

/* ------------------------------------------------------------------ import -> new project */
static const char *default_template(void) {
    int i;
    for (i = 0; i < g.ntpl; i++) if (!strcmp(g.tpl[i].id, "bb.outline")) return g.tpl[i].id;
    return g.ntpl ? g.tpl[0].id : NULL;
}
static cJSON *new_body(cJSON *transcript /* consumed */, const char *content_id, const char *tpl_id) {
    cJSON *b = cJSON_CreateObject(), *m, *sr, *st, *o, *sa, *ru, *se; char did[37]; int ti = -1, i;
    const cJSON *src = cJSON_GetObjectItemCaseSensitive(transcript, "source");
    for (i = 0; i < g.ntpl; i++) if (tpl_id && !strcmp(g.tpl[i].id, tpl_id)) ti = i;
    bbf_uuid_v4(did);
    cJSON_AddStringToObject(b, "schema", SS_DOC_SCHEMA);
    cJSON_AddStringToObject(b, "document_id", did);
    cJSON_AddStringToObject(b, "content_id", content_id);
    /* compose requires transcript.content_id == input.content_id: the project's copy of the transcript is bound to the
     * project's content item (the source transcript document and the registered source file stay unchanged) */
    if (cJSON_IsObject(transcript)) set_str(transcript, "content_id", content_id);
    cJSON_AddItemToObject(b, "transcript", transcript);
    cJSON_AddStringToObject(b, "transcript_sha256", "");
    m = cJSON_AddObjectToObject(b, "media");
    cJSON_AddStringToObject(m, "asset_id", js(src, "asset_id") ? js(src, "asset_id") : "00000000-0000-4000-8000-000000000000");
    cJSON_AddStringToObject(m, "asset_sha256", js(src, "asset_sha256") ? js(src, "asset_sha256") : "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    cJSON_AddNumberToObject(m, "width", 1080); cJSON_AddNumberToObject(m, "height", 1920); cJSON_AddNullToObject(m, "frame_rate");
    cJSON_AddStringToObject(b, "language", js(transcript, "language") ? js(transcript, "language") : "fa");
    sr = cJSON_AddObjectToObject(b, "style_ref");
    cJSON_AddStringToObject(sr, "template_id", ti >= 0 ? g.tpl[ti].id : "");
    cJSON_AddStringToObject(sr, "template_version", ti >= 0 ? g.tpl[ti].version : "");
    cJSON_AddStringToObject(sr, "template_sha256", ti >= 0 ? g.tpl[ti].sha : "");
    cJSON_AddObjectToObject(sr, "params");
    st = cJSON_AddObjectToObject(b, "style");
    cJSON_AddStringToObject(st, "font_family", "Vazirmatn");
    cJSON_AddNumberToObject(st, "font_size_px", 64);
    cJSON_AddNumberToObject(st, "weight", 700);
    cJSON_AddStringToObject(st, "fill", "#ffffffff");
    o = cJSON_AddObjectToObject(st, "outline"); cJSON_AddStringToObject(o, "color", "#000000cc"); cJSON_AddNumberToObject(o, "width_px", 4);
    cJSON_AddNullToObject(st, "shadow"); cJSON_AddNullToObject(st, "background");
    cJSON_AddStringToObject(st, "anchor", "bottom_center"); cJSON_AddNullToObject(st, "position");
    sa = cJSON_AddObjectToObject(st, "safe_area");
    cJSON_AddNumberToObject(sa, "top", 0.1); cJSON_AddNumberToObject(sa, "bottom", 0.15); cJSON_AddNumberToObject(sa, "left", 0.05); cJSON_AddNumberToObject(sa, "right", 0.05);
    ru = cJSON_AddObjectToObject(b, "rules");
    cJSON_AddNumberToObject(ru, "max_chars_per_line", 28); cJSON_AddNumberToObject(ru, "max_lines", 2);
    cJSON_AddNumberToObject(ru, "min_cue_us", 700000); cJSON_AddNumberToObject(ru, "max_cps", 17);
    se = cJSON_AddObjectToObject(b, "semantic");
    cJSON_AddStringToObject(se, "provider", "rules");
    cJSON_AddArrayToObject(se, "overrides");
    return b;
}
static int kit_dir(char *out, size_t cap) {
    const char *env = getenv("BB_ENG_SUBTITLE_KIT");
    if (env && env[0]) cpy(out, cap, env);
    else snprintf(out, cap, "%s/engineering/subtitle", bbf_exe_dir() ? bbf_exe_dir() : ".");
    return 0;
}
static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf), i;
    if (a < b) return 0;
    for (i = 0; i < b; i++) { char c = s[a - b + i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != suf[i]) return 0; }
    return 1;
}
int bb_ss_import_file(const char *path) {
    ss_init();
    if (!g_engine_ok) return g.import_status = BBF_E_UNAVAILABLE;
    if (scope(&(bbf_scope){ 0 })) return g.import_status = BBF_E_UNAVAILABLE;
    if (!path || !path[0]) return g.import_status = BBF_E_ARG;
    free(q_import_path); q_import_path = dup(path);
    g.import_status = 0; g.import_err[0] = 0;
    return BBF_OK;
}
int bb_ss_import_sample(void) {
    char k[1024], p[1200];
    ss_init();
    kit_dir(k, sizeof k);
    snprintf(p, sizeof p, "%s/samples/transcript_synthetic_mixed_fa.json", k);
    return bb_ss_import_file(p);
}
/* registers the source file as an external asset of the content (path + SHA-256; never moved or changed) */
static int register_asset(const char *content_id, const char *kind, const char *path, char out_id[37]) {
    bbf_scope sc; bbf_error e; int st;
    out_id[0] = 0;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    st = bbf_asset_register(store(), &sc, content_id, kind, path, out_id, &e);
    if (st != BBF_OK) cpy(g.err, sizeof g.err, e.message);
    return st;
}
/* the import job answered: create the content item, the source transcript document and the project document */
static void import_complete(void) {
    const bb_content_service *cs = bb_content_svc();
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char cid[37], aid[37], tdoc[37], pdoc[37], op[37], outid[37], title[200], *data;
    cJSON *transcript = NULL, *body; int st;
    memset(&e, 0, sizeof e);
    if (scope(&sc)) { g.import_status = BBF_E_UNAVAILABLE; return; }
    if (J.kind == 2) {
        cJSON *r = J.res ? cJSON_Parse(J.res) : NULL, *w;
        g.import_cues = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "cues"));
        g.import_warnings = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "warnings"));
        (void)w;
        cJSON_Delete(r);
    }
    {   const char *b = J.path2; const char *s = b + strlen(b); size_t n;
        while (s > b && s[-1] != '/' && s[-1] != '\\') s--;
        cpy(title, sizeof title, s);
        n = strlen(title);
        if (n > 5 && (ends_with(title, ".json") || ends_with(title, ".srt"))) title[n - (ends_with(title, ".json") ? 5 : 4)] = 0; }
    st = BBF_E_UNAVAILABLE;
    if (!cs->available || (st = bb_content_create(cs, title[0] ? title : "Subtitles", cid, &e)) != BBF_OK) { cpy(g.import_err, sizeof g.import_err, e.message); g.import_status = cs->available ? st : BBF_E_UNAVAILABLE; return; }
    st = register_asset(cid, J.kind == 2 ? "subtitle_srt" : "transcript_json", J.path2, aid);
    if (st != BBF_OK) { cpy(g.import_err, sizeof g.import_err, g.err); g.import_status = st; return; }
    if (J.kind == 2) {
        bbf_scope s2; char *aj; cJSON *a; char asha[65] = "";
        scope(&s2);
        aj = bbf_asset_get_json(store(), &s2, aid, &e);
        a = aj ? cJSON_Parse(aj) : NULL; cpy(asha, sizeof asha, js(a, "sha256")); cJSON_Delete(a); bbf_free(aj);
        data = srt_transcript(J.res, aid, asha, J.lang, g.engine_version);
        if (!data) { g.import_status = BBF_E_FORMAT; cpy(g.import_err, sizeof g.import_err, "the SRT file has no text cues"); return; }
        transcript = cJSON_Parse(data); free(data);
    } else transcript = cJSON_Parse(J.in_text);
    if (!cJSON_IsObject(transcript)) { cJSON_Delete(transcript); g.import_status = BBF_E_FORMAT; return; }
    /* the source transcript, unchanged, as its own document */
    bbf_uuid_v4(tdoc);
    data = doc_data(transcript, SS_TR_KIND, SS_TR_SCHEMA, cid, title);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    st = data ? bbf_entity_create(store(), &sc, "document", tdoc, data, outid, &ref, op, &e) : BBF_E_FORMAT;
    free(data);
    if (st != BBF_OK) { cJSON_Delete(transcript); g.import_status = st; cpy(g.import_err, sizeof g.import_err, e.message); return; }
    /* the project: compose request body with the default selection (the user changes it in the Studio) */
    body = new_body(cJSON_Duplicate(transcript, 1), cid, default_template());
    cJSON_Delete(transcript);
    g_body = body;   /* temporarily, for the digest */
    st = sha_of_transcript();
    g_body = NULL;
    if (st != BBF_OK) { cJSON_Delete(body); g.import_status = st; return; }
    bbf_uuid_v4(pdoc);
    data = doc_data(body, SS_DOC_KIND, SS_DOC_SCHEMA, cid, title);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    st = data ? bbf_entity_create(store(), &sc, "document", pdoc, data, outid, &ref, op, &e) : BBF_E_FORMAT;
    free(data);
    if (st != BBF_OK) { cJSON_Delete(body); g.import_status = st; cpy(g.import_err, sizeof g.import_err, e.message); return; }
    g.import_status = BBF_OK;
    bb_ss_refresh_projects();
    open_body(pdoc, body, ref.rev, ref.sha256, cid, title);
    cpy(g.transcript_doc_id, sizeof g.transcript_doc_id, tdoc);
}

/* ------------------------------------------------------------------ edits */
static void push_undo(void) {
    char *t = print(g_body);
    int i;
    if (!t) return;
    if (g_nundo == BB_SS_UNDO) { free(g_undo[0]); memmove(g_undo, g_undo + 1, sizeof g_undo[0] * (BB_SS_UNDO - 1)); g_nundo--; }
    g_undo[g_nundo++] = t;
    for (i = 0; i < g_nredo; i++) free(g_redo[i]);
    g_nredo = 0;
}
static void edited(void) {
    g.dirty = 1; g.edits++;
    sha_of_transcript();
    mirror_load();
    queue_compose();
    q_preview = 1;
}
static cJSON *word_obj(int i) { return cJSON_GetArrayItem(words_arr(), i); }
/* segments follow their words: bounds and text rebuilt, empty segments removed (ids of the others unchanged) */
static void rebuild_segments(void) {
    cJSON *segs = cJSON_GetObjectItemCaseSensitive(tr(), "segments"), *s, *w;
    int i = 0;
    while ((s = cJSON_GetArrayItem(segs, i)) != NULL) {
        const char *sid = js(s, "id"); long long a = -1, b = 0; char text[10001] = ""; int n = 0;
        cJSON_ArrayForEach(w, words_arr()) {
            if (!js(w, "segment_id") || strcmp(js(w, "segment_id"), sid)) continue;
            if (a < 0 || jll(w, "start_us") < a) a = jll(w, "start_us");
            if (jll(w, "end_us") > b) b = jll(w, "end_us");
            if (n++) strncat(text, " ", sizeof text - strlen(text) - 1);
            strncat(text, js(w, "text"), sizeof text - strlen(text) - 1);
        }
        if (!n) { cJSON_DeleteItemFromArray(segs, i); continue; }
        set_num(s, "start_us", (double)a); set_num(s, "end_us", (double)b); set_str(s, "text", text);
        i++;
    }
}
int bb_ss_select(int i) {
    ss_init();
    if (i < 0 || i >= g.nwords) return BBF_E_ARG;
    g.sel = i;
    g.playhead_us = (g.w[i].start_us + g.w[i].end_us) / 2;
    q_preview = 1;
    return BBF_OK;
}
int bb_ss_seek(long long t) {
    int i;
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (t < 0) t = 0;
    if (t > g.duration_us) t = g.duration_us;
    g.playhead_us = t;
    for (i = 0; i < g.nwords; i++) if (g.w[i].start_us <= t && t <= g.w[i].end_us) { g.sel = i; break; }
    q_preview = 1;
    return BBF_OK;
}
int bb_ss_set_text(int i, const char *text) {
    long cps; char t[804]; size_t a, b;
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords || !text) return BBF_E_ARG;
    a = strspn(text, " \t\r\n");
    cpy(t, sizeof t, text + a);
    b = strlen(t);
    while (b > 0 && strchr(" \t\r\n", t[b - 1])) t[--b] = 0;
    cps = bb_utf8_cps(t);
    if (cps < 1 || cps > 200 || strpbrk(t, "\r\n\t")) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.text_invalid"); return g.timing_status = BBF_E_ARG; }
    if (!strcmp(t, g.w[i].text)) return BBF_OK;
    g.timing_status = 0;
    push_undo();
    set_str(word_obj(i), "text", t);   /* the word keeps its id */
    rebuild_segments();
    edited();
    return BBF_OK;
}
/* per-word timing: start <= end, not before the previous word's end, not after the next word's start (monotonic and
 * non-overlapping); a refused value changes nothing and says why */
int bb_ss_set_timing(int i, long long a, long long b) {
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords) return BBF_E_ARG;
    g.timing_status = BBF_E_ARG;
    if (a < 0 || b < 0) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.negative"); return BBF_E_ARG; }
    if (b < a) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.end_before_start"); return BBF_E_ARG; }
    if (i > 0 && a < g.w[i - 1].end_us) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.overlaps_previous"); return BBF_E_ARG; }
    if (i + 1 < g.nwords && b > g.w[i + 1].start_us) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.overlaps_next"); return BBF_E_ARG; }
    g.timing_status = BBF_OK; g.timing_msg_key[0] = 0;
    if (a == g.w[i].start_us && b == g.w[i].end_us) return BBF_OK;
    push_undo();
    set_num(word_obj(i), "start_us", (double)a);
    set_num(word_obj(i), "end_us", (double)b);
    rebuild_segments();
    edited();
    g.sel = i;
    g.playhead_us = (a + b) / 2;   /* seek to the edited word: the preview shows it at its new time */
    return BBF_OK;
}
int bb_ss_delete_word(int i) {
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords || g.nwords <= 1) return BBF_E_ARG;
    push_undo();
    cJSON_DeleteItemFromArray(words_arr(), i);   /* the other words keep their ids; its overrides become orphans */
    rebuild_segments();
    edited();
    if (g.sel >= g.nwords) g.sel = g.nwords - 1;
    /* the selection moves to the word that took the deleted one's place and the playhead follows it, so the preview
     * never stays on the gap the deleted word left */
    if (g.sel >= 0) g.playhead_us = (g.w[g.sel].start_us + g.w[g.sel].end_us) / 2;
    return BBF_OK;
}
static int restore(char *text /* consumed */) {
    cJSON *b = text ? cJSON_Parse(text) : NULL;
    free(text);
    if (!b) return BBF_E_FORMAT;
    cJSON_Delete(g_body); g_body = b;
    g.dirty = 1;
    mirror_load();
    if (g.sel >= g.nwords) g.sel = g.nwords - 1;
    {   int i, inside = 0;   /* an undone/redone deletion must not leave the playhead on a gap: follow the selection */
        for (i = 0; i < g.nwords; i++) if (g.w[i].start_us <= g.playhead_us && g.playhead_us <= g.w[i].end_us) { inside = 1; break; }
        if (!inside && g.sel >= 0) g.playhead_us = (g.w[g.sel].start_us + g.w[g.sel].end_us) / 2; }
    queue_compose(); q_preview = 1;
    return BBF_OK;
}
int bb_ss_undo(void) {
    char *cur;
    ss_init();
    if (!g_body || !g_nundo) return BBF_E_STATE;
    cur = print(g_body);
    if (g_nredo < BB_SS_UNDO && cur) g_redo[g_nredo++] = cur; else free(cur);
    g.undos++;
    return restore(g_undo[--g_nundo]);
}
int bb_ss_redo(void) {
    char *cur;
    ss_init();
    if (!g_body || !g_nredo) return BBF_E_STATE;
    cur = print(g_body);
    if (g_nundo < BB_SS_UNDO && cur) g_undo[g_nundo++] = cur; else free(cur);
    g.redos++;
    return restore(g_redo[--g_nredo]);
}
/* ---- semantic: provider and manual overrides */
int bb_ss_set_provider_rules(int on) {
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if ((on != 0) == g.provider_rules) return BBF_OK;
    push_undo();
    set_str(sem(), "provider", on ? "rules" : "off");
    edited();
    return BBF_OK;
}
static void ov_remove(const char *wid, const char *field) {
    cJSON *a = cJSON_GetObjectItemCaseSensitive(sem(), "overrides"), *x; int i = 0;
    while ((x = cJSON_GetArrayItem(a, i)) != NULL) {
        if (js(x, "word_id") && !strcmp(js(x, "word_id"), wid) && js(x, "field") && !strcmp(js(x, "field"), field)) { cJSON_DeleteItemFromArray(a, i); continue; }
        i++;
    }
}
static void ov_add(const char *wid, const char *field, cJSON *value) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "word_id", wid); cJSON_AddStringToObject(o, "field", field);
    cJSON_AddItemToObject(o, "value", value); cJSON_AddBoolToObject(o, "approved", 1);
    cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(sem(), "overrides"), o);
}
/* "Emphasise" / "Do not emphasise" are one user decision recorded as two field overrides (highlight + emphasis) */
int bb_ss_set_override_highlight(int i, int v) {
    char wid[16];
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords) return BBF_E_ARG;
    cpy(wid, sizeof wid, g.w[i].id);
    push_undo();
    ov_remove(wid, "highlight"); ov_remove(wid, "emphasis");
    if (v >= 0) { ov_add(wid, "highlight", cJSON_CreateBool(v)); ov_add(wid, "emphasis", cJSON_CreateNumber(v ? 1.0 : 0.0)); }
    edited();
    return BBF_OK;
}
int bb_ss_set_override_break(int i, int v) {
    char wid[16];
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords) return BBF_E_ARG;
    cpy(wid, sizeof wid, g.w[i].id);
    push_undo();
    ov_remove(wid, "break_after");
    if (v >= 0) ov_add(wid, "break_after", cJSON_CreateBool(v));
    edited();
    return BBF_OK;
}
int bb_ss_drop_orphans(void) {
    cJSON *a, *x; int i = 0, n = 0;
    ss_init();
    if (!g_body || !g.norphans) return BBF_OK;
    push_undo();
    a = cJSON_GetObjectItemCaseSensitive(sem(), "overrides");
    while ((x = cJSON_GetArrayItem(a, i)) != NULL) {
        if (word_index(js(x, "word_id")) < 0) { cJSON_DeleteItemFromArray(a, i); n++; continue; }
        i++;
    }
    (void)n;
    edited();
    return BBF_OK;
}
int bb_ss_reanalyse(void) { ss_init(); if (!g_body) return BBF_E_STATE; queue_compose(); q_preview = 1; return BBF_OK; }
/* ---- style */
int bb_ss_set_template(int k) {
    cJSON *sr;
    ss_init();
    if (!g_body || k < 0 || k >= g.ntpl) return BBF_E_ARG;
    push_undo();
    sr = style_ref();
    set_str(sr, "template_id", g.tpl[k].id); set_str(sr, "template_version", g.tpl[k].version); set_str(sr, "template_sha256", g.tpl[k].sha);
    set_item(sr, "params", cJSON_CreateObject());   /* parameters belong to the template they were set for */
    edited();
    return BBF_OK;
}
int bb_ss_set_active_color(const char *hex) {
    cJSON *p; char c[16] = "";
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (g.pin_index < 0 || !g.tpl[g.pin_index].active_param[0]) return BBF_E_UNSUPPORTED;
    if (hex && hex[0]) { cpy(c, sizeof c, hex); lower(c); if (!color_ok(c)) return BBF_E_ARG; }
    if (!strcmp(c, g.active_color)) return BBF_OK;
    push_undo();
    p = cJSON_CreateObject();
    if (c[0]) cJSON_AddStringToObject(p, g.tpl[g.pin_index].active_param, c);
    set_item(style_ref(), "params", p);
    edited();
    return BBF_OK;
}
int bb_ss_set_emphasis(int mode, const char *hex) {
    cJSON *st; char c[16] = "";
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (mode == BB_EMPH_COLOR) { cpy(c, sizeof c, hex); lower(c); if (!color_ok(c)) return BBF_E_ARG; }
    if (mode == g.emph_mode && (mode != BB_EMPH_COLOR || !strcmp(c, g.emph_color))) return BBF_OK;
    push_undo();
    st = style();
    cJSON_DeleteItemFromObjectCaseSensitive(st, "highlight");
    if (mode == BB_EMPH_OFF) cJSON_AddNullToObject(st, "highlight");
    else if (mode == BB_EMPH_COLOR) cJSON_AddStringToObject(st, "highlight", c);
    edited();
    return BBF_OK;
}
int bb_ss_set_style(double size, const char *fill, int outline_on, const char *anchor) {
    cJSON *st; char f[16] = "";
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (size < 4 || size > 512) return BBF_E_ARG;
    if (fill && fill[0]) { cpy(f, sizeof f, fill); lower(f); if (!color_ok(f)) return BBF_E_ARG; }
    if (anchor && strcmp(anchor, "bottom_center") && strcmp(anchor, "center") && strcmp(anchor, "top_center")) return BBF_E_ARG;
    push_undo();
    st = style();
    set_num(st, "font_size_px", size);
    if (f[0]) set_str(st, "fill", f);
    if (outline_on) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "color", "#000000cc"); cJSON_AddNumberToObject(o, "width_px", 4); set_item(st, "outline", o); }
    else set_item(st, "outline", cJSON_CreateNull());
    if (anchor) set_str(st, "anchor", anchor);
    edited();
    return BBF_OK;
}
int bb_ss_refresh_catalog(void) { ss_init(); q_catalog = 1; return BBF_OK; }
/* ---- preview / export */
int bb_ss_preview(void) { ss_init(); if (!g_body) return BBF_E_STATE; q_preview = 1; return BBF_OK; }
void bb_ss_preview_size(int w, int h) { if (w >= 16 && h >= 16 && w <= 2160 && h <= 3840) { pv_want_w = w; pv_want_h = h; } }
int bb_ss_export(int fmt) {
    ss_init();
    if (!g_body || fmt < 0 || fmt >= BB_FMT_COUNT) return BBF_E_ARG;
    q_export = fmt;
    g.exp_status[fmt] = 0;
    return BBF_OK;
}
void bb_ss_set_export_dir(const char *dir) { ss_init(); cpy(g.export_dir, sizeof g.export_dir, dir); }
char *bb_ss_document_json(void) { char *t = g_doc ? cJSON_PrintUnformatted(g_doc) : NULL, *r = t ? dup(t) : NULL; cJSON_free(t); return r; }
char *bb_ss_body_json(void) { return g_body ? print(g_body) : NULL; }
const char *bb_ss_preview_path(void) { return g_pv_path; }

/* ------------------------------------------------------------------ job completion (UI thread) */
static void parse_orphans(const char *msg) {
    const char *p = msg ? strstr(msg, "overrides ") : NULL;
    int a = 0, b = 0, c = 0;
    g.engine_applied = g.engine_orphans = 0;
    if (p && sscanf(p, "overrides %d applied %d orphan", &a, &b) == 2) { g.engine_applied = a; g.engine_orphans = b; }
    (void)c;
}
static void complete(void *ui) {
    int op = J.op;
    g.busy = 0; g.busy_what = NULL;
    switch (op) {
    case J_COMPOSE:
        g.composes++;
        g.compose_status = J.st;
        cpy(g.compose_msg, sizeof g.compose_msg, J.msg);
        if (J.st == BBF_OK && J.res) {   /* the newest finished analysis (a later edit queues the next one) */
            cJSON *r = cJSON_Parse(J.res);
            cJSON *doc = cJSON_DetachItemFromObjectCaseSensitive(r, "output");
            cJSON_Delete(r);
            if (doc) {
                cJSON_Delete(g_doc); g_doc = doc;
                g.doc_seq++;
                parse_orphans(J.msg);
                doc_mirror(g_doc, 0);
                if (J.res2 && J.st2 == BBF_OK) { cJSON *r2 = cJSON_Parse(J.res2); doc_mirror(cJSON_GetObjectItemCaseSensitive(r2, "output"), 1); cJSON_Delete(r2); }
                else { int i; for (i = 0; i < g.nwords; i++) { g.w[i].rules_emphasis = g.w[i].emphasis; g.w[i].rules_highlight = g.w[i].highlight; } }
                q_preview = 1;
            }
        } else { g.last_status = J.st; cpy(g.err, sizeof g.err, J.msg); }
        break;
    case J_PREVIEW:
        g.previews++;
        g.preview_status = J.st;
        if (J.st == BBF_OK) {
            int w = 0, h = 0;
            cpy(g_pv_path, sizeof g_pv_path, J.path); g_pv_reload_failed = 0;
            cpy(g.pv_sha, sizeof g.pv_sha, J.file_sha);
            g.pv_at_us = J.at_us; g.pv_doc_seq = J.seq;
            if (ui) {
                cui_texture t = cui_image_load((cui_ctx *)ui, J.path, &w, &h);
                if (t) { if (g.pv_tex) cui_image_destroy((cui_ctx *)ui, (cui_texture)g.pv_tex); g.pv_tex = (uint64_t)t; }
            } else { w = pv_want_w; h = pv_want_h; }
            g.pv_w = w; g.pv_h = h;
        } else {
            cpy(g.err, sizeof g.err, J.msg);
            if (J.st == BBF_E_NOT_FOUND || J.st == BBF_E_VERIFY) q_catalog = 1;   /* re-read what is installed now */
        }
        break;
    case J_SPOT:
        g.spot_status[J.fmt] = J.st;
        if (J.st == BBF_OK) {
            int w = 0, h = 0;
            cpy(g_spot_path[J.fmt], sizeof g_spot_path[J.fmt], J.path);
            g.spot_at_us[J.fmt] = J.at_us; g.spot_seq[J.fmt] = J.seq;
            if (ui) {
                cui_texture t = cui_image_load((cui_ctx *)ui, J.path, &w, &h);
                if (t) { if (g.spot_tex[J.fmt]) cui_image_destroy((cui_ctx *)ui, (cui_texture)g.spot_tex[J.fmt]); g.spot_tex[J.fmt] = (uint64_t)t; }
            }
        }
        if (J.fmt >= 2) g.spot_running = 0;
        break;
    case J_EXPORT:
        g.exp_status[J.fmt] = J.st;
        if (J.st == BBF_OK) {
            cJSON *r = J.res ? cJSON_Parse(J.res) : NULL; char aid[37];
            g.exp_cues[J.fmt] = (int)jn(cJSON_GetObjectItemCaseSensitive(r, "output"), "cue_count", 0);
            cJSON_Delete(r);
            cpy(g.exp_path[J.fmt], sizeof g.exp_path[J.fmt], J.path);
            cpy(g.exp_sha[J.fmt], sizeof g.exp_sha[J.fmt], J.file_sha);
            register_asset(g.content_id, "subtitle_export", J.path, aid);
        } else cpy(g.err, sizeof g.err, J.msg);
        break;
    case J_IMPORT:
        if (J.st == BBF_OK) import_complete();
        else { g.import_status = J.st; cpy(g.import_err, sizeof g.import_err, J.msg[0] ? J.msg : J.err); }
        break;
    case J_CATALOG:
        g.catalog_status = J.st;
        if (J.st == BBF_OK) g.catalog_status = catalog_parse(J.out);
        else { g.ntpl = 0; cpy(g.err, sizeof g.err, J.err); }
        pin_refresh();
        break;
    case J_INSTALL:
        g.install_running = 0;
        g.install_status = J.st;
        if (J.st != BBF_OK) cpy(g.err, sizeof g.err, J.err);
        g_engine_checked = 0;
        q_catalog = 1;
        break;
    default: break;
    }
    bbf_free(J.res); bbf_free(J.res2); J.res = J.res2 = NULL;
    free(J.req); free(J.req2); J.req = J.req2 = NULL;
    free(J.out); J.out = NULL;
    free(J.in_text); J.in_text = NULL;
    bbf_job_release(J.j); J.j = NULL; J.op = J_NONE;
}

/* ------------------------------------------------------------------ engine resolution (UI thread) */
static void eng_trust(void) {
#if defined(BB_ENG_SUBTITLE_STUDIO)
    char k[1024], p[1200], *txt = NULL; size_t n = 0; cJSON *d; bbf_error e;
    if (!pm()) return;
    kit_dir(k, sizeof k);
    snprintf(p, sizeof p, "%s/test_key.json", k);
    if (bbf_read_file(p, &txt, &n) != BBF_OK) return;
    d = cJSON_Parse(txt); bbf_free(txt);
    memset(&e, 0, sizeof e);
    if (js(d, "key_id") && js(d, "public_key")) bbf_pkg_trust_add(pm(), js(d, "key_id"), js(d, "public_key"), "native,data", &e);
    cJSON_Delete(d);
#endif
}
static void engine_resolve(void) {
    bbf_error e; bbf_mod_info mi; char ver[64] = ""; bbf_module_inst *inst = NULL; const void *t;
    memset(&e, 0, sizeof e);
    g_engine_ok = 0;
    if (!g_host || !pm()) { g.state = BB_SS_NO_HOST; return; }
    eng_trust();
    if (bbf_pkg_active(pm(), SS_MODULE, ver, sizeof ver, NULL, 0) != 1) { g.state = BB_SS_NOT_INSTALLED; return; }
    cpy(g.engine_version, sizeof g.engine_version, ver);
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(g_host, SS_MODULE, &mi) == BBF_E_NOT_FOUND) bbf_host_declare(g_host, SS_MODULE, SS_MODULE, NULL);
    t = bbf_host_require(g_host, SS_CAP, &inst, &e);
    if (!t) {
        g.state = BB_SS_ENGINE_UNAVAILABLE;
        g.last_status = e.code ? e.code : BBF_E_UNAVAILABLE;
        cpy(g.err, sizeof g.err, e.message);
        return;
    }
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(g_host, SS_MODULE, &mi) == BBF_OK) g_loads = mi.loads;
    g_engine_ok = 1;
    if (g.state < BB_SS_NO_WORKSPACE || g.state == BB_SS_ENGINE_UNAVAILABLE) g.state = BB_SS_LIST;
    q_catalog = 1;
}

/* ------------------------------------------------------------------ scheduler */
static void schedule(void) {
    if (J.op != J_NONE) return;
    if (q_install) {
        q_install = 0;
        if (!pm()) return;
        J.pm = pm();
        kit_dir(J.kit, sizeof J.kit);
        g.install_running = 1;
        if (submit(J_INSTALL, "Subtitle Studio: install engineering packages", "ss.busy.install") != BBF_OK) { g.install_running = 0; g.install_status = g.last_status; }
        return;
    }
    if (!g_engine_ok) return;
    if (q_catalog) {
        q_catalog = 0;
        J.pm = pm();
        submit(J_CATALOG, "Subtitle Studio: template catalog", "ss.busy.catalog");
        return;
    }
    if (q_import_path) {
        char *path = q_import_path; size_t n = 0; char *txt = NULL; bbf_error e;
        q_import_path = NULL;
        memset(&e, 0, sizeof e);
        cpy(J.path2, sizeof J.path2, path);
        if (bbf_path_is_local(path, &e) != BBF_OK) { g.import_status = BBF_E_FORBIDDEN; cpy(g.import_err, sizeof g.import_err, e.message); free(path); return; }
        if (ends_with(path, ".srt")) {
            cJSON *in = cJSON_CreateObject(), *src; char h[37];
            /* language of the imported text: Persian when the file holds Arabic-script letters (U+0600..U+06FF) */
            const char *lang = "en";
            if (bbf_read_file(path, &txt, &n) == BBF_OK) { size_t i; for (i = 0; i + 1 < n; i++) if (((unsigned char)txt[i] == 0xD8 || (unsigned char)txt[i] == 0xD9 || (unsigned char)txt[i] == 0xDA || (unsigned char)txt[i] == 0xDB)) { lang = "fa"; break; } bbf_free(txt); }
            else { g.import_status = BBF_E_NOT_FOUND; cpy(g.import_err, sizeof g.import_err, path); free(path); return; }
            bbf_uuid_v4(h);
            cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_import_request.v1");
            src = cJSON_AddObjectToObject(in, "source");
            cJSON_AddStringToObject(src, "handle", h); cJSON_AddStringToObject(src, "display_name", "captions.srt");
            cJSON_AddStringToObject(in, "encoding", "auto");
            cJSON_AddStringToObject(in, "language", lang);
            cpy(J.lang, sizeof J.lang, lang);
            J.kind = 2; g.import_kind = 2;
            cpy(J.path, sizeof J.path, path);
            J.req = envelope("import_srt", in);
        } else {
            /* a blueberry.transcript.v1 document: the engine's own compose is the validation (the same request the
             * project will make), so nothing is stored unless the transcript is accepted */
            cJSON *t, *b;
            if (bbf_read_file(path, &txt, &n) != BBF_OK || n > SS_MAX_FILE) { if (txt) bbf_free(txt); g.import_status = BBF_E_NOT_FOUND; cpy(g.import_err, sizeof g.import_err, path); free(path); return; }
            J.in_text = dup(txt); bbf_free(txt);
            t = cJSON_Parse(J.in_text);
            if (!cJSON_IsObject(t) || !js(t, "schema") || strcmp(js(t, "schema"), SS_TR_SCHEMA)) {
                cJSON_Delete(t); free(J.in_text); J.in_text = NULL; g.import_status = BBF_E_FORMAT; cpy(g.import_err, sizeof g.import_err, "not a blueberry.transcript.v1 document"); free(path); return;
            }
            b = new_body(t, "00000000-0000-4000-8000-000000000000", default_template());
            {   cJSON *keep = g_body; g_body = b; sha_of_transcript(); J.req = compose_request(1); g_body = keep; }
            cJSON_Delete(b);
            J.kind = 1; g.import_kind = 1;
        }
        free(path);
        submit(J_IMPORT, "Subtitle Studio: import", "ss.busy.import");
        return;
    }
    if (!g_body) return;
    if (q_compose) {
        q_compose = 0;
        sha_of_transcript();
        J.req = compose_request(1);
        J.req2 = g.noverrides > 0 ? compose_request(0) : NULL;   /* Rules baseline: what Rules alone decides */
        J.seq = g.doc_seq + 1;
        submit(J_COMPOSE, "Subtitle Studio: compose (Rules analysis)", "ss.busy.compose");
        return;
    }
    if (q_export >= 0 && g_doc) {
        static const char *const OP[] = { "export_srt", "export_ass", "export_vtt" };
        static const char *const SC[] = { "blueberry.subtitle_export_srt_request.v1", "blueberry.subtitle_export_ass_request.v1", "blueberry.subtitle_export_vtt_request.v1" };
        static const char *const EXT[] = { "srt", "ass", "vtt" };
        int f = q_export; cJSON *in, *o; char h[37], dir[1024], name[300]; size_t i; bbf_error e;
        q_export = -1;
        if (g.export_dir[0]) cpy(dir, sizeof dir, g.export_dir); else if (ws_dir(dir, sizeof dir, "exports")) { g.exp_status[f] = BBF_E_UNAVAILABLE; return; }
        bbf_mkdirs(dir);
        cpy(name, sizeof name, g.title[0] ? g.title : "subtitles");
        for (i = 0; name[i]; i++) if (strchr("<>:\"/\\|?*", name[i]) || (unsigned char)name[i] < 32) name[i] = '_';
        if (snprintf(J.path, sizeof J.path, "%s/%s.%s", dir, name, EXT[f]) >= (int)sizeof J.path) { g.exp_status[f] = BBF_E_ARG; cpy(g.err, sizeof g.err, "export path too long"); return; }
        memset(&e, 0, sizeof e);
        if (bbf_path_is_local(J.path, &e) != BBF_OK) { g.exp_status[f] = BBF_E_FORBIDDEN; cpy(g.err, sizeof g.err, e.message); return; }
        bbf_uuid_v4(h);
        in = cJSON_CreateObject();
        cJSON_AddStringToObject(in, "schema", SC[f]);
        cJSON_AddItemToObject(in, "document", cJSON_Duplicate(g_doc, 1));
        o = cJSON_AddObjectToObject(in, "output");
        cJSON_AddStringToObject(o, "kind", "local_file"); snprintf(name, sizeof name, "captions.%s", EXT[f]);
        cJSON_AddStringToObject(o, "display_name", name); cJSON_AddStringToObject(o, "handle", h);
        J.req = envelope(OP[f], in);
        J.fmt = f;
        submit(J_EXPORT, "Subtitle Studio: export", "ss.busy.export");
        return;
    }
    if (q_preview && g_doc) {
        cJSON *in, *o; char h[37], dir[1024]; static unsigned n;
        q_preview = 0;
        if (ws_dir(dir, sizeof dir, "preview")) { g.preview_status = BBF_E_UNAVAILABLE; return; }
        snprintf(J.path, sizeof J.path, "%s/preview-%u.png", dir, (++n) % 4);
        bbf_uuid_v4(h);
        in = cJSON_CreateObject();
        cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_preview_request.v1");
        cJSON_AddItemToObject(in, "document", cJSON_Duplicate(g_doc, 1));
        cJSON_AddNumberToObject(in, "at_us", (double)g.playhead_us);
        cJSON_AddNumberToObject(in, "width", pv_want_w); cJSON_AddNumberToObject(in, "height", pv_want_h);
        o = cJSON_AddObjectToObject(in, "output");
        cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", "preview.png"); cJSON_AddStringToObject(o, "handle", h);
        J.req = envelope("render_preview", in);
        J.at_us = g.playhead_us; J.seq = g.doc_seq;
        submit(J_PREVIEW, "Subtitle Studio: preview", "ss.busy.preview");
        return;
    }
    if (q_spot >= 0 && q_spot < 3 && g_doc && g.ncues > 0) {
        /* SUB-04 spot check: the same render_preview at the middle of the first, the middle and the last cue */
        cJSON *in, *o; char h[37], dir[1024]; int k = q_spot; long long at;
        const bb_ss_cue *q = &g.cue[k == 0 ? 0 : k == 1 ? g.ncues / 2 : g.ncues - 1];
        q_spot = k + 1 < 3 ? k + 1 : -1;
        if (ws_dir(dir, sizeof dir, "preview")) { g.spot_status[k] = BBF_E_UNAVAILABLE; g.spot_running = q_spot >= 0; return; }
        at = k == 1 ? g.duration_us / 2 : (q->start_us + q->end_us) / 2;   /* middle: the middle of the timeline */
        snprintf(J.path, sizeof J.path, "%s/spot-%d.png", dir, k);
        bbf_uuid_v4(h);
        in = cJSON_CreateObject();
        cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_preview_request.v1");
        cJSON_AddItemToObject(in, "document", cJSON_Duplicate(g_doc, 1));
        cJSON_AddNumberToObject(in, "at_us", (double)at);
        cJSON_AddNumberToObject(in, "width", 270); cJSON_AddNumberToObject(in, "height", 480);
        o = cJSON_AddObjectToObject(in, "output");
        cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", "spot.png"); cJSON_AddStringToObject(o, "handle", h);
        J.req = envelope("render_preview", in);
        J.at_us = at; J.seq = g.doc_seq; J.fmt = k;
        submit(J_SPOT, "Subtitle Studio: spot check", "ss.busy.preview");
        return;
    }
}
int bb_ss_spot_check(void) {
    ss_init();
    if (!g_doc || g.ncues <= 0) return BBF_E_STATE;
    if (g.spot_running) return BBF_E_BUSY;
    q_spot = 0; g.spot_running = 1;
    return BBF_OK;
}

int bb_ss_poll(void *ui, void *host, void *jobs) {
    const bbf_ui_context *c;
    ss_init();
    g_host = (bbf_host *)host;
    g_jobs = (bbf_jobs *)jobs;
    if (J.op != J_NONE && J.j && bbf_job_done(J.j)) complete(ui);
    /* a new UI context (the shell was recreated, e.g. a real window after the headless one) has no texture for the last
     * frame the engine rendered: load it again from the rendered file instead of showing an empty preview */
    if (ui && !g.pv_tex && !g_pv_reload_failed && g.preview_status == BBF_OK && g_pv_path[0]) {
        int w = 0, h = 0; cui_texture t = cui_image_load((cui_ctx *)ui, g_pv_path, &w, &h);
        if (t) { g.pv_tex = (uint64_t)t; g.pv_w = w; g.pv_h = h; } else g_pv_reload_failed = 1;
    }
    if (ui) { int k; for (k = 0; k < 3; k++) if (!g.spot_tex[k] && g.spot_status[k] == BBF_OK && g_spot_path[k][0]) {
        int w = 0, h = 0; cui_texture t = cui_image_load((cui_ctx *)ui, g_spot_path[k], &w, &h);
        if (t) g.spot_tex[k] = (uint64_t)t; else g.spot_status[k] = BBF_E_IO; } }
    c = ctx();
    /* the live context changed (workspace switch / close, registry restore): nothing of the old scope survives */
    if ((c != NULL) != g_ctx_have || (c && (c->generation != g_ctx_gen || strcmp(g_ws, c->scope.workspace_id) || strcmp(g_brand, c->scope.brand_id)))) {
        int scope_changed = !c || strcmp(g_ws, c->scope.workspace_id) || strcmp(g_brand, c->scope.brand_id);
        g_ctx_have = c != NULL;
        g_ctx_gen = c ? c->generation : 0;
        cpy(g_ws, sizeof g_ws, c ? c->scope.workspace_id : "");
        cpy(g_brand, sizeof g_brand, c ? c->scope.brand_id : "");
        if (scope_changed && J.op == J_NONE) { project_clear(); if (g.state == BB_SS_READY) g.state = BB_SS_LIST; }
        g_engine_checked = 0;
        g.nproj = 0; g.proj_status = 0;
    }
    if (!g_engine_checked && J.op == J_NONE) {
        g_engine_checked = 1;
        engine_resolve();
        if (g_engine_ok && scope(&(bbf_scope){ 0 }) == 0) bb_ss_refresh_projects();
    }
    if (g_engine_ok && g_host) {   /* the module generation must still be the one resolved */
        bbf_mod_info mi; BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        if (bbf_host_info_by_id(g_host, SS_MODULE, &mi) != BBF_OK || !bbf_host_is_loaded(g_host, SS_MODULE) || mi.loads != g_loads) {
            if (J.op == J_NONE) { g_engine_ok = 0; g_engine_checked = 0; }
        }
    }
    if (g_engine_ok) {
        bbf_scope sc;
        if (scope(&sc)) { if (!g_body) g.state = BB_SS_NO_WORKSPACE; }
        else if (g.state == BB_SS_NO_WORKSPACE) { g.state = BB_SS_LIST; bb_ss_refresh_projects(); }
        if (!g_body && g.state == BB_SS_READY) g.state = BB_SS_LIST;
    }
    schedule();
    return bb_ss_pending();
}
/* diagnostic for the functional suite: what keeps the Studio busy (printed when a wait times out) */
int bb_ss_pending(void) { return J.op != J_NONE || q_compose || (q_preview && g_doc) || q_catalog || q_install || q_import_path || q_export >= 0 || (q_spot >= 0 && g_doc); }
int bb_ss_install_engineering(void) {
    ss_init();
#if defined(BB_ENG_SUBTITLE_STUDIO)
    if (!pm()) return BBF_E_UNAVAILABLE;
    if (g.install_running) return BBF_E_BUSY;
    q_install = 1;
    g.install_status = 0;
    return BBF_OK;
#else
    return BBF_E_UNSUPPORTED;
#endif
}
int bb_ss_wait_idle(void *ui, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    while (bb_ss_poll(ui, g_host, g_jobs)) {
        if (bbf_now() > until) return 0;
        bbf_sleep_ms(5);
    }
    return 1;
}
int bb_ss_quiesce(int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    q_compose = q_preview = q_catalog = q_install = 0; q_export = -1;
    free(q_import_path); q_import_path = NULL;
    while (J.op != J_NONE) {
        if (J.j && bbf_job_done(J.j)) { complete(NULL); continue; }
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_sleep_ms(5);
    }
    return BBF_OK;
}
void bb_ss_forget_textures(void) { g.pv_tex = 0; memset(g.spot_tex, 0, sizeof g.spot_tex); }
