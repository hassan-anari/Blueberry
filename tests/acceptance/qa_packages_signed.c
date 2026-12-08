/* E-QA PKG-11: independent signed-fixture lifecycle for the package manager (TB-005, D1 acceptance).
 * Owner: E-QA. Not production code. Built only when D's TEST-ONLY library bb_packages_testtrust exists (real build with
 * cJSON/miniz/Monocypher); it is linked by this executable alone (never with bbf_app), exactly like tests/packages.
 * Everything here is authored by E: keys from fixed seeds generated at test time, manifests, signatures (Monocypher
 * crypto_ed25519_*, RFC 8032), ZIP archives (miniz). Offline import only: no network, no transport.
 * Production isolation (F-04) is checked in qa_packages (PKG-10) against the production library. */
#include "qa.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "qa_pkg_sign.h"

static bbf_pkgmgr *open_pm(const char *root) {
    bbf_pkg_config c;
    bbf_error e;
    char pk[1100], tmp[1100];
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root);
    qa_mkdir(pk); qa_mkdir(tmp);
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag();
    c.core_api = BBF_CORE_API_VERSION;
    return bbf_pkg_open(&c, &e);
}
static int active(bbf_pkgmgr *pm, const char *id, char *v) {
    char dir[1100];
    v[0] = 0;
    return bbf_pkg_active(pm, id, v, 64, dir, sizeof dir);
}
static void setenv_qa(const char *k, const char *v) {
#if defined(_WIN32)
    _putenv_s(k, v ? v : "");
#else
    if (v) setenv(k, v, 1); else unsetenv(k);
#endif
}

static const qfile F1[] = { { "fonts/readme.txt", "E-QA font package v1\n" }, { "fonts/a.txt", "glyphs" } };
static const qfile F2[] = { { "fonts/readme.txt", "E-QA font package v2\n" }, { "fonts/a.txt", "glyphs v2" } };

/* child for the crash case: open, trust, import -> exits 77 at BBF_CRASH_AT */
static int child_crash(void) {
    const char *root = getenv("QA_PKG_ROOT"), *dir = getenv("QA_PKG_DIR");
    bbf_error e;
    bbf_pkgmgr *pm;
    qk k;
    if (!root || !dir) return 2;
    key_make(&k, "test-e-qa-data", 0x51);
    pm = open_pm(root);
    if (!pm) return 3;
    if (bbf_pkg_trust_add(pm, k.id, k.pub, "data", &e) != BBF_OK) return 4;
    bbf_pkg_import(pm, dir, "qa.crash", "1.0.0", NULL, &e);
    bbf_pkg_close(pm);
    return 0;   /* reached only if the crash point did not fire */
}

int main(int argc, char **argv) {
    char root[512], d[1100], v[64], tmp[1100];
    bbf_error e;
    bbf_pkgmgr *pm;
    qk kd, kn, kx;
    int st;
    if (argc == 2 && !strcmp(argv[1], "crash-child")) { bbf_platform_init(&e); return child_crash(); }
    qa_begin("packages_signed");
    bbf_platform_init(&e);
    if (qa_tmpdir(root, sizeof root, "pkgsig") != 0) { qa_fail("PKS-00", "temp dir"); return qa_end(); }
    key_make(&kd, "test-e-qa-data", 0x51);      /* allowed: data */
    key_make(&kn, "test-e-qa-native", 0x52);    /* allowed: native */
    key_make(&kx, "test-e-qa-unknown", 0x53);   /* never added */
    pm = open_pm(root);
    if (!pm) { qa_gate("PKS-01", e.code ? e.code : BBF_E_INTERNAL, "bbf_pkg_open (test-trust library)", "PKS-02..PKS-16"); return qa_end(); }
    qa_expect("PKS-01", bbf_pkg_trust_count(pm) == 0, "test-trust manager starts with no keys (count %d)", bbf_pkg_trust_count(pm));
    st = bbf_pkg_trust_add(pm, "e-qa-not-test", kd.pub, "data", &e);
    qa_expect("PKS-02", st != BBF_OK, "even the test library refuses a key id without the test- prefix (%s)", bbf_status_name(st));
    {   /* evaluated in order before reporting: argument evaluation order is unspecified (Windows CI printed count 0) */
        int s_d = bbf_pkg_trust_add(pm, kd.id, kd.pub, "data", &e);
        int s_n = bbf_pkg_trust_add(pm, kn.id, kn.pub, "native", &e);
        int cnt = bbf_pkg_trust_count(pm);
        qa_expect("PKS-03", s_d == BBF_OK && s_n == BBF_OK && cnt == 2, "fixture keys added in the test library only (data %s, native %s, count %d)",
                  bbf_status_name(s_d), bbf_status_name(s_n), cnt);
    }

    /* signed install */
    snprintf(d, sizeof d, "%s/in-ok", root);
    build_pkg(d, &kd, "qa.font", "1.0.0", "font", F1, 2, 0);
    st = bbf_pkg_import(pm, d, "qa.font", "1.0.0", NULL, &e);
    qa_expect("PKS-04", st == BBF_OK && active(pm, "qa.font", v) == 1 && !strcmp(v, "1.0.0") && bbf_pkg_verify(pm, "qa.font", &e) == BBF_OK,
              "signed data package imports, becomes active and verifies (%s, active %s)", bbf_status_name(st), v);

    /* tampering */
    {
        static const struct { const char *id, *why; const char *pid; int mut; } tm[] = {
            { "PKS-05", "manifest altered after signing", "qa.tm1", 1 },
            { "PKS-06", "archive altered after hashing", "qa.tm2", 2 },
            { "PKS-07", "signature made for the catalogue domain (cross-document replay)", "qa.tm3", 3 },
            { "PKS-08", "no signature file", "qa.tm4", 4 },
        };
        size_t i;
        for (i = 0; i < sizeof tm / sizeof *tm; i++) {
            char sd[1100], sp[1300];
            snprintf(d, sizeof d, "%s/tm%u", root, (unsigned)i);
            build_pkg(d, &kd, tm[i].pid, "1.0.0", "font", F1, 2, tm[i].mut);
            st = bbf_pkg_import(pm, d, tm[i].pid, "1.0.0", NULL, &e);
            snprintf(sd, sizeof sd, "%s/packages/store/%s", root, tm[i].pid);
            snprintf(sp, sizeof sp, "%s/1.0.0", sd);
            qa_expect(tm[i].id, st != BBF_OK && active(pm, tm[i].pid, v) != 1 && !qa_file_exists(sp),
                      "%s -> refused, nothing installed (%s)", tm[i].why, bbf_status_name(st));
        }
    }
    snprintf(d, sizeof d, "%s/unk", root);
    build_pkg(d, &kx, "qa.unk", "1.0.0", "font", F1, 2, 0);
    st = bbf_pkg_import(pm, d, "qa.unk", "1.0.0", NULL, &e);
    qa_expect("PKS-09", st == BBF_E_UNTRUSTED && active(pm, "qa.unk", v) != 1, "signer not in the store -> UNTRUSTED (%s)", bbf_status_name(st));
    snprintf(d, sizeof d, "%s/cls", root);
    build_pkg(d, &kn, "qa.cls", "1.0.0", "font", F1, 2, 0);
    st = bbf_pkg_import(pm, d, "qa.cls", "1.0.0", NULL, &e);
    qa_expect("PKS-10", st == BBF_E_UNTRUSTED && active(pm, "qa.cls", v) != 1, "data package signed by a native-only key -> UNTRUSTED (separate classes) (%s)", bbf_status_name(st));
    {
        static const qfile FX[] = { { "fonts/readme.txt", "x" }, { "fonts/tool.exe", "MZ\x90\x00 not really" } };
        snprintf(d, sizeof d, "%s/exe", root);
        build_pkg(d, &kd, "qa.exe", "1.0.0", "font", FX, 2, 0);
        st = bbf_pkg_import(pm, d, "qa.exe", "1.0.0", NULL, &e);
        qa_expect("PKS-11", st != BBF_OK && active(pm, "qa.exe", v) != 1, "data-class package carrying an executable -> refused (%s)", bbf_status_name(st));
    }

    /* update, downgrade, replay, rollback */
    snprintf(d, sizeof d, "%s/in-v2", root);
    build_pkg(d, &kd, "qa.font", "1.1.0", "font", F2, 2, 0);
    st = bbf_pkg_import(pm, d, "qa.font", "1.1.0", NULL, &e);
    qa_expect("PKS-12", st == BBF_OK && active(pm, "qa.font", v) == 1 && !strcmp(v, "1.1.0"), "signed update 1.0.0 -> 1.1.0 (%s, active %s)", bbf_status_name(st), v);
    snprintf(d, sizeof d, "%s/in-old", root);
    build_pkg(d, &kd, "qa.font", "1.0.1", "font", F1, 2, 0);
    st = bbf_pkg_import(pm, d, "qa.font", "1.0.1", NULL, &e);
    qa_expect("PKS-13", st != BBF_OK && active(pm, "qa.font", v) == 1 && !strcmp(v, "1.1.0"), "validly signed lower version (downgrade below the floor) refused (%s, active %s)", bbf_status_name(st), v);
    snprintf(d, sizeof d, "%s/in-ok", root);
    st = bbf_pkg_import(pm, d, "qa.font", "1.0.0", NULL, &e);
    qa_expect("PKS-14", active(pm, "qa.font", v) == 1 && !strcmp(v, "1.1.0"), "replaying the old signed 1.0.0 does not change the active version (%s, active %s)", bbf_status_name(st), v);
    st = bbf_pkg_rollback(pm, "qa.font", &e);
    qa_expect("PKS-15", st == BBF_OK && active(pm, "qa.font", v) == 1 && !strcmp(v, "1.0.0") && bbf_pkg_verify(pm, "qa.font", &e) == BBF_OK,
              "explicit rollback to the retained, re-verified 1.0.0 (%s, active %s)", bbf_status_name(st), v);
    /* installed payload tampered on disk -> verify fails */
    {
        char f[1300];
        snprintf(f, sizeof f, "%s/packages/store/qa.font/1.0.0/payload/fonts/a.txt", root);
        if (qa_file_exists(f)) {
            wbytes(f, "tampered", 8);
            st = bbf_pkg_verify(pm, "qa.font", &e);
            qa_expect("PKS-16", st != BBF_OK, "installed payload altered on disk -> verify fails (%s)", bbf_status_name(st));
        } else qa_blocked("PKS-16", "installed payload layout not found at store/<id>/<ver>/payload (layout changed?)");
    }
    bbf_pkg_close(pm);

    /* transactional recovery: crash after the store move, before the registry commit */
    {
        static const char *pts[] = { "pkg.install.staged", "pkg.install.moved", "pkg.install.committed" };
        int i;
        for (i = 0; i < 3; i++) {
            char r2[700], pd[1100], self[1100];
            int code = -1, rr;
            snprintf(r2, sizeof r2, "%s/crash%d", root, i); qa_mkdir(r2);
            snprintf(pd, sizeof pd, "%s/pkg", r2);
            build_pkg(pd, &kd, "qa.crash", "1.0.0", "font", F1, 2, 0);
            setenv_qa("QA_PKG_ROOT", r2); setenv_qa("QA_PKG_DIR", pd); setenv_qa("BBF_CRASH_AT", pts[i]);
            snprintf(self, sizeof self, "%s", argv[0]);
            rr = qa_spawn_self(self, "crash-child", &code);
            setenv_qa("BBF_CRASH_AT", NULL);
            if (rr != 0 || code != 77) { qa_blocked(i == 0 ? "PKS-17" : i == 1 ? "PKS-18" : "PKS-19", "crash point %s did not fire (spawn %d, exit %d)", pts[i], rr, code); continue; }
            pm = open_pm(r2);
            if (!pm) { qa_fail(i == 0 ? "PKS-17" : i == 1 ? "PKS-18" : "PKS-19", "reopen after crash at %s failed", pts[i]); continue; }
            bbf_pkg_trust_add(pm, kd.id, kd.pub, "data", &e);
            {
                int a = active(pm, "qa.crash", v), vr = a == 1 ? bbf_pkg_verify(pm, "qa.crash", &e) : BBF_OK, again;
                snprintf(tmp, sizeof tmp, "%s/packages/.staging", r2);
                again = a == 1 ? BBF_OK : bbf_pkg_import(pm, pd, "qa.crash", "1.0.0", NULL, &e);
                qa_expect(i == 0 ? "PKS-17" : i == 1 ? "PKS-18" : "PKS-19",
                          (a == 1 ? vr == BBF_OK : again == BBF_OK && active(pm, "qa.crash", v) == 1),
                          "crash at %s: after recovery the package is either active and verifying, or absent and installable again "
                          "(active %d, verify %s, reinstall %s); report: %.120s", pts[i], a, bbf_status_name(vr), bbf_status_name(again),
                          bbf_pkg_recovery_report(pm) ? bbf_pkg_recovery_report(pm) : "");
            }
            bbf_pkg_close(pm);
        }
    }
    return qa_end();
}
