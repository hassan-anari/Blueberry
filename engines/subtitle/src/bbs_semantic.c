/* subtitle@1 compose: component-private Semantic, Rules provider only (PH06-IJ-ADOPT01; Issue #69, CR-002 §4.3, OD-5/OD-6).
 *
 * Semantic is NOT a capability: there is no semantic@1. It enters only through SubtitleComposeInput.semantic
 * (operations.v1.json SemanticOptions, native contract 1.5.0), which a 1.5.0 host sends only to an engine whose signed
 * manifest declares feature "semantic_rules". The engines/semantic component (PR #52, reviewed a308d232 / tested
 * 48c12484; QA #58 Rules GO) is linked in its Rules-only build (BBSEM_RULES_ONLY: no model, no plugin, no runtime, no
 * dynamic loading). Its behaviour is used unchanged: projection digest v2 (bbsem-projection-v2, never compared with v1),
 * rule set bbsem-rules-1.0.0, overrides applied after the provider and never overwritten.
 *
 *   provider "off"    no recommendations; overrides still apply (they are the user's own decisions)
 *   provider "rules"  Rules recommendations + overrides
 *   provider "auto"   Rules (the model is not part of this module); the reason is reported in the result message
 *   provider "model"  BBF_E_UNAVAILABLE (feature semantic_model is not declared; model activation stays blocked)
 *                     PH06-SEM-ACT03, ENGINEERING VARIANT ONLY (-DBBS_SEMANTIC_MODEL, a distinct engineering engine
 *                     identity, never 1.1.0): the component's FP32 provider through the Foundation services route
 *                     (asset_acquire of the pinned model package, runtime_acquire of the pinned runtime package), with
 *                     the product resource admission 2048/7168 MANDATORY (BBSEM_ADMISSION_REQUIRED). The session is
 *                     kept in this module instance after a successful request (the host's retained account,
 *                     bb.subtitle / semantic.session) and ends when the host unloads the module; any failure leaves
 *                     no session. An explicit model request never yields a Rules result: FP32 or a truthful error.
 *   model_pin         must be null except with "auto"/"model" (a pin is never silently ignored for rules/off); with
 *                     "model" a given pin must equal this engine's compiled model identity (never substituted)
 * Mapping onto the frozen SubtitleDocument (no schema change):
 *   CueWord.emphasis  = final emphasis (0 when unavailable), CueWord.highlight = final highlight == 1.
 *   Semantic emphasis/highlight is independent of the template's active-word animation (owner D1, #68): it only sets
 *   CueWord.highlight; the currently spoken word stays the template's states.active, whatever the semantic result.
 *   break_after       only an OVERRIDE (a user decision) with value true/1/2 closes the cue after that word (when the
 *                     word timing allows a split); Rules break recommendations stay recommendations and do not change
 *                     cue grouping (grouping without overrides is identical to the semantic-absent document).
 * Provenance (no schema member exists for it): the result message names provider, rules version, interface version,
 * projection digest v2 and override counts. */
#include "bbs_internal.h"
#include "bbsem.h"
#ifdef BBS_SEMANTIC_MODEL
#include "bbsem_plat.h"   /* component-private mutex (engines/semantic/src) */
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int vfail(char *err, size_t cap, const char *fmt, const char *a) { bbs_err(err, cap, fmt, a); return BBF_E_ARG; }

#ifdef BBS_SEMANTIC_MODEL
/* compiled identities of this engineering variant (CMake: BBS_SEMANTIC_MODEL=eng|test) */
#if !defined(BBS_SEM_MODEL_PKG) || !defined(BBS_SEM_MODEL_VER) || !defined(BBS_SEM_RT_ID) || !defined(BBS_SEM_PLUGIN) || !defined(BBS_SEM_RTLIB)
#error "BBS_SEMANTIC_MODEL needs BBS_SEM_MODEL_PKG, BBS_SEM_MODEL_VER, BBS_SEM_RT_ID, BBS_SEM_PLUGIN, BBS_SEM_RTLIB"
#endif
#define BBS_SEM_MIN_AVAILABLE_MIB 2048   /* product admission values (bbsem.h), mandatory here */
#define BBS_SEM_MIN_TOTAL_MIB 7168
static bbsem_mutex *g_sem_mx;
static bbsem_ctx *g_sem;
static void sem_lock(void) {
    if (!__atomic_load_n(&g_sem_mx, __ATOMIC_ACQUIRE)) {
        bbsem_mutex *m = bbsem_mutex_new(), *exp = NULL;
        if (!__atomic_compare_exchange_n(&g_sem_mx, &exp, m, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) bbsem_mutex_free(m);
    }
    bbsem_mutex_lock(g_sem_mx);
}
static void sem_unlock(void) { bbsem_mutex_unlock(g_sem_mx); }
static int map_sem(int code) {
    switch (code) {
    case BBSEM_E_NOMEM: return BBF_E_BUSY;           /* the component's resource check refused: insufficient resources */
    case BBSEM_E_BUSY: return BBF_E_BUSY;
    case BBSEM_E_MISSING: return BBF_E_NOT_FOUND;
    case BBSEM_E_UNAVAILABLE: return BBF_E_UNAVAILABLE;
    case BBSEM_E_CORRUPT: return BBF_E_VERIFY;
    case BBSEM_E_INCOMPATIBLE: return BBF_E_INCOMPATIBLE;
    case BBSEM_E_ARG: case BBSEM_E_SCHEMA: return BBF_E_ARG;
    case BBSEM_E_CANCELLED: return BBF_CANCELLED;
    /* inference / runtime failure (E_INFERENCE, E_INCOMPATIBLE runtime, ...): the optional model cannot be used now. Only
     * statuses of the engine result contract may be returned (bbs_module.c status_name): BBF_E_MODULE is not one of
     * them and made the host quarantine the module (ACT03 run 49044938446, real runtime + fake model). */
    default: return BBF_E_UNAVAILABLE;
    }
}
/* loads the session once (host job thread). Caller holds sem_lock. */
static int model_session(bbs_ctx *c, const char *pin_sha, char *err, size_t cap) {
    bbsem_model_services_spec sp; bbsem_err e; int rc;
    if (!g_sem && !(g_sem = bbsem_ctx_create(NULL))) { bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    if (bbsem_ctx_model_loaded(g_sem)) return BBF_OK;
    if (!c->m->svc) { bbs_err(err, cap, "semantic provider 'model': the host offers no verified services route (native 1.5.0 runtime/asset services); nothing loaded"); return BBF_E_UNAVAILABLE; }
    memset(&sp, 0, sizeof sp); memset(&e, 0, sizeof e);
    sp.struct_size = (int)sizeof sp; sp.services = c->m->svc; sp.module_ctx = c->m->module_ctx;
    sp.model_package_id = BBS_SEM_MODEL_PKG; sp.model_package_version = BBS_SEM_MODEL_VER; sp.model_manifest_sha256 = pin_sha;
    sp.runtime_id = BBS_SEM_RT_ID; sp.plugin_library = BBS_SEM_PLUGIN; sp.runtime_library = BBS_SEM_RTLIB; sp.threads = 4;
    sp.min_available_mib = BBS_SEM_MIN_AVAILABLE_MIB; sp.min_total_mib = BBS_SEM_MIN_TOTAL_MIB;
    bbs_ctx_progress(c, 0.05, "semantic.model.loading");
    rc = bbsem_ctx_load_model_services(g_sem, &sp, NULL, &e);
    if (rc != BBSEM_OK) { bbs_err(err, cap, "semantic model not loaded: %s (%s); nothing substituted", e.msg, bbsem_status_name(rc)); return map_sem(rc); }
    bbs_log(1, "subtitle@1 semantic FP32 session loaded (%s %s, runtime %s, %.1f ms)", BBS_SEM_MODEL_PKG, BBS_SEM_MODEL_VER, BBS_SEM_RT_ID, bbsem_ctx_model_load_ms(g_sem));
    return BBF_OK;
}
static void model_drop_locked(void) { if (g_sem && bbsem_ctx_model_loaded(g_sem)) bbsem_ctx_cancel_and_unload(g_sem, 2000); }
void bbs_semantic_model_shutdown(void) {
    if (!__atomic_load_n(&g_sem_mx, __ATOMIC_ACQUIRE)) return;
    sem_lock();
    if (g_sem) { model_drop_locked(); bbsem_ctx_destroy(g_sem); g_sem = NULL; }
    sem_unlock();
}
static void model_variant_msg(const bbsem_result *r, char *out, size_t cap) {
    const bbsem_provenance *p = bbsem_result_provenance(r);
    snprintf(out, cap, "variant %s, %s", p && p->model_variant && p->model_variant[0] ? p->model_variant : "-", p && p->provider_id ? p->provider_id : "-");
}
int bbs_semantic_model_loaded(void) { int r; if (!__atomic_load_n(&g_sem_mx, __ATOMIC_ACQUIRE)) return 0; sem_lock(); r = g_sem && bbsem_ctx_model_loaded(g_sem); sem_unlock(); return r; }
#endif   /* without BBS_SEMANTIC_MODEL nothing above is compiled: the accepted Rules-only module's code is unchanged */

int bbs_semantic_apply(bbs_ctx *c, const cJSON *sem, const cJSON *tr, const char *tsha, const char *doc_id, int nw,
                       double *emph, int *hl, unsigned char *force_break, char *msg, size_t mcap, char *err, size_t cap) {
    static const char *const SK[] = {"provider", "overrides", 0};
    static const char *const SO[] = {"model_pin", 0};
    static const char *const OK_[] = {"word_id", "field", "value", "approved", 0};
    static const char *const PK[] = {"package_id", "version", "manifest_sha256", 0};
    char verr[400] = ""; bbs_v V = {verr, sizeof verr, 0}, *v = &V;
    for (int i = 0; i < nw; i++) { emph[i] = 0; hl[i] = 0; force_break[i] = 0; }
    if (!cJSON_IsObject(sem)) return vfail(err, cap, "%s", "input.semantic must be an object");
    if (bbs_v_keys(v, sem, "input.semantic", SK, SO)) return vfail(err, cap, "%s", verr);
    const cJSON *pv = cJSON_GetObjectItemCaseSensitive(sem, "provider");
    if (!cJSON_IsString(pv)) return vfail(err, cap, "%s", "input.semantic.provider must be a string");
    const char *prov = pv->valuestring;
    int p_off = !strcmp(prov, "off"), p_rules = !strcmp(prov, "rules"), p_auto = !strcmp(prov, "auto"), p_model = !strcmp(prov, "model");
    if (!p_off && !p_rules && !p_auto && !p_model) return vfail(err, cap, "input.semantic.provider '%.40s' is not off|rules|model|auto", prov);
    const cJSON *pin = cJSON_GetObjectItemCaseSensitive(sem, "model_pin");
    if (pin && !cJSON_IsNull(pin)) {
        if (!cJSON_IsObject(pin) || bbs_v_keys(v, pin, "input.semantic.model_pin", PK, NULL)) return vfail(err, cap, "%s", verr[0] ? verr : "input.semantic.model_pin must be null or a PackagePin");
        bbs_v_str(v, pin, "input.semantic.model_pin", "package_id", 1, 128, bbs_pat_pkg_id);
        bbs_v_str(v, pin, "input.semantic.model_pin", "version", 1, 64, NULL);
        bbs_v_str(v, pin, "input.semantic.model_pin", "manifest_sha256", 64, 64, bbs_pat_sha256);
        if (V.bad) return vfail(err, cap, "%s", verr);
        if (p_off || p_rules) return vfail(err, cap, "input.semantic.model_pin is only meaningful with provider model/auto (provider %s)", prov);
    }
#ifndef BBS_SEMANTIC_MODEL
    if (p_model) { bbs_err(err, cap, "semantic provider 'model' is unavailable: bb.subtitle provides semantic_rules only (the optional model path is not part of this module and stays blocked)"); return BBF_E_UNAVAILABLE; }
#else
    const char *pin_sha = NULL;
    if (p_model && cJSON_IsObject(pin)) {   /* a given pin must be this engine's compiled identity: never substituted */
        const cJSON *pi = cJSON_GetObjectItemCaseSensitive(pin, "package_id"), *pv2 = cJSON_GetObjectItemCaseSensitive(pin, "version"),
                    *ps = cJSON_GetObjectItemCaseSensitive(pin, "manifest_sha256");
        if (!cJSON_IsString(pi) || !cJSON_IsString(pv2) || strcmp(pi->valuestring, BBS_SEM_MODEL_PKG) || strcmp(pv2->valuestring, BBS_SEM_MODEL_VER)) {
            bbs_err(err, cap, "input.semantic.model_pin %.80s %.40s is not this engine's model %s %s; nothing substituted",
                    cJSON_IsString(pi) ? pi->valuestring : "?", cJSON_IsString(pv2) ? pv2->valuestring : "?", BBS_SEM_MODEL_PKG, BBS_SEM_MODEL_VER);
            return BBF_E_ARG; }
        if (cJSON_IsString(ps)) pin_sha = ps->valuestring;
    }
#endif
    const cJSON *ovs = cJSON_GetObjectItemCaseSensitive(sem, "overrides");
    if (!cJSON_IsArray(ovs)) return vfail(err, cap, "%s", "input.semantic.overrides must be an array");
    int nov_in = cJSON_GetArraySize(ovs);
    if (nov_in > 20000) return vfail(err, cap, "%s", "input.semantic.overrides holds more than 20000 items");
    /* per-word aggregation of the field-level overrides into the component's override records */
    bbsem_override *ov = (bbsem_override *)calloc((size_t)nov_in + 1, sizeof *ov);
    if (!ov) { bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    int nov = 0, rc = BBF_OK;
    const cJSON *o;
    int idx = 0;
    cJSON_ArrayForEach(o, ovs) {
        char path[64]; snprintf(path, sizeof path, "input.semantic.overrides[%d]", idx++);
        if (!cJSON_IsObject(o) || bbs_v_keys(v, o, path, OK_, NULL)) { rc = vfail(err, cap, "%s", verr[0] ? verr : "override must be an object"); break; }
        const char *wid = bbs_v_str(v, o, path, "word_id", 7, 10, bbs_pat_word_id);
        const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, "field"), *val = cJSON_GetObjectItemCaseSensitive(o, "value"), *ap = cJSON_GetObjectItemCaseSensitive(o, "approved");
        if (V.bad || !cJSON_IsString(f) || !cJSON_IsBool(ap) || !(cJSON_IsNumber(val) || cJSON_IsBool(val))) { rc = vfail(err, cap, "%s", verr[0] ? verr : "override: field string, value number|boolean, approved boolean"); break; }
        int k; for (k = 0; k < nov; k++) if (!strcmp(ov[k].word_id, wid)) break;
        if (k == nov) { ov[nov].word_id = wid; nov++; }
        bbsem_override *x = &ov[k];
        if (!strcmp(f->valuestring, "emphasis")) {
            if (x->set_emphasis) { rc = vfail(err, cap, "duplicate emphasis override for %s", wid); break; }
            if (!cJSON_IsNumber(val) || !(val->valuedouble >= 0 && val->valuedouble <= 1)) { rc = vfail(err, cap, "emphasis override for %s must be a number 0..1", wid); break; }
            x->set_emphasis = 1; x->emphasis = val->valuedouble;
        } else if (!strcmp(f->valuestring, "highlight")) {
            if (x->set_highlight) { rc = vfail(err, cap, "duplicate highlight override for %s", wid); break; }
            if (!cJSON_IsBool(val)) { rc = vfail(err, cap, "highlight override for %s must be a boolean", wid); break; }
            x->set_highlight = 1; x->highlight = cJSON_IsTrue(val) ? 1 : 0;
        } else if (!strcmp(f->valuestring, "break_after")) {
            if (x->set_break) { rc = vfail(err, cap, "duplicate break_after override for %s", wid); break; }
            int b;
            if (cJSON_IsBool(val)) b = cJSON_IsTrue(val) ? BBSEM_BREAK_PHRASE : BBSEM_BREAK_NONE;
            else if (val->valuedouble == 0 || val->valuedouble == 1 || val->valuedouble == 2) b = (int)val->valuedouble;
            else { rc = vfail(err, cap, "break_after override for %s must be a boolean or 0/1/2", wid); break; }
            x->set_break = 1; x->break_after = (bbsem_break)b;
        } else { rc = vfail(err, cap, "override field '%.20s' is not emphasis|highlight|break_after", f->valuestring); break; }
        if (cJSON_IsTrue(ap)) x->approved = 1;
    }
    if (rc != BBF_OK) { free(ov); return rc; }
    /* immutable projection of the transcript (component J1; digest v2 computed by the component) */
    const cJSON *words = cJSON_GetObjectItemCaseSensitive(tr, "words");
    bbsem_word *bw = (bbsem_word *)calloc((size_t)nw + 1, sizeof *bw);
    if (!bw) { free(ov); bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    { int i = 0; const cJSON *x;
      cJSON_ArrayForEach(x, words) {
          bw[i].id = cJSON_GetObjectItemCaseSensitive(x, "id")->valuestring; bw[i].text = cJSON_GetObjectItemCaseSensitive(x, "text")->valuestring;
          bw[i].start_us = (int64_t)cJSON_GetObjectItemCaseSensitive(x, "start_us")->valuedouble; bw[i].end_us = (int64_t)cJSON_GetObjectItemCaseSensitive(x, "end_us")->valuedouble;
          bw[i].segment_id = cJSON_GetObjectItemCaseSensitive(x, "segment_id")->valuestring; i++; } }
    bbsem_err se; memset(&se, 0, sizeof se);
    bbsem_input *in = bbsem_input_from_words(cJSON_GetObjectItemCaseSensitive(tr, "transcript_id")->valuestring,
                                             cJSON_GetObjectItemCaseSensitive(tr, "language")->valuestring,
                                             cJSON_GetObjectItemCaseSensitive(tr, "direction")->valuestring, bw, nw, tsha, doc_id, &se);
    free(bw);
    if (!in) { free(ov); bbs_err(err, cap, "semantic projection refused: %s (%s)", se.msg, bbsem_status_name(se.code)); return se.code == BBSEM_E_NOMEM ? BBF_E_INTERNAL : se.code == BBSEM_E_ARG || se.code == BBSEM_E_SCHEMA ? BBF_E_ARG : BBF_E_UNSUPPORTED; }
    int st = bbs_ctx_stop(c);
    if (st) { bbsem_input_release(in); free(ov); return st; }
    int orphans = 0, napplied = 0;
#ifdef BBS_SEMANTIC_MODEL
    char mvar[96] = "";
#endif
    if (p_off) {
        /* no provider: only the user's decisions */
        for (int k = 0; k < nov; k++) {
            int i; for (i = 0; i < nw; i++) if (!strcmp(bbsem_input_word(in, i)->id, ov[k].word_id)) break;
            if (i == nw) { orphans++; continue; }
            napplied++;
            if (ov[k].set_emphasis) emph[i] = ov[k].emphasis;
            if (ov[k].set_highlight) hl[i] = ov[k].highlight;
            if (ov[k].set_break && ov[k].break_after != BBSEM_BREAK_NONE) force_break[i] = 1;
        }
    } else {
        bbsem_ctx *sc;
        bbsem_options op; bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_RULES;
        bbsem_result *r = NULL;
        int ar;
#ifdef BBS_SEMANTIC_MODEL
        if (p_model) {   /* the retained FP32 session (loaded on first explicit use, kept until the module unloads) */
            int ls;
            sem_lock();
            ls = model_session(c, pin_sha, err, cap);
            if (ls != BBF_OK) { model_drop_locked(); sem_unlock(); bbsem_input_release(in); free(ov); return ls; }
            op.provider = BBSEM_PROVIDER_MODEL;
            bbs_ctx_progress(c, 0.3, "semantic.model.analysing");
            ar = bbsem_analyze(g_sem, in, &op, ov, nov, 1, NULL, &r, &se);
            if (ar == BBSEM_OK) model_variant_msg(r, mvar, sizeof mvar);
            if (r && ar == BBSEM_OK) {
                for (int i = 0; i < nw && i < bbsem_result_count(r); i++) {
                    const bbsem_rec *x = bbsem_result_rec(r, i);
                    double e = x->emphasis; emph[i] = e >= 0 ? (e > 1 ? 1 : e) : 0;
                    hl[i] = x->highlight == 1;
                    if (x->break_source == BBSEM_SRC_OVERRIDE && x->break_after != BBSEM_BREAK_NONE) force_break[i] = 1;
                }
                orphans = bbsem_result_orphan_overrides(r); napplied = nov - orphans;
            }
            if (r) bbsem_result_release(r);
            if (ar != BBSEM_OK) model_drop_locked();   /* a failed request leaves no session */
            sem_unlock();
            if (ar != BBSEM_OK) {
                bbsem_input_release(in); free(ov);
                bbs_err(err, cap, "semantic FP32 analysis failed: %s (%s); no Rules result substituted", se.msg, bbsem_status_name(ar));
                return map_sem(ar);
            }
            goto provenance;
        }
#endif
        sc = bbsem_ctx_create(NULL);
        if (!sc) { bbsem_input_release(in); free(ov); bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
        ar = bbsem_analyze(sc, in, &op, ov, nov, 1, NULL, &r, &se);
        if (ar != BBSEM_OK) {
            bbsem_ctx_destroy(sc); bbsem_input_release(in); free(ov);
            bbs_err(err, cap, "semantic rules analysis failed: %s (%s)", se.msg, bbsem_status_name(ar));
            return ar == BBSEM_E_ARG || ar == BBSEM_E_SCHEMA ? BBF_E_ARG : ar == BBSEM_E_NOMEM ? BBF_E_INTERNAL : ar == BBSEM_E_CANCELLED ? BBF_CANCELLED : BBF_E_INTERNAL;
        }
        for (int i = 0; i < nw && i < bbsem_result_count(r); i++) {
            const bbsem_rec *x = bbsem_result_rec(r, i);
            double e = x->emphasis; emph[i] = e >= 0 ? (e > 1 ? 1 : e) : 0;
            hl[i] = x->highlight == 1;
            if (x->break_source == BBSEM_SRC_OVERRIDE && x->break_after != BBSEM_BREAK_NONE) force_break[i] = 1;
        }
        orphans = bbsem_result_orphan_overrides(r);
        napplied = nov - orphans;
        bbsem_result_release(r);
        bbsem_ctx_destroy(sc);
    }
#ifdef BBS_SEMANTIC_MODEL
provenance:
    if (p_model) {
        snprintf(msg, mcap, "semantic: provider model (FP32, %s), model %s %s, runtime %s, component iface %d (private; no semantic@1), projection %s %s, overrides %d applied %d orphan",
                 mvar, BBS_SEM_MODEL_PKG, BBS_SEM_MODEL_VER, BBS_SEM_RT_ID, BBSEM_IFACE_VERSION, BBSEM_PROJECTION_DIGEST_TAG,
                 bbsem_input_projection_sha256(in), napplied, orphans);
        bbsem_input_release(in); free(ov);
        return BBF_OK;
    }
#endif
    snprintf(msg, mcap, "semantic: provider %s%s, rules %s, component iface %d (Rules-only, private; no semantic@1), projection %s %s, overrides %d applied %d orphan",
             p_off ? "off" : "rules", p_auto ? " (auto: model not part of this module)" : "", BBSEM_RULES_VERSION, BBSEM_IFACE_VERSION,
             BBSEM_PROJECTION_DIGEST_TAG, bbsem_input_projection_sha256(in), napplied, orphans);
    bbsem_input_release(in);
    free(ov);
    return BBF_OK;
}
