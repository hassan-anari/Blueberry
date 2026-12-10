/* PH06-IJ-ADOPT01: model provider stub for the Rules-only build linked INSIDE bb.subtitle (BBSEM_RULES_ONLY).
 *
 * The private Semantic path adopted into subtitle@1 compose is Rules-only (Issue #69, CR-002 OD-5/OD-6): no model, no
 * provider plugin, no inference runtime and no dynamic loading exist in that build. This file replaces bbsem_model.c
 * there; every model entry point reports BBSEM_E_UNAVAILABLE, so BBSEM_PROVIDER_MODEL fails truthfully and
 * BBSEM_PROVIDER_AUTO falls back to Rules with a recorded reason (bbsem_core.c, unchanged). The optional model path
 * (CR-002 §4.6) is a separate work package and is not affected by this file; the engineering/standalone builds of
 * engines/semantic keep linking bbsem_model.c unchanged. */
#include "bbsem_internal.h"

int bbsem_model_open(const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) {
    (void)spec; (void)cancel;
    if (out) *out = NULL;
    bbsem_seterr(e, BBSEM_E_UNAVAILABLE, "Rules-only build: the optional semantic model provider is not part of this module");
    return BBSEM_E_UNAVAILABLE;
}
/* PH06-J-MODEL02 compatibility (#51 x #82 consolidation): bbsem_core.c also exposes the Foundation services route
 * (bbsem_ctx_load_model_services); in the Rules-only build it reports BBSEM_E_UNAVAILABLE exactly like the path route,
 * touches no host service, acquires no runtime and loads nothing. */
int bbsem_model_open_services(const bbsem_model_services_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e) {
    (void)spec; (void)cancel;
    if (out) *out = NULL;
    bbsem_seterr(e, BBSEM_E_UNAVAILABLE, "Rules-only build: the optional semantic model provider is not part of this module");
    return BBSEM_E_UNAVAILABLE;
}
void bbsem_model_close(bbsem_model *m) { (void)m; }
int bbsem_model_score(bbsem_model *m, const char *const *words, int n, double *out, int *truncated, bbsem_cancel *cancel,
                      bbsem_err *e) {
    (void)m; (void)words; (void)n; (void)out; (void)truncated; (void)cancel;
    bbsem_seterr(e, BBSEM_E_UNAVAILABLE, "Rules-only build: no model provider");
    return BBSEM_E_UNAVAILABLE;
}
const bbsem_provenance *bbsem_model_provenance(const bbsem_model *m) { (void)m; return NULL; }
double bbsem_model_load_ms(const bbsem_model *m) { (void)m; return 0; }
double bbsem_model_verify_ms(const bbsem_model *m);
double bbsem_model_verify_ms(const bbsem_model *m) { (void)m; return 0; }
double bbsem_model_runtime_ms(const bbsem_model *m);
double bbsem_model_runtime_ms(const bbsem_model *m) { (void)m; return 0; }
