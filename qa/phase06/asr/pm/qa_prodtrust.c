/* PH06-H-QA01: production-trust negative control (QA-owned). Links the PRODUCTION package manager library
 * `bb_packages` (no BBF_PKG_TEST_TRUST) and offers it the reviewed test-signed module.asr package and the H-ASR test keys.
 * Expected: runtime trust insertion refused (BBF_E_FORBIDDEN, F-04) and import refused (BBF_E_UNTRUSTED); nothing active.
 *   qa_prodtrust ROOT PKGDIR TEST_TRUST_JSON   (PKGDIR = directory holding module.asr-1.0.0.{zip,manifest.json,manifest.json.sig}) */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    bbf_error e;
    bbf_pkg_config c;
    bbf_store_config sc;
    bbf_pkgmgr *pm;
    char pk[800], tmp[800], u[800], b[800], v[64];
    char *s = NULL;
    size_t n;
    int rc, rc_add = 0, fails = 0, nkeys = 0;
    if (argc != 4) { fprintf(stderr, "usage: qa_prodtrust ROOT PKGDIR TEST_TRUST_JSON\n"); return 2; }
    memset(&e, 0, sizeof e);
    snprintf(pk, sizeof pk, "%s/packages", argv[1]); snprintf(tmp, sizeof tmp, "%s/temp", argv[1]);
    snprintf(u, sizeof u, "%s/user", argv[1]); snprintf(b, sizeof b, "%s/backups", argv[1]);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&c, &e);
    printf("%s PT01 open production package manager (%s) — %s\n", pm ? "PASS" : "FAIL", bbf_platform_tag(), pm ? "" : e.message);
    if (!pm) return 1;
    memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    rc = bbf_pkg_bind_storage(pm, &sc, &e);
    printf("%s PT02 bind storage — rc=%d %s\n", rc == BBF_OK ? "PASS" : "FAIL", rc, rc ? e.message : ""); fails += rc != BBF_OK;
    printf("%s PT03 production trust store empty — count=%d\n", bbf_pkg_trust_count(pm) == 0 ? "PASS" : "FAIL", bbf_pkg_trust_count(pm));
    fails += bbf_pkg_trust_count(pm) != 0;
    if (bbf_read_file(argv[3], &s, &n) == BBF_OK) {
        char *k;
        for (k = s; (k = strstr(k, "\"key_id\"")) != NULL;) {
            char id[128] = "", hex[129] = "", allow[32] = "";
            char *q = strstr(k, "\"public_key_hex\""), *r = strstr(k, "\"allow\"");
            if (!q || !r) break;
            sscanf(strchr(k + 8, '"') + 1, "%127[^\"]", id);
            sscanf(strchr(q + 16, '"') + 1, "%128[^\"]", hex);
            sscanf(strchr(r + 7, '"') + 1, "%31[^\"]", allow);
            rc = bbf_pkg_trust_add(pm, id, hex, allow, &e);
            nkeys++;
            if (rc != BBF_E_FORBIDDEN) rc_add = rc ? rc : 1;
            printf("     trust_add(%s, allow %s) -> %d %s\n", id, allow, rc, e.message);
            k = r + 7;
        }
        bbf_free(s);
    }
    printf("%s PT04 runtime insertion of the H-ASR test keys refused (BBF_E_FORBIDDEN) — %d keys offered, count after=%d\n",
           nkeys == 2 && rc_add == 0 && bbf_pkg_trust_count(pm) == 0 ? "PASS" : "FAIL", nkeys, bbf_pkg_trust_count(pm));
    fails += !(nkeys == 2 && rc_add == 0 && bbf_pkg_trust_count(pm) == 0);
    rc = bbf_pkg_import(pm, argv[2], "module.asr", "1.0.0", NULL, &e);
    printf("%s PT05 import of the reviewed test-signed module.asr 1.0.0 refused — rc=%d (%s) %s\n",
           rc == BBF_E_UNTRUSTED ? "PASS" : "FAIL", rc, bbf_status_name(rc), e.message);
    fails += rc != BBF_E_UNTRUSTED;
    rc = bbf_pkg_active(pm, "module.asr", v, sizeof v, NULL, 0);
    printf("%s PT06 nothing active after the refusal — active=%d\n", rc != 1 ? "PASS" : "FAIL", rc);
    fails += rc == 1;
    bbf_pkg_close(pm);
    printf("qa_prodtrust: %d FAIL\n", fails);
    return fails ? 1 : 0;
}
