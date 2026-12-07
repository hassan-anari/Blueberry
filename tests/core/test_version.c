/* Core unit test: SemVer precedence and constraints (PR #9 behaviour, re-entrant tokenizer). Owner: A-CORE. */
#include "bbf/bbf_core.h"
#include "../contract/bbf_check.h"

int main(void) {
    /* SemVer 2.0 spec precedence example: 1.0.0-alpha < alpha.1 < alpha.beta < beta < beta.2 < beta.11 < rc.1 < 1.0.0 */
    static const char *order[] = { "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
                                   "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0" };
    size_t i;
    for (i = 0; i + 1 < sizeof order / sizeof order[0]; i++) {
        CHECK(bbf_version_cmp(order[i], order[i + 1]) < 0);
        CHECK(bbf_version_cmp(order[i + 1], order[i]) > 0);
    }
    CHECK(bbf_version_cmp("1.0.0+build.5", "1.0.0") == 0);        /* build metadata ignored */
    CHECK(bbf_version_cmp("1.2", "1.2.0") == 0);                  /* missing parts count as 0 */
    CHECK(bbf_version_cmp("v1.2.3", "1.2.3") == 0);
    CHECK(bbf_version_valid("0.2.0-ph02-g0") && bbf_version_valid("8.1.4-bb1"));
    CHECK(!bbf_version_valid("") && !bbf_version_valid(NULL) && !bbf_version_valid("one") && !bbf_version_valid("1.0.0-"));
    CHECK(bbf_version_cmp("garbage", "0.0.1") < 0);               /* invalid sorts lowest */
    /* constraints */
    CHECK(bbf_version_satisfies("1.4.2", "^1.2.0"));
    CHECK(!bbf_version_satisfies("2.0.0", "^1.2.0"));
    CHECK(bbf_version_satisfies("0.3.9", "^0.3.1") && !bbf_version_satisfies("0.4.0", "^0.3.1"));
    CHECK(bbf_version_satisfies("1.2.9", "~1.2.0") && !bbf_version_satisfies("1.3.0", "~1.2.0"));
    CHECK(bbf_version_satisfies("1.5.0", ">=1.0.0 <2.0.0") && !bbf_version_satisfies("2.0.0", ">=1.0.0 <2.0.0"));
    CHECK(bbf_version_satisfies("3.0.0", "<2.0.0 || >=3.0.0") && !bbf_version_satisfies("2.5.0", "<2.0.0 || >=3.0.0"));
    CHECK(bbf_version_satisfies("1.0.0", "=1.0.0") && bbf_version_satisfies("1.0.0", "1.0.0") && bbf_version_satisfies("9.9.9", "*"));
    CHECK(!bbf_version_satisfies("1.3.0-rc.1", "^1.2.0"));         /* prerelease excluded unless the base has one */
    CHECK(bbf_version_satisfies("1.2.0-rc.2", "^1.2.0-rc.1"));
    CHECK(!bbf_version_satisfies("not-a-version", "*"));
    CHECK(!bbf_version_satisfies("1.0.0", ">=bogus"));
    return CHECK_DONE("test_version");
}
