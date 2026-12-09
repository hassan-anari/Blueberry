/* E-QA contract v1.1.0 strict SemVer (PH02-CR-001 item 4, F-08): validity, SemVer 2.0.0 precedence (spec section 11),
 * total order and identity (non-canonical spellings never equal), overflow-free numeric identifiers, build metadata,
 * constraint fail-closed behaviour, pre-release admission, downgrade-check behaviour. Contract: bbf_core.h. */
#include "qa.h"

#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
/* tree still at contract v1.0.0: these v1.1.0 checks do not apply (reported, never passed) */
int main(void) {
    qa_begin("version");
    qa_unavailable("VS-00", "contract %s in this tree; v1.1.0 (PH02-CR-001) checks not applicable", BBF_CONTRACT_VERSION);
    return qa_end();
}
#else

static int sgn(int x) { return x < 0 ? -1 : (x > 0 ? 1 : 0); }

int main(void) {
    static const char *valid[] = { "0.0.0", "1.2.3", "10.20.30", "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-0.3.7", "1.0.0-x.7.z.92",
        "1.0.0-x-y-z.--", "1.0.0+20130313144700", "1.0.0-beta+exp.sha.5114f85", "1.0.0+21AF26D3----117B344092BD",
        "1.2.3+001", "1.2.3-0a", "999999999999999999.0.0" };
    static const char *invalid[] = { "", "1", "1.2", "v1.2.3", "V1.2.3", "01.2.3", "1.02.3", "1.2.03", "1.2.3-01", "1.2.3-alpha.01",
        "1.2.3-", "1.2.3+", "1.2.3-alpha..1", "1.2.3+a+b", " 1.2.3", "1.2.3 ", "1.2.3\n", "1.2.3.4", "1.2.-3", "-1.2.3",
        "1.2.3-\xc3\xa9", "9999999999999999999.0.0", "1.2.3-a_b", "=1.2.3", "1.2.x" };
    static const char *chain[] = { "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
        "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0-0", "2.0.0", "10.0.0" };
    size_t i, k; int ok; char bad[160];
    qa_begin("version");

    ok = 1; bad[0] = 0;
    for (i = 0; i < sizeof valid / sizeof *valid; i++) if (!bbf_version_valid(valid[i])) { ok = 0; snprintf(bad, sizeof bad, "%s", valid[i]); }
    qa_expect("VS-01", ok, "canonical SemVer 2.0.0 forms accepted (incl. build metadata, leading-zero build ids)%s%s", ok ? "" : ": rejected ", bad);
    ok = 1;
    for (i = 0; i < sizeof invalid / sizeof *invalid; i++) if (bbf_version_valid(invalid[i])) { ok = 0; snprintf(bad, sizeof bad, "%s", invalid[i]); }
    qa_expect("VS-02", ok && !bbf_version_valid(NULL), "non-canonical forms rejected (v-prefix, leading zeros, partial, whitespace, empty ids, overflow, non-ASCII)%s%s",
              ok ? "" : ": accepted ", bad);

    ok = 1;
    for (i = 0; i + 1 < sizeof chain / sizeof *chain; i++)
        if (!(bbf_version_cmp(chain[i], chain[i + 1]) < 0 && bbf_version_cmp(chain[i + 1], chain[i]) > 0)) { ok = 0; snprintf(bad, sizeof bad, "%s vs %s", chain[i], chain[i + 1]); }
    qa_expect("VS-03", ok, "SemVer 2.0.0 section 11 precedence chain%s%s", ok ? "" : ": broken at ", bad);
    qa_expect("VS-04", bbf_version_cmp("1.0.0-2", "1.0.0-10") < 0 && bbf_version_cmp("1.0.0-99999999999999999999", "1.0.0-100000000000000000000") < 0 &&
              bbf_version_cmp("1.0.0-alpha", "1.0.0-alpha.0") < 0 && bbf_version_cmp("1.0.0-1", "1.0.0-a") < 0,
              "numeric pre-release identifiers numeric and overflow-free; numeric < alphanumeric; fewer fields lower");
    qa_expect("VS-05", bbf_version_cmp("v1.2.3", "1.2.3") != 0 && bbf_version_cmp("01.2.3", "1.2.3") != 0 && bbf_version_cmp("1.2", "1.2.0") != 0 &&
              bbf_version_cmp("1.2.3-01", "1.2.3-1") != 0 && bbf_version_cmp("v1.2.3", "1.0.0") < 0 && bbf_version_cmp("1.0.0", "v9.9.9") > 0,
              "F-08: a non-canonical spelling never equals a canonical version; invalid sorts below every valid version");
    {   /* total order: antisymmetric and transitive over valid + invalid inputs */
        static const char *set[] = { "1.0.0", "1.0.0-rc.1", "v1.0.0", "01.0.0", "2.0.0", "1.0.0+b", "x", "", "0.0.1" };
        size_t n = sizeof set / sizeof *set, a, b, c; ok = 1;
        for (a = 0; a < n; a++) for (b = 0; b < n; b++) {
            if (sgn(bbf_version_cmp(set[a], set[b])) != -sgn(bbf_version_cmp(set[b], set[a]))) ok = 0;
            for (c = 0; c < n; c++)
                if (bbf_version_cmp(set[a], set[b]) < 0 && bbf_version_cmp(set[b], set[c]) < 0 && !(bbf_version_cmp(set[a], set[c]) < 0)) ok = 0;
        }
        qa_expect("VS-06", ok, "bbf_version_cmp is a total order (antisymmetric, transitive) over valid and invalid strings");
    }
    qa_expect("VS-07", bbf_version_cmp("1.2.3+build.1", "1.2.3+build.2") == 0 && bbf_version_cmp("1.2.3", "1.2.3+b") == 0,
              "build metadata ignored for precedence (SemVer 2.0.0 section 10); identity must therefore be the exact string (see A2 review F-13)");

    qa_expect("VS-08", bbf_version_satisfies("1.2.3", ">=1.2 <2") && bbf_version_satisfies("1.2.3", "^1") && bbf_version_satisfies("1.2.3", "*") &&
              bbf_version_satisfies("1.4.0", "^1.2.3") && !bbf_version_satisfies("2.0.0", "^1.2.3") && !bbf_version_satisfies("2.0.0-alpha", "^1.2.3") &&
              bbf_version_satisfies("0.2.5", "^0.2.3") && !bbf_version_satisfies("0.3.0", "^0.2.3") && bbf_version_satisfies("1.2.9", "~1.2.3") &&
              !bbf_version_satisfies("1.3.0", "~1.2.3") && bbf_version_satisfies("1.0.0", "<1.0.1 || >=3.0.0") && bbf_version_satisfies("3.1.0", "<1.0.1 || >=3.0.0"),
              "constraint grammar: partial operands, caret/tilde (incl. 0.x), alternatives");
    qa_expect("VS-09", !bbf_version_satisfies("v1.2.3", "*") && !bbf_version_satisfies("1.2.3", "=v1.2.3") && !bbf_version_satisfies("1.2.3", ">=01.2") &&
              !bbf_version_satisfies("1.2.3", "1.x") && !bbf_version_satisfies("1.2.3", ">= 1.2.3") && !bbf_version_satisfies("1.2.3", ">=1.0.0 junk") &&
              !bbf_version_satisfies("1.2.3", "=") && !bbf_version_satisfies(NULL, "*"),
              "non-canonical version or malformed clause fails closed");
    {   /* empty alternatives inside a non-empty constraint must not widen it to "any version" */
        static const char *c[] = { ">=1.0.0 ||", "|| >=1.0.0", ">=1.0.0 ||   ", "||", ">=1.0.0 || || <0.1.0" };
        ok = 1; bad[0] = 0;
        for (k = 0; k < sizeof c / sizeof *c; k++) if (bbf_version_satisfies("0.5.0", c[k])) { ok = 0; snprintf(bad, sizeof bad, "\"%s\"", c[k]); }
        qa_expect("VS-10", ok, "empty alternative fails closed (header: malformed constraints fail closed)%s%s", ok ? "" : "; 0.5.0 satisfied ", bad);
    }
    {   /* r3 (F-15/F-17): NULL, empty, whitespace-only and malformed ranges are INVALID and match nothing */
        static const char *bad_r[] = { "", " ", "   ", "||", ">=1.0.0 ||", "|| >=1.0.0", ">=1.0.0 || || <0.1.0", ">= 1.0.0", "=1", "=1.2",
            ">1", "<=1", "1", "===1.2.3", "=>1.0.0", "!1.0.0", "^v1", "^01", ">=1.0.0-", "1.2.3 - 2.0.0", "x", "*.*", "1.x",
            ">=1.0.0 garbage", ">=1.0.0\t<2.0.0", ">=1.0.0 || <0.5.0 || " };
        static const char *good_r[] = { "*", ">=1.2 <2", "^1", "~1.2", "==1.2.3", ">=1.0.0 || *", "<0.0.0", "^0.0.0", ">=1.2.4-rc.0 <1.3.0" };
        ok = 1; bad[0] = 0;
        for (k = 0; k < sizeof bad_r / sizeof *bad_r; k++)
            if (bbf_version_range_valid(bad_r[k]) || bbf_version_satisfies("1.2.3", bad_r[k]) || bbf_version_satisfies("0.0.1", bad_r[k])) { ok = 0; snprintf(bad, sizeof bad, "\"%s\"", bad_r[k]); }
        qa_expect("VS-11", ok && !bbf_version_range_valid(NULL) && !bbf_version_satisfies("1.2.3", NULL),
                  "r3: NULL/empty/whitespace/empty-alternative/malformed ranges are invalid and match nothing%s%s", ok ? "" : "; accepted ", bad);
        ok = 1;
        for (k = 0; k < sizeof good_r / sizeof *good_r; k++) if (!bbf_version_range_valid(good_r[k])) { ok = 0; snprintf(bad, sizeof bad, "\"%s\"", good_r[k]); }
        qa_expect("VS-14", ok, "r3: well-formed ranges are valid%s%s", ok ? "" : "; rejected ", bad);
    }
    {   /* r3 single pre-release rule: admitted only when the same alternative names a pre-release on the same M.m.p */
        qa_expect("VS-12", !bbf_version_satisfies("1.2.4-rc.1", "~1.2.3") && !bbf_version_satisfies("1.2.4-rc.1", ">=1.2.3 <1.3.0") &&
                  !bbf_version_satisfies("1.2.4-rc.1", "*") && bbf_version_satisfies("1.2.4-rc.1", ">=1.2.4-rc.0 <1.3.0") &&
                  !bbf_version_satisfies("1.3.0-beta", ">=1.2.4-rc.0") && bbf_version_satisfies("1.2.4", ">=1.2.4-rc.0") &&
                  !bbf_version_satisfies("2.0.0-alpha", "<2.0.0") && !bbf_version_satisfies("2.0.0-alpha", "^1.2.3") &&
                  bbf_version_satisfies("2.0.0-beta", "^2.0.0-alpha") && !bbf_version_satisfies("2.0.1-beta", "^2.0.0-alpha") &&
                  bbf_version_satisfies("1.2.4-rc.1", "<1.0.0 || >=1.2.4-rc.0 <1.3.0") && !bbf_version_satisfies("1.2.4-rc.1", ">=1.2.4-rc.0 <1.3.0 junk"),
                  "r3: one pre-release admission rule for every operator (incl. *, ^, ~, <, alternatives)");
        qa_expect("VS-15", bbf_version_satisfies("1.9.9", "~1") && !bbf_version_satisfies("2.0.0", "~1") && bbf_version_satisfies("0.9.9", "^0") &&
                  !bbf_version_satisfies("1.0.0", "^0") && bbf_version_satisfies("0.2.9", "^0.2") && !bbf_version_satisfies("0.3.0", "^0.2") &&
                  bbf_version_satisfies("0.0.3", "^0.0.3") && !bbf_version_satisfies("0.0.4", "^0.0.3"),
                  "r3: partial caret/tilde bounds as documented (~1 = <2.0.0, ^0 = <1.0.0, ^0.2 = <0.3.0, ^0.0.3 = <0.0.4)");
    }
    {   /* F-13: package identity is the exact canonical string without build metadata, never precedence equality */
        qa_expect("VS-16", bbf_version_package_valid("1.2.3") && bbf_version_package_valid("1.2.3-rc.1") && !bbf_version_package_valid("1.2.3+b") &&
                  !bbf_version_package_valid("v1.2.3") && !bbf_version_package_valid("") && !bbf_version_package_valid(NULL),
                  "package versions: canonical SemVer without build metadata");
        qa_expect("VS-17", bbf_version_identical("1.2.3", "1.2.3") && bbf_version_identical("1.2.3-rc.1", "1.2.3-rc.1") &&
                  !bbf_version_identical("1.2.3", "1.2.3+b") && !bbf_version_identical("1.2.3+b", "1.2.3+b") &&
                  !bbf_version_identical("v1.2.3", "v1.2.3") && !bbf_version_identical("01.2.3", "01.2.3") &&
                  !bbf_version_identical("1.2.3", "1.2.3-rc.1") && !bbf_version_identical("1.2.3", NULL) && !bbf_version_identical(NULL, NULL) &&
                  bbf_version_cmp("1.2.3+a", "1.2.3+b") == 0,
                  "identity is byte-exact on package-valid versions only; cmp()==0 (build metadata ignored) is not identity");
    }
    /* downgrade guard as a consumer would write it: accept only cmp(candidate, installed) > 0 with a valid candidate */
    qa_expect("VS-13", !(bbf_version_valid("v2.0.0") && bbf_version_cmp("v2.0.0", "1.0.0") > 0) && bbf_version_cmp("1.0.0-rc.1", "1.0.0") < 0 &&
              bbf_version_cmp("1.0.0+rebuild", "1.0.0") == 0,
              "downgrade guard: non-canonical candidate never newer; pre-release older than release; build-metadata-only change is not newer");
    return qa_end();
}
#endif
