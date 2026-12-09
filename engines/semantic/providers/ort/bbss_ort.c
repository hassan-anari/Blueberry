/* TB-016 bounded comparison ONLY: ShenavaSanj-v1.0 provider plugin on ONNX Runtime CPU (PH06-J01 J6).
 * Implements the same component-private "bbss" ABI 2 as the Tract plugin, so the host, tokenizer, windows, inputs and
 * scoring are identical and the runtime is the only variable. NOT a shipped component and not a selected runtime:
 * F07 keeps Tract INT8 provisional until the owner decides (RUNTIME_COMPARISON.md).
 *
 * onnxruntime.dll is loaded at bbss_open() from the plugin's own directory (or BBSS_ORT_DLL) and released at
 * bbss_close(), so unload behaviour can be measured. Session: CPU EP, intra-op = threads, inter-op = 1, sequential
 * execution, graph optimisation ORT_ENABLE_ALL (ORT default), no profiling, no telemetry calls.
 * Interrupt: OrtApi::RunOptionsSetTerminate on the in-flight run (any thread). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define BBSS_EXPORT __declspec(dllexport)
#else
#include <dlfcn.h>
#define BBSS_EXPORT __attribute__((visibility("default")))
#endif
#include "onnxruntime_c_api.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    void *lib;
    const OrtApi *api;
    OrtEnv *env;
    OrtSession *sess;
    OrtSessionOptions *so;
    OrtMemoryInfo *mem;
    OrtRunOptions *ro;
#ifdef _WIN32
    CRITICAL_SECTION mu;
#endif
    volatile int stop;
    char ver[64];
} H;

static char g_info[160] = "bb_sem_ort 0.1.0 (onnxruntime, not loaded)";

static void set_err(char *err, int len, const char *msg) {
    if (!err || len <= 0) return;
    snprintf(err, (size_t)len, "%s", msg);
}
static int ort_fail(H *h, OrtStatus *st, char *err, int len, const char *what) {
    char b[600];
    if (!st) return 0;
    snprintf(b, sizeof b, "%s: %s", what, h->api->GetErrorMessage(st));
    h->api->ReleaseStatus(st);
    set_err(err, len, b);
    return 1;
}

static void *load_ort(char *err, int len) {
    const char *env = getenv("BBSS_ORT_DLL");
#ifdef _WIN32
    wchar_t self[2048], path[2100]; HMODULE me = NULL; void *lib; wchar_t *s;
    if (env && *env) {
        int n = MultiByteToWideChar(CP_UTF8, 0, env, -1, path, 2100);
        if (n <= 0) { set_err(err, len, "bad BBSS_ORT_DLL"); return NULL; }
    } else {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)&load_ort, &me);
        GetModuleFileNameW(me, self, 2048);
        s = wcsrchr(self, L'\\'); if (s) s[1] = 0; else self[0] = 0;
        _snwprintf(path, 2100, L"%sonnxruntime.dll", self);
    }
    lib = (void *)LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!lib) { char b[128]; snprintf(b, sizeof b, "onnxruntime.dll not loadable (error %lu)", (unsigned long)GetLastError()); set_err(err, len, b); }
    return lib;
#else
    void *lib = dlopen(env && *env ? env : "libonnxruntime.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) set_err(err, len, dlerror());
    return lib;
#endif
}
static void *sym(void *lib, const char *n) {
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, n);
#else
    return dlsym(lib, n);
#endif
}
static void unload_ort(void *lib) {
#ifdef _WIN32
    if (lib) FreeLibrary((HMODULE)lib);
#else
    if (lib) dlclose(lib);
#endif
}

BBSS_EXPORT int bbss_abi_version(void) { return 2; }
BBSS_EXPORT const char *bbss_info(void) { return g_info; }

BBSS_EXPORT void bbss_close(void *hv);

BBSS_EXPORT void *bbss_open(const char *path, int threads, char *err, int errlen) {
    typedef const OrtApiBase *(ORT_API_CALL *base_fn)(void);
    H *h; base_fn gb; const OrtApiBase *base;
    if (!path) { set_err(err, errlen, "null path"); return NULL; }
    h = (H *)calloc(1, sizeof *h);
    if (!h) { set_err(err, errlen, "out of memory"); return NULL; }
#ifdef _WIN32
    InitializeCriticalSection(&h->mu);
#endif
    h->lib = load_ort(err, errlen);
    if (!h->lib) { bbss_close(h); return NULL; }
    gb = (base_fn)sym(h->lib, "OrtGetApiBase");
    if (!gb || !(base = gb())) { set_err(err, errlen, "OrtGetApiBase missing"); bbss_close(h); return NULL; }
    h->api = base->GetApi(ORT_API_VERSION);
    if (!h->api) { set_err(err, errlen, "onnxruntime does not provide the compiled ORT_API_VERSION"); bbss_close(h); return NULL; }
    snprintf(h->ver, sizeof h->ver, "%s", base->GetVersionString());
    snprintf(g_info, sizeof g_info, "bb_sem_ort 0.1.0 (onnxruntime %s, CPU EP)", h->ver);
    if (ort_fail(h, h->api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "bbsem", &h->env), err, errlen, "CreateEnv") ||
        ort_fail(h, h->api->CreateSessionOptions(&h->so), err, errlen, "CreateSessionOptions") ||
        ort_fail(h, h->api->SetIntraOpNumThreads(h->so, threads > 0 ? threads : 1), err, errlen, "SetIntraOpNumThreads") ||
        ort_fail(h, h->api->SetInterOpNumThreads(h->so, 1), err, errlen, "SetInterOpNumThreads") ||
        ort_fail(h, h->api->SetSessionExecutionMode(h->so, ORT_SEQUENTIAL), err, errlen, "SetSessionExecutionMode") ||
        ort_fail(h, h->api->SetSessionGraphOptimizationLevel(h->so, ORT_ENABLE_ALL), err, errlen, "SetSessionGraphOptimizationLevel")) {
        bbss_close(h); return NULL;
    }
    {
#ifdef _WIN32
        wchar_t wp[4096];
        if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, 4096) <= 0) { set_err(err, errlen, "bad path"); bbss_close(h); return NULL; }
        if (ort_fail(h, h->api->CreateSession(h->env, wp, h->so, &h->sess), err, errlen, "CreateSession")) { bbss_close(h); return NULL; }
#else
        if (ort_fail(h, h->api->CreateSession(h->env, path, h->so, &h->sess), err, errlen, "CreateSession")) { bbss_close(h); return NULL; }
#endif
    }
    if (ort_fail(h, h->api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &h->mem), err, errlen, "CreateCpuMemoryInfo")) { bbss_close(h); return NULL; }
    return h;
}

BBSS_EXPORT int bbss_run(void *hv, const int64_t *ids, int n, float *out, char *err, int errlen) {
    H *h = (H *)hv; int rc = 0, i;
    int64_t shape[2]; int64_t *mask = NULL, *tt = NULL, *idc = NULL;
    OrtValue *in[3] = {NULL, NULL, NULL}, *o = NULL; OrtRunOptions *ro = NULL;
    const char *names[3] = {"input_ids", "attention_mask", "token_type_ids"}, *onames[1] = {"scores"};
    float *res = NULL; OrtTensorTypeAndShapeInfo *info = NULL; size_t cnt = 0;
    if (!h || !ids || !out || n <= 0 || n > 512) { set_err(err, errlen, "bad arguments"); return 1; }
    if (h->stop) { set_err(err, errlen, "interrupted"); return 3; }
    shape[0] = 1; shape[1] = n;
    mask = (int64_t *)malloc(sizeof(int64_t) * (size_t)n); tt = (int64_t *)calloc((size_t)n, sizeof(int64_t)); idc = (int64_t *)malloc(sizeof(int64_t) * (size_t)n);
    if (!mask || !tt || !idc) { set_err(err, errlen, "out of memory"); rc = 2; goto done; }
    for (i = 0; i < n; i++) { mask[i] = 1; idc[i] = ids[i]; }
    if (ort_fail(h, h->api->CreateTensorWithDataAsOrtValue(h->mem, idc, sizeof(int64_t) * (size_t)n, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[0]), err, errlen, "tensor") ||
        ort_fail(h, h->api->CreateTensorWithDataAsOrtValue(h->mem, mask, sizeof(int64_t) * (size_t)n, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[1]), err, errlen, "tensor") ||
        ort_fail(h, h->api->CreateTensorWithDataAsOrtValue(h->mem, tt, sizeof(int64_t) * (size_t)n, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[2]), err, errlen, "tensor") ||
        ort_fail(h, h->api->CreateRunOptions(&ro), err, errlen, "CreateRunOptions")) { rc = 2; goto done; }
#ifdef _WIN32
    EnterCriticalSection(&h->mu); h->ro = ro; LeaveCriticalSection(&h->mu);
#else
    h->ro = ro;
#endif
    if (h->stop) { OrtStatus *ts = h->api->RunOptionsSetTerminate(ro); if (ts) h->api->ReleaseStatus(ts); }
    {
        OrtStatus *st = h->api->Run(h->sess, ro, names, (const OrtValue *const *)in, 3, onames, 1, &o);
#ifdef _WIN32
        EnterCriticalSection(&h->mu); h->ro = NULL; LeaveCriticalSection(&h->mu);
#else
        h->ro = NULL;
#endif
        if (st) {
            if (h->stop) { h->api->ReleaseStatus(st); set_err(err, errlen, "interrupted"); rc = 3; goto done; }
            ort_fail(h, st, err, errlen, "Run"); rc = 2; goto done;
        }
    }
    if (ort_fail(h, h->api->GetTensorMutableData(o, (void **)&res), err, errlen, "GetTensorMutableData") ||
        ort_fail(h, h->api->GetTensorTypeAndShape(o, &info), err, errlen, "GetTensorTypeAndShape") ||
        ort_fail(h, h->api->GetTensorShapeElementCount(info, &cnt), err, errlen, "GetTensorShapeElementCount")) { rc = 2; goto done; }
    if (cnt < (size_t)n) { set_err(err, errlen, "model returned fewer scores than tokens"); rc = 2; goto done; }
    memcpy(out, res, sizeof(float) * (size_t)n);
done:
    if (info) h->api->ReleaseTensorTypeAndShapeInfo(info);
    if (o) h->api->ReleaseValue(o);
    for (i = 0; i < 3; i++) if (in[i]) h->api->ReleaseValue(in[i]);
    if (ro) h->api->ReleaseRunOptions(ro);
    free(mask); free(tt); free(idc);
    return rc;
}

BBSS_EXPORT void bbss_interrupt(void *hv) {
    H *h = (H *)hv; if (!h) return;
    h->stop = 1;
#ifdef _WIN32
    EnterCriticalSection(&h->mu);
    if (h->ro) { OrtStatus *ts = h->api->RunOptionsSetTerminate(h->ro); if (ts) h->api->ReleaseStatus(ts); }
    LeaveCriticalSection(&h->mu);
#else
    if (h->ro) { OrtStatus *ts = h->api->RunOptionsSetTerminate(h->ro); if (ts) h->api->ReleaseStatus(ts); }
#endif
}
BBSS_EXPORT void bbss_clear_interrupt(void *hv) { H *h = (H *)hv; if (h) h->stop = 0; }

BBSS_EXPORT void bbss_close(void *hv) {
    H *h = (H *)hv; if (!h) return;
    if (h->api) {
        if (h->mem) h->api->ReleaseMemoryInfo(h->mem);
        if (h->sess) h->api->ReleaseSession(h->sess);
        if (h->so) h->api->ReleaseSessionOptions(h->so);
        if (h->env) h->api->ReleaseEnv(h->env);
    }
    unload_ort(h->lib);
#ifdef _WIN32
    DeleteCriticalSection(&h->mu);
#endif
    free(h);
}
