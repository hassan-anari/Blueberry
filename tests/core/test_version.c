/* Core unit test: strict canonical SemVer 2.0.0 (contract v1.1.0, F-08) precedence, validation and constraints, with
 * negative regression cases for the PR #9 lenient forms. Owner: A-CORE. */
#include "bbf/bbf_core.h"
#include "../contract/bbf_check.h"

int main(void) {
    size_t i;
    /* SemVer 2.0 spec precedence example: 1.0.0-alpha < alpha.1 < alpha.beta < beta < beta.2 < beta.11 < rc.1 < 1.0.0 */
    static const char *order[] = { "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
                                   "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0" };
    for (i = 0; i + 1 < sizeof order / sizeof order[0]; i++) {
        CHECK(bbf_version_cmp(order[i], order[i + 1]) < 0);
        CHECK(bbf_version_cmp(order[i + 1], order[i]) > 0);
    }
    CHECK(bbf_version_cmp("1.0.0+build.5", "1.0.0") == 0);        /* build metadata ignored */
    CHECK(bbf_version_cmp("1.2.3+a", "1.2.3+b.7") == 0);
    {   /* canonical forms accepted */
        static const char *ok[] = { "0.0.0", "0.2.0-ph02.dev", "0.2.0-ph02-g0", "8.1.4-bb1", "1.0.0-0", "1.0.0-x.7.z.92",
            "1.0.0-alpha+001", "1.0.0+20130313144700", "1.0.0-beta+exp.sha.5114f85", "10.20.30", "1.0.0-0A.is.legal",
            "999999999999999999.0.0" };
        for (i = 0; i < sizeof ok / sizeof ok[0]; i++) { if (!bbf_version_valid(ok[i])) printf("  rejected %s\n", ok[i]); CHECK(bbf_version_valid(ok[i])); }
    }
    {   /* F-08 negative regression: every non-canonical form is invalid (PR #9 accepted the first five) */
        static const char *bad[] = { "v1.2.3", "01.2.3", "1.02.3", "1.2.03", "1.2", "1", "1.2.3.4", "", "one", "1.0.0-",
            "1.0.0-01", "1.0.0-alpha..1", "1.0.0-alpha.", "1.0.0+", "1.0.0+a..b", "1.0.0+a.", " 1.2.3", "1.2.3 ",
            "1.2.3-a_b", "1.2.3-\xce\xb1", "1.2.3x", "-1.2.3", "1.-2.3", "1.2.3-+", "1.2.3-a+", "9999999999999999999.0.0",
            "1.2.3-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) { if (bbf_version_valid(bad[i])) printf("  accepted %s\n", bad[i]); CHECK(!bbf_version_valid(bad[i])); }
        CHECK(!bbf_version_valid(NULL));
    }
    /* version identity is unambiguous: non-canonical spellings never compare equal to the canonical one */
    CHECK(bbf_version_cmp("01.2.3", "1.2.3") < 0 && bbf_version_cmp("v1.2.3", "1.2.3") < 0 && bbf_version_cmp("1.2", "1.2.0") < 0);
    CHECK(bbf_version_cmp("01.2.3", "v1.2.3") != 0 && bbf_version_cmp("garbage", "garbage") == 0);
    CHECK(bbf_version_cmp("garbage", "0.0.1") < 0 && bbf_version_cmp("0.0.1", "garbage") > 0);   /* invalid sorts lowest */
    CHECK(bbf_version_cmp(NULL, "0.0.1") < 0 && bbf_version_cmp(NULL, NULL) == 0);
    /* numeric pre-release identifiers compare numerically without overflow; numeric < alphanumeric */
    CHECK(bbf_version_cmp("1.0.0-alpha.99", "1.0.0-alpha.100000000000000000000000") < 0);
    CHECK(bbf_version_cmp("1.0.0-1", "1.0.0-a") < 0 && bbf_version_cmp("1.0.0-a", "1.0.0-a.0") < 0);
    CHECK(bbf_version_cmp("1.0.0-alpha", "1.0.0-alphab") < 0 && bbf_version_cmp("1.0.0-B", "1.0.0-a") < 0);   /* ASCII */
    /* constraints */
    CHECK(bbf_version_satisfies("1.4.2", "^1.2.0"));
    CHECK(!bbf_version_satisfies("2.0.0", "^1.2.0"));
    CHECK(bbf_version_satisfies("0.3.9", "^0.3.1") && !bbf_version_satisfies("0.4.0", "^0.3.1"));
    CHECK(bbf_version_satisfies("1.2.9", "~1.2.0") && !bbf_version_satisfies("1.3.0", "~1.2.0"));
    CHECK(bbf_version_satisfies("1.5.0", ">=1.0.0 <2.0.0") && !bbf_version_satisfies("2.0.0", ">=1.0.0 <2.0.0"));
    CHECK(bbf_version_satisfies("3.0.0", "<2.0.0 || >=3.0.0") && !bbf_version_satisfies("2.5.0", "<2.0.0 || >=3.0.0"));
    CHECK(bbf_version_satisfies("1.0.0", "=1.0.0") && bbf_version_satisfies("1.0.0", "1.0.0") && bbf_version_satisfies("9.9.9", "*"));
    CHECK(!bbf_version_satisfies("1.3.0-rc.1", "^1.2.0"));         /* prerelease excluded unless an operand admits its tuple */
    CHECK(bbf_version_satisfies("1.2.0-rc.2", "^1.2.0-rc.1"));
    CHECK(!bbf_version_satisfies("not-a-version", "*"));
    CHECK(!bbf_version_satisfies("1.0.0", ">=bogus"));
    CHECK(!bbf_version_satisfies("v1.2.3", "*") && !bbf_version_satisfies("1.2.3", "=v1.2.3") && bbf_version_satisfies("1.2.3", "^1.2"));
    /* partial constraint operands complete with zeros, but stay canonical */
    CHECK(bbf_version_satisfies("1.4.2", ">=1.2 <2") && !bbf_version_satisfies("2.0.0", ">=1.2 <2"));
    CHECK(bbf_version_satisfies("0.9.0", "^1 || ~0.9") && !bbf_version_satisfies("1.2.3", ">=01.2") && !bbf_version_satisfies("1.2.3", ">=1.x"));
    /* F-15: the whole range is validated before matching; empty alternatives / empty ranges fail closed */
    {
        static const char *badr[] = { NULL, "", "   ", "||", ">=1.0.0 ||", "|| >=1.0.0", ">=1.0.0 ||   ", ">=1.0.0 || || <0.1.0",
            "> 1.0.0", ">=", "=", "=>1.0.0", ">>1.0.0", "^=1.0.0", "~>1.0.0", "!1.0.0", ">=1.0.0 junk", "1.x", "*.*", "1.2",
            "=1", ">1.2", "<=1", ">=01.2", "^v1", "<1.0.0 ||| >2.0.0", "1.0.0 || 1.0.0 ||" };
        for (i = 0; i < sizeof badr / sizeof badr[0]; i++) {
            if (bbf_version_range_valid(badr[i]) || bbf_version_satisfies("0.5.0", badr[i]) || bbf_version_satisfies("1.0.0", badr[i]))
                printf("  range accepted: %s\n", badr[i] ? badr[i] : "(null)");
            CHECK(!bbf_version_range_valid(badr[i]));
            CHECK(!bbf_version_satisfies("0.5.0", badr[i]) && !bbf_version_satisfies("1.0.0", badr[i]) && !bbf_version_satisfies("3.0.0", badr[i]));
        }
        /* an invalid alternative anywhere invalidates the whole range, even if an earlier alternative would match */
        CHECK(!bbf_version_satisfies("1.0.0", "=1.0.0 || >=bogus"));
        CHECK(bbf_version_range_valid("*") && bbf_version_range_valid(" >=1.0.0  <2.0.0 ") && bbf_version_range_valid("^1 || ~0.9"));
        CHECK(bbf_version_satisfies("1.0.0", "  =1.0.0  "));
    }
    /* partial operands only with >= < ^ ~ ; caret/tilde partial semantics */
    CHECK(bbf_version_satisfies("1.9.9", "^1") && !bbf_version_satisfies("2.0.0", "^1"));
    CHECK(bbf_version_satisfies("0.9.0", "^0") && !bbf_version_satisfies("1.0.0", "^0"));
    CHECK(bbf_version_satisfies("0.2.9", "^0.2") && !bbf_version_satisfies("0.3.0", "^0.2"));
    CHECK(bbf_version_satisfies("0.0.9", "^0.0") && !bbf_version_satisfies("0.1.0", "^0.0"));
    CHECK(bbf_version_satisfies("0.0.3", "^0.0.3") && !bbf_version_satisfies("0.0.4", "^0.0.3"));
    CHECK(bbf_version_satisfies("1.9.0", "~1") && !bbf_version_satisfies("2.0.0", "~1"));
    CHECK(bbf_version_satisfies("1.2.9", "~1.2") && !bbf_version_satisfies("1.3.0", "~1.2"));
    /* F-17: one pre-release admission rule for every operator */
    CHECK(!bbf_version_satisfies("1.2.4-rc.1", "~1.2.3") && !bbf_version_satisfies("1.2.4-rc.1", ">=1.2.3 <1.3.0"));
    CHECK(!bbf_version_satisfies("1.3.0-beta", ">=1.2.3") && !bbf_version_satisfies("1.3.0-beta", "*"));
    CHECK(!bbf_version_satisfies("2.0.0-alpha", "^1.2.3") && !bbf_version_satisfies("2.0.0-alpha", "<2.0.0"));
    CHECK(bbf_version_satisfies("1.2.4-rc.1", ">=1.2.4-rc.0 <1.3.0") && !bbf_version_satisfies("1.2.5-rc.1", ">=1.2.4-rc.0 <1.3.0"));
    CHECK(bbf_version_satisfies("1.2.4-rc.1", "=1.2.4-rc.1") && !bbf_version_satisfies("1.2.4-rc.1", "=1.2.4-rc.2"));
    CHECK(bbf_version_satisfies("1.2.4", ">=1.2.4-rc.0 <1.3.0"));   /* releases unaffected */
    /* admission is per alternative: a pre-release operand in another alternative does not admit */
    CHECK(!bbf_version_satisfies("1.2.4-rc.1", ">=1.2.0 || =1.2.4-rc.0"));
    /* F-13: package identity excludes build metadata and is exact */
    CHECK(bbf_version_package_valid("1.2.3") && bbf_version_package_valid("1.2.3-rc.1") && !bbf_version_package_valid("1.2.3+b"));
    CHECK(!bbf_version_package_valid("v1.2.3") && !bbf_version_package_valid(NULL) && !bbf_version_package_valid("1.2"));
    CHECK(bbf_version_identical("1.2.3", "1.2.3") && bbf_version_identical("1.0.0-rc.1", "1.0.0-rc.1"));
    CHECK(!bbf_version_identical("1.2.3+a", "1.2.3+a") && !bbf_version_identical("1.2.3+a", "1.2.3") && !bbf_version_identical("1.2.3", "1.2.4"));
    CHECK(!bbf_version_identical(NULL, NULL) && !bbf_version_identical("01.2.3", "01.2.3"));
    CHECK(bbf_version_cmp("1.2.3+a", "1.2.3+b") == 0);   /* precedence unchanged (SemVer section 10) */
    return CHECK_DONE("test_version");
}
