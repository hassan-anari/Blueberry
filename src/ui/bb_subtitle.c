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
/* D-SS-02 (PROPOSED, pending formal admission with D-SS-01; nothing admitted here): a project whose single document would
 * exceed entity.snapshot_max_bytes keeps its edited transcript as range parts (Media TRANSCRIPT_PARTS_PROPOSAL) and its
 * project document holds the compose input without the transcript body plus the verified part list */
#define SS_PROJ_SCHEMA "blueberry.subtitle_project.v1"
#define SS_ENTITY_MAX 262144u        /* limits.v1 entity.snapshot_max_bytes default (storage enforces the same value) */
#define SS_TR_KIND "transcript"
#define SS_TR_SCHEMA "blueberry.transcript.v1"
#define SS_MAX_FILE (32u * 1024u * 1024u)

static bb_ss g;
static int g_init;
static int g_wcap, g_ccap;               /* capacity of g.w / g.cue (grown on demand) */

static bbf_host *g_host;
static bbf_jobs *g_jobs;
static int g_engine_ok;                  /* subtitle@1 resolved through the host (provider loaded) */
static int g_engine_checked;
static int g_loads;
static uint64_t g_ctx_gen;
static int g_ctx_have;
static char g_ws[37], g_brand[37];

static cJSON *g_body;                    /* the open project: SubtitleComposeInput (owned) */
static cJSON *g_doc;                     /* the last composed SubtitleDocument (owned) */
static char *g_undo[BB_SS_UNDO], *g_redo[BB_SS_UNDO];
static int g_nundo, g_nredo;
/* range parts the open project was read from / last saved as (D-SS-02): exact bases for the next save */
typedef struct ss_part { char id[37]; long long rev; char sha[65]; } ss_part;
static ss_part g_parts[BB_SS_PARTS_MAX];
static int g_nparts;
static cJSON *g_outline_prev;            /* the project's outline object while the outline is switched off (restored when on) */
static char g_pv_path[1200];
static int g_pv_reload_failed;           /* the last frame could not be reloaded into a new UI context: do not retry every frame */

/* queued requests (each runs as one host job, one at a time) */
static int q_compose, q_preview, q_catalog, q_install, q_export = -1;
static int q_spot = -1;                 /* SUB-04 spot check: next frame index (0 beginning, 1 middle, 2 end), -1 none */
static char g_spot_path[3][1200];
static char *q_import_path;              /* owned */
static int pv_want_w = 540, pv_want_h = 960;

enum { J_NONE = 0, J_COMPOSE, J_PREVIEW, J_EXPORT, J_IMPORT, J_CATALOG, J_INSTALL, J_SPOT, J_TPLPV };
/* cached template sample frames (M1/O3): one engine render_preview per installed template, cached by identity */
static int q_tplpv = -1;
static uint64_t g_tplpv_tex[BB_SS_MAX_TPL];
#define TPV_PENDING 1                    /* not rendered yet (BBF_OK is 0) */
static int g_tplpv_st[BB_SS_MAX_TPL];           /* TPV_PENDING, BBF_OK rendered/cached, < 0 failed */
static char g_tplpv_path[BB_SS_MAX_TPL][1200];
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
    g.w = NULL; g.cue = NULL; g_wcap = g_ccap = 0;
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
/* the mirror holds every word of the body (never a silent prefix): grown to the body's size */
static int grow(void **p, int *cap, int need, size_t elem) {
    void *n; int c = *cap ? *cap : 256;
    if (need <= *cap) return 0;
    while (c < need) c *= 2;
    n = realloc(*p, (size_t)c * elem);
    if (!n) return -1;
    *p = n; *cap = c;
    return 0;
}
static void mirror_load(void) {
    const cJSON *x, *ovs, *st, *sr;
    int i, n;
    g.nwords = 0; g.ncues = 0; g.noverrides = 0; g.norphans = 0;
    if (!g_body) return;
    n = cJSON_GetArraySize(words_arr());
    if (n > BB_SS_MAX_WORDS || grow((void **)&g.w, &g_wcap, n, sizeof *g.w)) { g.last_status = BBF_E_INTERNAL; return; }
    cJSON_ArrayForEach(x, words_arr()) {
        bb_ss_word *w;
        const cJSON *c;
        w = &g.w[g.nwords++];
        memset(w, 0, sizeof *w);
        cpy(w->id, sizeof w->id, js(x, "id")); cpy(w->seg, sizeof w->seg, js(x, "segment_id"));
        w->text = js(x, "text") ? js(x, "text") : "";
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
    g.outline_on = cJSON_IsObject(x) || (!x && g.pin_index >= 0 && g.tpl[g.pin_index].has_stroke);   /* absent: the template's stroke */
    g.outline_px = cJSON_IsObject(x) ? jn(x, "width_px", 4) : 0;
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
    x = cJSON_GetObjectItemCaseSensitive(st, "outline");
    g.outline_on = cJSON_IsObject(x) || (!x && g.pin_index >= 0 && g.tpl[g.pin_index].has_stroke);
    g.can_undo = g_nundo > 0; g.can_redo = g_nredo > 0;
    g.undo_depth = g_nundo; g.redo_depth = g_nredo;
}
/* the composed document -> cues and per-word emphasis */
static void doc_mirror(const cJSON *doc, int rules_only) {
    const cJSON *c, *w;
    int ci = 0;
    if (!rules_only) { g.ncues = 0; if (grow((void **)&g.cue, &g_ccap, cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(doc, "cues")), sizeof *g.cue)) return; }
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
        cpy(t->def_fill, sizeof t->def_fill, js(x, "def_fill")); t->def_size = jn(x, "def_size", 0); t->def_weight = (int)jn(x, "def_weight", 700);
        t->has_stroke = (int)jn(x, "has_stroke", 0); t->has_shadow = (int)jn(x, "has_shadow", 0); t->has_background = (int)jn(x, "has_background", 0);
        cpy(t->desc_en, sizeof t->desc_en, js(x, "desc_en")); cpy(t->desc_fa, sizeof t->desc_fa, js(x, "desc_fa"));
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
        x = cJSON_GetObjectItemCaseSensitive(t, "description");
        cJSON_AddStringToObject(row, "desc_en", js(x, "en") ? js(x, "en") : "");
        cJSON_AddStringToObject(row, "desc_fa", js(x, "fa") ? js(x, "fa") : (js(x, "en") ? js(x, "en") : ""));
        {   /* the template's own look: base fill (#rrggbb[aa] -> #rrggbbaa lowercase), relative size, font weight */
            const cJSON *sty = cJSON_GetObjectItemCaseSensitive(t, "style"), *ty = cJSON_GetObjectItemCaseSensitive(t, "typography");
            const char *fl = js(sty, "fill"); char c[16] = "#ffffffff"; int wgt = 700; const cJSON *fo = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(t, "fonts"), 0);
            const char *ff = js(fo, "file");
            if (fl && fl[0] == '#' && (strlen(fl) == 7 || strlen(fl) == 9)) { snprintf(c, sizeof c, "%s%s", fl, strlen(fl) == 7 ? "ff" : ""); lower(c); }
            if (!color_ok(c)) cpy(c, sizeof c, "#ffffffff");
            cJSON_AddStringToObject(row, "def_fill", c);
            cJSON_AddNumberToObject(row, "def_size", jn(ty, "size", 0));
            if (ff) { if (strstr(ff, "-Black")) wgt = 900; else if (strstr(ff, "-ExtraBold")) wgt = 800; else if (strstr(ff, "-SemiBold")) wgt = 600;
                      else if (strstr(ff, "-Bold")) wgt = 700; else if (strstr(ff, "-Medium")) wgt = 500; else if (strstr(ff, "-Regular")) wgt = 400; }
            cJSON_AddNumberToObject(row, "def_weight", wgt);
            cJSON_AddNumberToObject(row, "has_stroke", js(sty, "stroke") && jn(sty, "stroke_width", 0) > 0 ? 1 : 0);
            cJSON_AddNumberToObject(row, "has_shadow", cJSON_GetObjectItemCaseSensitive(sty, "shadow") ? 1 : 0);
            cJSON_AddNumberToObject(row, "has_background", cJSON_GetObjectItemCaseSensitive(t, "background") && js(cJSON_GetObjectItemCaseSensitive(t, "background"), "type") && strcmp(js(cJSON_GetObjectItemCaseSensitive(t, "background"), "type"), "none") ? 1 : 0); }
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
    case J_TPLPV:   /* compose the fixed sample with the template, then render one frame of it (both through the host) */
        remove(jb->path);
        jb->st = engine_call(jb->host, jb->req, NULL, &jb->res, jb->msg, sizeof jb->msg);
        if (jb->st == BBF_OK) {
            cJSON *r = cJSON_Parse(jb->res), *in = cJSON_CreateObject(), *o; char h[37];
            bbf_uuid_v4(h);
            cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_preview_request.v1");
            cJSON_AddItemToObject(in, "document", cJSON_DetachItemFromObjectCaseSensitive(r, "output"));
            cJSON_AddNumberToObject(in, "at_us", (double)jb->at_us);
            cJSON_AddNumberToObject(in, "width", 270); cJSON_AddNumberToObject(in, "height", 480);
            o = cJSON_AddObjectToObject(in, "output");
            cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", "template.png"); cJSON_AddStringToObject(o, "handle", h);
            cJSON_Delete(r);
            jb->req2 = envelope("render_preview", in);
            jb->st = engine_call(jb->host, jb->req2, jb->path, &jb->res2, jb->msg, sizeof jb->msg);
        }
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
static int is_project_schema(const char *s) { return s && (!strcmp(s, SS_DOC_SCHEMA) || !strcmp(s, SS_PROJ_SCHEMA)); }

/* A storage refusal names its reason first ("published_content_protected: ...", "permission_unknown: ...", Content
 * Domain stage policy and authority, bb_stg_policy.c): the Studio shows the localized reason, never the code. */
static void reason_key(int code, const char *msg, char *out, size_t cap) {
    static const char *const KNOWN[] = { "published_content_protected", "publication_active", "permission_unknown", "forbidden",
                                         "linked_approval_unavailable", "tombstoned", NULL };
    int i;
    out[0] = 0;
    for (i = 0; msg && KNOWN[i]; i++) {
        size_t n = strlen(KNOWN[i]);
        if (!strncmp(msg, KNOWN[i], n) && (msg[n] == ':' || msg[n] == 0)) { snprintf(out, cap, "ss.reason.%s", KNOWN[i]); return; }
    }
    if (code == BBF_E_CONFLICT) cpy(out, cap, "ss.reason.conflict");
    else if (code == BBF_E_ARG && msg && strstr(msg, "larger than")) cpy(out, cap, "ss.reason.too_large");
    else if (code == BBF_E_FORBIDDEN) cpy(out, cap, "ss.reason.forbidden");
    else if (code != BBF_OK) cpy(out, cap, "ss.reason.storage");
}
/* the content item's current stage (Content Domain stage policy): published / scheduled content is not changed by the
 * Studio (storage refuses it); approved content is demoted to review by the save (storage does it in the same write) */
static void stage_refresh(void) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o;
    g.content_stage[0] = 0; g.save_block_key[0] = 0;
    if (!g.content_id[0] || scope(&sc)) return;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(store(), &sc, "content_item", g.content_id, &e);
    if (!j) { cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.tombstoned"); return; }
    o = cJSON_Parse(j); bbf_free(j);
    cpy(g.content_stage, sizeof g.content_stage, js(cJSON_GetObjectItemCaseSensitive(o, "data"), "stage"));
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "deleted"))) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.tombstoned");
    cJSON_Delete(o);
    if (!strcmp(g.content_stage, "published")) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.published_content_protected");
    else if (!strcmp(g.content_stage, "scheduled")) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.publication_active");
}

/* ---- range parts (D-SS-02 PROPOSED; Media TRANSCRIPT_PARTS_PROPOSAL shapes only: every part a complete
 * blueberry.transcript.v1 body of the same transcript, whole segments, contiguous source.range_us, ids unchanged) */
typedef struct ss_plan { cJSON *part[BB_SS_PARTS_MAX]; char *data[BB_SS_PARTS_MAX]; int n; } ss_plan;
static void plan_free(ss_plan *p) { int i; for (i = 0; i < p->n; i++) { cJSON_Delete(p->part[i]); free(p->data[i]); } p->n = 0; }
static cJSON *part_shell(const cJSON *t, long long a, long long b) {
    cJSON *p = cJSON_CreateObject(), *x, *src;
    cJSON_ArrayForEach(x, t) {
        if (!strcmp(x->string, "segments") || !strcmp(x->string, "words")) continue;
        cJSON_AddItemToObject(p, x->string, cJSON_Duplicate(x, 1));
    }
    src = cJSON_GetObjectItemCaseSensitive(p, "source");
    if (cJSON_IsObject(src)) {
        cJSON *r = cJSON_CreateObject();
        cJSON_AddNumberToObject(r, "start_us", (double)a); cJSON_AddNumberToObject(r, "end_us", (double)b);
        set_item(src, "range_us", r);
    }
    cJSON_AddArrayToObject(p, "segments");
    cJSON_AddArrayToObject(p, "words");
    return p;
}
/* split the transcript into parts whose printed document data fits; refuses (nothing planned) instead of truncating.
 * Sizes are summed per segment (cJSON prints an array as its items joined by commas), then every part is printed once
 * and checked exactly. */
static size_t plen(const cJSON *x) { char *t = cJSON_PrintUnformatted(x); size_t n = t ? strlen(t) : 0; cJSON_free(t); return n; }
static int plan_parts(const cJSON *t, const char *content_id, const char *title, ss_plan *pl) {
    const cJSON *segs = cJSON_GetObjectItemCaseSensitive(t, "segments"), *words = cJSON_GetObjectItemCaseSensitive(t, "words");
    const cJSON *rng = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(t, "source"), "range_us");
    long long r0 = cJSON_IsObject(rng) ? jll(rng, "start_us") : 0, r1 = cJSON_IsObject(rng) ? jll(rng, "end_us") : 0, a;
    int nseg = cJSON_GetArraySize(segs), si = 0, wi = 0, nw = cJSON_GetArraySize(words), i;
    const cJSON *w; char ttl[260];
    memset(pl, 0, sizeof *pl);
    cJSON_ArrayForEach(w, words) if (jll(w, "end_us") > r1) r1 = jll(w, "end_us");
    cJSON_ArrayForEach(w, segs) if (jll(w, "end_us") > r1) r1 = jll(w, "end_us");
    a = r0;
    while (si < nseg) {
        cJSON *p, *ps, *pw; size_t base, used; int nps = 0, npw = 0;
        if (pl->n >= BB_SS_PARTS_MAX) { plan_free(pl); return bbf_err(NULL, BBF_E_ARG, "studio", "more than %d parts", BB_SS_PARTS_MAX); }
        p = part_shell(t, a, r1);
        pl->part[pl->n] = p;
        ps = cJSON_GetObjectItemCaseSensitive(p, "segments"); pw = cJSON_GetObjectItemCaseSensitive(p, "words");
        snprintf(ttl, sizeof ttl, "%s (%d/%d)", title && title[0] ? title : "Transcript", BB_SS_PARTS_MAX, BB_SS_PARTS_MAX);
        {   char *d = doc_data(p, SS_TR_KIND, SS_TR_SCHEMA, content_id, ttl); base = d ? strlen(d) + 64 /* range digits */ : SS_ENTITY_MAX; free(d); }
        used = base;
        while (si < nseg) {
            const cJSON *sg = cJSON_GetArrayItem(segs, si); const char *sid = js(sg, "id"); size_t add = plen(sg) + (nps ? 1 : 0); int k = wi, nwk = 0;
            while (k < nw && sid && js(cJSON_GetArrayItem(words, k), "segment_id") && !strcmp(js(cJSON_GetArrayItem(words, k), "segment_id"), sid)) {
                add += plen(cJSON_GetArrayItem(words, k)) + ((npw + nwk) ? 1 : 0); k++; nwk++;
            }
            if (used + add > SS_ENTITY_MAX) break;
            cJSON_AddItemToArray(ps, cJSON_Duplicate(sg, 1)); nps++;
            for (; wi < k; wi++) { cJSON_AddItemToArray(pw, cJSON_Duplicate(cJSON_GetArrayItem(words, wi), 1)); npw++; }
            used += add; si++;
        }
        if (!nps) { plan_free(pl); return bbf_err(NULL, BBF_E_ARG, "studio", "one segment alone exceeds the entity limit"); }
        {   /* this part ends where the next segment starts (contiguous ranges); the last one at the whole range end */
            long long b = si < nseg ? jll(cJSON_GetArrayItem(segs, si), "start_us") : r1;
            cJSON *rr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p, "source"), "range_us");
            if (b < a) b = a;
            if (rr) set_num(rr, "end_us", (double)b);
            a = b;
        }
        pl->n++;
    }
    if (wi != nw) { plan_free(pl); return bbf_err(NULL, BBF_E_FORMAT, "studio", "words are not grouped by segment"); }
    for (i = 0; i < pl->n; i++) {
        snprintf(ttl, sizeof ttl, "%s (%d/%d)", title && title[0] ? title : "Transcript", i + 1, pl->n);
        pl->data[i] = doc_data(pl->part[i], SS_TR_KIND, SS_TR_SCHEMA, content_id, ttl);
        if (!pl->data[i] || strlen(pl->data[i]) > SS_ENTITY_MAX) { plan_free(pl); return bbf_err(NULL, BBF_E_ARG, "studio", "part larger than the entity limit"); }
    }
    return BBF_OK;
}
/* the project document of a parts project: the compose input without the transcript body + the part list */
static cJSON *parts_manifest(const cJSON *body, const ss_part *parts, int n, const ss_plan *pl) {
    cJSON *m = cJSON_CreateObject(), *x, *a; int i;
    cJSON_ArrayForEach(x, body) {
        if (!strcmp(x->string, "transcript")) continue;
        cJSON_AddItemToObject(m, x->string, cJSON_Duplicate(x, 1));
    }
    set_str(m, "schema", SS_PROJ_SCHEMA);
    set_str(m, "compose_schema", SS_DOC_SCHEMA);
    set_str(m, "transcript_id", js(cJSON_GetObjectItemCaseSensitive(body, "transcript"), "transcript_id") ? js(cJSON_GetObjectItemCaseSensitive(body, "transcript"), "transcript_id") : "");
    a = cJSON_AddArrayToObject(m, "transcript_parts");
    for (i = 0; i < n; i++) {
        cJSON *r = cJSON_CreateObject(); char bs[65]; const cJSON *rr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(pl->part[i], "source"), "range_us");
        jcs_sha(pl->part[i], bs);
        cJSON_AddStringToObject(r, "doc_id", parts[i].id);
        cJSON_AddNumberToObject(r, "rev", (double)parts[i].rev);
        cJSON_AddStringToObject(r, "body_sha256", bs);
        cJSON_AddNumberToObject(r, "start_us", (double)jll(rr, "start_us")); cJSON_AddNumberToObject(r, "end_us", (double)jll(rr, "end_us"));
        cJSON_AddNumberToObject(r, "words", cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(pl->part[i], "words")));
        cJSON_AddNumberToObject(r, "segments", cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(pl->part[i], "segments")));
        cJSON_AddItemToArray(a, r);
    }
    return m;
}
/* reassemble and verify a parts project (reopen): every part at its recorded revision and body digest, contiguous, the
 * same transcript, ids unique and ordered, the whole transcript's JCS digest equal to transcript_sha256 */
static int parts_open(const cJSON *m, cJSON **out_body, ss_part *parts, int *nparts) {
    bbf_scope sc; const cJSON *r; cJSON *t = NULL, *b; int n = 0; long long prev_end = -1; const char *tid = js(m, "transcript_id");
    *out_body = NULL; *nparts = 0;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(m, "transcript_parts")) {
        bbf_error e; char *j, bs[65]; cJSON *o, *d, *body, *x;
        if (n >= BB_SS_PARTS_MAX) { cJSON_Delete(t); return BBF_E_VERIFY; }
        memset(&e, 0, sizeof e);
        j = js(r, "doc_id") ? bbf_entity_get_json(store(), &sc, "document", js(r, "doc_id"), &e) : NULL;
        if (!j) { cJSON_Delete(t); cpy(g.err, sizeof g.err, "a transcript part is missing"); return BBF_E_VERIFY; }
        o = cJSON_Parse(j); bbf_free(j);
        d = cJSON_GetObjectItemCaseSensitive(o, "data"); body = cJSON_GetObjectItemCaseSensitive(d, "body");
        if (jll(o, "rev") != jll(r, "rev") || !js(d, "schema") || strcmp(js(d, "schema"), SS_TR_SCHEMA) || jcs_sha(body, bs) != BBF_OK ||
            !js(r, "body_sha256") || strcmp(bs, js(r, "body_sha256")) || !tid || !js(body, "transcript_id") || strcmp(tid, js(body, "transcript_id"))) {
            cJSON_Delete(o); cJSON_Delete(t); cpy(g.err, sizeof g.err, "a transcript part differs from the project's record"); return BBF_E_VERIFY;
        }
        {   const cJSON *rr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(body, "source"), "range_us");
            if (prev_end >= 0 && jll(rr, "start_us") != prev_end) { cJSON_Delete(o); cJSON_Delete(t); cpy(g.err, sizeof g.err, "transcript parts are not contiguous"); return BBF_E_VERIFY; }
            prev_end = jll(rr, "end_us"); }
        cpy(parts[n].id, sizeof parts[n].id, js(o, "id")); parts[n].rev = jll(o, "rev"); cpy(parts[n].sha, sizeof parts[n].sha, js(o, "sha256"));
        n++;
        if (!t) {
            t = cJSON_Duplicate(body, 1);
            {   cJSON *src = cJSON_GetObjectItemCaseSensitive(t, "source"), *rr = cJSON_GetObjectItemCaseSensitive(src, "range_us");
                if (rr) set_num(rr, "end_us", (double)prev_end); }
        } else {
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "segments")) cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(t, "segments"), cJSON_Duplicate(x, 1));
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "words")) cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(t, "words"), cJSON_Duplicate(x, 1));
            {   cJSON *rr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(t, "source"), "range_us"); if (rr) set_num(rr, "end_us", (double)prev_end); }
        }
        cJSON_Delete(o);
    }
    if (!t) return BBF_E_VERIFY;
    /* the whole range as the project recorded it before it was split */
    {   const cJSON *wr = cJSON_GetObjectItemCaseSensitive(m, "transcript_range_us"); cJSON *src = cJSON_GetObjectItemCaseSensitive(t, "source");
        if (src) set_item(src, "range_us", wr ? cJSON_Duplicate(wr, 1) : cJSON_CreateNull()); }
    b = cJSON_CreateObject();
    {   const cJSON *x;
        cJSON_ArrayForEach(x, m) {
            if (!strcmp(x->string, "transcript_parts") || !strcmp(x->string, "transcript_id") || !strcmp(x->string, "compose_schema") || !strcmp(x->string, "transcript_range_us")) continue;
            if (!strcmp(x->string, "transcript_sha256")) cJSON_AddItemToObject(b, "transcript", t);
            cJSON_AddItemToObject(b, x->string, cJSON_Duplicate(x, 1));
        } }
    if (!cJSON_GetObjectItemCaseSensitive(b, "transcript")) cJSON_AddItemToObject(b, "transcript", t);
    set_str(b, "schema", SS_DOC_SCHEMA);
    {   char d[65];
        if (jcs_sha(t, d) != BBF_OK || !js(b, "transcript_sha256") || strcmp(d, js(b, "transcript_sha256"))) { cJSON_Delete(b); cpy(g.err, sizeof g.err, "reassembled transcript digest differs"); return BBF_E_VERIFY; } }
    {   /* ids unique, words in start order */
        const cJSON *w; long long last = -1; int bad = 0;
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(t, "words")) { if (jll(w, "start_us") < last) bad = 1; last = jll(w, "start_us"); }
        if (bad) { cJSON_Delete(b); return BBF_E_VERIFY; } }
    *out_body = b; *nparts = n;
    return BBF_OK;
}
/* writes the parts and returns their new exact identities (inside the caller's transaction): parts that keep their
 * index are updated against their exact base, new ones created, surplus ones deleted against their exact base */
static int write_parts(const bbf_scope *sc, const ss_plan *pl, const ss_part *old, int nold, ss_part *neu, bbf_error *e) {
    int i, st = BBF_OK; char op[37], outid[37]; bbf_rev_ref ref;
    for (i = 0; i < pl->n && st == BBF_OK; i++) {
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        if (i < nold) { st = bbf_entity_update(store(), sc, "document", old[i].id, old[i].rev, old[i].sha, pl->data[i], &ref, op, e); cpy(neu[i].id, sizeof neu[i].id, old[i].id); }
        else { char id[37]; bbf_uuid_v4(id); st = bbf_entity_create(store(), sc, "document", id, pl->data[i], outid, &ref, op, e); cpy(neu[i].id, sizeof neu[i].id, id); }
        if (st == BBF_OK) { neu[i].rev = ref.rev; cpy(neu[i].sha, sizeof neu[i].sha, ref.sha256); }
    }
    for (i = pl->n; i < nold && st == BBF_OK; i++) st = bbf_entity_delete(store(), sc, "document", old[i].id, old[i].rev, old[i].sha, op, e);
    return st;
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
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !is_project_schema(js(d, "schema"))) continue;
        r = &g.proj[g.nproj++];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, js(o, "id")); cpy(r->content_id, sizeof r->content_id, js(d, "content_id"));
        cpy(r->title, sizeof r->title, js(d, "title"));
        r->rev = jll(o, "rev");
        b = cJSON_GetObjectItemCaseSensitive(d, "body");
        if (!strcmp(js(d, "schema"), SS_PROJ_SCHEMA)) {
            const cJSON *p;
            r->parts = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(b, "transcript_parts"));
            cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(b, "transcript_parts")) r->words += (int)jn(p, "words", 0);
        } else r->words = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(b, "transcript"), "words"));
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
    g.can_undo = g.can_redo = 0; g.undo_depth = g.redo_depth = 0;
}
static void project_clear(void) {
    cJSON_Delete(g_body); g_body = NULL;
    cJSON_Delete(g_doc); g_doc = NULL;
    undo_clear();
    g.doc_id[0] = g.content_id[0] = g.title[0] = g.transcript_doc_id[0] = 0;
    g.doc_rev = 0; g.doc_sha[0] = 0; g.dirty = 0; g.save_status = 0; g.saved_rev = 0; g.pins_status = 0; g.pins_added = 0;
    g.content_stage[0] = g.save_block_key[0] = g.save_reason_key[0] = 0; g.save_demoted = 0; g.pins_released_verified = 0;
    g.parts = 0; g.nparts = 0; g_nparts = 0;
    cJSON_Delete(g_outline_prev); g_outline_prev = NULL;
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
    stage_refresh();
    g.state = BB_SS_READY;
    if (g.nwords) { g.sel = 0; g.playhead_us = (g.w[0].start_us + g.w[0].end_us) / 2; }
    queue_compose();
    q_preview = 1;
    return BBF_OK;
}
int bb_ss_open(const char *id) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o, *d, *b; ss_part parts[BB_SS_PARTS_MAX]; int np = 0, is_parts;
    ss_init();
    memset(&e, 0, sizeof e);
    if (!g_engine_ok) return BBF_E_UNAVAILABLE;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    if (J.op != J_NONE) return BBF_E_BUSY;
    j = bbf_entity_get_json(store(), &sc, "document", id, &e);
    if (!j) { cpy(g.err, sizeof g.err, e.message); return g.last_status = e.code ? e.code : BBF_E_NOT_FOUND; }
    o = cJSON_Parse(j); bbf_free(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !is_project_schema(js(d, "schema"))) {
        cJSON_Delete(o); return g.last_status = BBF_E_FORMAT;
    }
    is_parts = !strcmp(js(d, "schema"), SS_PROJ_SCHEMA);
    if (is_parts) {
        int st = parts_open(cJSON_GetObjectItemCaseSensitive(d, "body"), &b, parts, &np);
        if (st != BBF_OK) { cJSON_Delete(o); return g.last_status = st; }   /* VERIFY: never a partial transcript */
    } else b = cJSON_DetachItemFromObjectCaseSensitive(d, "body");
    open_body(id, b, jll(o, "rev"), js(o, "sha256"), js(d, "content_id"), js(d, "title"));
    if (is_parts) { memcpy(g_parts, parts, sizeof parts[0] * (size_t)np); g_nparts = np; g.parts = 1; g.nparts = np; }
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
/* releases the pins a failed save added and reads the pin list back: 1 when every one of them is released */
static int release_pins(char ids[][37], int n) {
    bbf_scope sc; bbf_error e; int i, left = 0; char *j; cJSON *a, *o;
    if (scope(&sc)) return 0;
    for (i = 0; i < n; i++) { memset(&e, 0, sizeof e); bbf_pin_release(store(), &sc, ids[i], &e); }
    memset(&e, 0, sizeof e);
    j = bbf_pin_list_json(store(), &sc, &e);
    if (!j) return 0;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *rel = cJSON_GetObjectItemCaseSensitive(o, "released_ms");
        for (i = 0; i < n; i++) if (js(o, "id") && !strcmp(js(o, "id"), ids[i]) && (!rel || cJSON_IsNull(rel))) left++;
    }
    cJSON_Delete(a);
    return left == 0;
}
/* the pinned template's identity, read NOW from the installed pack through a verified lease (the catalog the UI shows
 * may be older): BBF_OK only when the exact id + version is installed with the exact pinned SHA-256 */
static int catalog_job(ss_job *jb);
static int pin_verify_now(void) {
    ss_job jb; cJSON *a, *x; int st, found = BBF_E_NOT_FOUND;
    if (!g.pin_id[0] || !g.pin_version[0] || strlen(g.pin_sha) != 64) return BBF_E_VERIFY;
    if (!pm()) return BBF_E_UNAVAILABLE;
    memset(&jb, 0, sizeof jb);
    jb.pm = pm();
    st = catalog_job(&jb);
    if (st != BBF_OK) { free(jb.out); return st == BBF_E_VERIFY ? BBF_E_VERIFY : BBF_E_NOT_FOUND; }
    a = cJSON_Parse(jb.out); free(jb.out);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(a, "templates")) {
        if (!js(x, "id") || strcmp(js(x, "id"), g.pin_id) || !js(x, "version") || strcmp(js(x, "version"), g.pin_version)) continue;
        found = js(x, "sha256") && !strcmp(js(x, "sha256"), g.pin_sha) ? BBF_OK : BBF_E_VERIFY;
    }
    cJSON_Delete(a);
    return found;
}
/* the project body -> storage against the exact bases it was opened from; verified pins first; the document write(s)
 * in ONE transaction (all or nothing); a refusal changes nothing and says why */
int bb_ss_save(void) {
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char op[37], outid[37], *data = NULL, added[2][37]; int st, nadded = 0, use_parts, was_approved;
    ss_plan pl; ss_part np[BB_SS_PARTS_MAX];
    ss_init();
    memset(&e, 0, sizeof e); memset(&pl, 0, sizeof pl);
    if (!g_body || g.state != BB_SS_READY) return BBF_E_STATE;
    g.save_reason_key[0] = 0; g.save_demoted = 0; g.pins_released_verified = 0;
    if (scope(&sc)) return g.save_status = BBF_E_UNAVAILABLE;
    /* QF-2: the template identity must be verified now (installed, exact version, exact SHA-256), never assumed */
    st = pin_verify_now();
    if (st != BBF_OK) {
        g.pin_state = st == BBF_E_VERIFY ? BB_PIN_VERIFY : BB_PIN_NOT_FOUND;
        cpy(g.save_reason_key, sizeof g.save_reason_key, st == BBF_E_VERIFY ? "ss.reason.template_changed" : "ss.reason.template_missing");
        return g.save_status = st == BBF_E_VERIFY ? BBF_E_VERIFY : BBF_E_NOT_FOUND;
    }
    /* Content Domain stage policy (storage enforces it; refused before anything is written, pins included) */
    stage_refresh();
    if (g.save_block_key[0]) { cpy(g.save_reason_key, sizeof g.save_reason_key, g.save_block_key); return g.save_status = BBF_E_STATE; }
    was_approved = !strcmp(g.content_stage, "approved");
    if ((st = sha_of_transcript()) != BBF_OK) return g.save_status = st;
    data = doc_data(g_body, SS_DOC_KIND, SS_DOC_SCHEMA, g.content_id, g.title);
    if (!data) return g.save_status = BBF_E_FORMAT;
    use_parts = g.parts || strlen(data) > SS_ENTITY_MAX;
    if (use_parts) {
        free(data); data = NULL;
        st = plan_parts(tr(), g.content_id, g.title, &pl);
        if (st == BBF_OK) {
            ss_part tmp[BB_SS_PARTS_MAX]; cJSON *m; int i;
            /* the manifest's size does not depend on the parts' new revisions beyond a few digits: plan it with the
             * expected identities (existing ids at rev+1, new ids filled after the write) */
            for (i = 0; i < pl.n; i++) { memset(&tmp[i], 0, sizeof tmp[i]); if (i < g_nparts) { tmp[i] = g_parts[i]; tmp[i].rev++; } else cpy(tmp[i].id, 37, "00000000-0000-4000-8000-000000000000"); }
            m = parts_manifest(g_body, tmp, pl.n, &pl);
            data = doc_data(m, SS_DOC_KIND, SS_PROJ_SCHEMA, g.content_id, g.title);
            cJSON_Delete(m);
            if (!data || strlen(data) > SS_ENTITY_MAX) st = BBF_E_ARG;
            free(data); data = NULL;
        }
        if (st != BBF_OK) { plan_free(&pl); reason_key(st, "larger than", g.save_reason_key, sizeof g.save_reason_key); return g.save_status = st; }
    }
    st = pin_packages(added, 2, &nadded);
    g.pins_status = st;
    if (st != BBF_OK) { g.pins_released_verified = release_pins(added, nadded); g.pins_added = 0; plan_free(&pl); free(data); reason_key(st, g.err, g.save_reason_key, sizeof g.save_reason_key); return g.save_status = st; }
    st = bbf_tx_begin(store(), &e);
    if (st == BBF_OK) {
        if (use_parts) {
            cJSON *m; const cJSON *rng = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(tr(), "source"), "range_us");
            st = write_parts(&sc, &pl, g_parts, g_nparts, np, &e);
            if (st == BBF_OK) {
                m = parts_manifest(g_body, np, pl.n, &pl);
                cJSON_AddItemToObject(m, "transcript_range_us", rng ? cJSON_Duplicate(rng, 1) : cJSON_CreateNull());
                data = doc_data(m, SS_DOC_KIND, SS_PROJ_SCHEMA, g.content_id, g.title);
                cJSON_Delete(m);
            }
        }   /* else: data already holds the single compose-request document planned above */
        if (st == BBF_OK && !data) st = BBF_E_FORMAT;
        if (st == BBF_OK) {
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            if (g.doc_rev == 0) st = bbf_entity_create(store(), &sc, "document", g.doc_id, data, outid, &ref, op, &e);
            else st = bbf_entity_update(store(), &sc, "document", g.doc_id, g.doc_rev, g.doc_sha, data, &ref, op, &e);
        }
        if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
        else bbf_tx_rollback(store());
    }
    free(data);
    if (st != BBF_OK) {
        if (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store());
        g.pins_released_verified = release_pins(added, nadded); g.pins_added = 0;
        cpy(g.err, sizeof g.err, e.message);
        reason_key(st, e.message, g.save_reason_key, sizeof g.save_reason_key);
        plan_free(&pl);
        stage_refresh();
        return g.save_status = st;
    }
    if (use_parts) { memcpy(g_parts, np, sizeof np[0] * (size_t)pl.n); g_nparts = pl.n; g.parts = 1; g.nparts = pl.n; }
    plan_free(&pl);
    g.doc_rev = ref.rev; cpy(g.doc_sha, sizeof g.doc_sha, ref.sha256); g.saved_rev = ref.rev;
    g.dirty = 0;
    stage_refresh();
    g.save_demoted = was_approved && strcmp(g.content_stage, "approved") != 0;
    bb_ss_refresh_projects();
    return g.save_status = BBF_OK;
}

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
     * project's content item (a Media handoff opens the transcript's own content item, so nothing changes there) */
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
    /* M5: the Style starts from the template's own look. Optional members (outline, shadow, background) stay ABSENT so the
     * template's stroke, shadow and pill apply (absent = template, null = off, value = override); a fixed white fill +
     * 4 px black outline drawn over every template made e.g. Outline Typography's active word a solid blob */
    cJSON_AddNumberToObject(st, "font_size_px", ti >= 0 && g.tpl[ti].def_size > 0 ? floor(g.tpl[ti].def_size * 1920 + 0.5) : 64);
    cJSON_AddNumberToObject(st, "weight", ti >= 0 ? g.tpl[ti].def_weight : 700);
    cJSON_AddStringToObject(st, "fill", ti >= 0 && g.tpl[ti].def_fill[0] ? g.tpl[ti].def_fill : "#ffffffff");
    if (ti < 0) { o = cJSON_AddObjectToObject(st, "outline"); cJSON_AddStringToObject(o, "color", "#000000cc"); cJSON_AddNumberToObject(o, "width_px", 4); }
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
static char q_handoff_content[37], q_handoff_doc[37], q_handoff_title[200];   /* Media handoff waiting for the engine's validation */
static char *q_handoff_text;             /* owned: the handoff transcript body */
int bb_ss_import_file(const char *path) {
    ss_init();
    if (!g_engine_ok) return g.import_status = BBF_E_UNAVAILABLE;
    if (scope(&(bbf_scope){ 0 })) return g.import_status = BBF_E_UNAVAILABLE;
    if (!path || !path[0]) return g.import_status = BBF_E_ARG;
    free(q_import_path); q_import_path = dup(path);
    free(q_handoff_text); q_handoff_text = NULL;
    g.import_status = 0; g.import_err[0] = 0; g.import_reason_key[0] = 0; g.import_rollback = 0;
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
/* reads back what a rolled-back import would have left: 1 when nothing of it exists (verified), -1 otherwise */
static int import_rollback_verified(const bbf_scope *sc, const char *cid, int own_content, const char *aid, const char *const *docs, int ndocs) {
    bbf_error e; char *j; int i, left = 0;
    memset(&e, 0, sizeof e);
    if (own_content && cid[0] && (j = bbf_entity_get_json(store(), sc, "content_item", cid, &e)) != NULL) { left++; bbf_free(j); }
    memset(&e, 0, sizeof e);
    if (aid && aid[0] && (j = bbf_asset_get_json(store(), sc, aid, &e)) != NULL) { left++; bbf_free(j); }
    for (i = 0; i < ndocs; i++) { memset(&e, 0, sizeof e); if (docs[i][0] && (j = bbf_entity_get_json(store(), sc, "document", docs[i], &e)) != NULL) { left++; bbf_free(j); } }
    return left ? -1 : 1;
}
/* creates the documents of a new project inside the caller's transaction: the source transcript unchanged (one document
 * or range parts) and the project (one compose-request document or, too large, its own parts + manifest) */
static int create_docs(const bbf_scope *sc, cJSON *transcript, cJSON *body, const char *cid, const char *title, char tdoc[37], char pdoc[37],
                       char made[][37], int *nmade, ss_part *pparts, int *npparts, int *is_parts, bbf_rev_ref *pref, bbf_error *e) {
    char op[37], outid[37], *data; bbf_rev_ref ref; int st, i;
    ss_plan pl;
    *nmade = 0; *npparts = 0; *is_parts = 0;
    /* the source transcript, unchanged */
    data = doc_data(transcript, SS_TR_KIND, SS_TR_SCHEMA, cid, title);
    if (!data) return BBF_E_FORMAT;
    if (strlen(data) <= SS_ENTITY_MAX) {
        bbf_uuid_v4(tdoc);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        st = bbf_entity_create(store(), sc, "document", tdoc, data, outid, &ref, op, e);
        free(data);
        if (st != BBF_OK) return st;
        cpy(made[(*nmade)++], 37, tdoc);
    } else {
        free(data);
        if ((st = plan_parts(transcript, cid, title, &pl)) != BBF_OK) return bbf_err(e, st, "studio", "the transcript cannot be stored: larger than %u bytes and not splittable", SS_ENTITY_MAX);
        for (i = 0; i < pl.n; i++) {
            char id[37]; bbf_uuid_v4(id);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            st = bbf_entity_create(store(), sc, "document", id, pl.data[i], outid, &ref, op, e);
            if (st != BBF_OK) { plan_free(&pl); return st; }
            cpy(made[(*nmade)++], 37, id);
            if (i == 0) cpy(tdoc, 37, id);
        }
        plan_free(&pl);
    }
    /* the project */
    bbf_uuid_v4(pdoc);
    data = doc_data(body, SS_DOC_KIND, SS_DOC_SCHEMA, cid, title);
    if (!data) return BBF_E_FORMAT;
    if (strlen(data) > SS_ENTITY_MAX) {
        cJSON *m; const cJSON *rng = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(body, "transcript"), "source"), "range_us");
        free(data); data = NULL;
        if ((st = plan_parts(cJSON_GetObjectItemCaseSensitive(body, "transcript"), cid, title, &pl)) != BBF_OK) return bbf_err(e, st, "studio", "the project cannot be stored as parts");
        st = write_parts(sc, &pl, NULL, 0, pparts, e);
        if (st == BBF_OK) {
            for (i = 0; i < pl.n; i++) cpy(made[(*nmade)++], 37, pparts[i].id);
            m = parts_manifest(body, pparts, pl.n, &pl);
            cJSON_AddItemToObject(m, "transcript_range_us", rng ? cJSON_Duplicate(rng, 1) : cJSON_CreateNull());
            data = doc_data(m, SS_DOC_KIND, SS_PROJ_SCHEMA, cid, title);
            cJSON_Delete(m);
            *npparts = pl.n; *is_parts = 1;
        }
        plan_free(&pl);
        if (st != BBF_OK) return st;
        if (!data || strlen(data) > SS_ENTITY_MAX) { free(data); return bbf_err(e, BBF_E_ARG, "studio", "project manifest larger than %u bytes", SS_ENTITY_MAX); }
    }
    BBF_STRUCT_INIT_HEADER(*pref, bbf_rev_ref, 1);
    st = bbf_entity_create(store(), sc, "document", pdoc, data, outid, pref, op, e);
    free(data);
    if (st == BBF_OK) cpy(made[(*nmade)++], 37, pdoc);
    return st;
}
/* the import job answered: the content item (unless it already exists), the source registration, the source transcript
 * document(s) and the project document(s) are written in ONE storage transaction. Any failure rolls everything back
 * and the rollback is read back (QF-1): a failed import never leaves a content item, asset or transcript behind. */
static void import_complete(void) {
    const bb_content_service *cs = bb_content_svc();
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char cid[37] = "", aid[37] = "", tdoc[37] = "", pdoc[37] = "", title[200], *data;
    char made[2 * BB_SS_PARTS_MAX + 2][37]; const char *made_p[2 * BB_SS_PARTS_MAX + 2];
    ss_part pparts[BB_SS_PARTS_MAX]; int npparts = 0, is_parts = 0, nmade = 0, i, own_content = 1;
    cJSON *transcript = NULL, *body; int st;
    memset(&e, 0, sizeof e);
    g.import_reason_key[0] = 0; g.import_rollback = 0;
    if (scope(&sc)) { g.import_status = BBF_E_UNAVAILABLE; return; }
    if (J.kind == 2) {
        cJSON *r = J.res ? cJSON_Parse(J.res) : NULL;
        g.import_cues = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "cues"));
        g.import_warnings = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "warnings"));
        cJSON_Delete(r);
    }
    if (J.kind == 3) cpy(title, sizeof title, q_handoff_title);   /* handoff: the transcript document's own title */
    else {
        const char *b = J.path2; const char *s = b + strlen(b); size_t n;
        while (s > b && s[-1] != '/' && s[-1] != '\\') s--;
        cpy(title, sizeof title, s);
        n = strlen(title);
        if (n > 5 && (ends_with(title, ".json") || ends_with(title, ".srt"))) title[n - (ends_with(title, ".json") ? 5 : 4)] = 0;
    }
    if (!cs->available) { g.import_status = BBF_E_UNAVAILABLE; return; }
    /* everything the import will write is prepared before the transaction */
    if (J.kind == 2) {
        char asha[65] = "", *t2;
        uint64_t n = 0;
        if (bbf_sha256_file(J.path2, asha, &n) != BBF_OK) { g.import_status = BBF_E_IO; return; }
        /* the transcript's source asset id is the registration made below (id fixed after register) */
        t2 = srt_transcript(J.res, "00000000-0000-4000-8000-000000000000", asha, J.lang, g.engine_version);
        if (!t2) { g.import_status = BBF_E_FORMAT; cpy(g.import_err, sizeof g.import_err, "the SRT file has no text cues"); return; }
        transcript = cJSON_Parse(t2); free(t2);
    } else transcript = cJSON_Parse(J.in_text);
    if (!cJSON_IsObject(transcript)) { cJSON_Delete(transcript); g.import_status = BBF_E_FORMAT; return; }
    /* content identity: a Media handoff (or a transcript that names a live content item of this scope) keeps it */
    if (J.kind == 3) { cpy(cid, sizeof cid, q_handoff_content); own_content = 0; }
    else if (js(transcript, "content_id")) {
        char *cj = bbf_entity_get_json(store(), &sc, "content_item", js(transcript, "content_id"), &e);
        if (cj) { cpy(cid, sizeof cid, js(transcript, "content_id")); own_content = 0; bbf_free(cj); }
        memset(&e, 0, sizeof e);
    }
    st = bbf_tx_begin(store(), &e);
    if (st == BBF_OK && own_content) st = bb_content_create(cs, title[0] ? title : "Subtitles", cid, &e);
    if (st == BBF_OK && J.kind != 3) {
        st = bbf_asset_register(store(), &sc, cid, J.kind == 2 ? "subtitle_srt" : "transcript_json", J.path2, aid, &e);
        if (st == BBF_OK && J.kind == 2) set_str(cJSON_GetObjectItemCaseSensitive(transcript, "source"), "asset_id", aid);
    }
    if (st == BBF_OK) {
        body = new_body(cJSON_Duplicate(transcript, 1), cid, default_template());
        {   cJSON *keep = g_body; g_body = body; st = sha_of_transcript(); g_body = keep; }
        if (st == BBF_OK) st = create_docs(&sc, transcript, body, cid, title, tdoc, pdoc, made, &nmade, pparts, &npparts, &is_parts, &ref, &e);
        if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
        if (st != BBF_OK) { cJSON_Delete(body); body = NULL; }
    } else body = NULL;
    if (st != BBF_OK) {
        while (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store());
        cpy(g.import_err, sizeof g.import_err, e.message);
        reason_key(st, e.message, g.import_reason_key, sizeof g.import_reason_key);
        for (i = 0; i < nmade; i++) made_p[i] = made[i];
        g.import_rollback = import_rollback_verified(&sc, cid, own_content, aid, made_p, nmade);
        cJSON_Delete(transcript);
        g.import_status = st;
        return;
    }
    cJSON_Delete(transcript);
    (void)data;
    g.import_status = BBF_OK;
    bb_ss_refresh_projects();
    open_body(pdoc, body, ref.rev, ref.sha256, cid, title);
    if (is_parts) { memcpy(g_parts, pparts, sizeof pparts[0] * (size_t)npparts); g_nparts = npparts; g.parts = 1; g.nparts = npparts; }
    cpy(g.transcript_doc_id, sizeof g.transcript_doc_id, tdoc);
}
/* Media handoff: the existing transcript document is validated by the engine's compose (the same request the project
 * will make) and becomes a project of ITS content item; nothing is registered (its source identity arrives in source) */
int bb_ss_import_transcript(const char *content_id, const char *transcript_doc_id) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o, *d;
    ss_init();
    if (!g_engine_ok) return g.import_status = BBF_E_UNAVAILABLE;
    if (scope(&sc)) return g.import_status = BBF_E_UNAVAILABLE;
    if (!content_id || !transcript_doc_id) return g.import_status = BBF_E_ARG;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(store(), &sc, "document", transcript_doc_id, &e);
    if (!j) { cpy(g.import_err, sizeof g.import_err, e.message); return g.import_status = e.code ? e.code : BBF_E_NOT_FOUND; }
    o = cJSON_Parse(j); bbf_free(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_TR_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_TR_SCHEMA) ||
        !js(d, "content_id") || strcmp(js(d, "content_id"), content_id)) { cJSON_Delete(o); return g.import_status = BBF_E_FORMAT; }
    free(q_handoff_text); q_handoff_text = print(cJSON_GetObjectItemCaseSensitive(d, "body"));
    cpy(q_handoff_content, sizeof q_handoff_content, content_id); cpy(q_handoff_doc, sizeof q_handoff_doc, transcript_doc_id);
    cpy(q_handoff_title, sizeof q_handoff_title, js(d, "title") ? js(d, "title") : "Transcript");
    cJSON_Delete(o);
    g.import_status = 0; g.import_err[0] = 0; g.import_reason_key[0] = 0; g.import_rollback = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ edits */
/* one snapshot per user operation (QF-4); the oldest steps are dropped beyond BB_SS_UNDO steps or BB_SS_UNDO_BYTES */
static size_t undo_bytes(void) { size_t n = 0; int i; for (i = 0; i < g_nundo; i++) n += strlen(g_undo[i]); for (i = 0; i < g_nredo; i++) n += strlen(g_redo[i]); return n; }
static void push_undo(void) {
    char *t = print(g_body);
    int i;
    if (!t) return;
    for (i = 0; i < g_nredo; i++) free(g_redo[i]);
    g_nredo = 0;
    while (g_nundo > 0 && (g_nundo == BB_SS_UNDO || undo_bytes() + strlen(t) > BB_SS_UNDO_BYTES)) { free(g_undo[0]); memmove(g_undo, g_undo + 1, sizeof g_undo[0] * (size_t)(g_nundo - 1)); g_nundo--; }
    g_undo[g_nundo++] = t;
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
/* QF-4: the word editor's Apply is ONE user operation: text and timing are validated together (nothing changes when
 * either is refused) and recorded as ONE undo step; an Apply that changes nothing records none */
int bb_ss_apply_word(int i, const char *text, long long a, long long b) {
    char t[804]; size_t x, y; long cps; int ch_text, ch_time;
    ss_init();
    if (!g_body || i < 0 || i >= g.nwords || !text) return BBF_E_ARG;
    x = strspn(text, " \t\r\n");
    cpy(t, sizeof t, text + x);
    y = strlen(t);
    while (y > 0 && strchr(" \t\r\n", t[y - 1])) t[--y] = 0;
    cps = bb_utf8_cps(t);
    if (cps < 1 || cps > 200 || strpbrk(t, "\r\n\t")) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.text_invalid"); return g.timing_status = BBF_E_ARG; }
    g.timing_status = BBF_E_ARG;
    if (a < 0 || b < 0) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.negative"); return BBF_E_ARG; }
    if (b < a) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.end_before_start"); return BBF_E_ARG; }
    if (i > 0 && a < g.w[i - 1].end_us) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.overlaps_previous"); return BBF_E_ARG; }
    if (i + 1 < g.nwords && b > g.w[i + 1].start_us) { cpy(g.timing_msg_key, sizeof g.timing_msg_key, "ss.timing.overlaps_next"); return BBF_E_ARG; }
    g.timing_status = BBF_OK; g.timing_msg_key[0] = 0;
    ch_text = strcmp(t, g.w[i].text) != 0;
    ch_time = a != g.w[i].start_us || b != g.w[i].end_us;
    if (!ch_text && !ch_time) return BBF_OK;
    push_undo();
    if (ch_text) set_str(word_obj(i), "text", t);   /* the word keeps its id */
    if (ch_time) { set_num(word_obj(i), "start_us", (double)a); set_num(word_obj(i), "end_us", (double)b); }
    rebuild_segments();
    edited();
    g.sel = i;
    if (ch_time) g.playhead_us = (a + b) / 2;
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
    if ((v < 0 && !g.w[i].ov_highlight) || (v >= 0 && g.w[i].ov_highlight && g.w[i].ov_highlight_v == (v != 0))) return BBF_OK;   /* no-op */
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
    if ((v < 0 && !g.w[i].ov_break) || (v >= 0 && g.w[i].ov_break && g.w[i].ov_break_v == (v != 0))) return BBF_OK;   /* no-op */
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
    cJSON *sr, *st; const bb_ss_tpl *old = g.pin_index >= 0 ? &g.tpl[g.pin_index] : NULL, *nt;
    ss_init();
    if (!g_body || k < 0 || k >= g.ntpl) return BBF_E_ARG;
    nt = &g.tpl[k];
    if (!strcmp(g.pin_id, nt->id) && !strcmp(g.pin_version, nt->version) && !strcmp(g.pin_sha, nt->sha)) return BBF_OK;   /* no-op */
    push_undo();
    sr = style_ref();
    set_str(sr, "template_id", nt->id); set_str(sr, "template_version", nt->version); set_str(sr, "template_sha256", nt->sha);
    set_item(sr, "params", cJSON_CreateObject());   /* parameters belong to the template they were set for */
    /* the Style members that still carry the previous template's own look follow the new template; a value the user
     * chose is kept (QF-5: no unrelated reset) */
    st = style();
    if (old) {
        if (js(st, "fill") && !strcmp(js(st, "fill"), old->def_fill) && nt->def_fill[0]) set_str(st, "fill", nt->def_fill);
        if (old->def_size > 0 && nt->def_size > 0 && fabs(jn(st, "font_size_px", 0) - floor(old->def_size * 1920 + 0.5)) < 0.5) set_num(st, "font_size_px", floor(nt->def_size * 1920 + 0.5));
        if ((int)jn(st, "weight", 0) == old->def_weight) set_num(st, "weight", nt->def_weight);
    }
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
    p = cJSON_GetObjectItemCaseSensitive(style_ref(), "params");
    if (!cJSON_IsObject(p)) { p = cJSON_CreateObject(); set_item(style_ref(), "params", p); }
    cJSON_DeleteItemFromObjectCaseSensitive(p, g.tpl[g.pin_index].active_param);   /* other parameters are kept */
    if (c[0]) cJSON_AddStringToObject(p, g.tpl[g.pin_index].active_param, c);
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
/* QF-5: one style property per call; members the user did not change (the other properties, the outline's colour and
 * width) are never reset; an unchanged value creates no undo step */
int bb_ss_set_font_size(double size) {
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (size < 4 || size > 512) return BBF_E_ARG;
    if (fabs(jn(style(), "font_size_px", 0) - size) < 1e-9) return BBF_OK;
    push_undo(); set_num(style(), "font_size_px", size); edited();
    return BBF_OK;
}
int bb_ss_set_fill(const char *fill) {
    char f[16] = "";
    ss_init();
    if (!g_body) return BBF_E_STATE;
    cpy(f, sizeof f, fill); lower(f);
    if (!color_ok(f)) return BBF_E_ARG;
    if (js(style(), "fill") && !strcmp(js(style(), "fill"), f)) return BBF_OK;
    push_undo(); set_str(style(), "fill", f); edited();
    return BBF_OK;
}
int bb_ss_set_outline(int on) {
    cJSON *st, *o;
    ss_init();
    if (!g_body) return BBF_E_STATE;
    st = style(); o = cJSON_GetObjectItemCaseSensitive(st, "outline");
    if ((on != 0) == (g.outline_on != 0)) return BBF_OK;
    push_undo();
    if (!on) { cJSON_Delete(g_outline_prev); g_outline_prev = o ? cJSON_Duplicate(o, 1) : NULL; set_item(st, "outline", cJSON_CreateNull()); }
    else if (cJSON_IsObject(g_outline_prev)) set_item(st, "outline", cJSON_Duplicate(g_outline_prev, 1));
    else if (g.pin_index >= 0 && g.tpl[g.pin_index].has_stroke) cJSON_DeleteItemFromObjectCaseSensitive(st, "outline");   /* the template's own stroke */
    else { cJSON *n = cJSON_CreateObject(); cJSON_AddStringToObject(n, "color", "#000000cc"); cJSON_AddNumberToObject(n, "width_px", 4); set_item(st, "outline", n); }
    edited();
    return BBF_OK;
}
int bb_ss_set_anchor(const char *anchor) {
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (!anchor || (strcmp(anchor, "bottom_center") && strcmp(anchor, "center") && strcmp(anchor, "top_center"))) return BBF_E_ARG;
    if (js(style(), "anchor") && !strcmp(js(style(), "anchor"), anchor)) return BBF_OK;
    push_undo(); set_str(style(), "anchor", anchor); edited();
    return BBF_OK;
}
/* several properties in one user action: ONE undo step, only the members that differ change */
int bb_ss_set_style(double size, const char *fill, int outline_on, const char *anchor) {
    char f[16] = ""; int ch_size, ch_fill, ch_out, ch_anchor; cJSON *st;
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (size < 4 || size > 512) return BBF_E_ARG;
    if (fill && fill[0]) { cpy(f, sizeof f, fill); lower(f); if (!color_ok(f)) return BBF_E_ARG; }
    if (anchor && strcmp(anchor, "bottom_center") && strcmp(anchor, "center") && strcmp(anchor, "top_center")) return BBF_E_ARG;
    st = style();
    ch_size = fabs(jn(st, "font_size_px", 0) - size) >= 1e-9;
    ch_fill = f[0] && !(js(st, "fill") && !strcmp(js(st, "fill"), f));
    ch_out = (outline_on != 0) != (g.outline_on != 0);
    ch_anchor = anchor && !(js(st, "anchor") && !strcmp(js(st, "anchor"), anchor));
    if (!ch_size && !ch_fill && !ch_out && !ch_anchor) return BBF_OK;
    push_undo();
    if (ch_size) set_num(st, "font_size_px", size);
    if (ch_fill) set_str(st, "fill", f);
    if (ch_anchor) set_str(st, "anchor", anchor);
    if (ch_out) {
        cJSON *o = cJSON_GetObjectItemCaseSensitive(st, "outline");
        if (!outline_on) { cJSON_Delete(g_outline_prev); g_outline_prev = o ? cJSON_Duplicate(o, 1) : NULL; set_item(st, "outline", cJSON_CreateNull()); }
        else if (cJSON_IsObject(g_outline_prev)) set_item(st, "outline", cJSON_Duplicate(g_outline_prev, 1));
        else if (g.pin_index >= 0 && g.tpl[g.pin_index].has_stroke) cJSON_DeleteItemFromObjectCaseSensitive(st, "outline");
        else { cJSON *n = cJSON_CreateObject(); cJSON_AddStringToObject(n, "color", "#000000cc"); cJSON_AddNumberToObject(n, "width_px", 4); set_item(st, "outline", n); }
    }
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

/* ------------------------------------------------------------------ template sample frames (cached) */
/* the fixed sample: two short Persian lines with word timing, the second word active at the rendered instant */
static const char SS_SAMPLE[] =
    "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"5a3c1f0e-7b2d-4c8a-9e61-0d4b2a7c9f11\",\"content_id\":null,"
    "\"source\":{\"asset_id\":\"00000000-0000-4000-8000-000000000000\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},"
    "\"language\":\"fa\",\"direction\":\"rtl\",\"engine\":{\"id\":\"sample\",\"version\":\"1\",\"package_id\":\"bb.subtitle\",\"package_version\":\"1.1.0\",\"word_timing\":\"native\"},"
    "\"low_confidence_threshold\":0.5,\"created_at\":\"2026-01-01T00:00:00Z\","
    "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":2000000,\"text\":\"\u0646\u0645\u0648\u0646\u0647\u0654 \u0632\u06cc\u0631\u0646\u0648\u06cc\u0633 \u0632\u06cc\u0628\u0627\",\"confidence\":null}],"
    "\"words\":["
    "{\"id\":\"w000001\",\"text\":\"\u0646\u0645\u0648\u0646\u0647\u0654\",\"start_us\":0,\"end_us\":600000,\"confidence\":null,\"segment_id\":\"s000001\"},"
    "{\"id\":\"w000002\",\"text\":\"\u0632\u06cc\u0631\u0646\u0648\u06cc\u0633\",\"start_us\":600000,\"end_us\":1300000,\"confidence\":null,\"segment_id\":\"s000001\"},"
    "{\"id\":\"w000003\",\"text\":\"\u0632\u06cc\u0628\u0627\",\"start_us\":1300000,\"end_us\":2000000,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
static int tplpv_path(int k, char *out, size_t cap) {
    char dir[1024], id[100]; size_t i;
    if (ws_dir(dir, sizeof dir, "templates")) return -1;
    cpy(id, sizeof id, g.tpl[k].id);
    for (i = 0; id[i]; i++) if (!((id[i] >= 'a' && id[i] <= 'z') || (id[i] >= '0' && id[i] <= '9') || id[i] == '.' || id[i] == '-' || id[i] == '_')) id[i] = '_';
    /* identity of the cached frame: template id + version + content hash, and the engine version that drew it */
    snprintf(out, cap, "%s/%s-%s-%.16s-e%s.png", dir, id, g.tpl[k].version, g.tpl[k].sha, g.engine_version);
    return 0;
}
static void tplpv_reset(void *ui) {
    int k;
    for (k = 0; k < BB_SS_MAX_TPL; k++) {
        if (ui && g_tplpv_tex[k]) cui_image_destroy((cui_ctx *)ui, (cui_texture)g_tplpv_tex[k]);
        g_tplpv_tex[k] = 0; g_tplpv_st[k] = TPV_PENDING; g_tplpv_path[k][0] = 0;
    }
    q_tplpv = -1;
    for (k = 0; k < g.ntpl; k++) {
        if (tplpv_path(k, g_tplpv_path[k], sizeof g_tplpv_path[k])) { g_tplpv_path[k][0] = 0; continue; }   /* no workspace yet: later */
        if (bbf_exists(g_tplpv_path[k]) == 1) g_tplpv_st[k] = BBF_OK;   /* cached: loaded into the UI on demand */
        else if (q_tplpv < 0) q_tplpv = k;
    }
}
static int sched_tplpv(void) {
    cJSON *t, *b; int k = q_tplpv;
    while (k >= 0 && k < g.ntpl && g_tplpv_st[k] != TPV_PENDING) k++;
    if (k < 0 || k >= g.ntpl) { q_tplpv = -1; return 0; }
    q_tplpv = k + 1 < g.ntpl ? k + 1 : -1;
    t = cJSON_Parse(SS_SAMPLE);
    b = new_body(t, "00000000-0000-4000-8000-000000000000", g.tpl[k].id);
    {   cJSON *keep = g_body; g_body = b; sha_of_transcript(); J.req = compose_request(1); g_body = keep; }
    cJSON_Delete(b);
    cpy(J.path, sizeof J.path, g_tplpv_path[k]);
    J.at_us = 950000; J.fmt = k;
    submit(J_TPLPV, "Subtitle Studio: template sample", "ss.busy.catalog");
    return 1;
}
/* tests and the view: TPV_PENDING (1) not rendered yet, BBF_OK, or the failure */
uint64_t bb_ss_tpl_preview(int k) { return k >= 0 && k < BB_SS_MAX_TPL ? g_tplpv_tex[k] : 0; }
int bb_ss_tpl_preview_status(int k) { return k >= 0 && k < BB_SS_MAX_TPL ? g_tplpv_st[k] : BBF_E_ARG; }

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
        tplpv_reset(ui);
        break;
    case J_TPLPV:
        g_tplpv_st[J.fmt] = J.st == BBF_OK ? BBF_OK : J.st;
        if (J.st != BBF_OK) cpy(g.err, sizeof g.err, J.msg);
        if (J.st == BBF_OK && ui) {
            int w = 0, h = 0; cui_texture t = cui_image_load((cui_ctx *)ui, J.path, &w, &h);
            if (t) { if (g_tplpv_tex[J.fmt]) cui_image_destroy((cui_ctx *)ui, (cui_texture)g_tplpv_tex[J.fmt]); g_tplpv_tex[J.fmt] = (uint64_t)t; }
        }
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
    if (q_handoff_text) {
        /* Media handoff: validated by the engine's compose (the same request the project makes); nothing stored before */
        cJSON *t = cJSON_Parse(q_handoff_text), *b;
        J.in_text = q_handoff_text; q_handoff_text = NULL;
        J.path2[0] = 0;
        if (!cJSON_IsObject(t) || !js(t, "schema") || strcmp(js(t, "schema"), SS_TR_SCHEMA)) { cJSON_Delete(t); free(J.in_text); J.in_text = NULL; g.import_status = BBF_E_FORMAT; return; }
        b = new_body(t, q_handoff_content, default_template());
        {   cJSON *keep = g_body; g_body = b; sha_of_transcript(); J.req = compose_request(1); g_body = keep; }
        cJSON_Delete(b);
        J.kind = 3; g.import_kind = 3;
        submit(J_IMPORT, "Subtitle Studio: open transcript", "ss.busy.import");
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
    if (!g_body) { if (q_tplpv >= 0) sched_tplpv(); return; }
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
    if (q_tplpv >= 0) sched_tplpv();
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
    /* the sample frames are cached in the open workspace: (re)plan them once a workspace is there */
    if (g_engine_ok && g.catalog_status == BBF_OK && g.ntpl > 0 && !g_tplpv_path[0][0] && J.op == J_NONE && store()) tplpv_reset(ui);
    if (ui) { int k; for (k = 0; k < g.ntpl && k < BB_SS_MAX_TPL; k++) if (!g_tplpv_tex[k] && g_tplpv_st[k] == BBF_OK && g_tplpv_path[k][0]) {
        int w = 0, h = 0; cui_texture t = cui_image_load((cui_ctx *)ui, g_tplpv_path[k], &w, &h);
        if (t) g_tplpv_tex[k] = (uint64_t)t; else g_tplpv_st[k] = BBF_E_IO; } }
    c = ctx();
    /* the live context changed (workspace switch / close, registry restore): nothing of the old scope survives */
    if ((c != NULL) != g_ctx_have || (c && (c->generation != g_ctx_gen || strcmp(g_ws, c->scope.workspace_id) || strcmp(g_brand, c->scope.brand_id)))) {
        int scope_changed = !c || strcmp(g_ws, c->scope.workspace_id) || strcmp(g_brand, c->scope.brand_id);
        g_ctx_have = c != NULL;
        g_ctx_gen = c ? c->generation : 0;
        cpy(g_ws, sizeof g_ws, c ? c->scope.workspace_id : "");
        cpy(g_brand, sizeof g_brand, c ? c->scope.brand_id : "");
        if (scope_changed && J.op == J_NONE) { project_clear(); if (g.state == BB_SS_READY) g.state = BB_SS_LIST; }
        if (scope_changed && J.op == J_NONE) tplpv_reset(ui);   /* another workspace keeps its own cached frames */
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
    {   /* the content item's stage can change outside the Studio (approval, publication): re-read it about once a second */
        static double last; double now = bbf_now();
        if (g.state == BB_SS_READY && g.content_id[0] && now - last > 0.5) { last = now; stage_refresh(); }
    }
    schedule();
    return bb_ss_pending();
}
/* diagnostic for the functional suite: what keeps the Studio busy (printed when a wait times out) */
int bb_ss_pending(void) { return J.op != J_NONE || q_compose || (q_preview && g_doc) || q_catalog || q_install || q_import_path || q_handoff_text || q_export >= 0 || (q_spot >= 0 && g_doc) || q_tplpv >= 0; }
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
    free(q_handoff_text); q_handoff_text = NULL;
    q_tplpv = -1;
    while (J.op != J_NONE) {
        if (J.j && bbf_job_done(J.j)) { complete(NULL); continue; }
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_sleep_ms(5);
    }
    return BBF_OK;
}
void bb_ss_forget_textures(void) { g.pv_tex = 0; memset(g.spot_tex, 0, sizeof g.spot_tex); memset(g_tplpv_tex, 0, sizeof g_tplpv_tex); }
