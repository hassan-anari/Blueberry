/* Core unit test: host trust gate bound to the package manager + composition-root wiring (PH02-CR-002 D-05).
 * Owner: A-CORE. Fail-closed in every configuration: without a verifying package manager no native module loads. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    bbf_trust_gate g;
    bbf_error e;
    bbf_pkgmgr *pm;
    bbf_pkg_config pc;
    static char fake;
    char path[512], ver[64];
    bbf_platform_init(NULL);

    /* argument checks: zeroed gate, BBF_E_ARG */
    memset(&g, 0x5a, sizeof g);
    CHECK_EQ_INT(bbf_pkg_trust_gate(NULL, &g, &e), BBF_E_ARG);
    CHECK(g.verify_native_entry == NULL && g.package_state == NULL && g.user == NULL);
    CHECK_EQ_INT(bbf_pkg_trust_gate((bbf_pkgmgr *)&fake, NULL, &e), BBF_E_ARG);

    /* the package manager of this build (G0 stub in the core tree: bbf_pkg_open is NOT_IMPLEMENTED) */
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.platform = bbf_platform_tag();
    pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    printf("package_manager=%s\n", pm ? "real" : bbf_status_name(e.code));
    if (!pm) pm = (bbf_pkgmgr *)&fake;   /* stub functions never dereference the handle */
    CHECK_EQ_INT(bbf_pkg_trust_gate(pm, &g, &e), BBF_OK);
    CHECK_EQ_INT(g.abi, 1);
    CHECK_EQ_INT(g.size, sizeof g);
    CHECK(g.user == pm && g.verify_native_entry && g.package_state);
    /* nothing installed: the gate refuses and reports NOT_INSTALLED */
    strcpy(path, "unchanged");
    CHECK(g.verify_native_entry(g.user, "pkg.absent", path, sizeof path, &e) != BBF_OK);
    CHECK(path[0] == 0);
    CHECK_EQ_INT(g.package_state(g.user, "pkg.absent", ver, sizeof ver), BBF_CAP_NOT_INSTALLED);
    CHECK(g.verify_native_entry(NULL, "pkg", path, sizeof path, &e) != BBF_OK);
    CHECK_EQ_INT(g.package_state(NULL, "pkg", ver, sizeof ver), BBF_CAP_NOT_INSTALLED);

    /* through the host: a native module behind this gate cannot load */
    {
        bbf_jobs_config jc;
        bbf_host_config hc;
        bbf_jobs *js;
        bbf_host *h;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 1;
        js = bbf_jobs_new(&jc, &e);
        CHECK(js != NULL);
        BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
        hc.jobs = js;
        hc.trust = &g;
        hc.locale = "en";
        h = bbf_host_new(&hc, &e);
        CHECK(h != NULL);
        CHECK_EQ_INT(bbf_host_declare(h, "bb.test.native", "pkg.native", NULL), BBF_OK);
        CHECK(bbf_host_load(h, "bb.test.native", &e) != BBF_OK);
        CHECK_EQ_INT(bbf_host_is_loaded(h, "bb.test.native"), 0);
        bbf_host_free(h);
        bbf_jobs_free(js);
    }
    if (pm != (bbf_pkgmgr *)&fake) bbf_pkg_close(pm);

    /* composition root: wiring keeps startup offline and the host fail-closed */
    {
        bbf_app_config ac;
        bbf_app *a;
        BBF_STRUCT_INIT_HEADER(ac, bbf_app_config, 1);
        ac.headless = 1;
        ac.locale = -1;
        a = bbf_app_init(&ac, &e);
        CHECK(a != NULL);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_HOST), BBF_OK);
        CHECK(strstr(bbf_app_startup_report(a), "network access: none") != NULL);
        bbf_app_shutdown(a);
    }
    printf("trust_gate=checked\n");
    return CHECK_DONE("test_trust_gate");
}
