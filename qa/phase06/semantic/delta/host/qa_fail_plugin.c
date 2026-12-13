/* PH06-J-QA02 (QA-owned, TEST ONLY): "bbss" ABI 2 plugin whose inference fails on purpose, for the F12 accounting check
 * of the reviewed bbsem.exe bench/cycles. QA_FAIL_MODE=always: every bbss_run fails (returns 2). QA_FAIL_MODE=alternate:
 * a counter file named by QA_FAIL_COUNTER counts bbss_open calls across load/unload cycles; runs fail when that count is
 * even, so exactly every second load/analyse cycle fails. Scores are constant 0.5 otherwise. Never packaged. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define EXP __declspec(dllexport)
static int envs(const char *k, char *b, int n) { DWORD r = GetEnvironmentVariableA(k, b, (DWORD)n); return r > 0 && r < (DWORD)n; }
#else
#define EXP __attribute__((visibility("default")))
static int envs(const char *k, char *b, int n) { const char *v = getenv(k); if (!v || !*v) return 0; snprintf(b, (size_t)n, "%s", v); return 1; }
#endif
typedef struct { volatile int stop; int fail; } H;
EXP int bbss_abi_version(void) { return 2; }
EXP const char *bbss_info(void) { return "qa-fail 0.0 (QA TEST PLUGIN, inference fails on purpose)"; }
EXP void *bbss_open(const char *path, int threads, char *err, int errlen) {
    char mode[32] = {0}, cf[1024]; H *h; FILE *f; long cnt = 0; (void)threads;
    f = fopen(path, "rb"); if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return NULL; } fclose(f);
    h = (H *)calloc(1, sizeof *h); envs("QA_FAIL_MODE", mode, sizeof mode);
    if (!strcmp(mode, "always")) h->fail = 1;
    else if (!strcmp(mode, "alternate") && envs("QA_FAIL_COUNTER", cf, sizeof cf)) {
        f = fopen(cf, "rb"); if (f) { if (fscanf(f, "%ld", &cnt) != 1) cnt = 0; fclose(f); }
        cnt++; f = fopen(cf, "wb"); if (f) { fprintf(f, "%ld\n", cnt); fclose(f); }
        h->fail = (cnt % 2) == 0;
    }
    return h;
}
EXP int bbss_run(void *hv, const int64_t *ids, int n, float *out, char *err, int errlen) {
    H *h = (H *)hv; int i; (void)ids;
    if (!h || n <= 0) { snprintf(err, (size_t)errlen, "bad args"); return 1; }
    if (h->stop) return 3;
    if (h->fail) { snprintf(err, (size_t)errlen, "qa-fail: injected inference failure"); return 2; }
    for (i = 0; i < n; i++) out[i] = 0.5f;
    return 0;
}
EXP void bbss_interrupt(void *h) { if (h) ((H *)h)->stop = 1; }
EXP void bbss_clear_interrupt(void *h) { if (h) ((H *)h)->stop = 0; }
EXP void bbss_close(void *h) { free(h); }
