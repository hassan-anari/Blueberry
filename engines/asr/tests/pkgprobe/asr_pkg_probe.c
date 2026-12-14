/* asr_pkg_probe — drives the REAL Blueberry package manager (src/packages, test-trust build bb_packages_testtrust,
 * storage-bound registry) with the H-ASR engine and model packages produced by packaging/make_packages.py.
 * Test/CI only; never shipped. Uses only the public contract include/bbf/bbf_pkg.h.
 *
 *   asr_pkg_probe install ROOT DIST     import + verify module.asr and every model pack under DIST/packages,
 *                                       negative checks (untrusted, tampered archive, re-import conflict),
 *                                       prints the installed packages root for the engine harness
 *   asr_pkg_probe remove  ROOT ID       remove an installed model pack (engine must then report it missing)
 *
 * Output: one "PASS|FAIL Kxx title — details" line per check; exit 1 on any FAIL. */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* engine package version under test (PH06-H02: the executable changed, so the package is module.asr 1.0.1; the
 * accepted 1.0.0 identity is never reused for different content) */
#define BBA_MODULE_VERSION "1.1.0"

static int g_fail, g_pass;
static void rec(const char *id, const char *title, int ok, const char *fmt, ...) {
    char d[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d, sizeof d, fmt, ap);
    va_end(ap);
    printf("%s %-4s %s — %s\n", ok ? "PASS" : "FAIL", id, title, d);
    fflush(stdout);
    ok ? g_pass++ : g_fail++;
}

static void copy(const char *src, const char *dst) {
    char *b;
    size_t n;
    if (bbf_read_file(src, &b, &n) == BBF_OK) { bbf_write_file_atomic(dst, b, n); bbf_free(b); }
}

static const char *MODELS[] = { "bb.asr.fa.shenava-rizeh-v1.5", "bb.asr.fa.tinyasr-en-fa", "bb.asr.fa.shenava-rizeh-v1.6" };
static const char *MVERS[] = { "1.5.0", "2026.12.5", "1.6.0" };

static bbf_pkgmgr *open_pm(const char *root, bbf_error *e) {
    char pk[800], tmp[800], u[800], b[800];
    bbf_pkg_config c;
    bbf_store_config sc;
    bbf_pkgmgr *pm;
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(tmp, sizeof tmp, "%s/temp", root);
    snprintf(u, sizeof u, "%s/user", root);
    snprintf(b, sizeof b, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag();
    c.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&c, e);
    if (!pm) return NULL;
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}

/* test-trust.json written by make_packages.py: {"keys":[{"key_id","public_key_hex","allow"}...]} — tiny scanner */
static int trust(bbf_pkgmgr *pm, const char *dist, bbf_error *e) {
    char p[1024], *s, *k;
    size_t n;
    int added = 0;
    snprintf(p, sizeof p, "%s/test-trust.json", dist);
    if (bbf_read_file(p, &s, &n) != BBF_OK) return -1;
    for (k = s; (k = strstr(k, "\"key_id\"")) != NULL;) {
        char id[128] = "", hex[129] = "", allow[32] = "";
        char *q = strstr(k, "\"public_key_hex\""), *r = strstr(k, "\"allow\"");
        if (!q || !r) break;
        sscanf(strchr(k + 8, '"') + 1, "%127[^\"]", id);
        sscanf(strchr(q + 16, '"') + 1, "%128[^\"]", hex);
        sscanf(strchr(r + 7, '"') + 1, "%31[^\"]", allow);
        if (bbf_pkg_trust_add(pm, id, hex, allow, e) == BBF_OK) added++;
        k = r + 7;
    }
    bbf_free(s);
    return added;
}

static int install(const char *root, const char *dist) {
    bbf_error e;
    bbf_pkgmgr *pm;
    char dir[1024], v[64], d[1024], dll[1024];
    int rc, i, ok;
    memset(&e, 0, sizeof e);
    pm = open_pm(root, &e);
    rec("K01", "open the real package manager (test-trust build) + bind storage registry", pm != NULL, "%s",
        pm ? bbf_platform_tag() : e.message);
    if (!pm) return 1;
    snprintf(dir, sizeof dir, "%s/packages/module.asr", dist);
    rc = bbf_pkg_import(pm, dir, "module.asr", BBA_MODULE_VERSION, NULL, &e);
    rec("K02", "engine package refused before its signer is trusted", rc == BBF_E_UNTRUSTED, "rc=%d (%s) %s", rc, bbf_status_name(rc), e.message);
    i = trust(pm, dist, &e);
    rec("K03", "test signing keys accepted only by the test-trust build", i == 2, "keys added=%d", i);

    rc = bbf_pkg_import(pm, dir, "module.asr", BBA_MODULE_VERSION, NULL, &e);
    ok = rc == BBF_OK && bbf_pkg_active(pm, "module.asr", v, sizeof v, d, sizeof d) == 1 && !strcmp(v, BBA_MODULE_VERSION);
    rec("K04", "offline import of the engine package (class native) -> active " BBA_MODULE_VERSION, ok, "rc=%d %s dir=%s", rc, rc ? e.message : "", ok ? d : "");
    rc = bbf_pkg_native_entry(pm, "module.asr", dll, sizeof dll, &e);
    rec("K05", "native entry of the installed engine package resolves to the verified DLL", rc == BBF_OK && bbf_exists(dll), "rc=%d %s", rc, rc ? e.message : dll);

    for (i = 0; i < 3; i++) {
        char t[64];
        snprintf(dir, sizeof dir, "%s/packages/%s", dist, MODELS[i]);
        rc = bbf_pkg_import(pm, dir, MODELS[i], MVERS[i], NULL, &e);
        ok = rc == BBF_OK && bbf_pkg_active(pm, MODELS[i], v, sizeof v, NULL, 0) == 1 && !strcmp(v, MVERS[i]);
        snprintf(t, sizeof t, "K%02d", 6 + i);
        rec(t, "offline import of a model package (class model, data only) -> active", ok, "%s@%s rc=%d %s", MODELS[i], MVERS[i], rc, rc ? e.message : "");
    }
    for (i = 0, ok = 1; i < 4; i++) {
        const char *id = i == 0 ? "module.asr" : MODELS[i - 1];
        rc = bbf_pkg_verify(pm, id, &e);
        if (rc != BBF_OK) { ok = 0; printf("  verify %s: %d %s\n", id, rc, e.message); }
    }
    rec("K09", "bbf_pkg_verify of all four installed packages (manifest signature + file hashes)", ok, "%s", ok ? "all verified" : "see above");
    snprintf(dir, sizeof dir, "%s/packages/%s", dist, MODELS[0]);
    rc = bbf_pkg_import(pm, dir, MODELS[0], MVERS[0], NULL, &e);
    rec("K10", "re-import of the same version is idempotent or refused, never a second copy", rc == BBF_OK || rc == BBF_E_CONFLICT,
        "rc=%d (%s)", rc, bbf_status_name(rc));
    {
        char *l = bbf_pkg_list_json(pm, &e);
        ok = l && strstr(l, "\"module.asr\"") && strstr(l, MODELS[0]) && strstr(l, MODELS[1]) && strstr(l, MODELS[2]);
        rec("K11", "registry lists the engine and the three model packages", ok != 0, "%zu bytes", l ? strlen(l) : 0);
        if (l) { FILE *f; char p[1024]; snprintf(p, sizeof p, "%s/list.json", root); f = fopen(p, "wb"); if (f) { fputs(l, f); fclose(f); } bbf_free(l); }
    }
    bbf_pkg_close(pm);

    {   /* tampered model archive, fresh registry: refused with BBF_E_VERIFY before anything is installed */
        char r2[1024], imp[1024], zp[1024], src[1024], name[300];
        char *z;
        size_t n;
        bbf_pkgmgr *p2;
        snprintf(r2, sizeof r2, "%s-tamper", root);
        snprintf(imp, sizeof imp, "%s/import", r2);
        bbf_mkdirs(imp);
        snprintf(name, sizeof name, "%s-%s", MODELS[1], MVERS[1]);
        snprintf(src, sizeof src, "%s/packages/%s/%s.manifest.json", dist, MODELS[1], name);
        snprintf(zp, sizeof zp, "%s/%s.manifest.json", imp, name); copy(src, zp);
        snprintf(src, sizeof src, "%s/packages/%s/%s.manifest.json.sig", dist, MODELS[1], name);
        snprintf(zp, sizeof zp, "%s/%s.manifest.json.sig", imp, name); copy(src, zp);
        snprintf(src, sizeof src, "%s/packages/%s/%s.zip", dist, MODELS[1], name);
        snprintf(zp, sizeof zp, "%s/%s.zip", imp, name);
        if (bbf_read_file(src, &z, &n) == BBF_OK) { ((unsigned char *)z)[n / 2] ^= 0x5a; bbf_write_file_atomic(zp, z, n); bbf_free(z); }
        p2 = open_pm(r2, &e);
        if (p2) {   /* the model package depends on module.asr >= 1.0.0: install the engine first so only integrity decides */
            char md[1024];
            trust(p2, dist, &e);
            snprintf(md, sizeof md, "%s/packages/module.asr", dist);
            if (bbf_pkg_import(p2, md, "module.asr", BBA_MODULE_VERSION, NULL, &e) != BBF_OK) printf("  tamper setup: module import %s\n", e.message);
        }
        rc = p2 ? bbf_pkg_import(p2, imp, MODELS[1], MVERS[1], NULL, &e) : -999;
        ok = rc == BBF_E_VERIFY && p2 && bbf_pkg_active(p2, MODELS[1], v, sizeof v, NULL, 0) != 1;
        rec("K12", "tampered model archive refused (BBF_E_VERIFY), nothing activated", ok, "rc=%d (%s) %s", rc, bbf_status_name(rc), e.message);
        if (p2) bbf_pkg_close(p2);
    }
    printf("packages_root=%s/packages\n", root);
    printf("pkg_probe install: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

static int remove_pack(const char *root, const char *id) {
    bbf_error e;
    char impact[2048] = "", v[64];
    int rc;
    bbf_pkgmgr *pm;
    memset(&e, 0, sizeof e);
    pm = open_pm(root, &e);
    if (!pm) { rec("K13", "reopen registry", 0, "%s", e.message); return 1; }
    rc = bbf_pkg_remove(pm, id, NULL, 0, impact, sizeof impact, &e);
    rec("K13", "remove a model package through the package manager", rc == BBF_OK && bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) != 1,
        "%s rc=%d (%s) %s impact=%s", id, rc, bbf_status_name(rc), rc ? e.message : "", impact);
    bbf_pkg_close(pm);
    printf("pkg_probe remove: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "install")) return install(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "remove")) return remove_pack(argv[2], argv[3]);
    fprintf(stderr, "usage: asr_pkg_probe install ROOT DIST | remove ROOT ID\n");
    return 2;
}
