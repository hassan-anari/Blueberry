/* PH06-J02 R5 probe (engineering/CI only): links the PRODUCT variant of the component library (no
 * BBSEM_ENGINEERING_RUNTIME) and tries to load a model with a runtime plugin. Expected: the pinned model descriptor is
 * accepted and the load is refused with E_UNAVAILABLE before any plugin code is loaded, and Rules still analyses.
 *   bbsem_gate_probe MODEL_DIR PLUGIN      exit 0 when the product library refused the runtime plugin and Rules ran */
#include "bbsem.h"
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    bbsem_ctx *c; bbsem_model_spec sp; bbsem_err e; int rc, rr; bbsem_input *in; bbsem_result *r = NULL; bbsem_options o;
    bbsem_word w[1] = {{"w000001", "سلام", 0, 250000, "s000001"}};
    if (argc < 3) { fprintf(stderr, "usage: bbsem_gate_probe MODEL_DIR PLUGIN\n"); return 2; }
    memset(&e, 0, sizeof e); c = bbsem_ctx_create(NULL);
    sp.model_dir = argv[1]; sp.plugin_path = argv[2]; sp.threads = 1;
    rc = bbsem_ctx_load_model(c, &sp, NULL, &e);
    printf("product library load_model: %s (%s)\n", bbsem_status_name(rc), e.msg);
    in = bbsem_input_from_words("00000000-0000-4000-8000-000000000001", "fa", "rtl", w, 1, NULL, NULL, &e);
    bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_AUTO;
    rr = in ? bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e) : -1;
    printf("AUTO analysis: %s provider=%s fallback=%s\n", bbsem_status_name(rr), r ? bbsem_result_provenance(r)->provider_id : "-",
           r ? bbsem_result_provenance(r)->fallback_reason : "-");
    rr = (rc == BBSEM_E_UNAVAILABLE && rr == BBSEM_OK && r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules")) ? 0 : 1;
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
    printf("%s product build refuses executable runtime plugins (engineering only, incl. the D4-pinned static runtime) and keeps Rules\n", rr ? "FAIL" : "PASS");
    return rr;
}
