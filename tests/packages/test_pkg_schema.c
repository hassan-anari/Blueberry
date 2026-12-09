/* Strict SemVer gate (F-08), manifest schema v1 validation and compatibility. Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf_check.h"
#include <string.h>

static const char *GOOD_FILES =
    "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":10,\"unpacked_bytes\":3},"
    "\"files\":[{\"path\":\"data/a.txt\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],";

static int parse(const char *kind_cls, const char *body, int *code) {
    char m[8192];
    pkg_manifest pm;
    bbf_error e;
    int rc;
    snprintf(m, sizeof m, "{\"schema\":1,\"id\":\"bb.t\",\"version\":\"1.0.0\",%s\"license\":\"MIT\",\"platforms\":[\"any\"],"
             "\"core_api\":{\"min\":1,\"max\":1},%s\"source\":\"x\",\"provenance\":{}}", kind_cls, body);
    rc = pkg_manifest_parse(m, strlen(m), &pm, &e);
    if (code) *code = rc;
    if (rc == BBF_OK) pkg_manifest_free(&pm);
    return rc;
}

int main(void) {
    int i, rc;
    bbf_error e;
    bbf_platform_init(&e);
    {   /* contract v1.1.0 version API as D uses it: package identity + ranges (F-08/F-13/F-15/F-17) */
        static const char *ok[] = { "0.0.0", "1.2.3", "10.20.30", "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-0.3.7", "1.0.0-x.7.z.92",
                                    "1.0.0-rc.1", "999999999.0.0" };
        static const char *no[] = { "", "1", "1.2", "v1.2.3", "01.2.3", "1.02.3", "1.2.03", "1.2.3-", "1.2.3+", "1.2.3-01",
                                    "1.2.3-a..b", "1.2.3.4", " 1.2.3", "1.2.3 ", "1.2.-3", "-1.2.3", "1.2.3-a_b",
                                    "1.0.0+20130313144700", "1.0.0-beta+exp.sha.5114f85" /* build metadata: not a package version */ };
        for (i = 0; i < (int)(sizeof ok / sizeof ok[0]); i++) { if (!bbf_version_package_valid(ok[i])) printf("rejected %s\n", ok[i]); CHECK(bbf_version_package_valid(ok[i])); }
        for (i = 0; i < (int)(sizeof no / sizeof no[0]); i++) { if (bbf_version_package_valid(no[i])) printf("accepted %s\n", no[i]); CHECK(!bbf_version_package_valid(no[i])); }
        CHECK(!bbf_version_package_valid(NULL));
        CHECK(bbf_version_identical("1.2.3", "1.2.3") && !bbf_version_identical("1.2.3", "1.2.3-rc.1") && !bbf_version_identical("1.2.3", "v1.2.3"));
        CHECK(bbf_version_valid("1.2.3+b") && bbf_version_cmp("1.2.3+b", "1.2.3") == 0 && !bbf_version_package_valid("1.2.3+b"));
        CHECK(bbf_version_range_valid("^1.0.0") && bbf_version_range_valid(">=1.0.0 <2.0.0") && bbf_version_range_valid("*") &&
              bbf_version_range_valid("1.2.3") && bbf_version_range_valid("~1.2.0 || ^2.0.0") && bbf_version_range_valid("==1.0.0") &&
              bbf_version_range_valid("^1"));
        CHECK(!bbf_version_range_valid(">=v1.0.0") && !bbf_version_range_valid("") && !bbf_version_range_valid("1.0.0 ||") &&
              !bbf_version_range_valid("|| 1.0.0") && !bbf_version_range_valid("=>1.0.0") && !bbf_version_range_valid(NULL) &&
              !bbf_version_range_valid("=1.2") && !bbf_version_range_valid("a || || b"));
        /* pre-release admission rule (one rule for every operator) */
        CHECK(!bbf_version_satisfies("1.2.4-rc.1", "~1.2.3") && !bbf_version_satisfies("1.2.4-rc.1", "*") && bbf_version_satisfies("1.2.4-rc.1", ">=1.2.4-rc.0 <1.3.0"));
    }
    {   /* manifest: positive controls */
        CHECK(parse("\"kind\":\"font\",\"signing_class\":\"data\",", GOOD_FILES, NULL) == BBF_OK);
        CHECK(parse("\"kind\":\"placeholder\",\"signing_class\":\"placeholder\",", "", NULL) == BBF_OK);
        CHECK(parse("\"kind\":\"font\",\"signing_class\":\"data\",", "\"capabilities\":[\"font.persian@1\"],\"locales\":[\"fa\",\"en\"],"
                    "\"dependencies\":[{\"id\":\"bb.base\",\"version\":\"^1.0.0\"}],\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":0},"
                    "\"files\":[{\"path\":\"e\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":0}],", NULL) == BBF_OK);
    }
    {   /* manifest: negative matrix */
        struct { const char *kc, *body; int want; const char *what; } bad[] = {
            { "\"kind\":\"plugin\",\"signing_class\":\"data\",", "", BBF_E_UNTRUSTED, "unknown kind" },
            { "\"kind\":\"font\",\"signing_class\":\"native\",", "", BBF_E_UNTRUSTED, "signing_class != class of kind" },
            { "\"kind\":\"native_module\",\"signing_class\":\"data\",", "", BBF_E_UNTRUSTED, "native kind claims data class" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",\"extra\":1,", "", BBF_E_FORMAT, "unknown key" },
            { "\"kind\":\"font\",\"kind\":\"font\",\"signing_class\":\"data\",", "", BBF_E_FORMAT, "duplicate key" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "", BBF_E_FORMAT, "data without archive" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"entry\":\"x.dll\",", BBF_E_FORMAT, "entry in data (no archive first)" },
            { "\"kind\":\"placeholder\",\"signing_class\":\"placeholder\",", "\"entry\":\"x.dll\",", BBF_E_UNSAFE, "entry in placeholder" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":3},"
              "\"files\":[{\"path\":\"bin/x.dll\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],", BBF_E_UNSAFE, "executable in data class" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":3},"
              "\"files\":[{\"path\":\"../x\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],", BBF_E_FORMAT, "traversal in inventory" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":6},"
              "\"files\":[{\"path\":\"A.txt\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3},"
              "{\"path\":\"a.TXT\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],", BBF_E_UNSAFE, "case-insensitive duplicate" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":4},"
              "\"files\":[{\"path\":\"a\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],", BBF_E_FORMAT, "sizes do not add up" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"ABCD\",\"bytes\":1,\"unpacked_bytes\":3},"
              "\"files\":[{\"path\":\"a\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],", BBF_E_FORMAT, "bad hash" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"dependencies\":[{\"id\":\"bb.t\",\"version\":\"^1.0.0\"}],", BBF_E_FORMAT, "self dependency" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"dependencies\":[{\"id\":\"bb.x\",\"version\":\"=1.0\"}],", BBF_E_FORMAT, "partial operand with = (invalid range)" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"dependencies\":[{\"id\":\"bb.x\",\"version\":\"^1.0.0\"},{\"id\":\"bb.x\",\"version\":\"^1.0.0\"}],", BBF_E_FORMAT, "duplicate dependency" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"capabilities\":[\"font\"],", BBF_E_FORMAT, "capability without @major" },
            { "\"kind\":\"font\",\"signing_class\":\"data\",", "\"locales\":[\"de\"],", BBF_E_FORMAT, "unsupported locale" },
        };
        for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
            parse(bad[i].kc, bad[i].body, &rc);
            if (rc != bad[i].want) printf("case %d (%s): got %s\n", i, bad[i].what, bbf_status_name(rc));
            CHECK(rc == bad[i].want);
        }
    }
    {   /* id / version / schema / native rules */
        pkg_manifest m;
        const char *nat = "{\"schema\":1,\"id\":\"bb.mod\",\"version\":\"1.0.0\",\"kind\":\"native_module\",\"signing_class\":\"native\",\"license\":\"MIT\","
                          "\"platforms\":[\"any\"],\"core_api\":{\"min\":1,\"max\":1},\"module_abi\":1,\"entry\":\"bin/m.dll\","
                          "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":3},"
                          "\"files\":[{\"path\":\"bin/m.dll\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],\"source\":\"x\",\"provenance\":{}}";
        CHECK(pkg_manifest_parse(nat, strlen(nat), &m, &e) == BBF_E_FORMAT);   /* native cannot target "any" */
        CHECK(pkg_manifest_parse("{\"schema\":2}", 12, &m, &e) == BBF_E_FORMAT);
        CHECK(pkg_manifest_parse("[]", 2, &m, &e) == BBF_E_FORMAT);
        CHECK(pkg_manifest_parse("{\"schema\":1,\"id\":\"BB.Upper\"}", 27, &m, &e) == BBF_E_FORMAT);
        CHECK(pkg_manifest_parse("{\"schema\":1,\"id\":\"bb.a\",\"version\":\"1.0\"}", 39, &m, &e) == BBF_E_FORMAT);
        CHECK(pkg_manifest_parse("{\"schema\":1,\"id\":\"bb.a\x00\"}", 25, &m, &e) == BBF_E_FORMAT);   /* embedded NUL */
        CHECK(pkg_id_valid("bb.font-vazir_2") && !pkg_id_valid("bb..x") && !pkg_id_valid(".x") && !pkg_id_valid("x.") && !pkg_id_valid("a/b") && !pkg_id_valid(""));
        {
            char nat2[4096];
            snprintf(nat2, sizeof nat2, "{\"schema\":1,\"id\":\"bb.mod\",\"version\":\"1.0.0\",\"kind\":\"native_module\",\"signing_class\":\"native\",\"license\":\"MIT\","
                     "\"platforms\":[\"%s\"],\"core_api\":{\"min\":1,\"max\":1},\"module_abi\":1,\"entry\":\"bin/m.dll\","
                     "\"archive\":{\"url\":\"a.zip\",\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"bytes\":1,\"unpacked_bytes\":3},"
                     "\"files\":[{\"path\":\"bin/m.dll\",\"sha256\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"bytes\":3}],\"source\":\"x\",\"provenance\":{}}",
                     bbf_platform_tag());
            CHECK(pkg_manifest_parse(nat2, strlen(nat2), &m, &e) == BBF_OK);
            CHECK(pkg_manifest_compatible(&m, bbf_platform_tag(), 1, &e) == BBF_OK);
            CHECK(pkg_manifest_compatible(&m, "windows-arm64", 1, &e) == BBF_E_INCOMPATIBLE);
            CHECK(pkg_manifest_compatible(&m, bbf_platform_tag(), 2, &e) == BBF_E_INCOMPATIBLE);
            m.module_abi = 2;
            CHECK(pkg_manifest_compatible(&m, bbf_platform_tag(), 1, &e) == BBF_E_INCOMPATIBLE);
            pkg_manifest_free(&m);
        }
    }
    {   /* trust permission vocabulary */
        unsigned b;
        CHECK(pkg_allow_parse("data,model", &b) == BBF_OK && b == (PKG_ALLOW_DATA | PKG_ALLOW_MODEL));
        CHECK(pkg_allow_parse("native", &b) == BBF_OK && b == PKG_ALLOW_NATIVE);
        CHECK(pkg_allow_parse("data,", &b) != BBF_OK && pkg_allow_parse("all", &b) != BBF_OK && pkg_allow_parse("", &b) != BBF_OK);
        CHECK(pkg_allow_bit_for_class(BBF_PKG_NATIVE) == PKG_ALLOW_NATIVE && pkg_allow_bit_for_class(BBF_PKG_UNKNOWN) == 0);
        CHECK(bbf_pkg_class_of("native_module") == BBF_PKG_NATIVE && bbf_pkg_class_of("x") == BBF_PKG_UNKNOWN);
    }
    return CHECK_DONE("test_pkg_schema");
}
