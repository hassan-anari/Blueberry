/* PH06-J-MODEL01 — bounded ONNX Runtime memory diagnosis probe (ENGINEERING/CI ONLY; not a product binary, not part of
 * the component). Measures, in a fresh process per mode, where the peak working set of a model load comes from and
 * whether memory left after unload is retained by the allocator or lost.
 *
 *   ort_mem_probe ORT_LIBRARY MODEL_FILE MODE THREADS OUT.json
 *   ort_mem_probe ORT_LIBRARY MODEL_FILE cycles THREADS OUT.json N
 *
 * MODE (one per process; the result is a JSON object with the memory counters at each stage):
 *   copy            = the current ABI-3 handoff: whole file read into a private buffer (the verified bytes), then
 *                     CreateSessionFromArray; buffer freed after the session exists
 *   copy-noprepack  = copy + session config session.disable_prepacking=1 (loaded-memory option; perf cost measured by bench)
 *   path            = CreateSession(path) — INFORMATIONAL ONLY: the runtime re-opens the file, so it does NOT meet the
 *                     exact-verified-bytes rule (F10) and is never proposed as the product handoff
 *   ortfmt-direct   = MODEL_FILE is an ORT-format model; verified bytes held in memory for the session lifetime with
 *                     session.use_ort_model_bytes_directly=1 and session.use_ort_model_bytes_for_initializers=1 (no
 *                     runtime copy of the weights; meets F10 because the session runs on the verified bytes)
 *   cycles          = N x (load library, copy handoff, one run, release session/env, unload library); after each
 *                     cycle the private bytes are recorded before and after asking the allocator to return free memory
 *                     (Windows: HeapCompact on every process heap; glibc: malloc_trim(0)) to separate allocator retention
 *                     from growth, and again after a 1 s settle (deferred runtime thread/teardown work).
 *   cycles-pinned   = the same, but the runtime library stays mapped for the whole process (Foundation unload_policy
 *                     "process"); only the session/env are released per cycle.
 * Session settings equal providers/ort/bbss_ort.c (CPU EP, intra-op = THREADS, inter-op 1, sequential, ORT_ENABLE_ALL).
 * The library is loaded by absolute path given on the command line (CI passes the pinned bundle copy). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#define _GNU_SOURCE
#include <dlfcn.h>
#include <time.h>
#include <malloc.h>
#endif
#include "onnxruntime_c_api.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { double ws, priv, peak_ws, peak_priv; } mem;
static void memnow(mem *m) {
    memset(m, 0, sizeof *m);
#ifdef _WIN32
    { PROCESS_MEMORY_COUNTERS_EX p; memset(&p, 0, sizeof p); p.cb = sizeof p;
      if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&p, sizeof p)) {
          m->ws = p.WorkingSetSize / 1048576.0; m->priv = p.PrivateUsage / 1048576.0;
          m->peak_ws = p.PeakWorkingSetSize / 1048576.0; m->peak_priv = p.PeakPagefileUsage / 1048576.0; } }
#else
    { FILE *f = fopen("/proc/self/status", "r"); char l[256]; unsigned long long v;
      if (!f) return;
      while (fgets(l, sizeof l, f)) {
          if (sscanf(l, "VmRSS: %llu", &v) == 1) m->ws = v / 1024.0;
          else if (sscanf(l, "VmHWM: %llu", &v) == 1) m->peak_ws = v / 1024.0;
          else if (sscanf(l, "RssAnon: %llu", &v) == 1) m->priv = v / 1024.0;
      }
      fclose(f); m->peak_priv = -1; }
#endif
}
static void settle(void) {
#ifdef _WIN32
    Sleep(1000);
#else
    { struct timespec t = {1, 0}; nanosleep(&t, NULL); }
#endif
}
static void trim(void) {
#ifdef _WIN32
    HANDLE hs[256]; DWORD n = GetProcessHeaps(256, hs), i;
    for (i = 0; i < n && i < 256; i++) HeapCompact(hs[i], 0);
#else
    malloc_trim(0);
#endif
}
static void *lib_open(const char *p) {
#ifdef _WIN32
    wchar_t w[4096]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 4096);
    return (void *)LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
    return dlopen(p, RTLD_NOW | RTLD_LOCAL);
#endif
}
static void *lib_sym(void *l, const char *n) {
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)l, n);
#else
    return dlsym(l, n);
#endif
}
static void lib_close(void *l) {
#ifdef _WIN32
    FreeLibrary((HMODULE)l);
#else
    dlclose(l);
#endif
}
static char *read_all(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); char *b; long s;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); s = ftell(f); fseek(f, 0, SEEK_SET);
    b = (char *)malloc(s > 0 ? (size_t)s : 1);
    if (b && fread(b, 1, (size_t)s, f) != (size_t)s) { free(b); b = NULL; }
    fclose(f); *n = (size_t)s;
    return b;
}

typedef const OrtApiBase *(ORT_API_CALL *base_fn)(void);
#define CK(x) do { OrtStatus *s_ = (x); if (s_) { fprintf(stderr, "ORT: %s (%s)\n", a->GetErrorMessage(s_), #x); a->ReleaseStatus(s_); return 2; } } while (0)

static FILE *out;
static void stage(const char *name, int first) {
    mem m; memnow(&m);
    fprintf(out, "%s\"%s\":{\"ws_mib\":%.1f,\"private_mib\":%.1f,\"peak_ws_mib\":%.1f,\"peak_private_mib\":%.1f}", first ? "" : ",", name, m.ws, m.priv, m.peak_ws, m.peak_priv);
    printf("%-22s ws %7.1f  private %7.1f  peak_ws %7.1f  peak_private %7.1f MiB\n", name, m.ws, m.priv, m.peak_ws, m.peak_priv);
}

static int one_run(const OrtApi *a, OrtSession *s) {
    int64_t ids[64], mask[64], tt[64], shape[2] = {1, 64}; int i; OrtMemoryInfo *mi; OrtValue *in[3] = {0}, *o = NULL;
    const char *names[3] = {"input_ids", "attention_mask", "token_type_ids"}, *on[1] = {"scores"};
    for (i = 0; i < 64; i++) { ids[i] = i == 0 ? 2 : i == 63 ? 3 : 1000 + 37 * i; mask[i] = 1; tt[i] = 0; }
    CK(a->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mi));
    CK(a->CreateTensorWithDataAsOrtValue(mi, ids, sizeof ids, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[0]));
    CK(a->CreateTensorWithDataAsOrtValue(mi, mask, sizeof mask, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[1]));
    CK(a->CreateTensorWithDataAsOrtValue(mi, tt, sizeof tt, shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[2]));
    CK(a->Run(s, NULL, names, (const OrtValue *const *)in, 3, on, 1, &o));
    a->ReleaseValue(o); for (i = 0; i < 3; i++) a->ReleaseValue(in[i]); a->ReleaseMemoryInfo(mi);
    return 0;
}

static int session(const OrtApi *a, const char *model, const char *mode, int threads, int record) {
    OrtEnv *env; OrtSessionOptions *so; OrtSession *s = NULL; char *buf = NULL; size_t n = 0; int direct = !strcmp(mode, "ortfmt-direct");
    CK(a->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "probe", &env));
    CK(a->CreateSessionOptions(&so));
    CK(a->SetIntraOpNumThreads(so, threads)); CK(a->SetInterOpNumThreads(so, 1));
    CK(a->SetSessionExecutionMode(so, ORT_SEQUENTIAL)); CK(a->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL));
    if (!strcmp(mode, "copy-noprepack")) CK(a->AddSessionConfigEntry(so, "session.disable_prepacking", "1"));
    if (direct) { CK(a->AddSessionConfigEntry(so, "session.use_ort_model_bytes_directly", "1"));
                  CK(a->AddSessionConfigEntry(so, "session.use_ort_model_bytes_for_initializers", "1")); }
    if (!strcmp(mode, "path")) {
#ifdef _WIN32
        wchar_t w[4096]; MultiByteToWideChar(CP_UTF8, 0, model, -1, w, 4096);
        CK(a->CreateSession(env, w, so, &s));
#else
        CK(a->CreateSession(env, model, so, &s));
#endif
        if (record) stage("session_created", 0);
    } else {
        if (!(buf = read_all(model, &n))) { fprintf(stderr, "cannot read %s\n", model); return 3; }
        if (record) stage("bytes_in_memory", 0);
        CK(a->CreateSessionFromArray(env, buf, n, so, &s));
        if (record) stage("session_created", 0);
        if (!direct) { free(buf); buf = NULL; }
        if (record) stage("handoff_buffer_released", 0);
    }
    if (one_run(a, s)) return 2;
    if (record) stage("after_first_run", 0);
    a->ReleaseSession(s); a->ReleaseSessionOptions(so); a->ReleaseEnv(env);
    free(buf);
    if (record) stage("after_release", 0);
    return 0;
}

int main(int argc, char **argv) {
    void *lib; base_fn gb; const OrtApi *a; const char *mode; int threads, rc = 0, i, n;
    if (argc < 6) { fprintf(stderr, "usage: ort_mem_probe ORT_LIBRARY MODEL MODE THREADS OUT.json [N]\n"); return 1; }
    mode = argv[3]; threads = atoi(argv[4]);
    if (!(out = fopen(argv[5], "wb"))) return 1;
    { const char *b = argv[2], *q; for (q = argv[2]; *q; q++) if (*q == '/' || *q == '\\') b = q + 1;   /* base name only: no path in JSON */
      fprintf(out, "{\"mode\":\"%s\",\"threads\":%d,\"model\":\"%s\",\"stages\":{", mode, threads, b); }
    stage("start", 1);
    if (strncmp(mode, "cycles", 6)) {
        if (!(lib = lib_open(argv[1])) || !(gb = (base_fn)lib_sym(lib, "OrtGetApiBase")) || !(a = gb()->GetApi(ORT_API_VERSION))) { fprintf(stderr, "cannot load %s\n", argv[1]); return 1; }
        stage("runtime_loaded", 0);
        rc = session(a, argv[2], mode, threads, 1);
        trim(); stage("after_allocator_trim", 0);
        fprintf(out, "},\"rc\":%d}\n", rc);
    } else {
        int pinned = !strcmp(mode, "cycles-pinned");
        n = argc > 6 ? atoi(argv[6]) : 20;
        lib = NULL;
        fprintf(out, "},\"cycles\":[");
        for (i = 0; i < n && !rc; i++) {
            mem m1, m2, m3;
            if (!lib && (!(lib = lib_open(argv[1])) || !(gb = (base_fn)lib_sym(lib, "OrtGetApiBase")) || !(a = gb()->GetApi(ORT_API_VERSION)))) { rc = 1; break; }
            rc = session(a, argv[2], "copy", threads, 0);
            if (!pinned) { lib_close(lib); lib = NULL; }
            memnow(&m1); trim(); memnow(&m2); settle(); trim(); memnow(&m3);
            fprintf(out, "%s{\"cycle\":%d,\"private_mib\":%.1f,\"private_after_trim_mib\":%.1f,\"private_after_1s_mib\":%.1f,\"ws_mib\":%.1f}", i ? "," : "", i + 1, m1.priv, m2.priv, m3.priv, m1.ws);
            printf("cycle %3d private %7.1f MiB  after trim %7.1f  after 1 s %7.1f MiB\n", i + 1, m1.priv, m2.priv, m3.priv);
        }
        if (lib) lib_close(lib);
        fprintf(out, "],\"pinned\":%d,\"rc\":%d}\n", pinned, rc);
    }
    fclose(out);
    return rc;
}
