/* PH06-I-QA01 (QA-owned): package-manager probe for the reviewed subtitle@1 packages.
 *
 * Links the REAL D-PACKAGES manager in its test-trust build (bb_packages_testtrust, BBF_PKG_TEST_TRUST=1: a "test-*"
 * fixture key may be trusted at run time; everything else is the production code path). Public header bbf_pkg.h only.
 * Written by QA; shares no code with engines/subtitle/tests/pkg_import. One operation per process so that every step
 * re-opens the persisted registry (what the application does across sessions):
 *
 *   qa_pm_probe open    ROOT                          fresh manager on ROOT (packages/, temp/, user/, backups/)
 *   qa_pm_probe trust   ROOT KEY_JSON ALLOW           bbf_pkg_trust_add(test key, ALLOW)
 *   qa_pm_probe import  ROOT DIR ID VERSION           bbf_pkg_import (offline import folder)
 *   qa_pm_probe verify  ROOT ID                       bbf_pkg_verify
 *   qa_pm_probe active  ROOT ID                       bbf_pkg_active -> version + dir
 *   qa_pm_probe entry   ROOT ID                       bbf_pkg_native_entry -> DLL path
 *   qa_pm_probe remove  ROOT ID VERSION               bbf_pkg_remove (force=0)
 *   qa_pm_probe list    ROOT                          bbf_pkg_list_json
 * Trust is runtime state of a manager instance (not persisted): when QA_PM_TRUST_KEY (test_key.json) and QA_PM_TRUST_ALLOW are
 * set, the key is added right after bbf_pkg_open, exactly like an application session re-establishing its trust store.
 * Output: "PM rc=<int> status=<name> <key>=<value> ... msg=<error message>" on stdout; exit 0 when rc == BBF_OK.
 * Trust note: the test key persists in the registry of ROOT only (QA work directory, discarded with the runner). */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *slurp(const char *p) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = (char *)malloc((size_t)l + 1); if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)l, f); fclose(f); b[r] = 0; return b;
}
static int jstr(const char *js, const char *key, char *out, size_t cap) {
    char pat[64]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(js, pat); if (!p) return -1;
    p = strchr(p + strlen(pat), ':'); if (!p) return -1;
    p = strchr(p, '"'); if (!p) return -1; p++;
    const char *q = strchr(p, '"'); if (!q || (size_t)(q - p) >= cap) return -1;
    memcpy(out, p, (size_t)(q - p)); out[q - p] = 0; return 0;
}
static bbf_pkgmgr *open_root(const char *root, bbf_error *e) {
    static char pk[1100], tmp[1100], u[1100], bk[1100];
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root);
    snprintf(u, sizeof u, "%s/user", root); snprintf(bk, sizeof bk, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(bk);
    bbf_pkg_config c; memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    bbf_pkgmgr *pm = bbf_pkg_open(&c, e);
    if (!pm) return NULL;
    bbf_store_config sc; memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = bk; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int done(int rc, const bbf_error *e, const char *extra) {
    printf("PM rc=%d status=%s %s msg=%s\n", rc, bbf_status_name(rc), extra ? extra : "", e && e->message[0] ? e->message : "-");
    fflush(stdout);
    return rc == BBF_OK ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: see header\n"); return 2; }
    const char *cmd = argv[1], *root = argv[2];
    bbf_error e; memset(&e, 0, sizeof e);
    bbf_mkdirs(root);
    bbf_pkgmgr *pm = open_root(root, &e);
    if (!pm) return done(e.code ? e.code : BBF_E_INTERNAL, &e, "phase=open");
    char extra[2400] = ""; int rc = BBF_OK;
    const char *rep = bbf_pkg_recovery_report(pm);
    const char *tk = getenv("QA_PM_TRUST_KEY"), *ta = getenv("QA_PM_TRUST_ALLOW");
    if (tk && *tk && ta && *ta) {
        char *kj = slurp(tk); char kid[64] = "", pub[80] = "";
        if (!kj || jstr(kj, "key_id", kid, sizeof kid) || jstr(kj, "public_key", pub, sizeof pub)) { free(kj); bbf_pkg_close(pm); return done(BBF_E_ARG, NULL, "phase=session_key_json"); }
        free(kj);
        int trc = bbf_pkg_trust_add(pm, kid, pub, ta, &e);
        if (trc != BBF_OK) { bbf_pkg_close(pm); return done(trc, &e, "phase=session_trust"); }
        printf("SESSION_TRUST key=%s allow=%s\n", kid, ta);
    }
    if (!strcmp(cmd, "open")) {
        snprintf(extra, sizeof extra, "platform=%s core_api=%d trust_count=%d recovery=%s", bbf_platform_tag(), BBF_CORE_API_VERSION, bbf_pkg_trust_count(pm), rep && *rep ? "yes" : "none");
    } else if (!strcmp(cmd, "trust") && argc >= 5) {
        char *kj = slurp(argv[3]); char kid[64] = "", pub[80] = "";
        if (!kj || jstr(kj, "key_id", kid, sizeof kid) || jstr(kj, "public_key", pub, sizeof pub)) { free(kj); bbf_pkg_close(pm); return done(BBF_E_ARG, NULL, "phase=key_json"); }
        free(kj);
        rc = bbf_pkg_trust_add(pm, kid, pub, argv[4], &e);
        snprintf(extra, sizeof extra, "key=%s allow=%s trust_count=%d", kid, argv[4], bbf_pkg_trust_count(pm));
    } else if (!strcmp(cmd, "import") && argc >= 6) {
        rc = bbf_pkg_import(pm, argv[3], argv[4], argv[5], NULL, &e);
        snprintf(extra, sizeof extra, "id=%s version=%s", argv[4], argv[5]);
    } else if (!strcmp(cmd, "verify") && argc >= 4) {
        rc = bbf_pkg_verify(pm, argv[3], &e);
        snprintf(extra, sizeof extra, "id=%s", argv[3]);
    } else if (!strcmp(cmd, "active") && argc >= 4) {
        char v[64] = "", d[1100] = "";
        int a = bbf_pkg_active(pm, argv[3], v, sizeof v, d, sizeof d);
        rc = a > 0 ? BBF_OK : BBF_E_NOT_FOUND;
        snprintf(extra, sizeof extra, "id=%s active=%d version=%s dir=%s", argv[3], a, v, d);
    } else if (!strcmp(cmd, "entry") && argc >= 4) {
        char dll[1100] = "";
        /* AUTHOR-VALIDATION ADAPTATION V9 (PH06-IJ-ADOPT01): native contract 1.5.0 hands a signed ENGINE package out only
         * through bbf_pkg_native_entry_ex (bbf_pkg_native_entry refuses it); same DLL path, flags recorded */
        { uint32_t ef = 0; rc = bbf_pkg_native_entry_ex(pm, argv[3], dll, sizeof dll, &ef, &e); }
        snprintf(extra, sizeof extra, "id=%s entry=%s", argv[3], dll);
    } else if (!strcmp(cmd, "remove") && argc >= 5) {
        char impact[1024] = "";
        rc = bbf_pkg_remove(pm, argv[3], argv[4], 0, impact, sizeof impact, &e);
        snprintf(extra, sizeof extra, "id=%s version=%s impact=%s", argv[3], argv[4], impact[0] ? impact : "-");
    } else if (!strcmp(cmd, "list")) {
        char *lj = bbf_pkg_list_json(pm, &e);
        rc = lj ? BBF_OK : (e.code ? e.code : BBF_E_INTERNAL);
        if (lj) { printf("LIST %s\n", lj); bbf_free(lj); }
    } else { bbf_pkg_close(pm); fprintf(stderr, "bad command\n"); return 2; }
    bbf_pkg_close(pm);
    return done(rc, &e, extra);
}
