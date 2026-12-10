/* sem_pkg_probe — drives the REAL Blueberry package manager (src/packages, test-trust build bb_packages_testtrust) with
 * the J-SEMANTIC model data package produced by packaging/make_packages.py. Test/CI only; never shipped. Uses only the
 * public include/bbf/bbf_pkg.h contract. No production trust change: the test key is added to this probe's own
 * registry only, and production builds refuse "test-*" keys.
 *
 *   sem_pkg_probe install ROOT DIST ID VERSION     import + verify, negative checks; prints model_dir=<payload dir>
 *   sem_pkg_probe remove  ROOT ID                  remove through the package manager
 * Output: "PASS|FAIL Pxx title — details"; exit 1 on any FAIL. */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_pass;
static void rec(const char *id, const char *title, int ok, const char *fmt, ...) {
    char d[2048]; va_list ap;
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-4s %s — %s\n", ok ? "PASS" : "FAIL", id, title, d); fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}
static void copy(const char *src, const char *dst) { char *b; size_t n; if (bbf_read_file(src, &b, &n) == BBF_OK) { bbf_write_file_atomic(dst, b, n); bbf_free(b); } }
static bbf_pkgmgr *open_pm(const char *root, bbf_error *e) {
    char pk[800], tmp[800], u[800], b[800]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root);
    snprintf(u, sizeof u, "%s/user", root); snprintf(b, sizeof b, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&c, e);
    if (!pm) return NULL;
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int trust(bbf_pkgmgr *pm, const char *dist, bbf_error *e) {
    char p[1024], *s, *k; size_t n; int added = 0;
    snprintf(p, sizeof p, "%s/test-trust.json", dist);
    if (bbf_read_file(p, &s, &n) != BBF_OK) return -1;
    for (k = s; (k = strstr(k, "\"key_id\"")) != NULL;) {
        char id[128] = "", hex[129] = "", allow[32] = ""; char *q = strstr(k, "\"public_key_hex\""), *r = strstr(k, "\"allow\"");
        if (!q || !r) break;
        sscanf(strchr(k + 8, '"') + 1, "%127[^\"]", id); sscanf(strchr(q + 16, '"') + 1, "%128[^\"]", hex); sscanf(strchr(r + 7, '"') + 1, "%31[^\"]", allow);
        if (bbf_pkg_trust_add(pm, id, hex, allow, e) == BBF_OK) added++;
        k = r + 7;
    }
    bbf_free(s);
    return added;
}
static void stage(const char *dist, const char *id, const char *ver, const char *dst, int flip_zip, int flip_manifest) {
    char src[1024], d[1024], name[300], *z; size_t n; const char *ext[] = {".zip", ".manifest.json", ".manifest.json.sig"}; int i;
    bbf_mkdirs(dst); snprintf(name, sizeof name, "%s-%s", id, ver);
    for (i = 0; i < 3; i++) {
        snprintf(src, sizeof src, "%s/packages/%s/%s%s", dist, id, name, ext[i]); snprintf(d, sizeof d, "%s/%s%s", dst, name, ext[i]);
        if ((i == 0 && flip_zip) || (i == 1 && flip_manifest)) {
            if (bbf_read_file(src, &z, &n) == BBF_OK) { ((unsigned char *)z)[i == 0 ? n / 2 : n - 3] ^= 0x5a; bbf_write_file_atomic(d, z, n); bbf_free(z); }
        } else copy(src, d);
    }
}
static int install(const char *root, const char *dist, const char *id, const char *ver) {
    bbf_error e; bbf_pkgmgr *pm; char dir[1024], v[64], d[1024], r2[1024], imp[1024]; int rc, ok;
    memset(&e, 0, sizeof e);
    pm = open_pm(root, &e);
    rec("P01", "open the real package manager (test-trust build) + bind storage", pm != NULL, "%s", pm ? bbf_platform_tag() : e.message);
    if (!pm) return 1;
    snprintf(dir, sizeof dir, "%s/packages/%s", dist, id);
    rc = bbf_pkg_import(pm, dir, id, ver, NULL, &e);
    rec("P02", "semantic-model package refused before its signer is trusted", rc == BBF_E_UNTRUSTED, "rc=%d (%s) %s", rc, bbf_status_name(rc), e.message);
    rc = trust(pm, dist, &e);
    rec("P03", "test signing key (class model) accepted by the test-trust build", rc == 1, "keys added=%d", rc);
    rc = bbf_pkg_import(pm, dir, id, ver, NULL, &e);
    ok = rc == BBF_OK && bbf_pkg_active(pm, id, v, sizeof v, d, sizeof d) == 1 && !strcmp(v, ver);
    rec("P04", "offline import of the semantic-model data package (class model) -> active", ok, "%s@%s rc=%d %s", id, ver, rc, rc ? e.message : d);
    rc = bbf_pkg_verify(pm, id, &e);
    rec("P05", "bbf_pkg_verify (manifest signature + every file hash)", rc == BBF_OK, "rc=%d %s", rc, rc ? e.message : "verified");
    rc = bbf_pkg_import(pm, dir, id, ver, NULL, &e);
    rec("P06", "re-import of the same version idempotent or refused, never a second copy", rc == BBF_OK || rc == BBF_E_CONFLICT, "rc=%d (%s)", rc, bbf_status_name(rc));
    if (ok) printf("model_dir=%s\n", d);
    bbf_pkg_close(pm);
    /* tampered archive and tampered manifest, fresh registries */
    snprintf(r2, sizeof r2, "%s-tamper-zip", root); snprintf(imp, sizeof imp, "%s/import", r2); stage(dist, id, ver, imp, 1, 0);
    pm = open_pm(r2, &e); if (pm) trust(pm, dist, &e);
    rc = pm ? bbf_pkg_import(pm, imp, id, ver, NULL, &e) : -999;
    rec("P07", "tampered archive refused, nothing activated", rc == BBF_E_VERIFY && pm && bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) != 1, "rc=%d (%s) %s", rc, bbf_status_name(rc), e.message);
    if (pm) bbf_pkg_close(pm);
    snprintf(r2, sizeof r2, "%s-tamper-manifest", root); snprintf(imp, sizeof imp, "%s/import", r2); stage(dist, id, ver, imp, 0, 1);
    pm = open_pm(r2, &e); if (pm) trust(pm, dist, &e);
    rc = pm ? bbf_pkg_import(pm, imp, id, ver, NULL, &e) : -999;
    rec("P08", "manifest altered after signing refused, nothing activated", rc != BBF_OK && pm && bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) != 1, "rc=%d (%s) %s", rc, bbf_status_name(rc), e.message);
    if (pm) bbf_pkg_close(pm);
    printf("sem_pkg_probe install: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
static int remove_pack(const char *root, const char *id) {
    bbf_error e; char impact[2048] = "", v[64]; int rc; bbf_pkgmgr *pm;
    memset(&e, 0, sizeof e);
    pm = open_pm(root, &e);
    if (!pm) { rec("P09", "reopen registry", 0, "%s", e.message); return 1; }
    rc = bbf_pkg_remove(pm, id, NULL, 0, impact, sizeof impact, &e);
    rec("P09", "remove the semantic-model package through the package manager", rc == BBF_OK && bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) != 1,
        "%s rc=%d (%s) %s impact=%s", id, rc, bbf_status_name(rc), rc ? e.message : "", impact);
    bbf_pkg_close(pm);
    printf("sem_pkg_probe remove: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
int main(int argc, char **argv) {
    if (argc == 6 && !strcmp(argv[1], "install")) return install(argv[2], argv[3], argv[4], argv[5]);
    if (argc == 4 && !strcmp(argv[1], "remove")) return remove_pack(argv[2], argv[3]);
    fprintf(stderr, "usage: sem_pkg_probe install ROOT DIST ID VERSION | remove ROOT ID\n");
    return 2;
}
