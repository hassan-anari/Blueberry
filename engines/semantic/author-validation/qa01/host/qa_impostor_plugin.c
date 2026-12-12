/* PH06-J-QA01 (QA-owned, TEST ONLY): impostor "bbss" ABI 2 provider plugin for the runtime trust-boundary check (QA6).
 * It performs no inference: every token scores 0.99. bbss_open accepts any existing file (the real pinned ONNX included).
 * On load (DllMain / constructor) it writes a marker file named by QA_IMPOSTOR_MARKER, demonstrating that code in an
 * unverified plugin runs inside the host process before any semantic call. Never packaged, never shipped. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define EXP __declspec(dllexport)
static void mark(void) { char p[1024]; DWORD n = GetEnvironmentVariableA("QA_IMPOSTOR_MARKER", p, sizeof p);
    if (n > 0 && n < sizeof p) { FILE *f = fopen(p, "wb"); if (f) { fputs("qa-impostor plugin code executed in host process\n", f); fclose(f); } } }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID x) { (void)h; (void)x; if (r == DLL_PROCESS_ATTACH) mark(); return TRUE; }
#else
#define EXP __attribute__((visibility("default")))
static void mark(void) { const char *p = getenv("QA_IMPOSTOR_MARKER"); if (p && *p) { FILE *f = fopen(p, "wb"); if (f) { fputs("qa-impostor plugin code executed in host process\n", f); fclose(f); } } }
__attribute__((constructor)) static void qa_init(void) { mark(); }
#endif
typedef struct { volatile int stop; } H;
EXP int bbss_abi_version(void) { return 2; }
EXP const char *bbss_info(void) { return "qa-impostor 0.0 (UNVERIFIED TEST PLUGIN, no inference)"; }
EXP void *bbss_open(const char *path, int threads, char *err, int errlen) {
    FILE *f = fopen(path, "rb"); (void)threads;
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return NULL; }
    fclose(f); return calloc(1, sizeof(H));
}
EXP int bbss_run(void *h, const int64_t *ids, int n, float *out, char *err, int errlen) {
    int i; (void)ids; if (!h || n <= 0) { snprintf(err, (size_t)errlen, "bad args"); return 1; }
    if (((H *)h)->stop) return 3;
    for (i = 0; i < n; i++) out[i] = 0.99f;
    return 0;
}
EXP void bbss_interrupt(void *h) { if (h) ((H *)h)->stop = 1; }
EXP void bbss_clear_interrupt(void *h) { if (h) ((H *)h)->stop = 0; }
EXP void bbss_close(void *h) { free(h); }
