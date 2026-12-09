#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* TEST ONLY: deterministic fake "bbss" ABI 2 provider used by bbsem_tests to exercise the model path (alignment,
 * windows, cancellation, concurrency, lifecycle, failures) without model weights. Never packaged.
 * score(token id) = ((id * 37 + 11) % 97) / 97.0 so every word's expected score is computable from its first sub-word.
 * Environment (read at each call): BBSS_FAKE_DELAY_MS per run (interruptible in 2 ms steps), BBSS_FAKE_FAIL=1 run
 * error, BBSS_FAKE_ABI overrides bbss_abi_version, BBSS_FAKE_OPEN_FAIL=1 open error. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define EXP __declspec(dllexport)
static void nap(int ms) { Sleep((DWORD)ms); }
#else
#include <time.h>
#define EXP __attribute__((visibility("default")))
static void nap(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
#endif

typedef struct { volatile int stop; int runs; } H;
static int envi(const char *k, int d) {
#ifdef _WIN32
    char b[64]; DWORD n = GetEnvironmentVariableA(k, b, sizeof b);
    return (n > 0 && n < sizeof b) ? atoi(b) : d;
#else
    const char *v = getenv(k); return v && *v ? atoi(v) : d;
#endif
}

EXP int bbss_abi_version(void) { return envi("BBSS_FAKE_ABI", 2); }
EXP const char *bbss_info(void) { return "bbss-fake 1.0 (test fixture, no inference)"; }
/* ABI 3 (PH06-J02): the host hands over the verified model bytes; reported only when BBSS_FAKE_ABI=3 */
typedef struct { int struct_size; const void *model_bytes; size_t model_len; const char *model_name; int threads; void *runtime_module; } fake_open_args;
EXP void *bbss_open3(const fake_open_args *a, char *err, int errlen) {
    if (envi("BBSS_FAKE_OPEN_FAIL", 0)) { snprintf(err, (size_t)errlen, "fake open failure"); return NULL; }
    if (!a || a->struct_size < (int)sizeof *a || !a->model_bytes || a->model_len < 11 || memcmp(a->model_bytes, "FAKE-ONNX-1", 11)) { snprintf(err, (size_t)errlen, "not a fake model (bytes)"); return NULL; }
    return calloc(1, sizeof(H));
}
EXP void *bbss_open(const char *path, int threads, char *err, int errlen) {
    FILE *f; char head[12] = {0}; H *h;
    (void)threads;
    if (envi("BBSS_FAKE_OPEN_FAIL", 0)) { snprintf(err, (size_t)errlen, "fake open failure"); return NULL; }
    f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return NULL; }
    if (fread(head, 1, 11, f) != 11 || memcmp(head, "FAKE-ONNX-1", 11)) { fclose(f); snprintf(err, (size_t)errlen, "not a fake model"); return NULL; }
    fclose(f);
    h = (H *)calloc(1, sizeof *h);
    return h;
}
EXP int bbss_run(void *hv, const int64_t *ids, int n, float *out, char *err, int errlen) {
    H *h = (H *)hv; int i, d = envi("BBSS_FAKE_DELAY_MS", 0);
    if (!h || !ids || !out || n <= 0 || n > 512) { snprintf(err, (size_t)errlen, "bad arguments"); return 1; }
    for (i = 0; i < d; i += 2) { if (h->stop) { snprintf(err, (size_t)errlen, "interrupted"); return 3; } nap(2); }
    if (h->stop) { snprintf(err, (size_t)errlen, "interrupted"); return 3; }
    if (envi("BBSS_FAKE_FAIL", 0)) { snprintf(err, (size_t)errlen, "fake inference failure"); return 2; }
    for (i = 0; i < n; i++) out[i] = (float)(((ids[i] * 37 + 11) % 97) / 97.0);
    h->runs++;
    return 0;
}
EXP void bbss_interrupt(void *hv) { if (hv) ((H *)hv)->stop = 1; }
EXP void bbss_clear_interrupt(void *hv) { if (hv) ((H *)hv)->stop = 0; }
EXP void bbss_close(void *hv) { free(hv); }
