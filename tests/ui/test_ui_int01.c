/* PRV-INT01 integration probe (Issue #136 B, C, D): the FINAL SET-02 composition and the cross-module wiring added by
 * the integration, on a REAL package manager bound through bbf_ui_context exactly as the composition root binds it, driven
 * through CUI input and the accessibility tree (the same path the Win32 backend feeds).
 *
 *  B  composition order: R03 acquisition card -> R02 "Add packages from a folder" -> Installed -> (pins) -> R09 Models,
 *     one catalogue card, one Models section; R03's card has no folder form of its own any more: "Install from a folder"
 *     opens R02's native import section (scrolled into view), whose pinned identities run through R03's service
 *  C  the R03 hook bb_ops_refresh_list is R02's notification (origin "provision"); every package-manager mutation job
 *     (central ops, R03 provisioning, R09 preparation) is joined by bb_ops_quiesce before handles are replaced, and the
 *     Models handle is closed then reopened lazily on the next draw (bound root kept)
 *  D  the ASR model picker / Subtitle Optional route: bb_models_request_focus + SET-02 shows the Models section in the
 *     viewport (navigation only: no preparation is started, no network grant is taken)
 * No package, model or network is used: nothing is installed, downloaded or prepared. */
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#ifdef BB_HAVE_PREP
#include "bb_prep.h"
#endif
#include <stdlib.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#define WIN_H 720

static int top_of(bb_shell *sh, const char *name, int prefix) {   /* y of the first node with that name, or -100000 */
    cui_rect r = { 0, 0, 0, 0 };
    return tk_find_ex(sh, name, 0, prefix, &r) >= 0 ? (int)r.y : -100000;
}
static int in_view(bb_shell *sh, const char *name, int prefix) {
    cui_rect r = { 0, 0, 0, 0 };
    if (tk_find_ex(sh, name, 0, prefix, &r) < 0) return 0;
    return r.y >= 0 && r.y + r.h <= WIN_H;
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_pkg_config pc;
    bbf_pkgmgr *pm;
    char root[600];
    uint64_t rev;
    int y_import, y_installed, y_models, y_prov;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-int01-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES);
    pc.temp_root = sc.temp_root;
    pc.platform = bbf_platform_tag();
    pc.core_api = BBF_CORE_API_VERSION;
    CHECK_EQ_INT(bbf_pkgreg_bind_storage(pc.packages_root, &e), BBF_OK);
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm != NULL);
    if (pm) CHECK_EQ_INT(bbf_pkg_bind_storage(pm, &sc, &e), BBF_OK);
#ifdef BB_HAVE_PREP
    {   /* the composition binds the data root beside the registry it opened (R09 D02 A) */
        const char *roots[BBF_ROOT_COUNT];
        int i;
        for (i = 0; i < BBF_ROOT_COUNT; i++) roots[i] = p.root[i];
        bb_prep_publish_roots(roots);
    }
#endif

    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.pkgmgr = pm;
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    bb_services_bind(st.svc.context);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1440, WIN_H, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh || !pm || !js) return CHECK_DONE("test_ui_int01");
    cui_a11y_enable(tk_ui(sh), true);

    /* ================= B: one composition, in the owner's order */
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 30);
    y_import = top_of(sh, bb_t(sh, "pkgi.title"), 1);
    y_installed = top_of(sh, bb_t(sh, "pkg.installed"), 0);
    CHECK(y_import > -100000);
    CHECK(y_installed > y_import);   /* 2 native import before 3 installed packages */
#ifdef BB_HAVE_PROVISION
    y_prov = top_of(sh, bb_t(sh, "prov.title"), 0);
    CHECK(y_prov > -100000 && y_prov < y_import);   /* 1 acquisition card first */
    CHECK(tk_find(sh, bb_t(sh, "prov.title"), NULL) >= 0 && tk_find_ex(sh, bb_t(sh, "prov.title"), 1, 0, NULL) < 0);   /* one card */
    /* the R03 card keeps its folder entry as a route into R02's native import: no second folder form */
    CHECK(tk_click(sh, bb_t(sh, "prov.from_folder")));
    tk_frames(sh, 20);
    CHECK(tk_find(sh, bb_t(sh, "prov.folder"), NULL) < 0);
    CHECK(tk_find(sh, bb_t(sh, "prov.install_all"), NULL) < 0);
    CHECK(in_view(sh, bb_t(sh, "pkgi.path"), 0));
    printf("B: R03 card -> R02 import section (no duplicate folder form), import field in view\n");
#else
    (void)y_prov;
    printf("B: provisioning service not in this configuration (card compiled out)\n");
#endif
#ifdef BB_HAVE_PREP
    y_models = top_of(sh, bb_t(sh, "prep.title"), 0);
    CHECK(y_models > y_installed);   /* 5 models last */
    CHECK(tk_find_ex(sh, bb_t(sh, "prep.title"), 1, 0, NULL) < 0);   /* one Models section */
#else
    (void)y_models;
#endif

    /* ================= C: R03's hook is R02's notification; quiescence joins every mutation owner */
    rev = bb_pkg_registry_revision();
    bb_ops_refresh_list();
    CHECK(bb_pkg_registry_revision() > rev);
    CHECK(!strcmp(bb_pkg_last_change_origin(), "provision"));
    CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);
#ifdef BB_HAVE_PREP
    CHECK_EQ_INT(bb_models_quiesce(1000), BBF_OK);   /* idempotent: no job, handle closed */
#endif
    tk_frames(sh, 10);   /* the sections draw again on the same handles: nothing was left half-closed */
    CHECK(top_of(sh, bb_t(sh, "pkgi.title"), 1) > -100000);

    /* ================= D: the ASR picker / Subtitle Optional route opens the Models section in view */
#ifdef BB_HAVE_PREP
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    tk_frames(sh, 10);
    rev = bb_pkg_registry_revision();
    bb_models_request_focus();
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    tk_frames(sh, 40);
    CHECK(in_view(sh, bb_t(sh, "prep.title"), 0));
    CHECK_EQ_INT(bbf_net_authorized(), 0);                  /* navigation only: no network grant */
    CHECK(bb_pkg_registry_revision() == rev);                /* nothing mutated */
    printf("D: Models section in view after the picker/Optional route; nothing started\n");
#endif

    CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
#ifdef BB_HAVE_PREP
    bb_prep_publish_roots(NULL);
#endif
    bbf_jobs_free(js);
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    return CHECK_DONE("test_ui_int01");
}
