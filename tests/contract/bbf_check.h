/* Minimal test harness shared by A-owned tests (contract, core). Owner: A-CORE.
 * Each check prints one line "PASS|FAIL <test> <expr>"; main returns non-zero on any failure, and a test that ran
 * zero checks fails (no false success from an empty test). */
#ifndef BBF_CHECK_H
#define BBF_CHECK_H
#include <stdio.h>

static int bbf_t_pass, bbf_t_fail;
#define CHECK(expr) do { if (expr) { bbf_t_pass++; } else { bbf_t_fail++; \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #expr); } } while (0)
#define CHECK_EQ_INT(a, b) do { long long _a = (long long)(a), _b = (long long)(b); if (_a == _b) { bbf_t_pass++; } \
    else { bbf_t_fail++; printf("FAIL %s:%d %s == %s (%lld != %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_DONE(name) (printf("%s %s: %d passed, %d failed\n", (bbf_t_fail || !bbf_t_pass) ? "FAIL" : "PASS", \
    name, bbf_t_pass, bbf_t_fail), (bbf_t_fail || !bbf_t_pass) ? 1 : 0)
#endif
