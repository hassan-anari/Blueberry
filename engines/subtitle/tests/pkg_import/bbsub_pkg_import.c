/* Real package-manager import of the subtitle@1 engineering packages (I-SUBTITLE, PH06-I01).
 *
 *   bbsub_pkg_import <import-dir> <work-root> <test_key.json> <report.txt> [remove|reinstall]
 *
 * Links the TEST-TRUST build of D-PACKAGES' real package manager (bb_packages_testtrust, BBF_PKG_TEST_TRUST): the only
 * difference from production is that a "test-*" fixture key may be added at run time (trust-policy.md F-04). Proves:
 *   I01  bbf_pkg_open + bbf_pkg_bind_storage on a clean root
 *   I02  unsigned / tampered imports are refused before anything is installed (fail closed)
 *   I03  a data-only key cannot authorise the native module (class separation)
 *   I04  bb.subtitle, font.base, bb.tpl.core import with the fixture key (signature, archive hash, inventory)
 *   I05  bbf_pkg_verify re-verifies every installed file
 *   I06  bbf_pkg_active/bbf_pkg_native_entry resolve the installed store paths; the entry DLL is inside the store
 * Prints the packages root and entry DLL ("PKGROOT=", "ENTRY=") for the harness run on the installed layout.
 * PH06-I02 (F3) phases on the same clean root, run after the import (the session trust is re-added per process):
 *   remove     R01 bbf_pkg_remove bb.tpl.core@1.0.0 (real removal protocol); R02 no active version afterwards
 *   reinstall  R03 bbf_pkg_import bb.tpl.core@1.0.0 again; R04 bbf_pkg_verify; R05 active again at 1.0.0
 * Around each phase CI runs "bbsub_harness pinprobe" against the module loaded from the store: a template pinned to
 * bb.karaoke@1.0.0 must give BBF_E_NOT_FOUND while bb.tpl.core is removed and the identical frame after re-import.
 * Package versions: the engine package bb.subtitle is 1.0.2 (changed executable bytes, PH06-I02 F1-F8 = 1.0.1, F2-R1 = 1.0.2); font.base and
 * bb.tpl.core keep 1.0.0 (contents unchanged).
 * Uses only public headers (bbf_pkg.h); the build-time configuration (BB_PKG_TEST_DEFS) is applied by pkg_import.cmake. */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENGINE_PKG_VERSION "1.1.0"

static int g_pass, g_fail;
static FILE *g_rep;
static void rec(const char *id, int ok, const char *what, const bbf_error *e) {
    char line[900];
    snprintf(line, sizeof line, "%s %-4s %s%s%s\n", ok ? "PASS" : "FAIL", id, what, e && e->message[0] ? " :: " : "", e && e->message[0] ? e->message : "");
    fputs(line, stdout); if (g_rep) fputs(line, g_rep);
    if (ok) g_pass++; else g_fail++;
}

static char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = (char *)malloc((size_t)l + 1); if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)l, f); fclose(f); b[r] = 0; if (n) *n = r; return b;
}
static int spit(const char *p, const void *d, size_t n) { FILE *f = fopen(p, "wb"); if (!f) return -1; size_t w = fwrite(d, 1, n, f); fclose(f); return w == n ? 0 : -1; }

/* tiny extractor for "key":"value" in test_key.json (flat object written by make_packages.py) */
static int jstr(const char *js, const char *key, char *out, size_t cap) {
    char pat[64]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(js, pat); if (!p) return -1;
    p = strchr(p + strlen(pat), '"'); if (!p) return -1; p++;
    const char *q = strchr(p, '"'); if (!q || (size_t)(q - p) >= cap) return -1;
    memcpy(out, p, (size_t)(q - p)); out[q - p] = 0; return 0;
}

static void copy_file(const char *src_dir, const char *dst_dir, const char *name) {
    char a[1200], b[1200]; size_t n = 0;
    snprintf(a, sizeof a, "%s/%s", src_dir, name); snprintf(b, sizeof b, "%s/%s", dst_dir, name);
    char *d = slurp(a, &n); if (d) { spit(b, d, n); free(d); }
}

static bbf_pkgmgr *open_root(const char *root, bbf_error *e) {
    char pk[1100], tmp[1100], u[1100], bk[1100];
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

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: bbsub_pkg_import <import-dir> <work-root> <test_key.json> <report.txt>\n"); return 2; }
    const char *imp = argv[1], *root = argv[2];
    g_rep = fopen(argv[4], "w");
    char *kj = slurp(argv[3], NULL), kid[64], pub[80];
    if (!kj || jstr(kj, "key_id", kid, sizeof kid) || jstr(kj, "public_key", pub, sizeof pub)) { fprintf(stderr, "bad test_key.json\n"); return 2; }
    free(kj);
    printf("platform=%s core_api=%d trust=test-fixture key=%s\n", bbf_platform_tag(), BBF_CORE_API_VERSION, kid);
    bbf_error e; memset(&e, 0, sizeof e);
    bbf_mkdirs(root);
    if (argc >= 6 && (!strcmp(argv[5], "remove") || !strcmp(argv[5], "reinstall"))) {
        char root2[1100]; snprintf(root2, sizeof root2, "%s/clean", root);
        bbf_pkgmgr *pm2 = open_root(root2, &e);
        if (!pm2) { rec("R00", 0, "reopen the installed root", &e); goto phase_end; }
        memset(&e, 0, sizeof e);
        rec("R00", bbf_pkg_trust_add(pm2, kid, pub, "native,data", &e) == BBF_OK, "session trust re-added (not persisted by the manager)", &e);
        char v[64] = "", d[1100] = "";
        if (!strcmp(argv[5], "remove")) {
            char impact[512] = ""; memset(&e, 0, sizeof e);
            int rr = bbf_pkg_remove(pm2, "bb.tpl.core", "1.0.0", 0, impact, sizeof impact, &e);
            rec("R01", rr == BBF_OK, "bbf_pkg_remove bb.tpl.core@1.0.0", &e);
            int act = bbf_pkg_active(pm2, "bb.tpl.core", v, sizeof v, d, sizeof d);
            rec("R02", act == 0, "bb.tpl.core has no active version after removal", NULL);
        } else {
            memset(&e, 0, sizeof e);
            rec("R03", bbf_pkg_import(pm2, imp, "bb.tpl.core", "1.0.0", NULL, &e) == BBF_OK, "re-import bb.tpl.core@1.0.0 (signature, archive, inventory)", &e);
            memset(&e, 0, sizeof e);
            rec("R04", bbf_pkg_verify(pm2, "bb.tpl.core", &e) == BBF_OK, "bbf_pkg_verify bb.tpl.core after re-import", &e);
            int act = bbf_pkg_active(pm2, "bb.tpl.core", v, sizeof v, d, sizeof d);
            rec("R05", act > 0 && !strcmp(v, "1.0.0"), "bb.tpl.core@1.0.0 active again", NULL);
        }
        bbf_pkg_close(pm2);
    phase_end:
        printf("RESULT pass=%d fail=%d\n", g_pass, g_fail);
        if (g_rep) { fprintf(g_rep, "RESULT pass=%d fail=%d\n", g_pass, g_fail); fclose(g_rep); }
        return g_fail || !g_pass ? 1 : 0;
    }
    bbf_pkgmgr *pm = open_root(root, &e);
    rec("I01", pm != NULL, "bbf_pkg_open + bbf_pkg_bind_storage on a clean root", &e);
    if (!pm) goto end;

    /* I02: no key trusted yet -> import refused (untrusted signature); tampered manifest copy refused even with the key */
    memset(&e, 0, sizeof e);
    int rc = bbf_pkg_import(pm, imp, "font.base", "1.0.0", NULL, &e);
    rec("I02a", rc != BBF_OK, "import before any key is trusted is refused", &e);
    char bad[1100]; snprintf(bad, sizeof bad, "%s/tampered", root); bbf_mkdirs(bad);
    copy_file(imp, bad, "bb.tpl.core-1.0.0.zip"); copy_file(imp, bad, "bb.tpl.core-1.0.0.manifest.json.sig");
    {   char a[1200]; size_t n = 0; snprintf(a, sizeof a, "%s/bb.tpl.core-1.0.0.manifest.json", imp);
        char *m = slurp(a, &n); char *t = m ? strstr(m, "\"title\": \"") : NULL; if (t) t[10] ^= 0x20;   /* flip case of one title byte */
        char b[1200]; snprintf(b, sizeof b, "%s/bb.tpl.core-1.0.0.manifest.json", bad); if (m) spit(b, m, n); free(m); }
    {   char a[1200]; snprintf(a, sizeof a, "%s/nosig", root); bbf_mkdirs(a);
        copy_file(imp, a, "bb.tpl.core-1.0.0.zip"); copy_file(imp, a, "bb.tpl.core-1.0.0.manifest.json");
        memset(&e, 0, sizeof e);
        /* I03: a key allowed only for data cannot authorise the native module */
        rc = bbf_pkg_trust_add(pm, kid, pub, "data", &e);
        rec("I03a", rc == BBF_OK, "fixture key added with allow=data only", &e);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, imp, "bb.subtitle", ENGINE_PKG_VERSION, NULL, &e);
        rec("I03b", rc != BBF_OK, "native module signed by a data-only key is refused", &e);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, a, "bb.tpl.core", "1.0.0", NULL, &e);
        rec("I02b", rc == BBF_E_UNTRUSTED, "unsigned offline import refused (BBF_E_UNTRUSTED)", &e);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, bad, "bb.tpl.core", "1.0.0", NULL, &e);
        rec("I02c", rc != BBF_OK, "manifest altered after signing is refused", &e);
        char v[64], d[1100];
        rec("I02d", bbf_pkg_active(pm, "bb.tpl.core", v, sizeof v, d, sizeof d) == 0, "nothing installed by the refused imports", NULL);
    }
    bbf_pkg_close(pm);

    /* I04: fresh manager, key allowed for native + data */
    memset(&e, 0, sizeof e);
    char root2[1100]; snprintf(root2, sizeof root2, "%s/clean", root);
    pm = open_root(root2, &e);
    if (!pm) { rec("I04", 0, "reopen clean root", &e); goto end; }
    memset(&e, 0, sizeof e);
    rc = bbf_pkg_trust_add(pm, kid, pub, "native,data", &e);
    rec("I04a", rc == BBF_OK && bbf_pkg_trust_count(pm) >= 1, "fixture key added with allow=native,data", &e);
    static const char *const ids[] = {"font.base", "bb.tpl.core", "bb.subtitle"};
    static const char *const vers[] = {"1.0.0", "1.0.0", ENGINE_PKG_VERSION};
    for (int i = 0; i < 3; i++) {
        char what[200]; memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, imp, ids[i], vers[i], NULL, &e);
        snprintf(what, sizeof what, "import %s@%s (signature, archive SHA-256/size, inventory, file hashes)", ids[i], vers[i]);
        rec(i == 0 ? "I04b" : i == 1 ? "I04c" : "I04d", rc == BBF_OK, what, &e);
    }
    for (int i = 0; i < 3; i++) {
        char what[200]; memset(&e, 0, sizeof e);
        rc = bbf_pkg_verify(pm, ids[i], &e);
        snprintf(what, sizeof what, "bbf_pkg_verify %s", ids[i]);
        rec(i == 0 ? "I05a" : i == 1 ? "I05b" : "I05c", rc == BBF_OK, what, &e);
    }
    char v[64], dir[1100], dll[1100];
    int act = bbf_pkg_active(pm, "font.base", v, sizeof v, dir, sizeof dir);
    printf("font.base active=%d version=%s dir=%s\n", act, v, dir);
    rec("I06a", act > 0 && !strcmp(v, "1.0.0"), "font.base@1.0.0 active", NULL);
    memset(&e, 0, sizeof e);
    /* PH06-IJ-ADOPT01: on the 1.5.0 foundation a signed ENGINE package is handed out only through
     * bbf_pkg_native_entry_ex (flag BBF_PKG_ENTRY_ENGINE), to a host that verifies its descriptor and tables
     * (bbf_pkg_trust_gate wires all three); bbf_pkg_native_entry refuses it (I06c). The product host path itself is
     * exercised by bbsub_product_host (real host + trust gate + asset services). */
    uint32_t eflags = 0;
    rc = bbf_pkg_native_entry_ex(pm, "bb.subtitle", dll, sizeof dll, &eflags, &e);
    printf("ENTRY=%s\n", rc == BBF_OK ? dll : "");
    rec("I06b", rc == BBF_OK && strstr(dll, "bb_subtitle.dll") != NULL && (eflags & BBF_PKG_ENTRY_ENGINE),
        "bbf_pkg_native_entry_ex resolves the installed bb_subtitle.dll as a signed ENGINE package (engine.manifest.json)", &e);
    {   char dll2[1100]; bbf_error e2; memset(&e2, 0, sizeof e2);
        int r2 = bbf_pkg_native_entry(pm, "bb.subtitle", dll2, sizeof dll2, &e2);
        rec("I06c", r2 != BBF_OK, "plain bbf_pkg_native_entry refuses the signed engine package (descriptor/table checks required)", &e2); }
    printf("PKGROOT=%s/packages\n", root2);
    char *lj = bbf_pkg_list_json(pm, &e);
    if (lj) { char p[1200]; snprintf(p, sizeof p, "%s/list.json", root); spit(p, lj, strlen(lj)); printf("list=%s\n", lj); bbf_free(lj); }
    bbf_pkg_close(pm);
end:
    printf("RESULT pass=%d fail=%d\n", g_pass, g_fail);
    if (g_rep) { fprintf(g_rep, "RESULT pass=%d fail=%d\n", g_pass, g_fail); fclose(g_rep); }
    return g_fail || !g_pass ? 1 : 0;
}
