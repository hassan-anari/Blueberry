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
 *   model_pin         must be null except with "auto"/"model" (a pin is never silently ignored for rules/off)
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
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int vfail(char *err, size_t cap, const char *fmt, const char *a) { bbs_err(err, cap, fmt, a); return BBF_E_ARG; }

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
    if (p_model) { bbs_err(err, cap, "semantic provider 'model' is unavailable: bb.subtitle provides semantic_rules only (the optional model path is not part of this module and stays blocked)"); return BBF_E_UNAVAILABLE; }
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
        bbsem_ctx *sc = bbsem_ctx_create(NULL);
        if (!sc) { bbsem_input_release(in); free(ov); bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
        bbsem_options op; bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_RULES;
        bbsem_result *r = NULL;
        int ar = bbsem_analyze(sc, in, &op, ov, nov, 1, NULL, &r, &se);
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
    snprintf(msg, mcap, "semantic: provider %s%s, rules %s, component iface %d (Rules-only, private; no semantic@1), projection %s %s, overrides %d applied %d orphan",
             p_off ? "off" : "rules", p_auto ? " (auto: model not part of this module)" : "", BBSEM_RULES_VERSION, BBSEM_IFACE_VERSION,
             BBSEM_PROJECTION_DIGEST_TAG, bbsem_input_projection_sha256(in), napplied, orphans);
    bbsem_input_release(in);
    free(ov);
    return BBF_OK;
}
