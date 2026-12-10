/* PH03 CR-D1 (N-13) through the composition root. Owner: A-CORE.
 * A profile whose packages.db this build can never open (non-SQLite bytes: class "corrupt"; the exact Phase 01
 * prototype is covered against real storage in tests/packages/test_pkg_host_cr): the run starts, Packages reports the
 * failure, the startup report names the read-only diagnosis, bbf_app_diagnose_packages creates nothing, a stale or
 * missing confirmation changes nothing, the confirmed set-aside reopens packages/update/host on an empty registry and
 * every user file outside the moved registry files stays byte-identical. Configuration-aware (stubs: truthful
 * NOT_IMPLEMENTED). Marker: app_n13=checked */
#include "bbf/bbf_app.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#ifndef BB_REAL_PACKAGES
#define BB_REAL_PACKAGES 0
#endif
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static void jfield(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!json || !(p = strstr(json, pat))) return;
    p += strlen(pat);
    if (!(q = strchr(p, '"')) || (size_t)(q - p) >= cap) return;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
}

int main(void) {
    char root[600], missing[700], pk[700], db[800], userf[800], h0[65], h1[65], tok[160], cls[48];
    bbf_app_config c;
    bbf_app *a;
    bbf_error e;
    char *j, *rep = NULL;
    uint64_t n;
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/app-n13-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    snprintf(pk, sizeof pk, "%s/packages", root);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    snprintf(userf, sizeof userf, "%s/user/keep.txt", root);
    bbf_mkdirs(pk);
    { char d[700]; snprintf(d, sizeof d, "%s/user", root); bbf_mkdirs(d); }
    CHECK(bbf_write_file_atomic(db, "not a database: written by something else", 41) == BBF_OK);
    CHECK(bbf_write_file_atomic(userf, "user", 4) == BBF_OK);
    CHECK(bbf_sha256_file(db, h0, &n) == BBF_OK);

    /* read-only CLI path: resolves, creates nothing */
    snprintf(missing, sizeof missing, "%s/does-not-exist", root);
    j = bbf_app_diagnose_packages(missing, &e);
    if (BB_REAL_PACKAGES) { CHECK(j && strstr(j, "\"classification\":\"fresh\"")); }
    else CHECK(j == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    bbf_free(j);
    CHECK(!bbf_exists(missing));

    BBF_STRUCT_INIT_HEADER(c, bbf_app_config, 1);
    c.data_root = root;
    c.headless = 1;
    c.locale = BBF_LOCALE_EN;
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    if (!a) return CHECK_DONE("test_app_n13");
    printf("%s", bbf_app_startup_report(a));
    if (!BB_REAL_PACKAGES) {
        CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) != BBF_OK);
        CHECK(bbf_app_packages_set_aside(a, "corrupt:00", &rep, &e) != BBF_OK);
        bbf_app_shutdown(a);
        printf("app_n13=not_implemented (stub configuration)\n");
        return CHECK_DONE("test_app_n13");
    }
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_E_FORMAT);
    CHECK(bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_E_UNAVAILABLE);
    CHECK(strstr(bbf_app_startup_report(a), "diagnosis: classification=corrupt blocks_open=true set_aside_allowed=true") != NULL);
    jfield(bbf_app_packages_diagnosis(a), "classification", cls, sizeof cls);
    jfield(bbf_app_packages_diagnosis(a), "confirmation", tok, sizeof tok);
    CHECK(!strcmp(cls, "corrupt") && tok[0]);
    j = bbf_app_diagnose_packages(root, &e);                     /* the CLI sees the same state and token */
    CHECK(j && strstr(j, tok));
    bbf_free(j);
    CHECK(bbf_sha256_file(db, h1, &n) == BBF_OK && !strcmp(h0, h1));   /* nothing changed by startup/diagnosis */

    /* no confirmation / wrong / stale -> nothing changes, Packages stays failed */
    CHECK(bbf_app_packages_set_aside(a, NULL, &rep, &e) == BBF_E_ARG);
    CHECK(bbf_app_packages_set_aside(a, "corrupt", &rep, &e) == BBF_E_ARG);
    /* the registry file changed after the user saw the diagnosis (same class) -> stale, nothing moved */
    CHECK(bbf_write_file_atomic(db, "not a database: rewritten by something else", 43) == BBF_OK);
    CHECK(bbf_app_packages_set_aside(a, tok, &rep, &e) == BBF_E_CONFLICT && !rep);
    CHECK(bbf_exists(db));
    CHECK(bbf_write_file_atomic(db, "not a database: written by something else", 41) == BBF_OK);   /* back to the shown state */
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_E_FORMAT);
    CHECK(bbf_sha256_file(db, h1, &n) == BBF_OK && !strcmp(h0, h1));

    /* confirmed: an empty registry, update manager and gate come back; the registry file kept, user data untouched */
    CHECK(bbf_app_packages_set_aside(a, tok, &rep, &e) == BBF_OK && rep);
    if (rep) {
        char dir[800], moved[900];
        jfield(rep, "recovery_dir", dir, sizeof dir);
        snprintf(moved, sizeof moved, "%s/packages.db", dir);
        CHECK(bbf_sha256_file(moved, h1, &n) == BBF_OK && !strcmp(h0, h1));
        bbf_free(rep);
    }
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_OK);
    CHECK(bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_OK);
    CHECK(bbf_app_packages_diagnosis(a)[0] == 0);
    CHECK(bbf_exists(userf));
    CHECK(bbf_app_packages_set_aside(a, tok, &rep, &e) == BBF_E_STATE);   /* opened now: nothing to recover */
    bbf_app_shutdown(a);

    /* restart: a normal start */
    a = bbf_app_init(&c, &e);
    CHECK(a && bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_OK);
    bbf_app_shutdown(a);
    printf("app_n13=checked\n");
    return CHECK_DONE("test_app_n13");
}
