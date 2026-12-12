/* J1/J5/J7: analysis job body, recommendations, overrides, provenance, revision binding, context lifecycle, cancel
 * tokens and the stale-result guard. No persistence: overrides are host-owned inputs and results are values; the host
 * keeps both in its canonical store (F03), never in a component database. */
#include "bbsem_internal.h"
#include "bbsem_sha256.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

double bbsem_model_verify_ms(const bbsem_model *m);
double bbsem_model_runtime_ms(const bbsem_model *m);

const char *bbsem_status_name(int st) {
    static const char *n[] = {"OK", "E_ARG", "E_SCHEMA", "E_MISSING", "E_INCOMPATIBLE", "E_CORRUPT", "E_INFERENCE", "E_CANCELLED",
                              "E_BUSY", "E_UNAVAILABLE", "E_STALE", "E_THREAD", "E_NOMEM", "E_IO", "E_TIMEOUT"};
    return (st >= 0 && st < (int)(sizeof n / sizeof n[0])) ? n[st] : "E_UNKNOWN";
}
const char *bbsem_source_name(bbsem_source s) {
    switch (s) { case BBSEM_SRC_RULES: return "rules"; case BBSEM_SRC_MODEL: return "model"; case BBSEM_SRC_OVERRIDE: return "override"; default: return "unavailable"; }
}
void bbsem_options_default(bbsem_options *o) {
    memset(o, 0, sizeof *o);
    o->provider = BBSEM_PROVIDER_RULES;
    o->phrase_pause_us = 280000; o->sentence_pause_us = 700000;
    o->highlight_threshold = 0.62; o->max_highlight_ratio = 0.34; o->suppress_fillers = 1; o->uncertain_margin = 0.1;
}

/* ------------------------------------------------------------------ cancel */
bbsem_cancel *bbsem_cancel_new(void) {
    bbsem_cancel *c = (bbsem_cancel *)calloc(1, sizeof *c);
    if (c && !(c->mu = bbsem_mutex_new())) { free(c); return NULL; }
    return c;
}
void bbsem_cancel_request(bbsem_cancel *c) {
    if (!c) return;
    bbsem_mutex_lock(c->mu);
    bbsem_atomic_store(&c->flag, 1);
    if (c->hook) c->hook(c->hook_user); /* under the lock: the hook's context cannot go away concurrently */
    bbsem_mutex_unlock(c->mu);
}
int bbsem_cancel_requested(const bbsem_cancel *c) { return c ? bbsem_atomic_load(&c->flag) : 0; }
int bbsem_cancel_set_hook(bbsem_cancel *c, void (*fn)(void *), void *user) {
    int was;
    bbsem_mutex_lock(c->mu);
    c->hook = fn; c->hook_user = user; was = bbsem_atomic_load(&c->flag);
    bbsem_mutex_unlock(c->mu);
    return was;
}
void bbsem_cancel_clear_hook(bbsem_cancel *c) { bbsem_mutex_lock(c->mu); c->hook = NULL; c->hook_user = NULL; bbsem_mutex_unlock(c->mu); }
void bbsem_cancel_free(bbsem_cancel *c) { if (c) { bbsem_mutex_free(c->mu); free(c); } }

/* ------------------------------------------------------------------ context */
#define MAX_SLOTS 64
struct bbsem_ctx {
    bbsem_ctx_config cfg;
    bbsem_mutex *mu; bbsem_cond *cv;
    bbsem_model *model;
    int loading;
    int active;                  /* analyses in flight */
    int model_users;             /* analyses currently using the model */
    int leases;                  /* live results referencing the model */
    bbsem_cancel *running[MAX_SLOTS];
    double load_ms;
};

struct bbsem_result {
    volatile int refs;
    bbsem_ctx *ctx;              /* non-NULL when the result holds a model lease */
    bbsem_input *in;
    int n;
    bbsem_rec *rec;
    bbsem_provenance prov;
    char prov_store[15][512];
    int orphans;
    uint64_t generation;
    double elapsed_ms;
    bbsem_options opts;
};

static const bbsem_provenance RULES_PROV = {"rules", BBSEM_RULES_VERSION, BBSEM_RULES_VERSION, "", "", "", "", "", "", "", 0, "", "", "", "", "", "", "", ""};

bbsem_ctx *bbsem_ctx_create(const bbsem_ctx_config *cfg) {
    bbsem_ctx *c = (bbsem_ctx *)calloc(1, sizeof *c);
    if (!c) return NULL;
    if (cfg) c->cfg = *cfg;
    if (c->cfg.max_concurrent <= 0) c->cfg.max_concurrent = 2;
    if (c->cfg.max_concurrent > MAX_SLOTS) c->cfg.max_concurrent = MAX_SLOTS;
    c->mu = bbsem_mutex_new(); c->cv = bbsem_cond_new();
    if (!c->mu || !c->cv) { bbsem_mutex_free(c->mu); bbsem_cond_free(c->cv); free(c); return NULL; }
    return c;
}
static int on_ui(bbsem_ctx *c) { return c->cfg.is_ui_thread && c->cfg.is_ui_thread(c->cfg.user); }

typedef int (*model_opener)(const void *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e);
static int open_path(const void *s, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) { return bbsem_model_open((const bbsem_model_spec *)s, cancel, out, e); }
static int open_services(const void *s, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) { return bbsem_model_open_services((const bbsem_model_services_spec *)s, cancel, out, e); }

static int load_common(bbsem_ctx *c, model_opener opener, const void *spec, bbsem_cancel *cancel, bbsem_err *e) {
    bbsem_model *m = NULL; int rc;
    if (!c) { bbsem_seterr(e, BBSEM_E_ARG, "no context"); return BBSEM_E_ARG; }
    if (on_ui(c)) { bbsem_seterr(e, BBSEM_E_THREAD, "model load must run on a host job thread, not the UI thread"); return BBSEM_E_THREAD; }
    bbsem_mutex_lock(c->mu);
    if (c->model || c->loading) { bbsem_mutex_unlock(c->mu); bbsem_seterr(e, BBSEM_E_BUSY, "a model is already loaded or loading"); return BBSEM_E_BUSY; }
    c->loading = 1;
    bbsem_mutex_unlock(c->mu);
    if (cancel && bbsem_cancel_requested(cancel)) { rc = BBSEM_E_CANCELLED; bbsem_seterr(e, rc, "cancelled before load"); }
    else rc = opener(spec, cancel, &m, e);
    bbsem_mutex_lock(c->mu);
    c->loading = 0;
    if (!rc && cancel && bbsem_cancel_requested(cancel)) { bbsem_model_close(m); m = NULL; rc = BBSEM_E_CANCELLED; bbsem_seterr(e, rc, "cancelled during load (model released)"); }
    if (!rc) { c->model = m; c->load_ms = bbsem_model_load_ms(m); }
    bbsem_cond_broadcast(c->cv);
    bbsem_mutex_unlock(c->mu);
    return rc;
}
int bbsem_ctx_load_model(bbsem_ctx *c, const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_err *e) {
    return load_common(c, open_path, spec, cancel, e);
}
int bbsem_ctx_load_model_services(bbsem_ctx *c, const bbsem_model_services_spec *spec, bbsem_cancel *cancel, bbsem_err *e) {
    return load_common(c, open_services, spec, cancel, e);
}
int bbsem_ctx_model_loaded(bbsem_ctx *c) { int r; bbsem_mutex_lock(c->mu); r = c->model != NULL; bbsem_mutex_unlock(c->mu); return r; }
double bbsem_ctx_model_load_ms(bbsem_ctx *c) { double r; bbsem_mutex_lock(c->mu); r = c->load_ms; bbsem_mutex_unlock(c->mu); return r; }
double bbsem_ctx_model_verify_ms(bbsem_ctx *c);
double bbsem_ctx_model_verify_ms(bbsem_ctx *c) { double r; bbsem_mutex_lock(c->mu); r = c->model ? bbsem_model_verify_ms(c->model) : 0; bbsem_mutex_unlock(c->mu); return r; }
double bbsem_ctx_model_runtime_ms(bbsem_ctx *c);
double bbsem_ctx_model_runtime_ms(bbsem_ctx *c) { double r; bbsem_mutex_lock(c->mu); r = c->model ? bbsem_model_runtime_ms(c->model) : 0; bbsem_mutex_unlock(c->mu); return r; }
int bbsem_ctx_active(bbsem_ctx *c) { int r; bbsem_mutex_lock(c->mu); r = c->active; bbsem_mutex_unlock(c->mu); return r; }
int bbsem_ctx_model_leases(bbsem_ctx *c) { int r; bbsem_mutex_lock(c->mu); r = c->leases; bbsem_mutex_unlock(c->mu); return r; }

static int unload_locked(bbsem_ctx *c, int *did) {
    *did = 0;
    if (c->loading) return BBSEM_E_BUSY;
    if (!c->model) return BBSEM_OK;
    if (c->model_users || c->leases) return BBSEM_E_BUSY;
    bbsem_model_close(c->model); c->model = NULL; *did = 1;
    return BBSEM_OK;
}
int bbsem_ctx_unload_check(bbsem_ctx *c) {
    int r;
    bbsem_mutex_lock(c->mu);
    r = (c->loading || (c->model && (c->model_users || c->leases))) ? BBSEM_E_BUSY : BBSEM_OK;
    bbsem_mutex_unlock(c->mu);
    return r;
}
int bbsem_ctx_unload_if_idle(bbsem_ctx *c) { int r, d; bbsem_mutex_lock(c->mu); r = unload_locked(c, &d); bbsem_mutex_unlock(c->mu); return r; }
int bbsem_ctx_cancel_and_unload(bbsem_ctx *c, int timeout_ms) {
    int i, r, d; double t_end = bbsem_now() + timeout_ms / 1000.0;
    bbsem_mutex_lock(c->mu);
    for (i = 0; i < MAX_SLOTS; i++) if (c->running[i]) bbsem_cancel_request(c->running[i]);
    for (;;) {
        double left;
        r = unload_locked(c, &d);
        if (r == BBSEM_OK) break;
        left = t_end - bbsem_now();
        if (left <= 0) { r = BBSEM_E_TIMEOUT; break; } /* stays loaded; references stay valid */
        bbsem_cond_wait(c->cv, c->mu, (int)(left * 1000) + 1);
    }
    bbsem_mutex_unlock(c->mu);
    return r;
}
int bbsem_ctx_destroy(bbsem_ctx *c) {
    int d;
    if (!c) return BBSEM_OK;
    bbsem_mutex_lock(c->mu);
    if (c->active || c->leases || c->loading) { bbsem_mutex_unlock(c->mu); return BBSEM_E_BUSY; }
    unload_locked(c, &d);
    bbsem_mutex_unlock(c->mu);
    bbsem_cond_free(c->cv); bbsem_mutex_free(c->mu); free(c);
    return BBSEM_OK;
}

/* ------------------------------------------------------------------ result */
static void result_free(bbsem_result *r) {
    if (!r) return;
    if (r->ctx) {
        bbsem_mutex_lock(r->ctx->mu); r->ctx->leases--; bbsem_cond_broadcast(r->ctx->cv); bbsem_mutex_unlock(r->ctx->mu);
    }
    bbsem_input_release(r->in);
    free(r->rec); free(r);
}
void bbsem_result_retain(bbsem_result *r) { if (r) bbsem_atomic_add(&r->refs, 1); }
void bbsem_result_release(bbsem_result *r) { if (r && bbsem_atomic_add(&r->refs, -1) == 0) result_free(r); }
int bbsem_result_count(const bbsem_result *r) { return r ? r->n : 0; }
const bbsem_rec *bbsem_result_rec(const bbsem_result *r, int i) { return (r && i >= 0 && i < r->n) ? &r->rec[i] : NULL; }
const bbsem_rec *bbsem_result_find(const bbsem_result *r, const char *id) {
    int i; if (!r || !id) return NULL;
    for (i = 0; i < r->n; i++) if (!strcmp(r->rec[i].word_id, id)) return &r->rec[i];
    return NULL;
}
const bbsem_provenance *bbsem_result_provenance(const bbsem_result *r) { return r ? &r->prov : NULL; }
const bbsem_input *bbsem_result_input(const bbsem_result *r) { return r ? r->in : NULL; }
uint64_t bbsem_result_generation(const bbsem_result *r) { return r ? r->generation : 0; }
int bbsem_result_orphan_overrides(const bbsem_result *r) { return r ? r->orphans : 0; }
double bbsem_result_elapsed_ms(const bbsem_result *r) { return r ? r->elapsed_ms : 0; }

static void copy_prov(bbsem_result *r, const bbsem_provenance *p, const char *fallback) {
    const char *src[15]; const char **dst[15]; int i;
    r->prov = *p;
#define CP(k, field, value) do { src[k] = (value); dst[k] = &r->prov.field; } while (0)
    CP(0, provider_version, p->provider_version); CP(1, model_file_sha256, p->model_file_sha256); CP(2, vocab_sha256, p->vocab_sha256);
    CP(3, model_variant, p->model_variant); CP(4, runtime, p->runtime); CP(5, tokenizer, p->tokenizer);
    CP(6, fallback_reason, fallback ? fallback : p->fallback_reason); CP(7, provider_id, p->provider_id);
    CP(8, runtime_id, p->runtime_id); CP(9, runtime_manifest_sha256, p->runtime_manifest_sha256); CP(10, runtime_plugin_sha256, p->runtime_plugin_sha256);
    CP(11, runtime_library_sha256, p->runtime_library_sha256); CP(12, runtime_closure, p->runtime_closure); CP(13, model_handoff, p->model_handoff);
    CP(14, runtime_trust, p->runtime_trust);
#undef CP
    for (i = 0; i < 15; i++) { snprintf(r->prov_store[i], sizeof r->prov_store[i], "%s", src[i] ? src[i] : ""); *dst[i] = r->prov_store[i]; }
}

/* ------------------------------------------------------------------ analysis */
static int find_word(const bbsem_input *in, const char *id) { int i; for (i = 0; i < in->n; i++) if (!strcmp(in->w[i].id, id)) return i; return -1; }

/* candidate order for automatic highlights: higher emphasis first; with a decision quantum (J02 R4 proposal, default
 * off) emphasis is compared in quantised steps and ties go to the higher Rules importance, then to the earlier word */
static int better(const bbsem_result *r, const double *rules, const bbsem_options *o, int i, int best) {
    double a = r->rec[i].emphasis, b = r->rec[best].emphasis;
    if (o->decision_quantum > 0) {
        double qa = floor(a / o->decision_quantum + 1e-9), qb = floor(b / o->decision_quantum + 1e-9);
        if (qa != qb) return qa > qb;
        if (rules[i] != rules[best]) return rules[i] > rules[best];
        return i < best;
    }
    return a > b;
}
static void select_highlights(bbsem_result *r, const uint32_t *flags, const bbsem_options *o, const unsigned char *hl_locked, const double *rules) {
    int n = r->n, a = 0;
    char ka[512], kb[512];
    while (a < n) {
        int b = a, nv, allow, k, i;
        while (b < n && r->rec[b].break_after == BBSEM_BREAK_NONE) b++;
        if (b < n) b++; /* phrase = [a, b) */
        nv = b - a;
        allow = (int)floor(o->max_highlight_ratio * nv + 1e-9); if (allow < 1) allow = 1;
        for (k = 0; k < allow; k++) {
            int best = -1;
            for (i = a; i < b; i++) {
                const bbsem_rec *x = &r->rec[i]; int dup = 0, j;
                if (hl_locked[i] || x->highlight == 1 || x->emphasis < 0 || x->emphasis < o->highlight_threshold) continue;
                if (o->suppress_fillers && (flags[i] & BBSEM_F_FILLER)) continue;
                if (flags[i] & BBSEM_F_REPEAT) continue;
                bbsem_fa_key(r->in->w[i].text, ka, sizeof ka);
                for (j = a; j < b && !dup; j++) if (j != i && r->rec[j].highlight == 1) { bbsem_fa_key(r->in->w[j].text, kb, sizeof kb); dup = !strcmp(ka, kb); }
                if (dup) continue; /* never highlight the same word twice in a phrase */
                if (best < 0 || better(r, rules, o, i, best)) best = i;
            }
            if (best < 0) break;
            r->rec[best].highlight = 1;
        }
        a = b;
    }
}

int bbsem_analyze(bbsem_ctx *c, bbsem_input *in, const bbsem_options *oin, const bbsem_override *ov, int nov,
                  uint64_t generation, bbsem_cancel *cancel, bbsem_result **out, bbsem_err *e) {
    bbsem_options o; bbsem_result *r = NULL; int rc = BBSEM_OK, n, i, slot = -1, use_model = 0, took_model = 0;
    uint32_t *flags = NULL; double *rs = NULL, *rcf = NULL, *ms = NULL; int *trunc = NULL; bbsem_break *brk = NULL;
    unsigned char *em_locked = NULL, *hl_locked = NULL;
    bbsem_cancel *own = NULL, *cx; const char **words = NULL; char fallback[600] = {0};
    double t0 = bbsem_now();
    if (out) *out = NULL;
    if (!c || !in || !out) { bbsem_seterr(e, BBSEM_E_ARG, "null argument"); return BBSEM_E_ARG; }
    if (nov < 0 || (nov > 0 && !ov)) { bbsem_seterr(e, BBSEM_E_ARG, "bad overrides"); return BBSEM_E_ARG; }
    if (oin) o = *oin; else bbsem_options_default(&o);
    if (o.provider != BBSEM_PROVIDER_RULES && o.provider != BBSEM_PROVIDER_MODEL && o.provider != BBSEM_PROVIDER_AUTO) { bbsem_seterr(e, BBSEM_E_ARG, "unknown provider"); return BBSEM_E_ARG; }
    if (o.highlight_threshold < 0 || o.highlight_threshold > 1 || o.max_highlight_ratio < 0 || o.max_highlight_ratio > 1 ||
        o.phrase_pause_us < 0 || o.sentence_pause_us < 0 || o.uncertain_margin < 0 || o.uncertain_margin > 0.5 ||
        !(o.decision_quantum >= 0 && o.decision_quantum <= 0.25)) { bbsem_seterr(e, BBSEM_E_ARG, "option out of range"); return BBSEM_E_ARG; }
    for (i = 0; i < nov; i++) {
        int j;
        if (!ov[i].word_id) { bbsem_seterr(e, BBSEM_E_ARG, "override %d has no word id", i); return BBSEM_E_ARG; }
        if (ov[i].set_emphasis && !(ov[i].emphasis >= 0 && ov[i].emphasis <= 1)) { bbsem_seterr(e, BBSEM_E_ARG, "override %s emphasis outside 0..1", ov[i].word_id); return BBSEM_E_ARG; }
        if (ov[i].set_highlight && ov[i].highlight != 0 && ov[i].highlight != 1) { bbsem_seterr(e, BBSEM_E_ARG, "override %s highlight must be 0/1", ov[i].word_id); return BBSEM_E_ARG; }
        if (ov[i].set_break && (ov[i].break_after < BBSEM_BREAK_NONE || ov[i].break_after > BBSEM_BREAK_SENTENCE)) { bbsem_seterr(e, BBSEM_E_ARG, "override %s break invalid", ov[i].word_id); return BBSEM_E_ARG; }
        if (ov[i].approved && !ov[i].set_emphasis && !ov[i].set_highlight && !ov[i].set_break) { bbsem_seterr(e, BBSEM_E_ARG, "approved override %s carries no decision", ov[i].word_id); return BBSEM_E_ARG; }
        for (j = 0; j < i; j++) if (!strcmp(ov[j].word_id, ov[i].word_id)) { bbsem_seterr(e, BBSEM_E_ARG, "duplicate override for %s", ov[i].word_id); return BBSEM_E_ARG; }
    }
    if (o.provider != BBSEM_PROVIDER_RULES && on_ui(c)) { bbsem_seterr(e, BBSEM_E_THREAD, "model analysis must run on a host job thread"); return BBSEM_E_THREAD; }
    if (!cancel) { own = bbsem_cancel_new(); if (!own) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return BBSEM_E_NOMEM; } }
    cx = cancel ? cancel : own;
    if (bbsem_cancel_requested(cx)) { bbsem_cancel_free(own); bbsem_seterr(e, BBSEM_E_CANCELLED, "cancelled before start"); return BBSEM_E_CANCELLED; }

    /* admission */
    bbsem_mutex_lock(c->mu);
    if (c->active >= c->cfg.max_concurrent) { bbsem_mutex_unlock(c->mu); bbsem_cancel_free(own); bbsem_seterr(e, BBSEM_E_BUSY, "concurrency limit %d reached", c->cfg.max_concurrent); return BBSEM_E_BUSY; }
    for (i = 0; i < MAX_SLOTS; i++) if (!c->running[i]) { slot = i; c->running[i] = cx; break; }
    c->active++;
    if (o.provider != BBSEM_PROVIDER_RULES && c->model) { use_model = 1; took_model = 1; c->model_users++; }
    bbsem_mutex_unlock(c->mu);

    n = in->n;
    flags = (uint32_t *)calloc((size_t)n + 1, sizeof *flags); rs = (double *)calloc((size_t)n + 1, sizeof *rs);
    rcf = (double *)calloc((size_t)n + 1, sizeof *rcf); ms = (double *)calloc((size_t)n + 1, sizeof *ms);
    trunc = (int *)calloc((size_t)n + 1, sizeof *trunc); brk = (bbsem_break *)calloc((size_t)n + 1, sizeof *brk);
    em_locked = (unsigned char *)calloc((size_t)n + 1, 1); hl_locked = (unsigned char *)calloc((size_t)n + 1, 1);
    words = (const char **)calloc((size_t)n + 1, sizeof *words);
    r = (bbsem_result *)calloc(1, sizeof *r);
    if (!flags || !rs || !rcf || !ms || !trunc || !brk || !em_locked || !hl_locked || !words || !r || !(r->rec = (bbsem_rec *)calloc((size_t)n + 1, sizeof(bbsem_rec)))) {
        rc = BBSEM_E_NOMEM; bbsem_seterr(e, rc, "out of memory"); goto done;
    }
    r->refs = 1; r->n = n; r->generation = generation; r->opts = o;
    bbsem_input_retain(in); r->in = in;

    bbsem_rules_flags(in, flags);
    bbsem_rules_scores(in, flags, rs, rcf);
    bbsem_rules_breaks(in, flags, &o, brk);

    if (o.provider == BBSEM_PROVIDER_MODEL && !use_model) { rc = BBSEM_E_UNAVAILABLE; bbsem_seterr(e, rc, "semantic model not loaded (Rules remains available)"); goto done; }
    if (use_model) {
        bbsem_err me; memset(&me, 0, sizeof me);
        for (i = 0; i < n; i++) words[i] = in->w[i].text;
        rc = bbsem_model_score(c->model, words, n, ms, trunc, cx, &me);
        if (rc == BBSEM_E_CANCELLED) { if (e) *e = me; goto done; }
        if (rc) {
            if (o.provider == BBSEM_PROVIDER_MODEL) { if (e) *e = me; goto done; }
            snprintf(fallback, sizeof fallback, "model failed (%s): %s", bbsem_status_name(rc), me.msg);
            use_model = 0; rc = BBSEM_OK;
        }
    } else if (o.provider == BBSEM_PROVIDER_AUTO) snprintf(fallback, sizeof fallback, "model not loaded");
    if (bbsem_cancel_requested(cx)) { rc = BBSEM_E_CANCELLED; bbsem_seterr(e, rc, "analysis cancelled"); goto done; }

    if (use_model) copy_prov(r, bbsem_model_provenance(c->model), NULL); else copy_prov(r, &RULES_PROV, fallback);

    for (i = 0; i < n; i++) {
        bbsem_rec *x = &r->rec[i];
        x->word_id = in->w[i].id;
        x->flags = flags[i] | (trunc[i] ? BBSEM_F_TRUNCATED : 0);
        x->break_after = brk[i]; x->break_source = BBSEM_SRC_RULES;
        if (use_model) {
            if (ms[i] < 0) { x->importance = -1; x->confidence = -1; x->score_source = BBSEM_SRC_UNAVAILABLE; x->uncertain = 1; }
            else {
                x->importance = ms[i]; x->score_source = BBSEM_SRC_MODEL;
                x->confidence = fabs(2 * ms[i] - 1); /* margin from the 0.5 decision point; uncalibrated */
                x->uncertain = fabs(ms[i] - 0.5) < o.uncertain_margin || trunc[i];
            }
        } else { x->importance = rs[i]; x->confidence = rcf[i]; x->score_source = BBSEM_SRC_RULES; x->uncertain = 0; }
        if (x->importance < 0) { x->emphasis = -1; x->emphasis_source = BBSEM_SRC_UNAVAILABLE; }
        else {
            x->emphasis = x->importance; x->emphasis_source = x->score_source;
            if (o.suppress_fillers && (flags[i] & BBSEM_F_FILLER)) { x->emphasis *= 0.3; x->emphasis_source = BBSEM_SRC_RULES; }
            if (x->emphasis > 1) x->emphasis = 1;
        }
        x->highlight = x->importance < 0 ? -1 : 0;
        x->highlight_source = x->importance < 0 ? BBSEM_SRC_UNAVAILABLE : x->emphasis_source;
    }
    /* overrides: applied after every provider, so re-analysis can never overwrite them */
    for (i = 0; i < nov; i++) {
        int k = find_word(in, ov[i].word_id); bbsem_rec *x;
        if (k < 0) { r->orphans++; continue; } /* kept by the host, reported, never silently re-targeted */
        x = &r->rec[k];
        if (ov[i].set_emphasis) { x->emphasis = ov[i].emphasis; x->emphasis_source = BBSEM_SRC_OVERRIDE; em_locked[k] = 1; }
        if (ov[i].set_highlight) { x->highlight = ov[i].highlight; x->highlight_source = BBSEM_SRC_OVERRIDE; hl_locked[k] = 1; }
        if (ov[i].set_break) { x->break_after = ov[i].break_after; x->break_source = BBSEM_SRC_OVERRIDE; }
        if (ov[i].approved) x->approved = 1;
    }
    /* automatic highlight state is derived from the FINAL emphasis (after overrides), so its availability and source
     * always agree with emphasis (PH06-J02, QA F8): an unscored word with an emphasis override gets an automatic
     * highlight decision sourced "override"; a word without any emphasis stays highlight null / "unavailable". */
    for (i = 0; i < n; i++) {
        bbsem_rec *x = &r->rec[i];
        if (hl_locked[i]) continue;
        if (x->emphasis < 0) { x->highlight = -1; x->highlight_source = BBSEM_SRC_UNAVAILABLE; }
        else x->highlight = 0;
    }
    select_highlights(r, flags, &o, hl_locked, rs);
    for (i = 0; i < n; i++) if (!hl_locked[i] && r->rec[i].emphasis >= 0)
        r->rec[i].highlight_source = r->rec[i].emphasis_source; /* automatic highlight follows whoever set emphasis */
    (void)em_locked;
    r->elapsed_ms = (bbsem_now() - t0) * 1000;

done:
    free(flags); free(rs); free(rcf); free(ms); free(trunc); free(brk); free(em_locked); free(hl_locked); free((void *)words);
    if (rc && r) { bbsem_input_release(r->in); free(r->rec); free(r); r = NULL; }
    bbsem_mutex_lock(c->mu);
    if (slot >= 0) c->running[slot] = NULL;
    c->active--;
    if (took_model) {
        c->model_users--;
        if (!rc && use_model) { c->leases++; r->ctx = c; } /* the result references the loaded model until released */
    }
    bbsem_cond_broadcast(c->cv);
    bbsem_mutex_unlock(c->mu);
    bbsem_cancel_free(own);
    *out = r;
    return rc;
}

/* ------------------------------------------------------------------ JSON (component-private result schema) */
typedef struct { char *b; size_t n, cap; int fail; } sbuf;
static void sb_put(sbuf *s, const char *t, size_t k) {
    if (s->fail) return;
    if (s->n + k + 1 > s->cap) {
        size_t nc = s->cap ? s->cap * 2 : 4096; char *nb;
        while (nc < s->n + k + 1) nc *= 2;
        if (!(nb = (char *)realloc(s->b, nc))) { s->fail = 1; return; }
        s->b = nb; s->cap = nc;
    }
    memcpy(s->b + s->n, t, k); s->n += k; s->b[s->n] = 0;
}
static void sb_s(sbuf *s, const char *t) { sb_put(s, t, strlen(t)); }
static void sb_f(sbuf *s, const char *fmt, ...) { char tmp[512]; va_list ap; int k; va_start(ap, fmt); k = vsnprintf(tmp, sizeof tmp, fmt, ap); va_end(ap); if (k > 0) sb_put(s, tmp, (size_t)(k < (int)sizeof tmp ? k : (int)sizeof tmp - 1)); }
static void sb_str(sbuf *s, const char *t) {
    const unsigned char *p = (const unsigned char *)(t ? t : "");
    sb_s(s, "\"");
    for (; *p; p++) {
        if (*p == '"' || *p == '\\') { char e2[3] = {'\\', (char)*p, 0}; sb_s(s, e2); }
        else if (*p < 0x20) sb_f(s, "\\u%04x", *p);
        else sb_put(s, (const char *)p, 1);
    }
    sb_s(s, "\"");
}
static void sb_num(sbuf *s, double v, int dec) {
    if (v < 0) { sb_s(s, "null"); return; }
    { double m = pow(10, dec); v = floor(v * m + 0.5) / m; } /* round half up, deterministic across platforms */
    sb_f(s, "%.*f", dec, v);
}
static char *result_json(const bbsem_result *r, int timing, int dec) {
    sbuf s = {0}; int i; uint32_t b; const bbsem_provenance *p = &r->prov; const char *brk[] = {"none", "phrase", "sentence"};
    sb_s(&s, "{\"schema\":"); sb_str(&s, BBSEM_RESULT_SCHEMA);
    sb_f(&s, ",\"interface_version\":%d,\"component_version\":", BBSEM_IFACE_VERSION); sb_str(&s, BBSEM_VERSION);
    sb_s(&s, ",\"binding\":{\"transcript_id\":"); sb_str(&s, r->in->transcript_id);
    sb_s(&s, ",\"transcript_sha256\":"); if (r->in->transcript_sha256[0]) sb_str(&s, r->in->transcript_sha256); else sb_s(&s, "null");
    sb_s(&s, ",\"projection_sha256\":"); sb_str(&s, r->in->projection_sha256);
    sb_s(&s, ",\"projection_digest\":"); sb_str(&s, BBSEM_PROJECTION_DIGEST_TAG);
    sb_s(&s, ",\"host_revision\":"); if (r->in->host_revision[0]) sb_str(&s, r->in->host_revision); else sb_s(&s, "null");
    sb_s(&s, ",\"language\":"); sb_str(&s, r->in->language);
    sb_f(&s, ",\"word_count\":%d,\"generation\":%llu}", r->in->n, (unsigned long long)r->generation);
    sb_s(&s, ",\"provenance\":{\"provider\":"); sb_str(&s, p->provider_id);
    sb_s(&s, ",\"provider_version\":"); sb_str(&s, p->provider_version);
    sb_s(&s, ",\"rules_version\":"); sb_str(&s, p->rules_version);
    sb_s(&s, ",\"model\":");
    if (p->model_repo && p->model_repo[0]) {
        sb_s(&s, "{\"repo\":"); sb_str(&s, p->model_repo); sb_s(&s, ",\"revision\":"); sb_str(&s, p->model_revision);
        sb_s(&s, ",\"variant\":"); sb_str(&s, p->model_variant); sb_s(&s, ",\"onnx_sha256\":"); sb_str(&s, p->model_file_sha256);
        sb_s(&s, ",\"vocab_sha256\":"); sb_str(&s, p->vocab_sha256); sb_s(&s, ",\"tokenizer\":"); sb_str(&s, p->tokenizer);
        sb_s(&s, ",\"runtime\":"); sb_str(&s, p->runtime); sb_f(&s, ",\"threads\":%d", p->threads);
        sb_s(&s, ",\"runtime_identity\":{\"runtime_id\":"); sb_str(&s, p->runtime_id);
        sb_s(&s, ",\"manifest_sha256\":"); if (p->runtime_manifest_sha256 && p->runtime_manifest_sha256[0]) sb_str(&s, p->runtime_manifest_sha256); else sb_s(&s, "null");
        sb_s(&s, ",\"plugin_sha256\":"); sb_str(&s, p->runtime_plugin_sha256);
        sb_s(&s, ",\"library_sha256\":"); if (p->runtime_library_sha256 && p->runtime_library_sha256[0]) sb_str(&s, p->runtime_library_sha256); else sb_s(&s, "null");
        sb_s(&s, ",\"dependency_closure\":"); sb_str(&s, p->runtime_closure);
        sb_s(&s, ",\"model_handoff\":"); sb_str(&s, p->model_handoff);
        sb_s(&s, "},\"runtime_trust\":"); sb_str(&s, p->runtime_trust); sb_s(&s, "}");
    } else sb_s(&s, "null");
    sb_s(&s, ",\"fallback_reason\":"); if (p->fallback_reason && p->fallback_reason[0]) sb_str(&s, p->fallback_reason); else sb_s(&s, "null");
    sb_s(&s, ",\"activation\":"); sb_str(&s, (p->model_repo && p->model_repo[0]) ? "engineering-only-not-activated" : "rules-default");
    sb_s(&s, ",\"semantic_scores_are_not_asr_confidence\":true}");
    sb_f(&s, ",\"options\":{\"provider\":\"%s\",\"phrase_pause_us\":%lld,\"sentence_pause_us\":%lld,\"highlight_threshold\":",
         r->opts.provider == BBSEM_PROVIDER_MODEL ? "model" : r->opts.provider == BBSEM_PROVIDER_AUTO ? "auto" : "rules",
         (long long)r->opts.phrase_pause_us, (long long)r->opts.sentence_pause_us);
    sb_num(&s, r->opts.highlight_threshold, 4); sb_s(&s, ",\"max_highlight_ratio\":"); sb_num(&s, r->opts.max_highlight_ratio, 4);
    sb_f(&s, ",\"suppress_fillers\":%s", r->opts.suppress_fillers ? "true" : "false");
    if (r->opts.decision_quantum > 0) { sb_s(&s, ",\"decision_quantum\":"); sb_num(&s, r->opts.decision_quantum, 4); }
    sb_s(&s, "}");
    sb_s(&s, ",\"words\":[");
    for (i = 0; i < r->n; i++) {
        const bbsem_rec *x = &r->rec[i]; int first = 1;
        if (i) sb_s(&s, ",");
        sb_s(&s, "{\"word_id\":"); sb_str(&s, x->word_id);
        sb_s(&s, ",\"importance\":"); sb_num(&s, x->importance, dec);
        sb_s(&s, ",\"confidence\":"); sb_num(&s, x->confidence, dec);
        sb_s(&s, ",\"emphasis\":"); sb_num(&s, x->emphasis, dec);
        sb_s(&s, ",\"highlight\":"); sb_s(&s, x->highlight < 0 ? "null" : x->highlight ? "true" : "false");
        sb_f(&s, ",\"break_after\":\"%s\",\"flags\":[", brk[x->break_after]);
        for (b = 1; b && b <= BBSEM_F_ZWNJ; b <<= 1) if (x->flags & b) { if (!first) sb_s(&s, ","); first = 0; sb_str(&s, bbsem_flag_name(b)); }
        sb_f(&s, "],\"score_source\":\"%s\",\"emphasis_source\":\"%s\",\"highlight_source\":\"%s\",\"break_source\":\"%s\",\"uncertain\":%s,\"approved\":%s}",
             bbsem_source_name(x->score_source), bbsem_source_name(x->emphasis_source), bbsem_source_name(x->highlight_source),
             bbsem_source_name(x->break_source), x->uncertain ? "true" : "false", x->approved ? "true" : "false");
    }
    sb_f(&s, "],\"orphan_overrides\":%d", r->orphans);
    if (timing) sb_f(&s, ",\"timing\":{\"elapsed_ms\":%.3f}", r->elapsed_ms);
    sb_s(&s, "}");
    if (s.fail) { free(s.b); return NULL; }
    return s.b;
}
char *bbsem_result_to_json(const bbsem_result *r, int include_timing) { return r ? result_json(r, include_timing, 6) : NULL; }
void bbsem_result_digest(const bbsem_result *r, int decimals, char hex[65]) {
    char *j = r ? result_json(r, 0, decimals < 0 ? 0 : decimals > 9 ? 9 : decimals) : NULL;
    if (!j) { hex[0] = 0; return; }
    bbsem_sha256_hex(j, strlen(j), hex);
    free(j);
}

/* ------------------------------------------------------------------ stale-result guard */
struct bbsem_slot { bbsem_mutex *mu; uint64_t latest; bbsem_result *cur; };
bbsem_slot *bbsem_slot_new(void) { bbsem_slot *s = (bbsem_slot *)calloc(1, sizeof *s); if (s && !(s->mu = bbsem_mutex_new())) { free(s); return NULL; } return s; }
uint64_t bbsem_slot_begin(bbsem_slot *s) { uint64_t g; bbsem_mutex_lock(s->mu); g = ++s->latest; bbsem_mutex_unlock(s->mu); return g; }
int bbsem_slot_accept(bbsem_slot *s, bbsem_result *r, const char *expected) {
    bbsem_result *old;
    if (!s || !r) return BBSEM_E_ARG;
    bbsem_mutex_lock(s->mu);
    if (r->generation != s->latest || (expected && strcmp(expected, r->in->projection_sha256))) { bbsem_mutex_unlock(s->mu); return BBSEM_E_STALE; }
    old = s->cur; s->cur = r;
    bbsem_mutex_unlock(s->mu);
    bbsem_result_release(old);
    return BBSEM_OK;
}
bbsem_result *bbsem_slot_current(bbsem_slot *s) { bbsem_result *r; bbsem_mutex_lock(s->mu); r = s->cur; bbsem_result_retain(r); bbsem_mutex_unlock(s->mu); return r; }
void bbsem_slot_free(bbsem_slot *s) { if (!s) return; bbsem_result_release(s->cur); bbsem_mutex_free(s->mu); free(s); }
