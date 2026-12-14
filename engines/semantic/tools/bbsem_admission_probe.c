/* PH06-J-MODEL-INT01 (QA03 follow-up "explicit resource admission for future product callers; no zero/default bypass in
 * product paths"), engineering/CI only. Links the PRODUCT variant of the component library (no BBSEM_ENGINEERING_RUNTIME)
 * and calls the Foundation services route with every way of omitting the admission values. Expected: each omission is
 * refused with BBSEM_E_ARG "explicit resource admission required" before the host services, the activation gate or any
 * model byte is touched; the explicit product values (2048 / 7168) pass the admission check and then stop at the next
 * product gate (no host services here -> BBSEM_E_UNAVAILABLE); nothing is loaded and Rules still analyses.
 * A second build of this file linked with the ENGINEERING library (BBSEM_ADMISSION_PROBE_ENG) records that the
 * J-MODEL03 measurement semantics (0 = no check) exist only in engineering/test builds.
 *   bbsem_admission_probe        exit 0 when every case behaves as expected */
#include "bbsem.h"
#include <stdio.h>
#include <string.h>
static int g_fail;
static void fill(bbsem_model_services_spec *s, int size, int mina, int mint) {
    memset(s, 0, sizeof *s); s->struct_size = size; s->services = NULL; s->module_ctx = NULL;
    s->model_package_id = "bb.semantic.shenavasanj-fp32"; s->model_package_version = "1.0.0"; s->model_manifest_sha256 = NULL;
    s->runtime_id = "runtime.semantic-ort"; s->plugin_library = "bbss_ort.dll"; s->runtime_library = "bb_onnxruntime_mt.dll";
    s->threads = 4; if (size >= (int)sizeof *s) { s->min_available_mib = mina; s->min_total_mib = mint; }
}
static void one(bbsem_ctx *c, const char *id, const char *what, int size, int mina, int mint, int want, const char *want_msg) {
    bbsem_model_services_spec s; bbsem_err e; int rc, ok;
    memset(&e, 0, sizeof e); fill(&s, size, mina, mint);
    rc = bbsem_ctx_load_model_services(c, &s, NULL, &e);
    ok = rc == want && !bbsem_ctx_model_loaded(c) && (!want_msg || strstr(e.msg, want_msg));
    if (!ok) g_fail++;
    printf("%s %s | %s -> %s (%s) loaded=%d\n", ok ? "PASS" : "FAIL", id, what, bbsem_status_name(rc), e.msg, bbsem_ctx_model_loaded(c));
}
int main(void) {
    bbsem_ctx *c = bbsem_ctx_create(NULL); bbsem_err e; bbsem_input *in; bbsem_result *r = NULL; bbsem_options o; int rr, req;
    bbsem_word w[1] = {{"w000001", "سلام", 0, 250000, "s000001"}};
#ifndef BBSEM_ADMISSION_PROBE_ENG
    const char *ADM = "explicit resource admission required";
#endif
    req = bbsem_admission_required();
#ifndef BBSEM_ADMISSION_PROBE_ENG
    printf("%s A0 | product library variant reports admission required = %d\n", req == 1 ? "PASS" : "FAIL", req); if (req != 1) g_fail++;
    one(c, "A1", "V1-size spec (struct ends at threads, no admission fields)", BBSEM_MODEL_SERVICES_SPEC_V1_SIZE, 0, 0, BBSEM_E_ARG, ADM);
    one(c, "A2", "full spec, min_available_mib=0 min_total_mib=0 (zero/default)", (int)sizeof(bbsem_model_services_spec), 0, 0, BBSEM_E_ARG, ADM);
    one(c, "A3", "full spec, available only (2048 / 0)", (int)sizeof(bbsem_model_services_spec), 2048, 0, BBSEM_E_ARG, ADM);
    one(c, "A4", "full spec, total only (0 / 7168)", (int)sizeof(bbsem_model_services_spec), 0, 7168, BBSEM_E_ARG, ADM);
    one(c, "A5", "full spec, negative values (-1 / -1)", (int)sizeof(bbsem_model_services_spec), -1, -1, BBSEM_E_ARG, ADM);
    one(c, "A6", "explicit product admission (2048 / 7168): passes admission, stops at the next product gate", (int)sizeof(bbsem_model_services_spec), 2048, 7168, BBSEM_E_UNAVAILABLE, NULL);
#else
    printf("%s E0 | engineering library variant reports admission required = %d (J-MODEL03 measurement semantics, never shipped)\n", req == 0 ? "PASS" : "FAIL", req); if (req != 0) g_fail++;
    one(c, "E1", "engineering: full spec 0 / 0 is not refused for admission (reaches the host-services check)", (int)sizeof(bbsem_model_services_spec), 0, 0, BBSEM_E_UNAVAILABLE, NULL);
#endif
    memset(&e, 0, sizeof e);
    in = bbsem_input_from_words("00000000-0000-4000-8000-000000000001", "fa", "rtl", w, 1, NULL, NULL, &e);
    bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_AUTO;
    rr = in ? bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e) : -1;
    rr = (rr == BBSEM_OK && r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules")) ? 0 : 1;
    printf("%s R | AUTO analysis after the refusals: provider=%s\n", rr ? "FAIL" : "PASS", r ? bbsem_result_provenance(r)->provider_id : "-");
    g_fail += rr;
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
    printf("bbsem_admission_probe: %s\n", g_fail ? "FAIL" : "PASS");
    return g_fail ? 1 : 0;
}
