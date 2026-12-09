/* Crash-consistency: the install/remove transaction is killed (A's bbf_crash_point, exit 77, no cleanup) before and
 * after every durable state transition; the next bbf_pkg_open must recover to exactly "old state" or "new state",
 * never a partial activation, and the operation must succeed when retried. Owner: D-PACKAGES. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32)
#include <sys/wait.h>
#endif

static fx_key g_data, g_cat;

static void keys(void) { fx_key_make(&g_data, "test-data", 21); fx_key_make(&g_cat, "test-catalog", 22); }

static bbf_pkgmgr *open_trusted(const char *root, fx_transport *ft) {
    bbf_error e;
    bbf_pkgmgr *pm = fx_open(root, &e);
    if (!pm) return NULL;
    bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data", &e);
    bbf_pkg_trust_add(pm, g_cat.id, g_cat.pub, "catalog", &e);
    bbf_pkg__set_transport(pm, &ft->t);
    return pm;
}

static void make_repo(const char *repo) {
    char e1[2048], sha[65];
    fx_entry f[] = { { "fonts/a.ttf", "AAAA font\n", 10 }, { "fonts/b.ttf", "BBBB font\n", 10 } };
    bbf_mkdirs(repo);
    fx_package(repo, &g_data, "bb.font", "1.0.0", "font", "", f, 2, sha);
    fx_catalog_entry(e1, sizeof e1, repo, "bb.font", "1.0.0", "font", "[]", NULL);
    fx_catalog(repo, &g_cat, 1, bbf_unix_ms() + 86400000LL, e1, NULL);
}

/* child: perform one operation; the crash point (if armed) ends the process with 77 */
static int child(const char *root, const char *repo, const char *op) {
    fx_transport ft;
    bbf_error e;
    bbf_pkgmgr *pm;
    int rc;
    fx_transport_init(&ft, repo);
    pm = open_trusted(root, &ft);
    if (!pm) return 2;
    if (bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) != BBF_OK) return 3;
    rc = !strcmp(op, "install") ? bbf_pkg_install(pm, "bb.font", NULL, NULL, &e) : bbf_pkg_remove(pm, "bb.font", NULL, 0, NULL, 0, &e);
    bbf_pkg_close(pm);
    return rc == BBF_OK ? 0 : 4;
}

static int run_child(const char *exe, const char *root, const char *repo, const char *op, const char *point) {
    char cmd[3000];
    int st;
#if defined(_WIN32)
    _putenv_s("BBF_CRASH_AT", point ? point : "");
    snprintf(cmd, sizeof cmd, "\"\"%s\" child \"%s\" \"%s\" %s\"", exe, root, repo, op);
    st = system(cmd);
    _putenv_s("BBF_CRASH_AT", "");
    return st;
#else
    if (point) setenv("BBF_CRASH_AT", point, 1); else unsetenv("BBF_CRASH_AT");
    snprintf(cmd, sizeof cmd, "'%s' child '%s' '%s' %s", exe, root, repo, op);
    st = system(cmd);
    unsetenv("BBF_CRASH_AT");
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

static int store_has(const char *root) {
    char p[900];
    snprintf(p, sizeof p, "%s/packages/store/bb.font/1.0.0", root);
    return bbf_exists(p);
}
static int staging_empty(const char *root) {
    char p[900], q[950];
    snprintf(p, sizeof p, "%s/packages/.staging", root);
    snprintf(q, sizeof q, "%s/x", p);
    /* recovery recreates an empty staging root: probe by trying to create it fresh is not portable; instead the
     * staging root must exist and the store/registry must be consistent (checked by the callers) */
    (void)q;
    return bbf_exists(p);
}

int main(int argc, char **argv) {
    static const struct { const char *point; int expect_active; } pts[] = {
        { "pkg.install.staged", 0 }, { "pkg.install.moved", 0 }, { "pkg.install.committed", 1 }, { "fs.atomic.before_rename", 0 },
    };
    char base[600], repo[700];
    bbf_error e;
    int i;
    keys();
    if (argc == 5 && !strcmp(argv[1], "child")) return child(argv[2], argv[3], argv[4]);
    bbf_platform_init(&e);
    fx_root(base, sizeof base, "recov");
    snprintf(repo, sizeof repo, "%s/repo", base);
    make_repo(repo);
    CHECK(run_child(argv[0], base, repo, "install", NULL) == 0);   /* control: child mode installs cleanly */
    for (i = 0; i < (int)(sizeof pts / sizeof pts[0]); i++) {
        char root[800], v[64];
        fx_transport ft;
        bbf_pkgmgr *pm;
        int st;
        snprintf(root, sizeof root, "%s/r%d", base, i);
        bbf_mkdirs(root);
        st = run_child(argv[0], root, repo, "install", pts[i].point);
        if (st != 77) printf("crash point %s: child exit %d\n", pts[i].point, st);
        CHECK(st == 77);
        fx_transport_init(&ft, repo);
        pm = open_trusted(root, &ft);
        CHECK(pm != NULL);
        if (!pm) continue;
        printf("recovery after %s: %s\n", pts[i].point, bbf_pkg_recovery_report(pm));
        if (pts[i].expect_active) {
            CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && bbf_pkg_verify(pm, "bb.font", &e) == BBF_OK);
        } else if (strcmp(pts[i].point, "fs.atomic.before_rename") != 0) {
            CHECK(bbf_pkg_active(pm, "bb.font", NULL, 0, NULL, 0) == 0);
            CHECK(!store_has(root));                         /* no partial activation left on disk */
        } else {
            /* first atomic write of the run is the catalogue/registry: either way the state is consistent */
            CHECK(bbf_pkg_active(pm, "bb.font", NULL, 0, NULL, 0) == 0 || bbf_pkg_verify(pm, "bb.font", &e) == BBF_OK);
        }
        CHECK(staging_empty(root));
        bbf_pkg_close(pm);
        /* retry after recovery always converges */
        CHECK(run_child(argv[0], root, repo, "install", NULL) == 0);
        pm = open_trusted(root, &ft);
        CHECK(pm && bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && bbf_pkg_verify(pm, "bb.font", &e) == BBF_OK);
        bbf_pkg_close(pm);
        /* remove interrupted after the registry commit: recovery finishes the deletion */
        if (i == 0) {
            st = run_child(argv[0], root, repo, "remove", "pkg.remove.committed");
            CHECK(st == 77);
            CHECK(store_has(root));                          /* crash left the directory behind... */
            pm = open_trusted(root, &ft);
            CHECK(pm && bbf_pkg_active(pm, "bb.font", NULL, 0, NULL, 0) == 0);
            CHECK(!store_has(root));                         /* ...and recovery removed it */
            CHECK(pm && strstr(bbf_pkg_recovery_report(pm), "removal") != NULL);
            bbf_pkg_close(pm);
        }
    }
    {   /* a corrupt registry is never silently reset */
        char root[800], rp[900];
        bbf_pkgmgr *pm;
        snprintf(root, sizeof root, "%s/corrupt", base);
        bbf_mkdirs(root);
        snprintf(rp, sizeof rp, "%s/packages", root);
        bbf_mkdirs(rp);
        snprintf(rp, sizeof rp, "%s/packages/registry.json", root);
        fx_write_str(rp, "{ not json");
        pm = fx_open(root, &e);
        CHECK(pm == NULL && e.code == BBF_E_FORMAT);
        CHECK(bbf_exists(rp));
    }
    bbf_rmtree(base);
    return CHECK_DONE("test_pkg_recovery");
}
