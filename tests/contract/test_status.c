/* Contract test: status values are frozen (PR #9 values + Phase 02 appended codes), names are unique, errors format.
 * Owner: A-CORE. Contract v1.0.0. */
#include "bbf/bbf_core.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    static const struct { int code; int value; const char *name; } frozen[] = {
        { BBF_OK, 0, "BBF_OK" }, { BBF_CANCELLED, 1, "BBF_CANCELLED" }, { BBF_E_ARG, -1, "BBF_E_ARG" },
        { BBF_E_IO, -2, "BBF_E_IO" }, { BBF_E_NOT_FOUND, -3, "BBF_E_NOT_FOUND" }, { BBF_E_FORMAT, -4, "BBF_E_FORMAT" },
        { BBF_E_VERIFY, -5, "BBF_E_VERIFY" }, { BBF_E_UNTRUSTED, -6, "BBF_E_UNTRUSTED" },
        { BBF_E_INCOMPATIBLE, -7, "BBF_E_INCOMPATIBLE" }, { BBF_E_DEPENDENCY, -8, "BBF_E_DEPENDENCY" },
        { BBF_E_UNSAFE, -9, "BBF_E_UNSAFE" }, { BBF_E_BUSY, -10, "BBF_E_BUSY" }, { BBF_E_STATE, -11, "BBF_E_STATE" },
        { BBF_E_NETWORK, -12, "BBF_E_NETWORK" }, { BBF_E_INTERRUPTED, -13, "BBF_E_INTERRUPTED" },
        { BBF_E_CONFLICT, -14, "BBF_E_CONFLICT" }, { BBF_E_FORBIDDEN, -15, "BBF_E_FORBIDDEN" },
        { BBF_E_OFFLINE, -16, "BBF_E_OFFLINE" }, { BBF_E_UNKNOWN_OUTCOME, -17, "BBF_E_UNKNOWN_OUTCOME" },
        { BBF_E_DB, -18, "BBF_E_DB" }, { BBF_E_MODULE, -19, "BBF_E_MODULE" }, { BBF_E_UNSUPPORTED, -20, "BBF_E_UNSUPPORTED" },
        { BBF_E_TIMEOUT, -21, "BBF_E_TIMEOUT" }, { BBF_E_DISK_FULL, -22, "BBF_E_DISK_FULL" },
        { BBF_E_NOT_IMPLEMENTED, -23, "BBF_E_NOT_IMPLEMENTED" }, { BBF_E_UNAVAILABLE, -24, "BBF_E_UNAVAILABLE" },
        { BBF_E_INTERNAL, -99, "BBF_E_INTERNAL" }
    };
    size_t i, j;
    bbf_error e;
    int v;
    for (i = 0; i < sizeof frozen / sizeof frozen[0]; i++) {
        CHECK_EQ_INT(frozen[i].code, frozen[i].value);
        CHECK(strcmp(bbf_status_name(frozen[i].code), frozen[i].name) == 0);
        CHECK(bbf_status_is_valid(frozen[i].code));
        for (j = i + 1; j < sizeof frozen / sizeof frozen[0]; j++) CHECK(frozen[i].code != frozen[j].code);
    }
    /* every value in the assigned range is named; unassigned values are reported as unknown */
    for (v = BBF_STATUS_MIN_VALUE; v <= 1; v++) CHECK(bbf_status_is_valid(v));
    CHECK(!bbf_status_is_valid(2));
    CHECK(!bbf_status_is_valid(BBF_STATUS_MIN_VALUE - 1));
    CHECK(strcmp(bbf_status_name(-50), "BBF_STATUS_UNKNOWN") == 0);
    /* the codes stubs use are never success and never cancellation */
    CHECK(BBF_E_NOT_IMPLEMENTED < 0 && BBF_E_UNAVAILABLE < 0 && BBF_E_TIMEOUT < 0 && BBF_E_DISK_FULL < 0);
    /* structured errors */
    CHECK_EQ_INT(bbf_err(&e, BBF_E_TIMEOUT, "core", "waited %d ms", 25), BBF_E_TIMEOUT);
    CHECK_EQ_INT(e.code, BBF_E_TIMEOUT);
    CHECK(strcmp(e.domain, "core") == 0 && strcmp(e.message, "waited 25 ms") == 0);
    bbf_err_clear(&e);
    CHECK(e.code == BBF_OK && e.domain[0] == 0 && e.message[0] == 0);
    CHECK_EQ_INT(bbf_err(NULL, BBF_E_IO, "core", "x"), BBF_E_IO);   /* NULL err is allowed */
    {
        char longmsg[1000];
        memset(longmsg, 'x', sizeof longmsg - 1);
        longmsg[sizeof longmsg - 1] = 0;
        bbf_err(&e, BBF_E_FORMAT, "a-domain-name-that-is-longer-than-thirty-two-bytes", "%s", longmsg);
        CHECK(strlen(e.domain) == sizeof e.domain - 1 && strlen(e.message) == sizeof e.message - 1);
    }
    /* contract identity */
    CHECK(strcmp(BBF_CONTRACT_VERSION, "1.6.0") == 0 && BBF_CONTRACT_VERSION_MINOR == 6);   /* 1.6.0 admission candidate (1.5.0 + N-1..N-13 + director_view@1/A1) */
    CHECK_EQ_INT(BBF_CORE_API_VERSION, 1);
    CHECK(strcmp(bbf_build()->contract_version, BBF_CONTRACT_VERSION) == 0);
    CHECK(strcmp(bbf_build()->channel, "engineering") == 0);
    return CHECK_DONE("test_status");
}
