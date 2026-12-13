/* PRV-R09-D02 A — model preparation works under the data root the REAL composition bound (bbf_app_init), never under a root
 * it resolves itself. Custom root (--data-root): published at compose, beside the registry the package manager opened;
 * preparation opens there, cleans up there; withdrawn at shutdown; republished identically after a restart. Probe mode
 * (headless, no data root) binds nothing: preparation is unavailable, it is not redirected to the default root. The default
 * per-user root is the same publish of bbf_paths_init(NULL) (checked with the user folders redirected to a temp tree). */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_prep.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_ui.h"
#include "bbf_app_online.h"
#include "bbf_check.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_env(const char *k, const char *v) {
#ifdef _WIN32
    char b[1200];
    snprintf(b, sizeof b, "%s=%s", k, v ? v : "");
    _putenv(b);
#else
    if (v) setenv(k, v, 1); else unsetenv(k);
#endif
}

static bbf_app *compose(const char *root) {
    bbf_app_config cfg;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = root;
    cfg.headless = 1;
    cfg.locale = -1;
    return bbf_app_init(&cfg, &e);
}

int main(void) {
    bbf_error e;
    char base[700], custom[800], fake_home[800], wr[1200], want[1200], pk[1200], want_pk[1200], f[1300];
    const char *t = getenv("TEMP");
    bbf_app *a;
    bbf_prep *p;
    bbf_prep_config c;
    bbf_paths dp;
    int round;
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    if (!t || !*t) t = getenv("TMPDIR");
    if (!t || !*t) t = "/tmp";
    snprintf(base, sizeof base, "%s/bbprep-bind-%d", t, (int)(bbf_now() * 1000.0) % 100000);
    bbf_rmtree(base);
    bbf_mkdirs(base);
    snprintf(custom, sizeof custom, "%s/custom root", base);   /* a space in the path, as user folders have */
    snprintf(fake_home, sizeof fake_home, "%s/home", base);
    bbf_mkdirs(fake_home);
    /* the per-user default root is redirected into the temp tree: anything written there would be a redirect */
    put_env("LOCALAPPDATA", fake_home);
    put_env("XDG_DATA_HOME", fake_home);

    /* nothing composed: unbound, never a default */
    CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_E_UNAVAILABLE);

    for (round = 0; round < 2; round++) {   /* round 1 is the restart */
        a = compose(custom);
        CHECK(a != NULL);
        if (!a) break;
        CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_OK);
        CHECK_EQ_INT(bb_prep_bound_packages_root(pk, sizeof pk, &e), BBF_OK);
        bbf_path_join(want, sizeof want, custom, "cache");
        bbf_path_join(want, sizeof want, want, "prep");
        bbf_path_join(want_pk, sizeof want_pk, custom, "packages");
        printf("round %d bound work root %s\n         packages root %s\n", round, wr, pk);
        CHECK(!strcmp(wr, want));
        CHECK(!strcmp(pk, want_pk));
        CHECK(bbf_exists(want_pk));   /* the registry the composition opened lives beside the preparation area */
        {
            const bbf_ui_context *ctx = bbf_app__context(a);
            CHECK(ctx && ctx->pkgmgr);
            if (ctx && ctx->pkgmgr) {
                memset(&c, 0, sizeof c);
                c.abi = 1; c.size = (uint32_t)sizeof c; c.pm = ctx->pkgmgr; c.work_root = wr;
                p = bbf_prep_open(&c, &e);
                CHECK(p != NULL);
                if (p) {
                    char *l = bbf_prep_list_json(p, &e);
                    CHECK(l != NULL);
                    bbf_free(l);
                    bbf_mkdirs(wr);
                    bbf_path_join(f, sizeof f, wr, "j");
                    bbf_mkdirs(f);   /* a stale job folder: cleanup removes it, in the bound root */
                    CHECK_EQ_INT(bbf_prep_cleanup(p, NULL, NULL, BBF_PREP_CLEAN_PARTIAL | BBF_PREP_CLEAN_TOOLCHAIN, &e), BBF_OK);
                    printf("cleanup rc=%s j-left=%d\n", bbf_status_name(e.code), bbf_exists(f));
                    bbf_prep_close(p);
                }
            }
        }
        bbf_path_join(f, sizeof f, fake_home, "Blueberry");
        CHECK(!bbf_exists(f));        /* nothing under the default per-user root (Windows name) */
        bbf_path_join(f, sizeof f, fake_home, "blueberry");
        CHECK(!bbf_exists(f));        /* nor under the XDG one */
        bbf_app_shutdown(a);
        CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_E_UNAVAILABLE);   /* withdrawn at shutdown */
    }

    /* probe mode (headless, no data root): nothing bound, nothing created under the default root */
    a = compose(NULL);
    CHECK(a != NULL);
    CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_E_UNAVAILABLE);
    if (a) bbf_app_shutdown(a);
    bbf_path_join(f, sizeof f, fake_home, "Blueberry");
    CHECK(!bbf_exists(f));

    /* the default per-user root: the same publish of bbf_paths_init(NULL) roots (no portable flag beside this test) */
    if (bbf_paths_resolve(&dp, NULL, &e) == BBF_OK) {
        const char *roots[BBF_ROOT_COUNT];
        int i;
        for (i = 0; i < BBF_ROOT_COUNT; i++) roots[i] = dp.root[i];
        bb_prep_publish_roots(roots);
        CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_OK);
        printf("default root (redirected user folders) work root %s\n", wr);
        CHECK(strncmp(wr, fake_home, strlen(fake_home)) == 0);
        bb_prep_publish_roots(NULL);
        CHECK_EQ_INT(bb_prep_bound_work_root(wr, sizeof wr, &e), BBF_E_UNAVAILABLE);
    }
    bbf_rmtree(base);
    return CHECK_DONE("test_prep_binding");
}
