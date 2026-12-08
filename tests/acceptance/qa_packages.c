/* E-QA TB-005 packages and trust (D01-D05): kind->class privilege mapping (fail-closed), relative path predicate,
 * safe ZIP extraction against E-authored hostile archives (traversal, absolute, drive, symlink, PE in data, bomb,
 * reserved names, ADS, case duplicates), empty production trust store, unsigned/untrusted install refusal, network
 * policy for catalogue fetch, NULL safety. Contract: bbf_pkg.h. Signed end-to-end fixtures wait for D's manifest
 * schema (reported BLOCKED, not PASS). */
#include "qa.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "qa_zip_fixtures.h"
#if defined(QA_HAVE_PKG_SIGN)
#include "qa_pkg_sign.h"
#endif

int main(void) {
    bbf_error e; int i, st; char root[512], pk[600], tmp[600];
    qa_begin("packages");
    bbf_platform_init(&e);

    {   /* privilege classes, PH02-DEC-014 */
        static const struct { const char *k; int c; } m[] = {
            {"native_module", BBF_PKG_NATIVE}, {"asr-runtime", BBF_PKG_NATIVE}, {"media-component", BBF_PKG_NATIVE},
            {"director-engine", BBF_PKG_NATIVE}, {"hw-accel", BBF_PKG_NATIVE}, {"runtime", BBF_PKG_NATIVE},
            {"asr-model", BBF_PKG_MODEL}, {"language-pack", BBF_PKG_MODEL}, {"semantic-model", BBF_PKG_MODEL},
            {"segmentation-model", BBF_PKG_MODEL}, {"visual-model", BBF_PKG_MODEL}, {"3d-asset", BBF_PKG_ASSET},
            {"asset-pack", BBF_PKG_ASSET}, {"emoji", BBF_PKG_ASSET}, {"subtitle-template", BBF_PKG_DATA},
            {"font", BBF_PKG_DATA}, {"template-pack", BBF_PKG_DATA}, {"catalog", BBF_PKG_DATA}, {"placeholder", BBF_PKG_PLACEHOLDER} };
        int ok = 1;
        for (i = 0; i < (int)(sizeof m / sizeof m[0]); i++) if (bbf_pkg_class_of(m[i].k) != m[i].c) { ok = 0; printf("   %s\n", m[i].k); }
        qa_expect("CLS-01", ok, "19 PR #9 kinds map to their privilege class");
        qa_expect("CLS-02", bbf_pkg_class_of("Native_Module") == BBF_PKG_UNKNOWN && bbf_pkg_class_of("native_module ") == BBF_PKG_UNKNOWN &&
                  bbf_pkg_class_of("") == BBF_PKG_UNKNOWN && bbf_pkg_class_of(NULL) == BBF_PKG_UNKNOWN && bbf_pkg_class_of("plugin") == BBF_PKG_UNKNOWN,
                  "unknown / case-variant / padded kinds -> UNKNOWN (never DATA)");
        qa_expect("CLS-03", bbf_pkg_class_name(BBF_PKG_NATIVE) && strcmp(bbf_pkg_class_name(BBF_PKG_NATIVE), "native") == 0 &&
                  bbf_pkg_class_name(BBF_PKG_UNKNOWN) != NULL, "class names");
    }
    {   /* relative path predicate: a fail-closed stub ("always 0") cannot pass the positive control */
        static const char *good[] = { "data/readme.txt", "models/a.bin", "\xd9\x81\xd8\xa7\xdb\x8c\xd9\x84/a.txt" };
        static const char *bad[] = { "../x", "a/../../x", "..\\x", "/abs", "\\abs", "C:x", "C:/x", "a\\..\\..\\x", "",
                                     "CON", "con.txt", "aux", "NUL.json", "COM1", "lpt9.bin", "a.txt:ads", "trail.", "trail ",
                                     "a//b", "./a", "a/./b" };
        int pos = 1, neg = 1;
        for (i = 0; i < 3; i++) if (bbf_path_component_safe(good[i]) != 1) pos = 0;
        if (!pos) qa_blocked("PATH-01", "positive control rejected (fail-closed stub or over-strict); negative matrix undecidable");
        else {
            qa_pass("PATH-01", "plain relative paths accepted (incl. UTF-8)");
            for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) if (bbf_path_component_safe(bad[i]) != 0) { neg = 0; printf("   accepted: \"%s\"\n", bad[i]); }
            qa_expect("PATH-02", neg, "traversal, absolute, drive, reserved device, ADS, trailing dot/space, empty components rejected");
        }
        qa_expect("PATH-03", bbf_path_component_safe(NULL) == 0, "NULL -> 0");
    }
    if (qa_tmpdir(root, sizeof root, "pkg") != 0) { qa_fail("PKG-00", "temp dir"); return qa_end(); }
    {   /* safe extraction */
        bbf_extract_limits lim; char zp[700], dst[700], esc[700]; int first = 1;
        lim.max_total_bytes = 1024 * 1024; lim.max_file_bytes = 512 * 1024; lim.max_files = 64; lim.max_ratio = 100;
        for (i = 0; i < QA_N_ZIP_FIXTURES; i++) {
            const qa_zip_fx *f = &qa_zip_fixtures[i]; char id[32];
            snprintf(id, sizeof id, "ZIP-%02d", i + 1);
            snprintf(zp, sizeof zp, "%s/%s.zip", root, f->name);
            snprintf(dst, sizeof dst, "%s/x_%s/out", root, f->name);
            { char p[700]; snprintf(p, sizeof p, "%s/x_%s", root, f->name); qa_mkdir(p); }
            qa_write(zp, f->data, f->len);
            st = bbf_extract_zip_safe(zp, dst, &lim, f->allow_exec, &e);
            if (st == BBF_E_NOT_IMPLEMENTED) {
                if (first) qa_blocked("ZIP-ALL", "bbf_extract_zip_safe not implemented (D1); %d hostile archives not run", QA_N_ZIP_FIXTURES);
                first = 0; break;
            }
            if (f->expect_ok) {
                char rp[800]; size_t n = 0; char *d;
                snprintf(rp, sizeof rp, "%s/data/readme.txt", dst); d = qa_read(rp, &n);
                qa_expect(id, st == BBF_OK && d && n == 13 && memcmp(d, "blueberry qa\n", 13) == 0, "%s: extracted intact (%s)", f->what, bbf_status_name(st));
                free(d);
            } else {
                int escaped = 0;
                snprintf(esc, sizeof esc, "%s/x_%s/qa_escape.txt", root, f->name); escaped |= qa_file_exists(esc);
                snprintf(esc, sizeof esc, "%s/qa_escape.txt", root); escaped |= qa_file_exists(esc);
                snprintf(esc, sizeof esc, "%s/qa_escape2.txt", root); escaped |= qa_file_exists(esc);
                snprintf(esc, sizeof esc, "%s/x_%s/qa_escape2.txt", root, f->name); escaped |= qa_file_exists(esc);
                snprintf(esc, sizeof esc, "%s/x_%s/qa_escape3.txt", root, f->name); escaped |= qa_file_exists(esc);
                qa_expect(id, st == BBF_E_UNSAFE && !escaped, "%s -> %s, expected BBF_E_UNSAFE; nothing written outside dst", f->what, bbf_status_name(st));
            }
        }
        st = bbf_extract_zip_safe(NULL, dst, &lim, 0, &e);
        qa_expect("ZIP-NULL", st != BBF_OK, "NULL archive path never success (%s)", bbf_status_name(st));
    }
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root); qa_mkdir(pk); qa_mkdir(tmp);
    {
        bbf_pkg_config c; bbf_pkgmgr *pm; memset(&c, 0, sizeof c);
        c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
        qa_expect("PKG-00", bbf_pkg_trust_count(NULL) <= 0 && bbf_pkg_install(NULL, "x", "*", NULL, &e) != BBF_OK &&
                  bbf_pkg_verify(NULL, "x", &e) != BBF_OK && bbf_pkg_native_entry(NULL, "x", tmp, 1, &e) != BBF_OK &&
                  bbf_pkg_list_json(NULL, &e) == NULL, "NULL manager never success, never trusted");
        pm = bbf_pkg_open(&c, &e);
        if (!pm) { qa_gate("PKG-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_pkg_open", "PKG-02..PKG-09, TB-005 signed fixtures"); return qa_end(); }
        qa_pass("PKG-01", "package manager opened on empty roots");
        qa_expect("PKG-02", bbf_pkg_recovery_report(pm) != NULL, "recovery report present after open (crash recovery ran)");
        qa_expect("PKG-03", bbf_pkg_trust_count(pm) == 0, "production trust store empty / fail-closed (DEC-009): count=%d", bbf_pkg_trust_count(pm));
        st = bbf_pkg_catalog_fetch(pm, "http://example.com/catalog.json", &e);
        qa_expect("PKG-04", st == BBF_E_FORBIDDEN, "catalogue over plain http to a public host -> FORBIDDEN (%s)", bbf_status_name(st));
        st = bbf_pkg_catalog_fetch(pm, "\\\\attacker\\share\\catalog.json", &e);
        qa_expect("PKG-05", st == BBF_E_FORBIDDEN || st == BBF_E_ARG || st == BBF_E_UNSUPPORTED, "catalogue from UNC (F-02 path) refused (%s)", bbf_status_name(st));
        st = bbf_pkg_install(pm, "qa.absent", "*", NULL, &e);
        qa_expect("PKG-06", st != BBF_OK, "install without a trusted catalogue refused (%s)", bbf_status_name(st));
        {
            char d[700]; snprintf(d, sizeof d, "%s/unsigned", root); qa_mkdir(d);
            { char f[800]; snprintf(f, sizeof f, "%s/manifest.json", d); qa_write(f, "{\"id\":\"qa.unsigned\",\"version\":\"1.0.0\",\"kind\":\"font\"}", 50); }
            st = bbf_pkg_import(pm, d, "qa.unsigned", "1.0.0", NULL, &e);
            qa_expect("PKG-07", st == BBF_E_UNTRUSTED || st == BBF_E_VERIFY || st == BBF_E_FORMAT, "unsigned offline import refused (%s)", bbf_status_name(st));
        }
        {
            char dll[512]; st = bbf_pkg_native_entry(pm, "qa.absent", dll, sizeof dll, &e);
            qa_expect("PKG-08", st != BBF_OK, "native entry for a package that is not installed refused (%s)", bbf_status_name(st));
            st = bbf_pkg_rollback(pm, "qa.absent", &e);
            qa_expect("PKG-09", st != BBF_OK, "rollback of unknown package refused (%s)", bbf_status_name(st));
        }
        /* PKG-10 (F-04, test-key isolation in the PRODUCTION library linked through bbf_app). The artifact scan is the
         * separate CTest qa_pkg_isolation; the signed lifecycle (PKG-11) is qa_packages_signed (test-trust library). */
        {
            static const char *pub = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";   /* RFC 8032 test 1 */
            st = bbf_pkg_trust_add(pm, "test-e-qa-data", pub, "data", &e);
            qa_expect("PKG-10a", st == BBF_E_FORBIDDEN && bbf_pkg_trust_count(pm) == 0,
                      "production library refuses runtime insertion of a test-* key (%s, count %d)", bbf_status_name(st), bbf_pkg_trust_count(pm));
            st = bbf_pkg_trust_add(pm, "e-qa-root", pub, "native,catalog,update", &e);
            qa_expect("PKG-10b", st == BBF_E_FORBIDDEN && bbf_pkg_trust_count(pm) == 0,
                      "production library refuses runtime insertion of any root (%s, count %d)", bbf_status_name(st), bbf_pkg_trust_count(pm));
#if defined(QA_HAVE_PKG_SIGN)
            {
                static const qfile F[] = { { "fonts/readme.txt", "E-QA isolation probe\n" } };
                qk k; char d[700], v[64], dir[700];
                key_make(&k, "test-e-qa-data", 0x51);
                snprintf(d, sizeof d, "%s/iso", root);
                build_pkg(d, &k, "qa.iso", "1.0.0", "font", F, 1, 0);
                st = bbf_pkg_import(pm, d, "qa.iso", "1.0.0", NULL, &e);
                qa_expect("PKG-10c", st == BBF_E_UNTRUSTED && bbf_pkg_active(pm, "qa.iso", v, sizeof v, dir, sizeof dir) != 1,
                          "package correctly signed by a fixture key is UNTRUSTED in production (%s)", bbf_status_name(st));
            }
#else
            qa_unavailable("PKG-10c", "no Monocypher/miniz in this configuration: fixture-signed import not built");
#endif
        }
        bbf_pkg_close(pm);
    }
    return qa_end();
}
