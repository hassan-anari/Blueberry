/* PH03-CR-002 I01 (final), ACCEPTANCE_MATRIX TMP-10: the PRODUCTION package library (linked through bbf_app, like the
 * shipped binary; empty compiled-in trust roots, no runtime trust insertion) opens a store of TEST-signed packages
 * written by test_pkg_cr002_mech and must refuse EVERY lease at the lease boundary (asset active / exact, runtime
 * on-demand, load-time runtimes through a module load), never hand out a byte of them, and never mark a version broken
 * because trust is absent. Owner: D-PACKAGES + A-CORE. Author evidence, not independent acceptance. */
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include "pkg_internal.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    bbf_error e;
    bbf_pkg_config c;
    bbf_store_config sc;
    bbf_pkgmgr *pm;
    bbf_trust_gate g;
    char pk[900], tmp[900], u[900], b[900];
    void *l = NULL;
    char *json = NULL, *j;
    int r, refused = 0, total = 0;
    bbf_platform_init(&e);
    CHECK(pkg_trust_is_test_build() == 0);                                      /* the production library */
    snprintf(pk, sizeof pk, "%s/packages", BB_CR002_PROD_DIR);
    snprintf(tmp, sizeof tmp, "%s/temp", BB_CR002_PROD_DIR);
    snprintf(u, sizeof u, "%s/user", BB_CR002_PROD_DIR);
    snprintf(b, sizeof b, "%s/backups", BB_CR002_PROD_DIR);
    CHECK(bbf_exists(pk));                                                       /* written by test_pkg_cr002_mech */
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&c, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_production_cr002");
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    bbf_pkg_bind_storage(pm, &sc, &e);
    CHECK(bbf_pkg_trust_count(pm) == 0);
    CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK && g.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE);
#define LEASE(expr, what) do { l = NULL; json = NULL; r = (expr); total++; printf("tmp10 %s -> %s (%s)\n", what, bbf_status_name(r), e.message); \
        if (r != BBF_OK) refused++; else if (l) g.lease_release(g.user, l); bbf_free(json); } while (0)
    LEASE(g.lease_asset(g.user, "bb.test.interop", "bb.test.pack", NULL, NULL, &l, &json, &e), "asset active");
    LEASE(g.lease_asset(g.user, "bb.test.interop", "bb.test.pack", "1.0.0", NULL, &l, &json, &e), "asset exact");
    LEASE(g.lease_runtime(g.user, "bb.test.interop", "bb.test.rt.b", BBF_TRUST_LEASE_ONDEMAND, &l, &json, &e), "runtime on-demand");
    LEASE(g.lease_runtime(g.user, "bb.test.interop", NULL, BBF_TRUST_LEASE_LOADTIME, &l, &json, &e), "runtime load-time");
    CHECK_EQ_INT(refused, total);                                                /* every lease refused */
    CHECK_EQ_INT(bbf_pkg_lease_count(pm, NULL), 0);
    {   /* through the host: the engine module never loads, so no service is ever reachable */
        bbf_jobs_config jc;
        bbf_jobs *js;
        bbf_host_config hc;
        bbf_host *h;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 1;
        js = bbf_jobs_new(&jc, &e);
        BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
        hc.jobs = js; hc.trust = &g; hc.locale = "en";
        h = bbf_host_new(&hc, &e);
        CHECK(h != NULL);
        if (h) {
            CHECK(bbf_host_declare(h, "bb.test.interop", "bb.test.interop", NULL) == BBF_OK);
            r = bbf_host_load(h, "bb.test.interop", &e);
            printf("tmp10 module load -> %s (%s)\n", bbf_status_name(r), e.message);
            CHECK(r != BBF_OK);
            CHECK(!bbf_host_is_loaded(h, "bb.test.interop"));
            bbf_host_free(h);
        }
        bbf_jobs_free(js);
    }
    j = bbf_pkg_list_json(pm, &e);
    CHECK(j && strstr(j, "\"broken\"") == NULL);                                /* trust absence never marks broken */
    bbf_free(j);
    printf("cr002_tmp10=checked refused=%d/%d\n", refused, total);
    bbf_pkg_close(pm);
    return CHECK_DONE("test_pkg_production_cr002");
}
