/* PRV-R09 — the PRODUCTION preparation library (bb_prep over the production bb_packages): test seams are refused, the
 * compiled-in recipes parse and name exactly the accepted identities, nothing is substituted, nothing touches the
 * network, and on a platform without the pinned runtime every recipe is reported blocked (never "available"). */
#include "bbf_check.h"
#include <stdlib.h>
#include "bbf/bbf_platform.h"
#include "bbf/bbf_prep.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static const char *IDS[][3] = {
    { "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0", "17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9" },
    { "bb.asr.fa.tinyasr-en-fa", "2026.12.5", "760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c" },
    { "bb.asr.fa.shenava-rizeh-v1.6", "1.6.0", "7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c" },
    { "bb.semantic.shenavasanj-fp32", "1.0.0-bb.1", NULL } };

int main(void) {
    bbf_error e;
    bbf_paths paths;
    char root[1100], pk[1200], tmp[1200], wr[1200];
    bbf_pkg_config pc;
    bbf_prep_config c;
    bbf_pkgmgr *pm;
    bbf_prep *p;
    bbf_prep_plan plan;
    char *l;
    cJSON *d, *it;
    int n = 0, i;
    bbf_platform_init(&e);
    snprintf(root, sizeof root, "%s/bb-prep-prod-%lld", getenv("TMPDIR") ? getenv("TMPDIR") : (getenv("TEMP") ? getenv("TEMP") : "/tmp"), (long long)bbf_unix_ms());
    (void)paths;
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root); snprintf(wr, sizeof wr, "%s/prep", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp);
    memset(&pc, 0, sizeof pc);
    pc.abi = 1; pc.size = (uint32_t)sizeof pc; pc.packages_root = pk; pc.temp_root = tmp; pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_prep_production");
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.pm = pm; c.work_root = wr;
    c.test_interpreter = "/usr/bin/python3";
    CHECK(bbf_prep_open(&c, &e) == NULL && e.code == BBF_E_FORBIDDEN);   /* no test seam in production */
    c.test_interpreter = NULL;
    p = bbf_prep_open(&c, &e);
    CHECK(p != NULL);
    if (!p) { bbf_pkg_close(pm); return CHECK_DONE("test_prep_production"); }
    l = bbf_prep_list_json(p, &e);
    d = l ? cJSON_Parse(l) : NULL;
    CHECK(d != NULL);
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(d, "items")) {
        const char *id = cJSON_GetObjectItemCaseSensitive(it, "id")->valuestring, *v = cJSON_GetObjectItemCaseSensitive(it, "version")->valuestring;
        const char *st = cJSON_GetObjectItemCaseSensitive(it, "state")->valuestring;
        int known = 0;
        for (i = 0; i < 4; i++) if (!strcmp(IDS[i][0], id) && !strcmp(IDS[i][1], v)) known = 1;
        CHECK(known);
        printf("recipe %s@%s state=%s download=%.0f peak=%.0f\n", id, v, st, cJSON_GetObjectItemCaseSensitive(it, "download_bytes")->valuedouble,
               cJSON_GetObjectItemCaseSensitive(it, "disk_peak_bytes")->valuedouble);
        if (!strcmp(id, "bb.semantic.shenavasanj-fp32"))   /* use needs runtime + engine: reported, not installed here */
            CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(it, "needs_for_use_missing")) == 2);
#ifndef _WIN32
        CHECK(!strcmp(st, "blocked"));   /* the pinned runtime is Windows x64 only: truthful, never "available" */
#endif
        n++;
    }
    CHECK_EQ_INT(n, 4);
    cJSON_Delete(d);
    bbf_free(l);
    memset(&plan, 0, sizeof plan); plan.abi = 1; plan.size = (uint32_t)sizeof plan;
    CHECK_EQ_INT(bbf_prep_plan_get(p, "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0", &plan, &e), BBF_OK);
    CHECK(plan.download_total_bytes == 34619127ull + 2204103ull + 11133606ull);   /* pinned files + the pinned runtime */
    CHECK_EQ_INT(bbf_prep_plan_get(p, "bb.asr.fa.shenava-rizeh-v1.5", "1.5.1", &plan, &e), BBF_E_NOT_FOUND);   /* no nearest-version fallback */
    CHECK_EQ_INT(bbf_prep_plan_get(p, "bb.semantic.shenavasanj-fp32", "1.0.0-bb.1", &plan, &e), BBF_OK);
    CHECK(plan.requires_missing == 0);   /* the model can be prepared before its runtime/engine (catalogue, R03) arrive */
    {
        bbf_progress pr; volatile int cancel = 0;
        memset(&pr, 0, sizeof pr); pr.cancel = &cancel;
        CHECK(bbf_prep_run(p, "bb.asr.fa.tinyasr-en-fa", "2026.12.5", &pr, &e) != BBF_OK);   /* no grant / no runtime: refused */
    }
    bbf_prep_close(p);
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    return CHECK_DONE("test_prep_production");
}
