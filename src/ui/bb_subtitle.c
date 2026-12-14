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
#include "bbf/bbf_storage_revision.h"
#include "bbf/bbf_ui.h"
#include "bb_ss_tref.h"              /* I03 B: transcript_ref consumer (PR #115 candidate) */
#include "../core/bbf_jcs.h"        /* the core's RFC 8785 canonicaliser: transcript_sha256 = SHA-256(JCS(transcript)) */
#include <cui/cui.h>
#include <cJSON.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SS_MODULE "bb.subtitle"
#define SS_MODULE_FP32_ENG "1.2.0-eng.1"   /* BB-PRODUCT-INT06: issued FP32 engineering engine (optional, user-installed) */
#define SS_CAP "subtitle@1"
#define SS_TPL_PACK "bb.tpl.core"
#define SS_FONT_PACK "font.base"
#define SS_DOC_KIND "subtitle_doc"
#define SS_DOC_SCHEMA "blueberry.subtitle_compose_request.v1"
/* I03 B: blueberry.subtitle_project.v1 with transcript_ref (PR #115 candidate, NOT ADMITTED). The same schema name was
 * used by D-SS-02 parts projects ("transcript_parts" + manifest): those are recognised by shape and stay read-only. */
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
static uint64_t g_reg_seen;   /* PRV-008: registry revision the resolution reflects */
static int g_loads;
static uint64_t g_ctx_gen;
static int g_ctx_have;
static char g_ws[37], g_brand[37];

static cJSON *g_body;                    /* the open project: SubtitleComposeInput (owned) */
static cJSON *g_doc;                     /* the last composed SubtitleDocument (owned) */
static cJSON *g_ref;                     /* I03: the open project's verified transcript_ref (owned) */
static cJSON *g_src;                     /* I03: the verified, reassembled source transcript, unedited (owned; edits = diff) */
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
static bb_ss_model_route g_route;   /* PH06-SEM-ACT03: FP32 compose route (empty = none) */
static int J_via_route;             /* the running J was handed to g_route (no J.j) */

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
    {   /* P1/P2 (I04): low against the transcript's OWN threshold, null confidence stays unknown; a word's timing is
         * "edited" only when it differs from the verified source word with the same stable id (never inferred) */
        const cJSON *thr = cJSON_GetObjectItemCaseSensitive(tr(), "low_confidence_threshold"), *sw;
        int k2;
        g.low_threshold = cJSON_IsNumber(thr) ? thr->valuedouble : 0;
        g.conf_unknown = g.conf_low = g.timing_edited = 0;
        for (k2 = 0; k2 < g.nwords; k2++) {
            bb_ss_word *w = &g.w[k2];
            w->low = w->has_conf && w->conf < g.low_threshold;
            g.conf_unknown += !w->has_conf; g.conf_low += w->low;
            w->timing_edited = 0;
            if (g_src) cJSON_ArrayForEach(sw, cJSON_GetObjectItemCaseSensitive(g_src, "words"))
                if (js(sw, "id") && !strcmp(js(sw, "id"), w->id)) { w->timing_edited = jll(sw, "start_us") != w->start_us || jll(sw, "end_us") != w->end_us; break; }
            g.timing_edited += w->timing_edited;
        }
        cpy(g.word_timing, sizeof g.word_timing, js(cJSON_GetObjectItemCaseSensitive(tr(), "engine"), "word_timing"));
    }
    g.duration_us = g.nwords ? g.w[g.nwords - 1].end_us : 0;
    cpy(g.language, sizeof g.language, js(g_body, "language"));
    g.rtl = js(tr(), "direction") && !strcmp(js(tr(), "direction"), "rtl");
    g.media_w = (int)jn(cJSON_GetObjectItemCaseSensitive(g_body, "media"), "width", 1080);
    g.media_h = (int)jn(cJSON_GetObjectItemCaseSensitive(g_body, "media"), "height", 1920);
    g.provider_rules = !(js(sem(), "provider") && !strcmp(js(sem(), "provider"), "off"));
    g.provider_model = js(sem(), "provider") && !strcmp(js(sem(), "provider"), "model");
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
        /* BB-PRODUCT-INT06: the optional FP32 engineering engine (installed by the user from the Optional card) is kept
         * active; the kit never re-imports the accepted 1.1.0 over it (removing the FP32 engine re-activates 1.1.0) */
        if (!strcmp(order[i], SS_MODULE) && bbf_pkg_active(jb->pm, order[i], have, sizeof have, NULL, 0) == 1 && !strcmp(have, SS_MODULE_FP32_ENG)) continue;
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
/* PH06-SEM-ACT03: the FP32 compose on the activation controller's job worker: the same two subtitle@1 compose calls */
static int model_work(void *arg, volatile int *cancel, char *msg, size_t cap) {
    ss_job *jb = (ss_job *)arg;
    (void)cancel;   /* the engine call itself is cancelled through the host job (bbf_job_cancel of the FP32 job) */
    jb->st = engine_call(jb->host, jb->req, NULL, &jb->res, jb->msg, sizeof jb->msg);
    if (jb->st == BBF_OK && jb->req2) jb->st2 = engine_call(jb->host, jb->req2, NULL, &jb->res2, NULL, 0);
    if (msg && cap) cpy(msg, cap, jb->msg);
    return jb->st;
}
static void complete(void *ui);
static int submit(int op, const char *title, const char *busy_key) {
    bbf_error e; memset(&e, 0, sizeof e);
    J.op = op; J.st = J.st2 = -999; J.res = J.res2 = NULL; J.err[0] = J.msg[0] = 0; J.out = NULL;
    J.host = g_host;
    J_via_route = 0;
    if (op == J_COMPOSE && g.provider_model && g_route.submit) {   /* explicit FP32: the activation controller's job */
        char m[480] = ""; int rs = g_route.submit(g_route.user, model_work, &J, m, sizeof m);
        if (rs != BBF_OK) {   /* refused before any job (opt-in, installed, admission, prepare): the compose's truthful result */
            J.st = rs; cpy(J.msg, sizeof J.msg, m[0] ? m : bbf_status_name(rs));
            J.j = NULL; complete(NULL);
            return rs;
        }
        J_via_route = 1; J.j = NULL;
        g.busy = 1; g.busy_what = busy_key;
        return BBF_OK;
    }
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
    /* I03 C-1 (executed U172): the storage envelope marks a tombstone with "deleted_at" (a time), not a boolean "deleted";
     * the I02 check read a member that never exists, so a deleted content item was never blocked here */
    if (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "deleted_at")) || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "deleted")))
        cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.tombstoned");
    cJSON_Delete(o);
    if (!strcmp(g.content_stage, "published")) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.published_content_protected");
    else if (!strcmp(g.content_stage, "scheduled")) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.publication_active");
    if (g.legacy) cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.legacy_record");   /* previous engineering records stay read-only */
}

/* ---- I03 B / I04: the project REFERENCES its source transcript (blueberry.subtitle_project.v1 transcript_ref, the
 * shared transcript contract ADMITTED at PR #115 e76354bf; engineering configuration only). The transcript documents
 * (Media's, or the one a file import writes once) are immutable; the project document holds the exact references with
 * the producer's completeness commitment (copied verbatim, never rebuilt or re-committed), the user's word edits and
 * the overrides. Verification (R0a..R14) and reassembly: bb_ss_tref.c. Nothing is copied, nothing is migrated. */
typedef struct tref_ctx { bbf_scope sc; const cJSON *ref; } tref_ctx;
/* R14: every stored revision-1 transcript document of (content_id, transcript_id), tombstoned ones included
 * (bbf_entity_list_json include_deleted 1, TRANSCRIPT_REF.md section 2). A document is immutable, so its head data is
 * its revision-1 data; one whose head moved past revision 1 is still listed (it is a stored part of that transcript). */
static char *tref_list(void *u, const char *cid, const char *tid) {
    tref_ctx *c = (tref_ctx *)u; bbf_error e; char *j, *out; cJSON *a, *o, *ids;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(store(), &c->sc, "document", 1, &e);
    if (!j) return NULL;
    a = cJSON_Parse(j); bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return NULL; }
    ids = cJSON_CreateArray();
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body");
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_TR_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_TR_SCHEMA)) continue;
        if (!js(d, "content_id") || !cid || strcmp(js(d, "content_id"), cid) || !js(b, "transcript_id") || !tid || strcmp(js(b, "transcript_id"), tid)) continue;
        if (js(o, "id")) cJSON_AddItemToArray(ids, cJSON_CreateString(js(o, "id")));
    }
    out = print(ids);
    cJSON_Delete(ids); cJSON_Delete(a);
    return out;
}
/* the exact stored revision (document_id, rev) as {"sha256", "data"} text: the head when it is that revision, else the
 * revision read by its exact (rev, referenced digest) through the revision API (a transcript is written once, so the
 * head IS revision 1 unless something changed it; such a change is then caught by R4 against the stored digest) */
static char *tref_get(void *u, const char *doc, long long rev) {
    tref_ctx *c = (tref_ctx *)u; bbf_error e; char *j, *out = NULL; cJSON *o, *r;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(store(), &c->sc, "document", doc, &e);
    o = j ? cJSON_Parse(j) : NULL;
    bbf_free(j);
    if (o && (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "deleted_at")) || !cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(o, "data")))) { cJSON_Delete(o); return NULL; }   /* a tombstoned part is missing */
    if (o && jll(o, "rev") != rev) {
        const cJSON *p; bbf_rev_ref ref; char *t;
        cJSON_Delete(o); o = NULL;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        ref.rev = rev; ref.sha256[0] = 0;
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(c->ref, "parts")) if (js(p, "document_id") && !strcmp(js(p, "document_id"), doc)) cpy(ref.sha256, sizeof ref.sha256, js(p, "revision_sha256"));
        memset(&e, 0, sizeof e);
        t = bbf_entity_revision_get_json(store(), &c->sc, "document", doc, &ref, &e);
        o = t ? cJSON_Parse(t) : NULL;
        bbf_free(t);
        if (o && !cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(o, "data"))) { cJSON_Delete(o); o = NULL; }
    }
    if (!o) return NULL;
    r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "sha256", js(o, "sha256") ? js(o, "sha256") : "");
    cJSON_AddItemToObject(r, "data", cJSON_DetachItemFromObjectCaseSensitive(o, "data"));
    out = print(r);
    cJSON_Delete(r); cJSON_Delete(o);
    return out;
}
static int verify_ref(const cJSON *ref, const char *project_cid, cJSON **whole, bb_ss_tref_result *r) {
    tref_ctx c; int st;
    memset(r, 0, sizeof *r);
    if (scope(&c.sc)) return r->status = BBF_E_UNAVAILABLE;
    c.ref = ref;
    st = bb_ss_tref_verify(ref, project_cid, SS_ENTITY_MAX, tref_get, tref_list, &c, whole, r);
    g.ref_status = st; cpy(g.ref_reason, sizeof g.ref_reason, r->reason); cpy(g.ref_rule, sizeof g.ref_rule, r->rule);
    return st;
}
/* localized key of a transcript_ref refusal: ss.reason.ref_<reason> (verified / tampered / incomplete sources) */
static void ref_reason_key(const bb_ss_tref_result *r, char *out, size_t cap) {
    static const char *const INCOMPLETE[] = { "missing_part", "range_gap", "part_count", "commitment", "incomplete_set", "extent_mismatch", "unreferenced_part", NULL };
    int k;
    for (k = 0; INCOMPLETE[k]; k++) if (!strcmp(r->reason, INCOMPLETE[k])) { cpy(out, cap, "ss.reason.source_incomplete"); return; }
    if (!strcmp(r->reason, "reader")) cpy(out, cap, "ss.reason.storage");
    else if (!strcmp(r->reason, "cross_content") || !strcmp(r->reason, "cross_transcript")) cpy(out, cap, "ss.reason.source_ambiguous");
    else cpy(out, cap, "ss.reason.source_tampered");
}
/* a one-document reference to a stored transcript document (the reference of a transcript that fits one document);
 * digests computed from the STORED text: revision = SHA-256(JCS(data)), body = SHA-256(JCS(data.body)).
 * The completeness commitment is the PRODUCER's statement (TRANSCRIPT_REF.md section 2). The Studio states it only where
 * it is the truth without a guess: a document with a null range is one whole-source part ({whole_source, null, 1});
 * a ranged document the Studio itself writes (a file import) covers exactly its stated range ({requested_range, range,
 * 1}: the file claims that range, never the whole recording). A ranged document of another producer has no reference
 * here (NULL, *ranged = 1): whole-source and requested-range identity come only from that producer's own reference. */
static cJSON *ref_single_c(const char *doc_id, const char *entity_text, int own_write, int *ranged) {
    cJSON *o = cJSON_Parse(entity_text), *ref, *parts, *p; const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *rg;
    char rs[65] = "", bs[65] = "", *dt = NULL;
    if (!d) { cJSON_Delete(o); return NULL; }
    {   /* the data member's own text: digests on the exact stored values */
        dt = print(d);
        if (!dt || bb_ss_jcs_member(dt, NULL, rs, NULL) != BBF_OK || bb_ss_jcs_member(dt, "body", bs, NULL) != BBF_OK) { free(dt); cJSON_Delete(o); return NULL; }
        free(dt);
    }
    ref = cJSON_CreateObject();
    cJSON_AddStringToObject(ref, "transcript_id", js(cJSON_GetObjectItemCaseSensitive(d, "body"), "transcript_id") ? js(cJSON_GetObjectItemCaseSensitive(d, "body"), "transcript_id") : "");
    cJSON_AddStringToObject(ref, "content_id", js(d, "content_id") ? js(d, "content_id") : "");
    cJSON_AddStringToObject(ref, "digest_basis", BB_SS_TREF_BASIS);
    parts = cJSON_AddArrayToObject(ref, "parts");
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "document_id", doc_id);
    cJSON_AddNumberToObject(p, "rev", 1);
    cJSON_AddStringToObject(p, "revision_sha256", rs);
    cJSON_AddStringToObject(p, "body_sha256", bs);
    rg = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(d, "body"), "source"), "range_us");
    cJSON_AddItemToObject(p, "range_us", cJSON_IsObject(rg) ? cJSON_Duplicate(rg, 1) : cJSON_CreateNull());
    cJSON_AddItemToArray(parts, p);
    if (ranged) *ranged = cJSON_IsObject(rg);
    if (cJSON_IsObject(rg) && !own_write) { cJSON_Delete(ref); cJSON_Delete(o); return NULL; }
    {   cJSON *c = cJSON_CreateObject();
        cJSON_AddStringToObject(c, "scope", cJSON_IsObject(rg) ? "requested_range" : "whole_source");
        cJSON_AddItemToObject(c, "extent_us", cJSON_IsObject(rg) ? cJSON_Duplicate(rg, 1) : cJSON_CreateNull());
        cJSON_AddNumberToObject(c, "part_count", 1);
        /* member order of the schema: transcript_id, content_id, digest_basis, commitment, parts */
        cJSON_DetachItemViaPointer(ref, parts);
        cJSON_AddItemToObject(ref, "commitment", c);
        cJSON_AddItemToObject(ref, "parts", parts); }
    cJSON_Delete(o);
    return ref;
}
static cJSON *ref_single(const char *doc_id, const char *entity_text) { return ref_single_c(doc_id, entity_text, 0, NULL); }
/* segments follow their words (bounds and text rebuilt, empty ones removed, ids unchanged) - the editor's rule, applied
 * the same way when a project's stored edits are re-applied on open */
static void rebuild_segments_of(cJSON *t) {
    cJSON *segs = cJSON_GetObjectItemCaseSensitive(t, "segments"), *s, *w, *words = cJSON_GetObjectItemCaseSensitive(t, "words");
    int i = 0;
    while ((s = cJSON_GetArrayItem(segs, i)) != NULL) {
        const char *sid = js(s, "id"); long long a = -1, b = 0; char text[10001] = ""; int n = 0;
        cJSON_ArrayForEach(w, words) {
            if (!js(w, "segment_id") || !sid || strcmp(js(w, "segment_id"), sid)) continue;
            if (a < 0 || jll(w, "start_us") < a) a = jll(w, "start_us");
            if (jll(w, "end_us") > b) b = jll(w, "end_us");
            if (n++) strncat(text, " ", sizeof text - strlen(text) - 1);
            strncat(text, js(w, "text") ? js(w, "text") : "", sizeof text - strlen(text) - 1);
        }
        if (!n) { cJSON_DeleteItemFromArray(segs, i); continue; }
        set_num(s, "start_us", (double)a); set_num(s, "end_us", (double)b); set_str(s, "text", text);
        i++;
    }
}
/* the open compose input (g_body) -> the project document body (subtitle_project.v1): exact refs, edits, overrides */
static cJSON *project_body(const cJSON *body, const cJSON *ref, const cJSON *src) {
    cJSON *p = cJSON_CreateObject(), *edits = NULL, *se; const cJSON *sem_in = cJSON_GetObjectItemCaseSensitive(body, "semantic");
    if (bb_ss_tref_diff(src, cJSON_GetObjectItemCaseSensitive(body, "transcript"), &edits) != BBF_OK) { cJSON_Delete(p); return NULL; }
    cJSON_AddStringToObject(p, "schema", SS_PROJ_SCHEMA);
    cJSON_AddStringToObject(p, "document_id", js(body, "document_id") ? js(body, "document_id") : "");
    cJSON_AddStringToObject(p, "content_id", js(body, "content_id") ? js(body, "content_id") : "");
    cJSON_AddItemToObject(p, "transcript_ref", cJSON_Duplicate(ref, 1));
    cJSON_AddItemToObject(p, "edits", edits);
    cJSON_AddItemToObject(p, "media", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(body, "media"), 1));
    cJSON_AddStringToObject(p, "language", js(body, "language") ? js(body, "language") : "fa");
    cJSON_AddItemToObject(p, "style_ref", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(body, "style_ref"), 1));
    cJSON_AddItemToObject(p, "style", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(body, "style"), 1));
    cJSON_AddItemToObject(p, "rules", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(body, "rules"), 1));
    se = cJSON_AddObjectToObject(p, "semantic");
    cJSON_AddStringToObject(se, "provider", js(sem_in, "provider") ? js(sem_in, "provider") : "rules");
    cJSON_AddNullToObject(se, "model_pin");   /* the optional model is not available in this build (Issue #69 / #105) */
    cJSON_AddItemToObject(p, "overrides", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(sem_in, "overrides"), 1));
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(p, "overrides"))) cJSON_ReplaceItemInObjectCaseSensitive(p, "overrides", cJSON_CreateArray());
    return p;
}
/* the project body + the verified, edited transcript (consumed) -> the unchanged subtitle@1 compose input */
static cJSON *compose_body(const cJSON *p, cJSON *transcript) {
    cJSON *b = cJSON_CreateObject(), *se; const cJSON *ov = cJSON_GetObjectItemCaseSensitive(p, "overrides");
    cJSON_AddStringToObject(b, "schema", SS_DOC_SCHEMA);
    cJSON_AddStringToObject(b, "document_id", js(p, "document_id") ? js(p, "document_id") : "");
    cJSON_AddStringToObject(b, "content_id", js(p, "content_id") ? js(p, "content_id") : "");
    cJSON_AddItemToObject(b, "transcript", transcript);
    cJSON_AddStringToObject(b, "transcript_sha256", "");
    cJSON_AddItemToObject(b, "media", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(p, "media"), 1));
    cJSON_AddStringToObject(b, "language", js(p, "language") ? js(p, "language") : "fa");
    cJSON_AddItemToObject(b, "style_ref", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(p, "style_ref"), 1));
    cJSON_AddItemToObject(b, "style", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(p, "style"), 1));
    cJSON_AddItemToObject(b, "rules", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(p, "rules"), 1));
    se = cJSON_AddObjectToObject(b, "semantic");
    cJSON_AddStringToObject(se, "provider", js(cJSON_GetObjectItemCaseSensitive(p, "semantic"), "provider") ? js(cJSON_GetObjectItemCaseSensitive(p, "semantic"), "provider") : "rules");
    cJSON_AddItemToObject(se, "overrides", cJSON_IsArray(ov) ? cJSON_Duplicate(ov, 1) : cJSON_CreateArray());
    return b;
}
/* stored subtitle_project.v1 projects (with transcript_ref) of (content_id, transcript_id): count, the first id */
static int find_projects(const char *cid, const char *tid, char out_id[37]) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a, *o; int n = 0;
    out_id[0] = 0;
    if (scope(&sc)) return -1;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(store(), &sc, "document", 0, &e);
    if (!j) return -1;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body"), *r = cJSON_GetObjectItemCaseSensitive(b, "transcript_ref");
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_PROJ_SCHEMA) || !cJSON_IsObject(r)) continue;
        if (!js(d, "content_id") || strcmp(js(d, "content_id"), cid) || !js(r, "transcript_id") || strcmp(js(r, "transcript_id"), tid)) continue;
        if (!n++) cpy(out_id, 37, js(o, "id"));
    }
    cJSON_Delete(a);
    return n;
}
/* the stored transcript documents of (content_id, transcript_id), each with its source-body digest and range; content_id
 * NULL = any content item. Returns the count (< 0 storage error). */
typedef struct tdoc_row { char id[37], cid[37], body_sha[65]; long long rev; int ranged; long long start_us, end_us; } tdoc_row;
static int find_transcripts(const char *cid, const char *tid, const char *asset_sha, tdoc_row *rows, int cap) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a, *o; int n = 0;
    if (scope(&sc)) return -1;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(store(), &sc, "document", 0, &e);
    if (!j) return -1;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body"), *src = cJSON_GetObjectItemCaseSensitive(b, "source");
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_TR_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_TR_SCHEMA)) continue;
        if (cid && (!js(d, "content_id") || strcmp(js(d, "content_id"), cid))) continue;
        if (tid && (!js(b, "transcript_id") || strcmp(js(b, "transcript_id"), tid))) continue;
        if (asset_sha && (!js(src, "asset_sha256") || strcmp(js(src, "asset_sha256"), asset_sha))) continue;
        if (n < cap) {
            char *dt = print(d);
            memset(&rows[n], 0, sizeof rows[n]);
            cpy(rows[n].id, 37, js(o, "id")); cpy(rows[n].cid, 37, js(d, "content_id")); rows[n].rev = jll(o, "rev");
            if (dt) bb_ss_jcs_member(dt, "body", rows[n].body_sha, NULL);
            free(dt);
            rows[n].ranged = cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(src, "range_us"));
            rows[n].start_us = rows[n].ranged ? jll(cJSON_GetObjectItemCaseSensitive(src, "range_us"), "start_us") : 0;
            rows[n].end_us = rows[n].ranged ? jll(cJSON_GetObjectItemCaseSensitive(src, "range_us"), "end_us") : 0;
        }
        n++;
    }
    cJSON_Delete(a);
    return n;
}

/* ---- previous engineering records, READ-ONLY (TRANSCRIPT_REF.md section 8: recognised by schema, never rewritten,
 * migrated or deleted): D-SS-01 A (subtitle_compose_request.v1 with an embedded transcript) and D-SS-02 parts
 * projects (subtitle_project.v1 with "transcript_parts" + manifest). Opened for viewing; Save is refused with a reason. */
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
        if (!t) t = cJSON_Duplicate(body, 1);
        else {
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "segments")) cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(t, "segments"), cJSON_Duplicate(x, 1));
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "words")) cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(t, "words"), cJSON_Duplicate(x, 1));
        }
        cJSON_Delete(o);
    }
    if (!t) return BBF_E_VERIFY;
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
    *out_body = b; *nparts = n;
    return BBF_OK;
}
/* which representation a stored project document uses: 0 subtitle_project.v1 + transcript_ref (current), 1 D-SS-01 A
 * compose request (legacy), 2 D-SS-02 parts project (legacy), -1 not a Studio project */
static int project_kind(const cJSON *d) {
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(d, "body");
    if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !js(d, "schema")) return -1;
    if (!strcmp(js(d, "schema"), SS_DOC_SCHEMA)) return 1;
    if (!strcmp(js(d, "schema"), SS_PROJ_SCHEMA)) return cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(b, "transcript_ref")) ? 0 : 2;
    return -1;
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
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b, *p;
        bb_ss_proj *r; int kind = project_kind(d);
        if (g.nproj >= BB_SS_MAX_PROJ) break;
        if (kind < 0) continue;
        r = &g.proj[g.nproj++];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, js(o, "id")); cpy(r->content_id, sizeof r->content_id, js(d, "content_id"));
        cpy(r->title, sizeof r->title, js(d, "title"));
        r->rev = jll(o, "rev");
        r->legacy = kind;
        b = cJSON_GetObjectItemCaseSensitive(d, "body");
        if (kind == 0) {   /* word count of the referenced documents (display only; opening verifies everything) */
            const cJSON *x; int nd = 0;
            r->parts = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(b, "transcript_ref"), "parts"));
            cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(b, "transcript_ref"), "parts")) {
                cJSON_ArrayForEach(x, a) {
                    if (!js(x, "id") || !js(p, "document_id") || strcmp(js(x, "id"), js(p, "document_id"))) continue;
                    r->words += cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(x, "data"), "body"), "words"));
                    nd++;
                }
            }
            cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(b, "edits")) r->words -= cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "deleted"));
            if (nd != r->parts) r->words = -1;   /* a referenced document is missing: opening will refuse it */
        } else if (kind == 2) {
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
    cJSON_Delete(g_ref); g_ref = NULL;
    cJSON_Delete(g_src); g_src = NULL;
    undo_clear();
    g.doc_id[0] = g.content_id[0] = g.title[0] = g.transcript_doc_id[0] = g.transcript_id[0] = 0;
    g.doc_rev = 0; g.doc_sha[0] = 0; g.dirty = 0; g.save_status = 0; g.saved_rev = 0; g.pins_status = 0; g.pins_added = 0;
    g.content_stage[0] = g.save_block_key[0] = g.save_reason_key[0] = 0; g.save_demoted = 0; g.pins_released_verified = 0;
    g.parts = 0; g.nparts = 0; g_nparts = 0; g.legacy = 0; g.nedits = 0;
    g.src_scope[0] = 0; g.src_extent_start_us = g.src_extent_end_us = -1; g.src_part_count = 0;
    g.conf_unknown = g.conf_low = g.timing_edited = 0; g.low_threshold = 0; g.word_timing[0] = 0;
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
/* section 4a for the open project: the verified set's commitment (scope, extent, part count) as the producer stated it */
static void set_source_summary(const bb_ss_tref_result *r) {
    cpy(g.src_scope, sizeof g.src_scope, r->scope);
    g.src_extent_start_us = r->extent_start_us; g.src_extent_end_us = r->extent_end_us;
    g.src_part_count = r->part_count;
}
/* a subtitle_project.v1 project: the referenced transcript is verified (every part, exact digests, R0..R12) before
 * anything opens; the stored edits are checked and applied in memory; one logical project for every length, but a
 * transcript of more than one part stays GATED (long-transcript editing is not enabled before combined acceptance) */
static int open_ref_project(const char *id, const cJSON *o) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *p = cJSON_GetObjectItemCaseSensitive(d, "body"), *ref = cJSON_GetObjectItemCaseSensitive(p, "transcript_ref");
    cJSON *whole = NULL, *edited, *b; bb_ss_tref_result r; char why[200], reason[40]; int st;
    g.open_reason_key[0] = 0;
    if (bb_ss_project_check(p, why, sizeof why) != BBF_OK || !js(p, "content_id") || !js(d, "content_id") || strcmp(js(p, "content_id"), js(d, "content_id"))) {
        cpy(g.err, sizeof g.err, why); cpy(g.open_reason_key, sizeof g.open_reason_key, "ss.reason.project_invalid"); return BBF_E_FORMAT;
    }
    /* every check R0a..R14 first (an incomplete or truncated reference is refused as such), then the gate: a verified
     * reference of more than one part stays GATED until combined acceptance */
    st = verify_ref(ref, js(d, "content_id"), &whole, &r);
    if (st != BBF_OK) { snprintf(g.err, sizeof g.err, "%s %s: %s", r.rule, r.reason, r.detail); ref_reason_key(&r, g.open_reason_key, sizeof g.open_reason_key); return st; }
    if (r.nparts > 1) { cJSON_Delete(whole); cpy(g.open_reason_key, sizeof g.open_reason_key, "ss.reason.long_gated"); return BBF_E_UNSUPPORTED; }
    st = bb_ss_tref_check_edits(cJSON_GetObjectItemCaseSensitive(p, "edits"), whole, reason, why, sizeof why);
    if (st != BBF_OK) { cJSON_Delete(whole); snprintf(g.err, sizeof g.err, "%s %s", reason, why); cpy(g.open_reason_key, sizeof g.open_reason_key, "ss.reason.project_invalid"); return st; }
    edited = cJSON_Duplicate(whole, 1);
    bb_ss_tref_apply_edits(edited, cJSON_GetObjectItemCaseSensitive(p, "edits"));
    if (cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(p, "edits")) > 0) rebuild_segments_of(edited);
    b = compose_body(p, edited);
    open_body(id, b, jll(o, "rev"), js(o, "sha256"), js(d, "content_id"), js(d, "title"));
    g_ref = cJSON_Duplicate(ref, 1);
    g_src = whole;
    g.nparts = r.nparts; g.nedits = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(p, "edits"));
    set_source_summary(&r);
    mirror_load();   /* per-word timing provenance against the now known source */
    cpy(g.transcript_doc_id, sizeof g.transcript_doc_id, js(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(ref, "parts"), 0), "document_id"));
    cpy(g.transcript_id, sizeof g.transcript_id, js(ref, "transcript_id"));
    return BBF_OK;
}
int bb_ss_open(const char *id) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o, *d, *b; ss_part parts[BB_SS_PARTS_MAX]; int np = 0, kind, st;
    ss_init();
    memset(&e, 0, sizeof e);
    g.open_reason_key[0] = 0;
    if (!g_engine_ok) return BBF_E_UNAVAILABLE;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    if (J.op != J_NONE) return BBF_E_BUSY;
    j = bbf_entity_get_json(store(), &sc, "document", id, &e);
    if (!j) { cpy(g.err, sizeof g.err, e.message); return g.last_status = e.code ? e.code : BBF_E_NOT_FOUND; }
    o = cJSON_Parse(j); bbf_free(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    kind = project_kind(d);
    if (kind < 0) { cJSON_Delete(o); return g.last_status = BBF_E_FORMAT; }
    if (kind == 0) { st = open_ref_project(id, o); cJSON_Delete(o); return g.last_status = st; }
    /* previous engineering records: read-only */
    if (kind == 2) {
        st = parts_open(cJSON_GetObjectItemCaseSensitive(d, "body"), &b, parts, &np);
        if (st != BBF_OK) { cJSON_Delete(o); cpy(g.open_reason_key, sizeof g.open_reason_key, "ss.reason.source_tampered"); return g.last_status = st; }   /* never a partial transcript */
    } else b = cJSON_DetachItemFromObjectCaseSensitive(d, "body");
    open_body(id, b, jll(o, "rev"), js(o, "sha256"), js(d, "content_id"), js(d, "title"));
    g.legacy = kind;
    if (kind == 2) { memcpy(g_parts, parts, sizeof parts[0] * (size_t)np); g_nparts = np; g.parts = 1; g.nparts = np; }
    cpy(g.save_block_key, sizeof g.save_block_key, "ss.reason.legacy_record");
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
    if (st != BBF_OK) cpy(g.err, sizeof g.err, jb.err);   /* SS-INT-1: the package manager's own reason, never a stale one */
    /* SS-INT-1: the main thread never waits for the package manager (pkg_owner: try once), so a template-pack lease
     * refused because another thread owns the manager at this instant (a preview render, a catalog read, an install)
     * is BBF_E_BUSY: the template's identity is not known now. It is never reported as a missing template. */
    if (st == BBF_E_BUSY) { free(jb.out); return BBF_E_BUSY; }
    if (st != BBF_OK) { free(jb.out); return st == BBF_E_VERIFY ? BBF_E_VERIFY : BBF_E_NOT_FOUND; }
    a = cJSON_Parse(jb.out); free(jb.out);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(a, "templates")) {
        if (!js(x, "id") || strcmp(js(x, "id"), g.pin_id) || !js(x, "version") || strcmp(js(x, "version"), g.pin_version)) continue;
        found = js(x, "sha256") && !strcmp(js(x, "sha256"), g.pin_sha) ? BBF_OK : BBF_E_VERIFY;
    }
    cJSON_Delete(a);
    return found;
}
/* the project document -> storage against the exact base it was opened from; verified pins first; ONE document write
 * in ONE transaction; a refusal changes nothing and says why. The transcript documents are never written by a save:
 * user edits and overrides live in the project document only (TRANSCRIPT_REF.md section 5). */
int bb_ss_save(void) {
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char op[37], outid[37], *data = NULL, added[2][37], why[200]; int st, nadded = 0, was_approved;
    cJSON *p;
    ss_init();
    memset(&e, 0, sizeof e);
    if (!g_body || g.state != BB_SS_READY) return BBF_E_STATE;
    g.save_reason_key[0] = 0; g.save_demoted = 0; g.pins_released_verified = 0;
    if (g.legacy || !g_ref || !g_src) { cpy(g.save_reason_key, sizeof g.save_reason_key, "ss.reason.legacy_record"); return g.save_status = BBF_E_STATE; }
    if (scope(&sc)) return g.save_status = BBF_E_UNAVAILABLE;
    /* QF-2: the template identity must be verified now (installed, exact version, exact SHA-256), never assumed */
    st = pin_verify_now();
    if (st == BBF_E_BUSY) {   /* SS-INT-1: not verified now, nothing written, the pin state and the edits are kept; retry */
        cpy(g.save_reason_key, sizeof g.save_reason_key, "ss.reason.packages_busy");
        return g.save_status = BBF_E_BUSY;
    }
    if (st != BBF_OK) {
        g.pin_state = st == BBF_E_VERIFY ? BB_PIN_VERIFY : BB_PIN_NOT_FOUND;
        cpy(g.save_reason_key, sizeof g.save_reason_key, st == BBF_E_VERIFY ? "ss.reason.template_changed" : "ss.reason.template_missing");
        return g.save_status = st == BBF_E_VERIFY ? BBF_E_VERIFY : BBF_E_NOT_FOUND;
    }
    /* Content Domain stage policy (storage enforces it; refused before anything is written, pins included) */
    stage_refresh();
    if (g.save_block_key[0]) { cpy(g.save_reason_key, sizeof g.save_reason_key, g.save_block_key); return g.save_status = BBF_E_STATE; }
    was_approved = !strcmp(g.content_stage, "approved");
    p = project_body(g_body, g_ref, g_src);
    if (!p || bb_ss_project_check(p, why, sizeof why) != BBF_OK) { cJSON_Delete(p); cpy(g.err, sizeof g.err, p ? why : "an edited word is not in the source transcript"); cpy(g.save_reason_key, sizeof g.save_reason_key, "ss.reason.project_invalid"); return g.save_status = BBF_E_FORMAT; }
    data = doc_data(p, SS_DOC_KIND, SS_PROJ_SCHEMA, g.content_id, g.title);
    cJSON_Delete(p);
    if (!data) return g.save_status = BBF_E_FORMAT;
    st = pin_packages(added, 2, &nadded);
    g.pins_status = st;
    if (st != BBF_OK) { g.pins_released_verified = release_pins(added, nadded); g.pins_added = 0; free(data); reason_key(st, g.err, g.save_reason_key, sizeof g.save_reason_key); return g.save_status = st; }
    st = bbf_tx_begin(store(), &e);
    if (st == BBF_OK) {
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        if (g.doc_rev == 0) st = bbf_entity_create(store(), &sc, "document", g.doc_id, data, outid, &ref, op, &e);
        else st = bbf_entity_update(store(), &sc, "document", g.doc_id, g.doc_rev, g.doc_sha, data, &ref, op, &e);
        if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
        else bbf_tx_rollback(store());
    }
    free(data);
    if (st != BBF_OK) {
        if (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store());
        g.pins_released_verified = release_pins(added, nadded); g.pins_added = 0;
        cpy(g.err, sizeof g.err, e.message);
        reason_key(st, e.message, g.save_reason_key, sizeof g.save_reason_key);
        stage_refresh();
        return g.save_status = st;
    }
    g.doc_rev = ref.rev; cpy(g.doc_sha, sizeof g.doc_sha, ref.sha256); g.saved_rev = ref.rev;
    g.dirty = 0;
    {   cJSON *ed = NULL; if (bb_ss_tref_diff(g_src, tr(), &ed) == BBF_OK) g.nedits = cJSON_GetArraySize(ed); cJSON_Delete(ed); }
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
static char *q_handoff_text;             /* owned: the handoff transcript body (verified, reassembled) */
static cJSON *q_handoff_ref;             /* owned: its verified transcript_ref (I03 B) */
/* PRV-R04 (PRV-022): bb_ss_path_normalize / bb_ss_file_kind live in bb_ss_path.c (pure, unit-tested) */
static int import_refuse_now(int st, const char *key, const char *detail) {
    g.import_status = st;
    cpy(g.import_reason_key, sizeof g.import_reason_key, key);
    cpy(g.import_err, sizeof g.import_err, detail ? detail : "");
    g.import_rollback = 0; g.import_kind = 0; g.import_reopened = 0;
    return st;
}
/* PRV-R04 (PRV-022): the reason of a source file that could not be read, never a "pinned package" message */
static const char *file_read_reason(int st) {
    return st == BBF_E_NOT_FOUND ? "ss.reason.file_missing" : st == BBF_E_FORBIDDEN ? "ss.reason.file_not_local" : "ss.reason.file_unreadable";
}
int bb_ss_import_file(const char *path) {
    char p[1100];
    int kind;
    ss_init();
    g.import_status = 0; g.import_err[0] = 0; g.import_reason_key[0] = 0; g.import_rollback = 0;
    if (!g_engine_ok) return import_refuse_now(BBF_E_UNAVAILABLE, "ss.reason.renderer_unavailable", "");
    if (scope(&(bbf_scope){ 0 })) return import_refuse_now(BBF_E_UNAVAILABLE, "ss.reason.no_workspace", "");
    if (bb_ss_path_normalize(path, p, sizeof p) != BBF_OK || !p[0]) return import_refuse_now(BBF_E_ARG, "ss.reason.path_empty", "");
    /* a text-only import needs neither Media nor speech recognition: the subtitle engine alone validates it */
    kind = bb_ss_file_kind(p);
    if (kind == BB_SS_FILE_MEDIA) return import_refuse_now(BBF_E_UNSUPPORTED, "ss.reason.file_is_media", p);
    if (kind == BB_SS_FILE_OTHER) return import_refuse_now(BBF_E_UNSUPPORTED, "ss.reason.file_unsupported", p);
    if (!bbf_exists(p)) return import_refuse_now(BBF_E_NOT_FOUND, "ss.reason.file_missing", p);
    free(q_import_path); q_import_path = dup(p);
    free(q_handoff_text); q_handoff_text = NULL;
    return BBF_OK;
}
static void sample_path(char *p, size_t cap) {
    char k[1024];
    kit_dir(k, sizeof k);
    snprintf(p, cap, "%s/samples/transcript_synthetic_mixed_fa.json", k);
}
int bb_ss_pkg_active(const char *package_id, char *ver, size_t cap) {
    char v[64] = "";
    int r;
    if (ver && cap) ver[0] = 0;
    if (!pm() || !package_id) return -1;
    r = bbf_pkg_active(pm(), package_id, v, sizeof v, NULL, 0) == 1;
    if (r && ver && cap) cpy(ver, cap, v);
    return r;
}
int bb_ss_sample_available(void) { char p[1200]; sample_path(p, sizeof p); return bbf_exists(p) ? 1 : 0; }
int bb_ss_import_sample(void) {
    char p[1200];
    ss_init();
    sample_path(p, sizeof p);
    /* PRV-R04 (PRV-022): the sample ships with the engineering kit only; its absence is said as such */
    if (!bbf_exists(p)) { g.import_status = 0; return import_refuse_now(BBF_E_NOT_FOUND, "ss.reason.sample_missing", p); }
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
static int import_refuse(int st, const char *key, const char *detail) {
    g.import_status = st;
    cpy(g.import_reason_key, sizeof g.import_reason_key, key);
    cpy(g.import_err, sizeof g.import_err, detail ? detail : "");
    return st;
}
/* opens the stored project `pdoc` through the verifying path (the transcript is verified before anything opens) */
static int open_stored(const char *pdoc) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o; int st;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(store(), &sc, "document", pdoc, &e);
    if (!j) return e.code ? e.code : BBF_E_NOT_FOUND;
    o = cJSON_Parse(j); bbf_free(j);
    st = project_kind(cJSON_GetObjectItemCaseSensitive(o, "data")) == 0 ? open_ref_project(pdoc, o) : BBF_E_FORMAT;
    cJSON_Delete(o);
    return st;
}
/* the transcript_ref (verbatim, commitment included) of the one existing project whose reference names document
 * `doc_id` on content `cid`; NULL when there is none or more than one. Re-import of a stored source reuses the
 * reference the project already holds instead of re-deriving a commitment. */
static cJSON *existing_ref(const char *cid, const char *unused, const char *doc_id) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a, *o, *out = NULL; int n = 0;
    (void)unused;
    if (scope(&sc)) return NULL;
    memset(&e, 0, sizeof e);
    j = bbf_entity_list_json(store(), &sc, "document", 0, &e);
    if (!j) return NULL;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body"), *r = cJSON_GetObjectItemCaseSensitive(b, "transcript_ref"), *p;
        if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_DOC_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_PROJ_SCHEMA) || !cJSON_IsObject(r)) continue;
        if (!js(d, "content_id") || strcmp(js(d, "content_id"), cid)) continue;
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(r, "parts")) if (js(p, "document_id") && !strcmp(js(p, "document_id"), doc_id)) {
            if (!n++) out = cJSON_Duplicate(r, 1);
            break;
        }
    }
    cJSON_Delete(a);
    if (n != 1) { cJSON_Delete(out); out = NULL; }
    return out;
}
/* the existing project of (content_id, transcript_id): reopened when it references exactly `ref`'s documents and
 * digests (re-import is idempotent: nothing is written); 0 when there is none; < 0 when it cannot be decided safely */
static int reopen_existing(const char *cid, const cJSON *ref) {
    char pid[37]; int n = find_projects(cid, js(ref, "transcript_id"), pid), st;
    if (n == 0) return 0;
    if (n < 0) return import_refuse(BBF_E_DB, "ss.reason.storage", "project lookup failed");
    if (n > 1) return import_refuse(BBF_E_CONFLICT, "ss.reason.source_ambiguous", "more than one project references this transcript");
    {   bbf_scope sc; bbf_error e; char *j; cJSON *o; const cJSON *r2; char a[65], b[65]; char *t1, *t2;
        if (scope(&sc)) return import_refuse(BBF_E_UNAVAILABLE, "ss.reason.storage", "");
        memset(&e, 0, sizeof e);
        j = bbf_entity_get_json(store(), &sc, "document", pid, &e);
        o = j ? cJSON_Parse(j) : NULL; bbf_free(j);
        r2 = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(o, "data"), "body"), "transcript_ref");
        t1 = print(cJSON_GetObjectItemCaseSensitive(ref, "parts")); t2 = print(cJSON_GetObjectItemCaseSensitive(r2, "parts"));
        st = t1 && t2 && bb_ss_jcs_member(t1, NULL, a, NULL) == BBF_OK && bb_ss_jcs_member(t2, NULL, b, NULL) == BBF_OK && !strcmp(a, b);
        free(t1); free(t2);
        if (st) {   /* the same parts AND the same completeness commitment (whole source vs requested range) */
            t1 = print(cJSON_GetObjectItemCaseSensitive(ref, "commitment")); t2 = print(cJSON_GetObjectItemCaseSensitive(r2, "commitment"));
            st = t1 && t2 && bb_ss_jcs_member(t1, NULL, a, NULL) == BBF_OK && bb_ss_jcs_member(t2, NULL, b, NULL) == BBF_OK && !strcmp(a, b);
            free(t1); free(t2);
        }
        cJSON_Delete(o);
        if (!st) return import_refuse(BBF_E_CONFLICT, "ss.reason.source_ambiguous", "a project of this transcript references other source documents");
    }
    st = open_stored(pid);
    if (st != BBF_OK) return import_refuse(st, g.open_reason_key[0] ? g.open_reason_key : "ss.reason.storage", g.err);
    g.import_status = BBF_OK; g.import_reopened = 1;
    bb_ss_refresh_projects();
    return 1;
}
/* creates the project document referencing `ref` (verified by the caller) inside the caller's transaction */
static int create_project_doc(const bbf_scope *sc, const cJSON *ref, const cJSON *whole, const char *cid, const char *title, char pdoc[37], bbf_error *e) {
    cJSON *b, *p; char *data, op[37], outid[37], why[200]; bbf_rev_ref r; int st;
    b = new_body(cJSON_Duplicate(whole, 1), cid, default_template());
    bbf_uuid_v4(pdoc);
    set_str(b, "document_id", pdoc);
    p = project_body(b, ref, whole);
    cJSON_Delete(b);
    if (!p || bb_ss_project_check(p, why, sizeof why) != BBF_OK) { cJSON_Delete(p); return bbf_err(e, BBF_E_FORMAT, "studio", "project body: %s", why); }
    data = doc_data(p, SS_DOC_KIND, SS_PROJ_SCHEMA, cid, title);
    cJSON_Delete(p);
    if (!data) return BBF_E_FORMAT;
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    st = bbf_entity_create(store(), sc, "document", pdoc, data, outid, &r, op, e);
    free(data);
    return st;
}
/* the import job answered (the engine's compose accepted the transcript). Handoff (kind 3): the Media document is
 * REFERENCED, only the project document is written. File (kind 1 JSON, 2 SRT): the content item (unless the transcript
 * names an existing one), the source registration, ONE immutable transcript document and the project document are
 * written in ONE storage transaction; any failure rolls everything back and the rollback is read back (QF-1). A
 * transcript larger than one document (a long transcript) is refused before anything is written (gated). */
static void import_complete(void) {
    const bb_content_service *cs = bb_content_svc();
    bbf_scope sc; bbf_error e; char cid[37] = "", aid[37] = "", tdoc[37] = "", pdoc[37] = "", title[200];
    char made[3][37]; const char *made_p[3]; int nmade = 0, i, own_content = 1, st;
    cJSON *transcript = NULL;
    memset(&e, 0, sizeof e);
    g.import_reason_key[0] = 0; g.import_rollback = 0; g.import_reopened = 0;
    if (scope(&sc)) { g.import_status = BBF_E_UNAVAILABLE; return; }
    if (J.kind == 2) {
        cJSON *r = J.res ? cJSON_Parse(J.res) : NULL;
        g.import_cues = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "cues"));
        g.import_warnings = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "output"), "warnings"));
        cJSON_Delete(r);
    }
    if (J.kind == 3) {   /* Media handoff: verified (bb_ss_import_transcript) and validated; reference it, copy nothing */
        cJSON *ref = q_handoff_ref, *whole = NULL; bb_ss_tref_result r;
        q_handoff_ref = NULL;
        cpy(title, sizeof title, q_handoff_title);
        cpy(cid, sizeof cid, q_handoff_content);
        if (!ref) { g.import_status = BBF_E_STATE; return; }
        /* re-verified at write time: the stored documents must still be exactly what was validated */
        st = verify_ref(ref, cid, &whole, &r);
        if (st != BBF_OK) { ref_reason_key(&r, g.import_reason_key, sizeof g.import_reason_key); snprintf(g.import_err, sizeof g.import_err, "%s %s", r.reason, r.detail); cJSON_Delete(ref); g.import_status = st; return; }
        if (reopen_existing(cid, ref) != 0) { cJSON_Delete(ref); cJSON_Delete(whole); return; }   /* reopened, or refused */
        st = bbf_tx_begin(store(), &e);
        if (st == BBF_OK) st = create_project_doc(&sc, ref, whole, cid, title, pdoc, &e);
        if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
        cJSON_Delete(ref); cJSON_Delete(whole);
        if (st != BBF_OK) {
            while (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store());
            cpy(g.import_err, sizeof g.import_err, e.message);
            reason_key(st, e.message, g.import_reason_key, sizeof g.import_reason_key);
            made_p[0] = pdoc;
            g.import_rollback = import_rollback_verified(&sc, cid, 0, NULL, made_p, 1);
            g.import_status = st;
            return;
        }
        g.import_status = BBF_OK;
        bb_ss_refresh_projects();
        st = open_stored(pdoc);
        if (st != BBF_OK) g.import_status = st;
        return;
    }
    {   const char *b = J.path2; const char *s = b + strlen(b); size_t n;
        while (s > b && s[-1] != '/' && s[-1] != '\\') s--;
        cpy(title, sizeof title, s);
        n = strlen(title);
        if (n > 5 && (ends_with(title, ".json") || ends_with(title, ".srt"))) title[n - (ends_with(title, ".json") ? 5 : 4)] = 0;
    }
    if (!cs->available) { g.import_status = BBF_E_UNAVAILABLE; return; }
    /* everything the import will write is prepared before the transaction */
    {   char asha[65] = "";
        uint64_t n = 0;
        int hr = bbf_sha256_file(J.path2, asha, &n);
        if (hr != BBF_OK) { import_refuse_now(hr == BBF_E_NOT_FOUND ? BBF_E_NOT_FOUND : BBF_E_IO, file_read_reason(hr), J.path2); return; }
        if (J.kind == 2) {
            char *t2 = srt_transcript(J.res, "00000000-0000-4000-8000-000000000000", asha, J.lang, g.engine_version);
            if (!t2) { g.import_status = BBF_E_FORMAT; cpy(g.import_err, sizeof g.import_err, "the SRT file has no text cues"); return; }
            transcript = cJSON_Parse(t2); free(t2);
        } else transcript = cJSON_Parse(J.in_text);
        if (!cJSON_IsObject(transcript)) { cJSON_Delete(transcript); g.import_status = BBF_E_FORMAT; return; }
        /* idempotent re-import of the same source: the stored transcript document of this source is reused and its
         * project reopened; a different transcript under the same identity is refused (nothing written) */
        {   tdoc_row rows[8]; int nr, k, same = 1;
            nr = J.kind == 2 ? find_transcripts(NULL, NULL, asha, rows, 8) : find_transcripts(NULL, js(transcript, "transcript_id"), NULL, rows, 8);
            if (nr < 0) { cJSON_Delete(transcript); import_refuse(BBF_E_DB, "ss.reason.storage", "transcript lookup failed"); return; }
            if (nr > 8) { cJSON_Delete(transcript); import_refuse(BBF_E_CONFLICT, "ss.reason.source_ambiguous", "too many stored transcripts of this source"); return; }
            for (k = 1; k < nr; k++) if (strcmp(rows[k].body_sha, rows[0].body_sha) || strcmp(rows[k].cid, rows[0].cid)) same = 0;
            if (nr > 0) {
                cJSON *ref, *whole = NULL; bb_ss_tref_result r; char *ej; bbf_error e2;
                if (!same) {   /* disjoint range parts of a longer transcript: gated; otherwise two different sources: ambiguous */
                    int rg = 1, k2; for (k = 0; k < nr; k++) { if (!rows[k].ranged) rg = 0; for (k2 = 0; k2 < k; k2++) if (rows[k].ranged && rows[k2].ranged && rows[k].start_us < rows[k2].end_us && rows[k2].start_us < rows[k].end_us) rg = 0; }
                    cJSON_Delete(transcript);
                    if (rg) import_refuse(BBF_E_UNSUPPORTED, "ss.reason.long_gated", "the stored transcript is a set of range parts");
                    else import_refuse(BBF_E_CONFLICT, "ss.reason.source_ambiguous", "the stored transcripts of this source differ");
                    return;
                }
                if (J.kind == 1) {   /* the same transcript: bound to the stored document's content item, the bodies must be equal */
                    char *t, ws[65];
                    set_str(transcript, "content_id", rows[0].cid);
                    t = print(transcript);
                    if (!t || bb_ss_jcs_member(t, NULL, ws, NULL) != BBF_OK || strcmp(ws, rows[0].body_sha)) { free(t); cJSON_Delete(transcript); import_refuse(BBF_E_CONFLICT, "ss.reason.source_conflict", "a different transcript with this transcript_id is already stored"); return; }
                    free(t);
                }
                cJSON_Delete(transcript);
                if (rows[0].ranged && nr > 1) { import_refuse(BBF_E_UNSUPPORTED, "ss.reason.long_gated", ""); return; }
                memset(&e2, 0, sizeof e2);
                ref = existing_ref(rows[0].cid, NULL, rows[0].id);   /* the project's own stored reference, verbatim */
                if (!ref) {
                    ej = bbf_entity_get_json(store(), &sc, "document", rows[0].id, &e2);
                    ref = ej ? ref_single(rows[0].id, ej) : NULL;
                    bbf_free(ej);
                }
                if (!ref && rows[0].ranged) { import_refuse(BBF_E_UNSUPPORTED, "ss.reason.ref_required", "a ranged transcript of another producer opens only from that producer's reference"); return; }
                st = ref ? verify_ref(ref, rows[0].cid, &whole, &r) : BBF_E_NOT_FOUND;
                if (st != BBF_OK) { if (ref) ref_reason_key(&r, g.import_reason_key, sizeof g.import_reason_key); cJSON_Delete(ref); import_refuse(st, g.import_reason_key[0] ? g.import_reason_key : "ss.reason.source_incomplete", r.detail); return; }
                if (reopen_existing(rows[0].cid, ref) == 0) {   /* the source is stored but has no project: reference it */
                    st = bbf_tx_begin(store(), &e);
                    if (st == BBF_OK) st = create_project_doc(&sc, ref, whole, rows[0].cid, title, pdoc, &e);
                    if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
                    if (st != BBF_OK) { while (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store()); reason_key(st, e.message, g.import_reason_key, sizeof g.import_reason_key); g.import_status = st; }
                    else { g.import_status = BBF_OK; bb_ss_refresh_projects(); if ((st = open_stored(pdoc)) != BBF_OK) g.import_status = st; }
                }
                cJSON_Delete(ref); cJSON_Delete(whole);
                return;
            }
        }
    }
    /* content identity: a transcript that names a live content item of this scope keeps it */
    if (js(transcript, "content_id")) {
        char *cj = bbf_entity_get_json(store(), &sc, "content_item", js(transcript, "content_id"), &e);
        if (cj) { cpy(cid, sizeof cid, js(transcript, "content_id")); own_content = 0; bbf_free(cj); }
        memset(&e, 0, sizeof e);
    }
    st = bbf_tx_begin(store(), &e);
    if (st == BBF_OK && own_content) st = bb_content_create(cs, title[0] ? title : "Subtitles", cid, &e);
    if (st == BBF_OK) {
        st = bbf_asset_register(store(), &sc, cid, J.kind == 2 ? "subtitle_srt" : "transcript_json", J.path2, aid, &e);
        if (st == BBF_OK && J.kind == 2) set_str(cJSON_GetObjectItemCaseSensitive(transcript, "source"), "asset_id", aid);
    }
    if (st == BBF_OK) {   /* ONE immutable transcript document (the source as imported, bound to its content item) */
        char *data, op[37], outid[37], *wrapped; bbf_rev_ref r; cJSON *ref = NULL, *whole = NULL; bb_ss_tref_result vr;
        set_str(transcript, "content_id", cid);
        data = doc_data(transcript, SS_TR_KIND, SS_TR_SCHEMA, cid, title);
        if (!data) st = BBF_E_FORMAT;
        else if (strlen(data) > SS_ENTITY_MAX) {   /* a long transcript: gated, refused with nothing written */
            free(data); data = NULL;
            st = bbf_err(&e, BBF_E_UNSUPPORTED, "studio", "long_gated: the transcript needs more than one document (long-transcript editing is not enabled)");
            cpy(g.import_reason_key, sizeof g.import_reason_key, "ss.reason.long_gated");
        }
        if (st == BBF_OK) {
            bbf_uuid_v4(tdoc);
            BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
            st = bbf_entity_create(store(), &sc, "document", tdoc, data, outid, &r, op, &e);
            if (st == BBF_OK) cpy(made[nmade++], 37, tdoc);
        }
        if (st == BBF_OK) {   /* the reference is built from the text just stored and verified inside the transaction */
            wrapped = (char *)malloc(strlen(data) + 16);
            if (wrapped) { sprintf(wrapped, "{\"data\":%s}", data); ref = ref_single_c(tdoc, wrapped, 1, NULL); free(wrapped); }
            st = ref ? verify_ref(ref, cid, &whole, &vr) : BBF_E_INTERNAL;
            if (st != BBF_OK && ref) { ref_reason_key(&vr, g.import_reason_key, sizeof g.import_reason_key); bbf_err(&e, st, "studio", "%s %s", vr.reason, vr.detail); }
        }
        free(data);
        if (st == BBF_OK) { st = create_project_doc(&sc, ref, whole, cid, title, pdoc, &e); if (st == BBF_OK) cpy(made[nmade++], 37, pdoc); }
        cJSON_Delete(ref); cJSON_Delete(whole);
    }
    if (st == BBF_OK) st = bbf_tx_commit(store(), &e);
    cJSON_Delete(transcript);
    if (st != BBF_OK) {
        while (bbf_store_tx_depth(store()) > 0) bbf_tx_rollback(store());
        cpy(g.import_err, sizeof g.import_err, e.message);
        if (!g.import_reason_key[0]) reason_key(st, e.message, g.import_reason_key, sizeof g.import_reason_key);
        for (i = 0; i < nmade; i++) made_p[i] = made[i];
        g.import_rollback = import_rollback_verified(&sc, cid, own_content, aid, made_p, nmade);
        g.import_status = st;
        return;
    }
    g.import_status = BBF_OK;
    bb_ss_refresh_projects();
    st = open_stored(pdoc);
    if (st != BBF_OK) g.import_status = st;
}
/* Media handoff of ONE stored transcript document: refused, with nothing written, when the document is not an
 * unchanged transcript of that content item, when other stored documents hold a DIFFERENT body under the same
 * transcript_id (range parts of a long transcript: gated; otherwise ambiguous), or when its reference does not verify.
 * The same transcript handed off again reopens its existing project. Otherwise the engine validates it and the project
 * document that references it is the only thing written. */
static int handoff(const char *content_id, const char *transcript_doc_id, cJSON *given_ref /* consumed; NULL = build */);
int bb_ss_import_transcript(const char *content_id, const char *transcript_doc_id) { return handoff(content_id, transcript_doc_id, NULL); }
/* given_ref: the producer's verified one-part reference, used VERBATIM (its commitment is never rebuilt) */
static int handoff(const char *content_id, const char *transcript_doc_id, cJSON *given_ref) {
    bbf_scope sc; bbf_error e; char *j; cJSON *o, *d, *ref, *whole = NULL; const char *tid; bb_ss_tref_result r; tdoc_row rows[BB_SS_PARTS_MAX + 1];
    int st, n, k, others = 0, ranged = 0, doc_ranged = 0;
    ss_init();
    g.import_status = 0; g.import_err[0] = 0; g.import_reason_key[0] = 0; g.import_rollback = 0; g.import_reopened = 0;
    if (!g_engine_ok) { cJSON_Delete(given_ref); return g.import_status = BBF_E_UNAVAILABLE; }
    if (scope(&sc)) { cJSON_Delete(given_ref); return g.import_status = BBF_E_UNAVAILABLE; }
    if (!content_id || !transcript_doc_id) { cJSON_Delete(given_ref); return g.import_status = BBF_E_ARG; }
    if (J.op != J_NONE || q_handoff_ref) { cJSON_Delete(given_ref); return g.import_status = BBF_E_BUSY; }
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(store(), &sc, "document", transcript_doc_id, &e);
    if (!j) { cJSON_Delete(given_ref); return import_refuse(e.code ? e.code : BBF_E_NOT_FOUND, "ss.reason.source_incomplete", e.message); }
    o = cJSON_Parse(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!js(d, "doc_kind") || strcmp(js(d, "doc_kind"), SS_TR_KIND) || !js(d, "schema") || strcmp(js(d, "schema"), SS_TR_SCHEMA) ||
        !js(d, "content_id") || strcmp(js(d, "content_id"), content_id)) { cJSON_Delete(o); bbf_free(j); cJSON_Delete(given_ref); return import_refuse(BBF_E_FORMAT, "ss.reason.not_a_transcript", ""); }
    tid = js(cJSON_GetObjectItemCaseSensitive(d, "body"), "transcript_id");
    n = tid ? find_transcripts(content_id, tid, NULL, rows, BB_SS_PARTS_MAX + 1) : -1;
    if (n < 0) { cJSON_Delete(o); bbf_free(j); cJSON_Delete(given_ref); return import_refuse(BBF_E_FORMAT, "ss.reason.not_a_transcript", "no transcript_id"); }
    {   /* other stored documents under the same transcript_id with a DIFFERENT body: equal bodies are copies (earlier
         * engineering builds), not parts. A differing document whose range is disjoint from (contiguous with) this one is
         * another range part of a longer transcript (gated); one that overlaps it is a competing source (ambiguous). */
        const tdoc_row *me = NULL; int overlap = 0, i2;
        for (i2 = 0; i2 < n && i2 <= BB_SS_PARTS_MAX; i2++) if (!strcmp(rows[i2].id, transcript_doc_id)) me = &rows[i2];
        for (k = 0; k < n && k <= BB_SS_PARTS_MAX; k++) {
            if (!me || &rows[k] == me || !strcmp(rows[k].body_sha, me->body_sha)) continue;
            others++;
            if (me->ranged && rows[k].ranged && (rows[k].end_us <= me->start_us || rows[k].start_us >= me->end_us)) ranged = 1;
            else overlap = 1;
        }
        if (overlap) ranged = 0;
    }
    if (others) {   /* never a project of one range part of a longer transcript; never a guess between two sources */
        cJSON_Delete(o); bbf_free(j); cJSON_Delete(given_ref);
        return ranged ? import_refuse(BBF_E_UNSUPPORTED, "ss.reason.long_gated", "the document is one range part of a longer transcript")
                      : import_refuse(BBF_E_CONFLICT, "ss.reason.source_ambiguous", "other stored documents hold a different transcript under this transcript_id");
    }
    ref = given_ref ? given_ref : existing_ref(content_id, NULL, transcript_doc_id);   /* a project's own reference, verbatim */
    if (!ref) ref = ref_single_c(transcript_doc_id, j, 0, &doc_ranged);
    bbf_free(j);
    cpy(q_handoff_title, sizeof q_handoff_title, js(d, "title") ? js(d, "title") : "Transcript");
    cJSON_Delete(o);
    if (!ref && doc_ranged)   /* a ranged document: whole source or a requested range is the producer's statement, never guessed */
        return import_refuse(BBF_E_UNSUPPORTED, "ss.reason.ref_required", "a ranged transcript opens only from its producer's reference (completeness commitment)");
    st = ref ? verify_ref(ref, content_id, &whole, &r) : BBF_E_FORMAT;
    if (st != BBF_OK) { char key[64] = "ss.reason.source_tampered"; if (ref) ref_reason_key(&r, key, sizeof key); cJSON_Delete(ref); return import_refuse(st, key, ref ? r.reason : ""); }
    k = reopen_existing(content_id, ref);
    if (k != 0) { cJSON_Delete(ref); cJSON_Delete(whole); return k > 0 ? BBF_OK : g.import_status; }
    free(q_handoff_text); q_handoff_text = print(whole);
    cJSON_Delete(whole);
    q_handoff_ref = ref;
    cpy(q_handoff_content, sizeof q_handoff_content, content_id); cpy(q_handoff_doc, sizeof q_handoff_doc, transcript_doc_id);
    return BBF_OK;
}
/* D1 / producer interop: an explicit transcript_ref (any number of parts). Every part is verified (completeness,
 * digests, order); a reference of more than one part is then refused as GATED with nothing written (long-transcript
 * editing is not enabled before combined acceptance); a one-part reference continues as the handoff of that document. */
int bb_ss_import_ref(const char *ref_json) {
    cJSON *ref = ref_json ? cJSON_Parse(ref_json) : NULL; bb_ss_tref_result r; int st;
    ss_init();
    g.import_status = 0; g.import_err[0] = 0; g.import_reason_key[0] = 0; g.import_reopened = 0;
    if (!cJSON_IsObject(ref)) { cJSON_Delete(ref); return import_refuse(BBF_E_FORMAT, "ss.reason.source_incomplete", "not a transcript_ref"); }
    st = verify_ref(ref, js(ref, "content_id"), NULL, &r);
    g.ref_words = r.nwords; g.ref_parts = r.nparts;
    if (st != BBF_OK) { char key[64]; ref_reason_key(&r, key, sizeof key); cJSON_Delete(ref); return import_refuse(st, key, r.reason); }
    if (r.nparts > 1) { cJSON_Delete(ref); return import_refuse(BBF_E_UNSUPPORTED, "ss.reason.long_gated", "verified complete; editing gated"); }
    {   char cid[37], doc[37];   /* one part: the handoff of that document under THIS reference (commitment kept verbatim) */
        cpy(cid, sizeof cid, js(ref, "content_id")); cpy(doc, sizeof doc, js(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(ref, "parts"), 0), "document_id"));
        return handoff(cid, doc, ref);
    }
}
int bb_ss_verify_ref(const char *ref_json, const char *project_content_id, int *words, int *segments, char transcript_sha[65], char reason[40]) {
    cJSON *ref = ref_json ? cJSON_Parse(ref_json) : NULL; bb_ss_tref_result r; int st;
    ss_init();
    st = ref ? verify_ref(ref, project_content_id, NULL, &r) : BBF_E_FORMAT;
    if (!ref) { memset(&r, 0, sizeof r); cpy(r.reason, sizeof r.reason, "format"); }
    if (words) *words = r.nwords;
    if (segments) *segments = r.nsegments;
    if (transcript_sha) cpy(transcript_sha, 65, r.transcript_sha256);
    if (reason) cpy(reason, 40, r.reason);
    cJSON_Delete(ref);
    return st;
}
/* D1 harness helper (producer side): the reference to stored documents named in order (digests from the stored text;
 * nothing is trusted: bb_ss_verify_ref / bb_ss_import_ref verify it). Owned JSON (free) or NULL. */
char *bb_ss_ref_from_documents(const char *const *doc_ids, int n) {
    bbf_scope sc; bbf_error e; cJSON *ref = NULL, *parts; int i; char *out;
    if (scope(&sc) || n < 1 || n > BB_SS_TREF_MAX_PARTS) return NULL;
    for (i = 0; i < n; i++) {
        char *j; cJSON *one;
        memset(&e, 0, sizeof e);
        j = bbf_entity_get_json(store(), &sc, "document", doc_ids[i], &e);
        one = j ? ref_single_c(doc_ids[i], j, 1, NULL) : NULL;
        bbf_free(j);
        if (!one) { cJSON_Delete(ref); return NULL; }
        if (!ref) { ref = one; continue; }
        parts = cJSON_GetObjectItemCaseSensitive(ref, "parts");
        cJSON_AddItemToArray(parts, cJSON_DetachItemFromArray(cJSON_GetObjectItemCaseSensitive(one, "parts"), 0));
        cJSON_Delete(one);
    }
    {   /* the harness acts as the PRODUCER here: it commits to exactly the documents it names (extent = first start ..
         * last end; whole_source when that starts at 0). bb_ss_verify_ref / bb_ss_import_ref then verify everything,
         * including the stored part set (R14). */
        cJSON *parts2 = cJSON_GetObjectItemCaseSensitive(ref, "parts"), *c = cJSON_GetObjectItemCaseSensitive(ref, "commitment");
        const cJSON *r0 = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts2, 0), "range_us"), *rn = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts2, n - 1), "range_us");
        cJSON_ReplaceItemInObjectCaseSensitive(c, "part_count", cJSON_CreateNumber(n));
        if (cJSON_IsObject(r0) && cJSON_IsObject(rn)) {
            cJSON *x = cJSON_CreateObject();
            cJSON_AddNumberToObject(x, "start_us", (double)jll(r0, "start_us")); cJSON_AddNumberToObject(x, "end_us", (double)jll(rn, "end_us"));
            cJSON_ReplaceItemInObjectCaseSensitive(c, "extent_us", x);
            cJSON_ReplaceItemInObjectCaseSensitive(c, "scope", cJSON_CreateString(jll(r0, "start_us") == 0 ? "whole_source" : "requested_range"));
        }
    }
    out = print(ref);
    cJSON_Delete(ref);
    return out;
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
static void rebuild_segments(void) { rebuild_segments_of(tr()); }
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
void bb_ss_set_model_route(const bb_ss_model_route *r) { if (r) g_route = *r; else memset(&g_route, 0, sizeof g_route); }
int bb_ss_compose_now(void) { ss_init(); if (!g_body) return BBF_E_STATE; q_compose = 1; return BBF_OK; }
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
int bb_ss_set_provider(const char *p) {
    const char *cur;
    ss_init();
    if (!g_body) return BBF_E_STATE;
    if (!p || (strcmp(p, "rules") && strcmp(p, "off") && strcmp(p, "model"))) return BBF_E_ARG;
    cur = js(sem(), "provider") ? js(sem(), "provider") : "rules";
    if (!strcmp(cur, p)) return BBF_OK;
    push_undo();
    set_str(sem(), "provider", p);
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
        else {   /* PRV-R04: the engine's refusal is the engine's, never a guess about packages or the file */
            g.import_status = J.st; cpy(g.import_err, sizeof g.import_err, J.msg[0] ? J.msg : J.err);
            cpy(g.import_reason_key, sizeof g.import_reason_key, J.st == BBF_E_FORMAT || J.st == BBF_E_ARG ? "ss.reason.engine_rejected_content" : "ss.reason.engine_refused");
        }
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
        /* QA02 observation: a sample frame the renderer cannot draw ("Needs a newer renderer") is that tile's status,
         * never the open project's error: g.err is not touched here */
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
        bb_pkg_notify_changed("subtitle-kit");   /* PRV-008: the central list and every feature re-read the registry */
        break;
    default: break;
    }
    bbf_free(J.res); bbf_free(J.res2); J.res = J.res2 = NULL;
    free(J.req); free(J.req2); J.req = J.req2 = NULL;
    free(J.out); J.out = NULL;
    free(J.in_text); J.in_text = NULL;
    if (J.j) bbf_job_release(J.j);
    J.j = NULL; J.op = J_NONE; J_via_route = 0;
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
        if (bbf_path_is_local(path, &e) != BBF_OK) { import_refuse_now(BBF_E_FORBIDDEN, "ss.reason.file_not_local", e.message); free(path); return; }
        if (ends_with(path, ".srt")) {
            cJSON *in = cJSON_CreateObject(), *src; char h[37];
            /* language of the imported text: Persian when the file holds Arabic-script letters (U+0600..U+06FF) */
            const char *lang = "en";
            int rr = bbf_read_file(path, &txt, &n);
            if (rr == BBF_OK) { size_t i; for (i = 0; i + 1 < n; i++) if (((unsigned char)txt[i] == 0xD8 || (unsigned char)txt[i] == 0xD9 || (unsigned char)txt[i] == 0xDA || (unsigned char)txt[i] == 0xDB)) { lang = "fa"; break; } bbf_free(txt); }
            else { cJSON_Delete(in); import_refuse_now(rr == BBF_E_NOT_FOUND ? BBF_E_NOT_FOUND : rr, file_read_reason(rr), path); free(path); return; }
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
            int rr = bbf_read_file(path, &txt, &n);
            if (rr != BBF_OK) { if (txt) bbf_free(txt); import_refuse_now(rr, file_read_reason(rr), path); free(path); return; }
            if (n > SS_MAX_FILE) { bbf_free(txt); import_refuse_now(BBF_E_ARG, "ss.reason.file_too_large", path); free(path); return; }
            J.in_text = dup(txt); bbf_free(txt);
            t = cJSON_Parse(J.in_text);
            if (!cJSON_IsObject(t) || !js(t, "schema") || strcmp(js(t, "schema"), SS_TR_SCHEMA)) {
                cJSON_Delete(t); free(J.in_text); J.in_text = NULL; import_refuse_now(BBF_E_FORMAT, "ss.reason.not_transcript_json", "not a blueberry.transcript.v1 document"); free(path); return;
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
    else if (J.op != J_NONE && J_via_route && (!g_route.done || g_route.done(g_route.user))) {
        if (J.st == -999) { J.st = BBF_CANCELLED; cpy(J.msg, sizeof J.msg, "the FP32 request was cancelled before it started"); }
        complete(ui);
    }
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
    /* PRV-008: a registry mutation anywhere (central import/remove, another kit): resolve the engine again, between jobs */
    if (J.op == J_NONE && bb_pkg_registry_revision() != g_reg_seen) { g_reg_seen = bb_pkg_registry_revision(); g_engine_checked = 0; }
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
    cJSON_Delete(q_handoff_ref); q_handoff_ref = NULL;
    q_tplpv = -1;
    if (J_via_route && g_route.cancel) g_route.cancel(g_route.user);
    while (J.op != J_NONE) {
        if (J.j && bbf_job_done(J.j)) { complete(NULL); continue; }
        if (J_via_route && (!g_route.done || g_route.done(g_route.user))) { if (J.st == -999) J.st = BBF_CANCELLED; complete(NULL); continue; }
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_sleep_ms(5);
    }
    return BBF_OK;
}
void bb_ss_forget_textures(void) { g.pv_tex = 0; memset(g.spot_tex, 0, sizeof g.spot_tex); memset(g_tplpv_tex, 0, sizeof g_tplpv_tex); }
