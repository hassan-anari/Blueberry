/* PH06-I-QA01 (QA-owned): independent native host for the reviewed bb_subtitle.dll (subtitle@1, module ABI 1).
 * Written from include/bbf/bbf_module.h and contracts/v1/native/bbf_interop_v1.h only (frozen headers, unmodified);
 * shares no code with engines/subtitle/harness. Built with MSVC (second compiler; the module is MinGW-built).
 *
 *   qa_sub_host native DLL PKGROOT CASES OUT              native ABI / lifecycle / cancel / concurrency / memory (N*)
 *   qa_sub_host plan   DLL PKGROOT CASES OUT PLAN.tsv     executes a request plan written by qa_cases.py
 *   qa_sub_host one    DLL PKGROOT CASES OUT ID MODE REQ NPATHS PATHS   one request (child process for isolation)
 *   qa_sub_host probe  DLL PKGROOT REQ OUTPNG             one render_preview (package-manager scenarios)
 * All paths are UTF-8 (wmain + wide Win32 APIs). Output: OUT/results.tsv, OUT/results/<id>.json, OUT/native.txt. */
#define WIN32_LEAN_AND_MEAN
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h"   /* bbf_root_kind only */
#include "bbf_interop_v1.h"

/* ------------------------------------------------------------------ utf-8 <-> wide, files */
static wchar_t *W(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    return w;
}
static char *U(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = (char *)malloc((size_t)(n > 0 ? n : 1));
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else s[0] = 0;
    return s;
}
static FILE *uopen(const char *p, const char *m) { wchar_t *a = W(p), *b = W(m); FILE *f = _wfopen(a, b); free(a); free(b); return f; }
static int uexists(const char *p) { wchar_t *w = W(p); DWORD a = GetFileAttributesW(w); free(w); return a != INVALID_FILE_ATTRIBUTES; }
static void uremove(const char *p) { wchar_t *w = W(p); DeleteFileW(w); free(w); }
static void umkdir(const char *p) { wchar_t *w = W(p); CreateDirectoryW(w, NULL); free(w); }
static char *slurp(const char *p, size_t *n) {
    FILE *f = uopen(p, "rb"); if (!f) return NULL;
    size_t cap = 1 << 16, len = 0; char *b = (char *)malloc(cap + 1); size_t k;
    while ((k = fread(b + len, 1, cap - len, f)) > 0) { len += k; if (len == cap) { cap *= 2; b = (char *)realloc(b, cap + 1); } }
    fclose(f); b[len] = 0; if (n) *n = len; return b;
}
static int spit(const char *p, const char *d, size_t n) { FILE *f = uopen(p, "wb"); if (!f) return -1; size_t w = fwrite(d, 1, n, f); fclose(f); return w == n ? 0 : -1; }
static int same_file(const char *a, const char *b) {
    size_t na, nb; char *x = slurp(a, &na), *y = slurp(b, &nb);
    int r = x && y && na == nb && !memcmp(x, y, na); free(x); free(y); return r;
}
static int count_parts(const char *dir) {   /* *.part temp files left behind in dir */
    char pat[2048]; snprintf(pat, sizeof pat, "%s\\*.part", dir);
    wchar_t *w = W(pat); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(w, &fd); free(w);
    int n = 0; if (h == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileW(h, &fd)); FindClose(h); return n;
}
static double now_ms(void) { static LARGE_INTEGER f; LARGE_INTEGER c; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }

/* ------------------------------------------------------------------ process resources */
typedef struct pres { double priv_mb, ws_mb, peak_ws_mb; DWORD handles; int threads; } pres;
static pres res_now(void) {
    pres r; memset(&r, 0, sizeof r);
    PROCESS_MEMORY_COUNTERS_EX pm; memset(&pm, 0, sizeof pm); pm.cb = sizeof pm;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm);
    r.priv_mb = pm.PrivateUsage / 1048576.0; r.ws_mb = pm.WorkingSetSize / 1048576.0; r.peak_ws_mb = pm.PeakWorkingSetSize / 1048576.0;
    GetProcessHandleCount(GetCurrentProcess(), &r.handles);
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 te; te.dwSize = sizeof te; DWORD pid = GetCurrentProcessId();
    if (s != INVALID_HANDLE_VALUE) { if (Thread32First(s, &te)) do if (te.th32OwnerProcessID == pid) r.threads++; while (Thread32Next(s, &te)); CloseHandle(s); }
    return r;
}

/* ------------------------------------------------------------------ report */
static FILE *g_nat; static int g_pass, g_fail, g_info;
static void rec(const char *kind, const char *id, const char *what, const char *fmt, ...) {
    char d[2048]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-5s %s — %s\n", kind, id, what, d); fflush(stdout);
    if (g_nat) { fprintf(g_nat, "%s %-5s %s — %s\n", kind, id, what, d); fflush(g_nat); }
    if (!strcmp(kind, "PASS")) g_pass++; else if (!strcmp(kind, "FAIL")) g_fail++; else g_info++;
}
#define CHECK(id, cond, what, ...) rec((cond) ? "PASS" : "FAIL", id, what, __VA_ARGS__)

/* ------------------------------------------------------------------ host api + module */
static char g_pkgroot[2048], g_tmp[2048], g_out[2048], g_cases[2048], g_in[2048];
static volatile LONG g_logs, g_logs_warn;
static FILE *g_log;
static CRITICAL_SECTION g_loglock;
static void h_log(int level, const char *mod, const char *msg) {
    InterlockedIncrement(&g_logs); if (level >= 2) InterlockedIncrement(&g_logs_warn);
    EnterCriticalSection(&g_loglock); if (g_log) { fprintf(g_log, "[%d] %s: %s\n", level, mod ? mod : "?", msg ? msg : ""); fflush(g_log); } LeaveCriticalSection(&g_loglock);
}
static const void *h_require(const char *m, const char *c, bbf_module_inst **p) { (void)m; (void)c; if (p) *p = NULL; return NULL; }
static const char *h_path(int k) { return k == BBF_ROOT_PACKAGES ? g_pkgroot : k == BBF_ROOT_TEMP || k == BBF_ROOT_CACHE ? g_tmp : g_out; }
static const char *h_locale(void) { return "fa"; }
static int h_net(void) { return 0; }
static bbf_host_api g_host;

typedef struct mod { HMODULE h; const bbf_module_desc *d; bbf_module_inst *m; const bbf_engine_v1 *e; } mod;
static int mod_load(mod *x, const char *dll, char *err, size_t ec) {
    memset(x, 0, sizeof *x);
    wchar_t *w = W(dll); x->h = LoadLibraryExW(w, NULL, LOAD_WITH_ALTERED_SEARCH_PATH); free(w);
    if (!x->h) { snprintf(err, ec, "LoadLibrary failed (%lu)", GetLastError()); return -1; }
    bbf_module_entry_fn f = (bbf_module_entry_fn)(void *)GetProcAddress(x->h, BBF_MODULE_ENTRY_SYMBOL);
    if (!f) { snprintf(err, ec, "no bbf_module_entry"); return -1; }
    x->d = f(BBF_MODULE_ABI);
    if (!x->d) { snprintf(err, ec, "entry refused host ABI"); return -1; }
    return 0;
}
static int mod_create(mod *x, char *err, size_t ec) {
    int rc = x->d->create(&g_host, "", &x->m, err, ec);
    if (rc) return rc;
    x->e = (const bbf_engine_v1 *)x->d->query(x->m, BBF_CAP_SUBTITLE_V1);
    return x->e ? 0 : -99;
}
static void mod_unload(mod *x) { if (x->m) x->d->destroy(x->m); x->m = NULL; if (x->h) FreeLibrary(x->h); x->h = NULL; }

/* ------------------------------------------------------------------ request execution */
typedef struct cb { volatile int cancel; char stage_trigger[32]; int nstages; char stages[512]; double t_cancel; } cb;
static void report(void *user, double f, const char *stage) {
    cb *c = (cb *)user; (void)f;
    if (stage && strlen(c->stages) + strlen(stage) + 2 < sizeof c->stages) { if (c->stages[0]) strcat(c->stages, ","); strcat(c->stages, stage); }
    c->nstages++;
    if (c->stage_trigger[0] && stage && !strcmp(stage, c->stage_trigger) && !c->cancel) { c->cancel = 1; c->t_cancel = now_ms(); }
}
static void subst(const char *in, char *out, size_t cap) {   /* {OUT} {IN} {OUTW} */
    char outw[2048]; snprintf(outw, sizeof outw, "%s", g_out); for (char *p = outw; *p; p++) if (*p == '/') *p = '\\';
    size_t n = 0; out[0] = 0;
    while (*in && n + 1 < cap) {
        const char *rep = NULL; size_t sk = 0;
        if (!strncmp(in, "{OUTW}", 6)) { rep = outw; sk = 6; } else if (!strncmp(in, "{OUT}", 5)) { rep = g_out; sk = 5; } else if (!strncmp(in, "{IN}", 4)) { rep = g_in; sk = 4; }
        if (rep) { size_t l = strlen(rep); if (n + l + 1 >= cap) break; memcpy(out + n, rep, l); n += l; in += sk; }
        else out[n++] = *in++;
    }
    out[n] = 0;
    for (char *p = out; *p; p++) if (*p == '/' && strncmp(out, "\\\\", 2)) *p = '\\';
}
static const char *status_of(const char *json, char *buf, size_t cap) {
    const char *p = json ? strstr(json, "\"status\":\"") : NULL; buf[0] = 0;
    if (!p) return buf; p += 10; size_t i = 0; while (p[i] && p[i] != '"' && i + 1 < cap) { buf[i] = p[i]; i++; } buf[i] = 0; return buf;
}
typedef struct runres { int rc; double ms; int aw_held, aw_after; char *json; int file_exists; int parts; char stages[512]; double cancel_lat; } runres;
static void exec_req(mod *x, const char *req, const char *paths_tok, int npaths, const char *mode, runres *r) {
    memset(r, 0, sizeof *r);
    char pbuf[8][2048]; const char *pp[8]; int np = 0;
    if (paths_tok && *paths_tok) {
        char tmp[8192]; snprintf(tmp, sizeof tmp, "%s", paths_tok);
        char *ctx = NULL;
        for (char *t = strtok_s(tmp, "|", &ctx); t && np < 8; t = strtok_s(NULL, "|", &ctx)) {
            if (!strcmp(t, "<NULL>")) { pp[np++] = NULL; continue; }
            subst(t, pbuf[np], sizeof pbuf[np]); pp[np] = pbuf[np]; np++;
        }
    }
    cb c; memset(&c, 0, sizeof c);
    bbf_progress pr; pr.user = &c; pr.report = report; pr.cancel = &c.cancel;
    if (!strncmp(mode, "cancel_at:", 10)) snprintf(c.stage_trigger, sizeof c.stage_trigger, "%s", mode + 10);
    if (!strcmp(mode, "cancel_pre")) c.cancel = 1;
    char err[512] = ""; char *out = NULL;
    double t0 = now_ms();
    r->rc = x->e->run(x->m, req, np ? pp : NULL, npaths, &pr, &out, err, sizeof err);
    r->ms = now_ms() - t0;
    if (c.t_cancel > 0) r->cancel_lat = now_ms() - c.t_cancel;
    r->aw_held = x->d->active_work(x->m);
    if (out) { r->json = _strdup(out); x->e->free_mem(out); }
    r->aw_after = x->d->active_work(x->m);
    r->file_exists = (np >= 1 && pp[0]) ? uexists(pp[0]) : -1;
    if (np >= 1 && pp[0]) { char d[2048]; snprintf(d, sizeof d, "%s", pp[0]); char *s = strrchr(d, '\\'); if (s) { *s = 0; r->parts = count_parts(d); } }
    snprintf(r->stages, sizeof r->stages, "%s", c.stages);
}

/* JSON string escaper for results.tsv (raw result goes to its own file) */
static void write_result(FILE *tsv, const char *id, runres *r, const char *note) {
    char st[64]; status_of(r->json, st, sizeof st);
    fprintf(tsv, "%s\t%d\t%s\t%.3f\t%d\t%d\t%d\t%d\t%s\t%.3f\t%s\n", id, r->rc, st[0] ? st : "-", r->ms, r->aw_held, r->aw_after, r->file_exists, r->parts,
            r->stages[0] ? r->stages : "-", r->cancel_lat, note ? note : "-");
    fflush(tsv);
    char p[2048]; snprintf(p, sizeof p, "%s\\results\\%s.json", g_out, id);
    if (r->json) spit(p, r->json, strlen(r->json));
}

/* ------------------------------------------------------------------ plan */
static wchar_t g_selfw[2048];
static int run_isolated(const char *dll, const char *id, const char *mode, const char *req, const char *np, const char *paths, FILE *tsv) {
    char cmd[16384];
    char *self = U(g_selfw);
    snprintf(cmd, sizeof cmd, "\"%s\" one \"%s\" \"%s\" \"%s\" \"%s\" \"%s\" run \"%s\" %s \"%s\"", self, dll, g_pkgroot, g_cases, g_out, id, req, np, paths && *paths ? paths : "-");
    free(self);
    wchar_t *wc = W(cmd);
    STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si; memset(&pi, 0, sizeof pi);
    double t0 = now_ms();
    if (!CreateProcessW(NULL, wc, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { free(wc); fprintf(tsv, "%s\t-98\tSPAWN_FAILED\t0\t0\t0\t-1\t0\t-\t0\tspawn\n", id); return -1; }
    free(wc);
    DWORD w = WaitForSingleObject(pi.hProcess, 120000);
    PROCESS_MEMORY_COUNTERS pmc; memset(&pmc, 0, sizeof pmc); pmc.cb = sizeof pmc; GetProcessMemoryInfo(pi.hProcess, &pmc, sizeof pmc);
    DWORD code = 0; char note[256];
    if (w == WAIT_TIMEOUT) { TerminateProcess(pi.hProcess, 0xDEAD); WaitForSingleObject(pi.hProcess, 10000); snprintf(note, sizeof note, "child timeout 120 s (killed); peak_ws_mb=%.1f", pmc.PeakWorkingSetSize / 1048576.0); }
    else { GetExitCodeProcess(pi.hProcess, &code); snprintf(note, sizeof note, "child exit 0x%08lx; peak_ws_mb=%.1f", (unsigned long)code, pmc.PeakWorkingSetSize / 1048576.0); }
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    double ms = now_ms() - t0;
    char p[2048]; snprintf(p, sizeof p, "%s\\results\\%s.child.tsv", g_out, id);
    size_t n = 0; char *line = slurp(p, &n);
    if (w != WAIT_TIMEOUT && code == 0 && line && n) { while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0; fprintf(tsv, "%s;%s\n", line, note); }
    else fprintf(tsv, "%s\t%d\t%s\t%.3f\t-1\t-1\t-1\t-1\t-\t0\t%s\n", id, w == WAIT_TIMEOUT ? -97 : -96, w == WAIT_TIMEOUT ? "HOST_TIMEOUT" : "HOST_CRASH", ms, note);
    fflush(tsv); free(line);
    return 0;
}
static int cmd_plan(const char *dll, const char *plan) {
    char err[512]; mod x;
    if (mod_load(&x, dll, err, sizeof err) || mod_create(&x, err, sizeof err)) { fprintf(stderr, "load/create: %s\n", err); return 2; }
    char tp[2048]; snprintf(tp, sizeof tp, "%s\\results.tsv", g_out);
    FILE *tsv = uopen(tp, "ab");
    size_t n = 0; char *pl = slurp(plan, &n); if (!pl) { fprintf(stderr, "no plan\n"); return 2; }
    int cnt = 0;
    for (char *line = pl, *next; line && *line; line = next) {
        next = strchr(line, '\n'); if (next) *next++ = 0;
        if (*line && line[strlen(line) - 1] == '\r') line[strlen(line) - 1] = 0;
        char *f[5] = {0}; int k = 0; char *s = line; f[k++] = s;
        while (*s && k < 5) { if (*s == '\t') { *s = 0; f[k++] = s + 1; } s++; }
        if (k < 4) continue;
        const char *id = f[0], *mode = f[1], *rq = f[2], *np = f[3], *paths = k > 4 ? f[4] : "";
        char rp[2048]; snprintf(rp, sizeof rp, "%s\\%s", g_cases, rq); for (char *q = rp; *q; q++) if (*q == '/') *q = '\\';
        if (!strcmp(mode, "isolate")) { run_isolated(dll, id, mode, rp, np, paths, tsv); cnt++; continue; }
        size_t rl = 0; char *req = slurp(rp, &rl); if (!req) { fprintf(tsv, "%s\t-98\tNO_REQUEST\t0\t0\t0\t-1\t0\t-\t0\t-\n", id); continue; }
        runres r; exec_req(&x, req, paths, atoi(np), mode, &r);
        if (!strcmp(mode, "twice")) {
            /* determinism: identical second run; output copied aside and compared */
            char first[2048] = "", copy[2048] = "";
            if (r.file_exists == 1) { char pb[2048], p0[2048]; snprintf(p0, sizeof p0, "%s", paths); char *bar = strchr(p0, '|'); if (bar) *bar = 0; subst(p0, pb, sizeof pb); snprintf(first, sizeof first, "%s", pb); snprintf(copy, sizeof copy, "%s.first", pb);
                wchar_t *a = W(first), *b = W(copy); CopyFileW(a, b, FALSE); free(a); free(b); }
            runres r2; exec_req(&x, req, paths, atoi(np), "run", &r2);
            char note[128]; snprintf(note, sizeof note, "twice:result_identical=%d,file_identical=%d", r.json && r2.json && !strcmp(r.json, r2.json), first[0] ? same_file(first, copy) : -1);
            write_result(tsv, id, &r2, note); free(r.json); free(r2.json);
        } else { write_result(tsv, id, &r, NULL); free(r.json); }
        free(req); cnt++;
    }
    fclose(tsv); free(pl);
    int aw = x.d->active_work(x.m);
    mod_unload(&x);
    printf("plan %s: %d requests, active_work at end %d\n", plan, cnt, aw);
    return 0;
}
static int cmd_one(const char *dll, const char *id, const char *mode, const char *rq, const char *np, const char *paths) {
    char err[512]; mod x;
    if (mod_load(&x, dll, err, sizeof err) || mod_create(&x, err, sizeof err)) { fprintf(stderr, "load/create: %s\n", err); return 2; }
    size_t rl = 0; char *req = slurp(rq, &rl); if (!req) return 3;
    runres r; exec_req(&x, req, strcmp(paths, "-") ? paths : "", atoi(np), mode, &r);
    pres m = res_now();
    char p[2048]; snprintf(p, sizeof p, "%s\\results\\%s.child.tsv", g_out, id);
    FILE *t = uopen(p, "wb"); char note[200]; snprintf(note, sizeof note, "isolated: peak_ws_mb_self=%.1f", m.peak_ws_mb);
    write_result(t, id, &r, note); fclose(t);
    free(r.json); free(req); mod_unload(&x);
    return 0;
}
static int cmd_probe(const char *dll, const char *rq, const char *png) {
    char err[512]; mod x;
    if (mod_load(&x, dll, err, sizeof err)) { printf("PROBE load_failed %s\n", err); return 2; }
    if (mod_create(&x, err, sizeof err)) { printf("PROBE create_failed %s\n", err); return 2; }
    size_t rl = 0; char *req = slurp(rq, &rl); if (!req) { printf("PROBE no_request\n"); return 3; }
    const char *pp[1] = {png}; char *out = NULL; char e2[512] = "";
    uremove(png);
    int rc = x.e->run(x.m, req, pp, 1, NULL, &out, e2, sizeof e2);
    char st[64]; status_of(out, st, sizeof st);
    char dllpath[2048]; { wchar_t wb[2048]; GetModuleFileNameW(x.h, wb, 2048); char *u = U(wb); snprintf(dllpath, sizeof dllpath, "%s", u); free(u); }
    printf("PROBE rc=%d status=%s file=%d module=%s msg=%s\n", rc, st, uexists(png), dllpath, e2);
    if (out) { char p[2048]; snprintf(p, sizeof p, "%s.result.json", png); spit(p, out, strlen(out)); x.e->free_mem(out); }
    free(req); mod_unload(&x);
    return rc == BBF_OK ? 0 : 1;
}

/* ------------------------------------------------------------------ native suite */
static char *case_req(const char *id) { char p[2048]; snprintf(p, sizeof p, "%s\\requests\\%s.json", g_cases, id); return slurp(p, NULL); }
typedef struct thr_arg { mod *x; const char *req; char path[2048]; int iters; int rc_bad; int done; volatile int *cancel; int rc_last; double ms; } thr_arg;
static unsigned __stdcall thr_preview(void *p) {
    thr_arg *a = (thr_arg *)p;
    for (int i = 0; i < a->iters; i++) {
        const char *pp[1] = {a->path}; char *out = NULL; char err[256];
        cb c; memset(&c, 0, sizeof c); bbf_progress pr; pr.user = &c; pr.report = report; pr.cancel = a->cancel ? a->cancel : &c.cancel;
        double t0 = now_ms();
        int rc = a->x->e->run(a->x->m, a->req, a->req && strstr(a->req, "\"operation\":\"compose\"") ? NULL : pp, a->req && strstr(a->req, "\"operation\":\"compose\"") ? 0 : 1, &pr, &out, err, sizeof err);
        a->ms = now_ms() - t0;
        a->rc_last = rc; if (rc && !a->cancel) a->rc_bad++;
        if (out) a->x->e->free_mem(out);
    }
    a->done = 1;
    return 0;
}
static unsigned __stdcall thr_cancel_all(void *p) { thr_arg *a = (thr_arg *)p; Sleep((DWORD)a->iters); a->ms = now_ms(); a->x->d->cancel_all(a->x->m); return 0; }

static void native_suite(const char *dll) {
    char err[512] = ""; mod x;
    pres r0 = res_now();
    /* N01 */
    {
        int ok = !mod_load(&x, dll, err, sizeof err);
        bbf_module_entry_fn f = ok ? (bbf_module_entry_fn)(void *)GetProcAddress(x.h, BBF_MODULE_ENTRY_SYMBOL) : NULL;
        int refuse = f && !f(0) && !f(2) && !f(0xFFFFFFFFu);
        const bbf_module_desc *d = x.d;
        CHECK("N01", ok && refuse && d && d->abi == BBF_MODULE_ABI && d->size >= BBF_MODULE_DESC_MIN_SIZE && d->size == sizeof(bbf_module_desc) && !strcmp(d->id, "bb.subtitle") &&
              !strcmp(d->version, getenv("QA_ENGINE_VERSION") ? getenv("QA_ENGINE_VERSION") : "1.0.0") /* PH06-I-QA02: QA_ENGINE_VERSION */ && !strcmp(d->provides, "subtitle@1") && d->requires_caps && !strcmp(d->requires_caps, "") && d->core_api_min == 1 && d->core_api_max == 1 &&
              d->create && d->destroy && d->query && d->active_work && d->cancel_all && d->resources,
              "entry/descriptor: ABI 1 only, size, id, version, provides, core 1..1, all functions", "load=%d refuse(0|2|~0)=%d abi=%u size=%u (MSVC sizeof %zu, min %zu) id=%s version=%s provides=%s requires='%s'",
              ok, refuse, d ? d->abi : 0, d ? d->size : 0, sizeof(bbf_module_desc), (size_t)BBF_MODULE_DESC_MIN_SIZE, d ? d->id : "", d ? d->version : "", d ? d->provides : "", d && d->requires_caps ? d->requires_caps : "(null)");
        if (!ok) return;
    }
    /* N02/N03 create negotiation */
    {
        bbf_host_api h2 = g_host; h2.abi = 2; bbf_module_inst *m = NULL; char e[256] = "";
        int a = x.d->create(&h2, "", &m, e, sizeof e);
        bbf_host_api h3 = g_host; h3.size = 8; int b = x.d->create(&h3, "", &m, e, sizeof e);
        bbf_host_api h4 = g_host; h4.core_api = 2; int c = x.d->create(&h4, "", &m, e, sizeof e);
        int dd = x.d->create(&g_host, "", NULL, e, sizeof e);
        int ok = mod_create(&x, err, sizeof err);
        bbf_module_inst *m2 = NULL; int f = x.d->create(&g_host, "", &m2, e, sizeof e);
        CHECK("N02", a == BBF_E_INCOMPATIBLE && b == BBF_E_INCOMPATIBLE && c == BBF_E_INCOMPATIBLE && dd == BBF_E_ARG && ok == 0 && f == BBF_E_STATE && m2 == NULL,
              "create(): host ABI 2 / short host table / core API 2 / NULL out refused; valid create; second instance refused", "abi2=%d short=%d core2=%d nullout=%d create=%d second=%d (%s)", a, b, c, dd, ok, f, e);
        const bbf_engine_v1 *t = x.e;
        CHECK("N03", t && t->abi == BBF_INTEROP_ABI && t->size >= BBF_ENGINE_V1_MIN_SIZE && t->size == sizeof(bbf_engine_v1) && t->describe && t->run && t->free_mem &&
              !x.d->query(x.m, "asr@1") && !x.d->query(x.m, "subtitle@2") && !x.d->query(x.m, "render@1") && !x.d->query(x.m, NULL),
              "query(): subtitle@1 table abi/size (BBF_ENGINE_V1_MIN_SIZE) and functions; other capabilities NULL", "abi=%u size=%u min=%zu sizeof=%zu", t ? t->abi : 0, t ? t->size : 0,
              (size_t)BBF_ENGINE_V1_MIN_SIZE, sizeof(bbf_engine_v1));
    }
    /* N04 describe */
    {
        char *j = NULL; int rc = x.e->describe(x.m, &j); int aw = x.d->active_work(x.m);
        bbf_mod_resources mr; memset(&mr, 0, sizeof mr); mr.abi = 1; mr.size = sizeof mr; x.d->resources(x.m, &mr);
        char p[2048]; snprintf(p, sizeof p, "%s\\describe.json", g_out); if (j) spit(p, j, strlen(j));
        x.e->free_mem(j);
        int aw2 = x.d->active_work(x.m); int rcn = x.e->describe(x.m, NULL); char *j2 = (char *)1; int rcm = x.e->describe(NULL, &j2);
        CHECK("N04", rc == BBF_OK && j && aw == 1 && aw2 == 0 && mr.open_handles == 1 && mr.bytes_reserved > 0 && mr.worker_threads == 0 && rcn == BBF_E_ARG && rcm == BBF_E_ARG && j2 == NULL,
              "describe(): owned result counted in active_work/resources until free_mem; NULL arguments refused", "rc=%d held aw=%d open_handles=%d bytes=%llu threads=%d after free aw=%d null-out=%d null-inst=%d (out cleared=%d)",
              rc, aw, mr.open_handles, (unsigned long long)mr.bytes_reserved, mr.worker_threads, aw2, rcn, rcm, j2 == NULL);
    }
    char *rq_base = case_req("R01_base"), *rq_comp = case_req("C01_news"), *rq_long = case_req("C34_30000_words"), *rq_srt = case_req("X_srt_base");
    char *rq_imp = case_req("I01_utf8");
    char o1[2048], o2[2048]; snprintf(o1, sizeof o1, "%s\\n_base.png", g_out); snprintf(o2, sizeof o2, "%s\\n_base2.png", g_out);
    /* N05 run argument errors */
    {
        char *out = (char *)1; char e[256]; const char *pp[1] = {o1};
        int a = x.e->run(x.m, NULL, pp, 1, NULL, &out, e, sizeof e); int a_out = out == NULL;
        int b = x.e->run(x.m, rq_base, pp, 1, NULL, NULL, e, sizeof e);
        out = (char *)1; int c = x.e->run(x.m, rq_base, pp, -1, NULL, &out, e, sizeof e);
        out = (char *)1; int d = x.e->run(x.m, rq_base, NULL, 1, NULL, &out, e, sizeof e);
        int fake[64]; memset(fake, 0, sizeof fake); out = (char *)1; int f = x.e->run((bbf_module_inst *)fake, rq_base, pp, 1, NULL, &out, e, sizeof e);
        out = NULL; int g = x.e->run(x.m, rq_base, pp, 1, NULL, &out, NULL, 0); if (out) x.e->free_mem(out);
        CHECK("N05", a == BBF_E_ARG && a_out && b == BBF_E_ARG && c == BBF_E_ARG && d == BBF_E_ARG && f == BBF_E_STATE && g == BBF_OK && x.d->active_work(x.m) == 0,
              "run(): NULL request / NULL out / negative or NULL paths / foreign instance refused; NULL err buffer accepted", "null-req=%d (out cleared=%d) null-out=%d npaths<0=%d paths-NULL=%d foreign=%d err-NULL=%d", a, a_out, b, c, d, f, g);
    }
    /* N06 free_mem misuse, N07 destroy with held results */
    {
        char *a = NULL, *b = NULL, e[256]; const char *pp[1] = {o1};
        x.e->run(x.m, rq_base, pp, 1, NULL, &a, e, sizeof e); x.e->describe(x.m, &b);
        int held = x.d->active_work(x.m);
        bbf_mod_resources mr; memset(&mr, 0, sizeof mr); mr.abi = 1; mr.size = sizeof mr; x.d->resources(x.m, &mr);
        char *foreign = (char *)malloc(32); strcpy(foreign, "not the module's");
        x.e->free_mem(NULL); x.e->free_mem(foreign); int after_bad = x.d->active_work(x.m);
        x.d->destroy(x.m);   /* must be refused: results held */
        char *c = NULL; int rc_after = x.e->run(x.m, rq_base, pp, 1, NULL, &c, e, sizeof e); if (c) x.e->free_mem(c);
        x.e->free_mem(a); x.e->free_mem(a); x.e->free_mem(b);
        int fin = x.d->active_work(x.m);
        free(foreign);
        CHECK("N06", held == 2 && mr.open_handles == 2 && after_bad == 2 && fin == 0, "free_mem(NULL / foreign / double) ignored; accounting exact",
              "held=%d open_handles=%d bytes=%llu after bad frees=%d final=%d", held, mr.open_handles, (unsigned long long)mr.bytes_reserved, after_bad, fin);
        CHECK("N07", rc_after == BBF_OK, "destroy() with unreleased results is refused and the instance stays usable", "run after refused destroy rc=%d", rc_after);
    }
    /* N08 progress stages + cancel at each stage */
    {
        const char *ops[5][3] = {{"R01_base", "{OUT}/n_c_prev.png", "1"}, {"C01_news", "", "0"}, {"X_srt_base", "{OUT}/n_c.srt", "1"}, {"X_vtt_base", "{OUT}/n_c.vtt", "1"}, {"I01_utf8", "{IN}/i01_utf8.srt", "1"}};
        for (int k = 0; k < 5; k++) {
            char *rq = case_req(ops[k][0]); runres r; exec_req(&x, rq, ops[k][1], atoi(ops[k][2]), "run", &r); free(r.json);
            char stages[512]; snprintf(stages, sizeof stages, "%s", r.stages);
            char all[1024] = ""; int okall = r.rc == BBF_OK;
            char tmp[512]; snprintf(tmp, sizeof tmp, "%s", stages);
            char *ctx = NULL;
            for (char *s = strtok_s(tmp, ",", &ctx); s; s = strtok_s(NULL, ",", &ctx)) {
                char mode[64]; snprintf(mode, sizeof mode, "cancel_at:%s", s);
                { char fp0[2048]; subst(ops[k][1], fp0, sizeof fp0); if (k != 1 && k != 4) uremove(fp0); }   /* no stale output from the previous run */
                runres rc; exec_req(&x, rq, ops[k][1], atoi(ops[k][2]), mode, &rc);
                char st[64]; status_of(rc.json, st, sizeof st);
                int okk = (rc.rc == BBF_CANCELLED && !strcmp(st, "BBF_CANCELLED") && rc.parts == 0 && (k == 1 || k == 4 || rc.file_exists == 0)) || (rc.rc == BBF_OK && !strcmp(s, "done"));
                okall &= okk;
                char seg[160]; snprintf(seg, sizeof seg, "%s%s->%s(file=%d,part=%d,%.1fms)", all[0] ? " " : "", s, st, rc.file_exists, rc.parts, rc.cancel_lat);
                if (strlen(all) + strlen(seg) < sizeof all) strcat(all, seg);
                free(rc.json);
                char fp[2048]; subst(ops[k][1], fp, sizeof fp); if (k != 1 && k != 4) uremove(fp);
            }
            { char fp0[2048]; subst(ops[k][1], fp0, sizeof fp0); if (k != 1 && k != 4) uremove(fp0); }
            runres rp; exec_req(&x, rq, ops[k][1], atoi(ops[k][2]), "cancel_pre", &rp); char st[64]; status_of(rp.json, st, sizeof st);
            okall &= rp.rc == BBF_CANCELLED && rp.parts == 0;
            char id[8]; snprintf(id, sizeof id, "N08%c", 'a' + k);
            CHECK(id, okall, "progress stages reported; host cancel flag at every stage -> BBF_CANCELLED, nothing under the final name, no temp left",
                  "%s stages=[%s] %s | preset flag -> %s", ops[k][0], stages, all, st);
            free(rp.json); free(rq);
        }
    }
    /* N09 cancel_all (epoch) and deadline during long work */
    {
        thr_arg ca; memset(&ca, 0, sizeof ca); ca.x = &x; ca.iters = 30;
        HANDLE th = (HANDLE)_beginthreadex(NULL, 0, thr_cancel_all, &ca, 0, NULL);
        char *out = NULL, e[256]; double t0 = now_ms(); int rc = x.e->run(x.m, rq_long, NULL, 0, NULL, &out, e, sizeof e); double t1 = now_ms();
        WaitForSingleObject(th, INFINITE); CloseHandle(th);
        char st[64]; status_of(out, st, sizeof st); if (out) x.e->free_mem(out);
        /* baseline duration */
        out = NULL; double b0 = now_ms(); int rb = x.e->run(x.m, rq_long, NULL, 0, NULL, &out, e, sizeof e); double b1 = now_ms(); if (out) x.e->free_mem(out);
        rec(rc == BBF_CANCELLED ? "PASS" : (rb == BBF_OK && b1 - b0 < 60 ? "INFO" : "FAIL"), "N09a", "cancel_all() from another thread during a 30 000-word compose",
            "rc=%d %s, returned %.1f ms after cancel_all (call %.1f ms; uncancelled compose %.1f ms rc=%d)", rc, st, t1 - ca.ms, t1 - t0, b1 - b0, rb);
        /* heavy preview + cancel_all: does rendering observe the epoch? */
        char *heavy = case_req("N_heavy_preview");
        char hp[2048]; snprintf(hp, sizeof hp, "%s\\n_heavy.png", g_out); const char *pp[1] = {hp};
        out = NULL; double h0 = now_ms(); int rh = x.e->run(x.m, heavy, pp, 1, NULL, &out, e, sizeof e); double h1 = now_ms(); if (out) x.e->free_mem(out);
        memset(&ca, 0, sizeof ca); ca.x = &x; ca.iters = (int)((h1 - h0) / 3 > 1 ? (h1 - h0) / 3 : 1);
        uremove(hp);   /* the uncancelled render above left its output: start without it */
        th = (HANDLE)_beginthreadex(NULL, 0, thr_cancel_all, &ca, 0, NULL);
        out = NULL; double c0 = now_ms(); int rcc = x.e->run(x.m, heavy, pp, 1, NULL, &out, e, sizeof e); double c1 = now_ms();
        WaitForSingleObject(th, INFINITE); CloseHandle(th); status_of(out, st, sizeof st); if (out) x.e->free_mem(out);
        rec(rcc == BBF_CANCELLED && c1 - ca.ms < 100 ? "PASS" : "INFO", "N09b", "cancel_all() during a 4096x4096 preview (rendering phase)",
            "uncancelled %.1f ms rc=%d; with cancel_all at +%d ms: rc=%d %s, returned %.1f ms after cancel_all (call %.1f ms), file=%d", h1 - h0, rh, ca.iters, rcc, st, c1 - ca.ms, c1 - c0, uexists(hp));
        uremove(hp);
        /* deadlines */
        char *dl = case_req("B11_preview_deadline_1ms");
        out = NULL; double d0 = now_ms(); int rd = x.e->run(x.m, dl, pp, 1, NULL, &out, e, sizeof e); double d1 = now_ms(); status_of(out, st, sizeof st); if (out) x.e->free_mem(out);
        CHECK("N09c", rd == BBF_E_TIMEOUT && !uexists(hp) && count_parts(g_out) == 0, "deadline_ms=1 on a 4096x4096 preview -> BBF_E_TIMEOUT, no output",
              "rc=%d %s after %.1f ms (deadline overshoot %.1f ms; uncancelled render %.1f ms)", rd, st, d1 - d0, d1 - d0 - 1, h1 - h0);
        char *dl2 = case_req("N_long_deadline5");
        out = NULL; d0 = now_ms(); rd = x.e->run(x.m, dl2, NULL, 0, NULL, &out, e, sizeof e); d1 = now_ms(); status_of(out, st, sizeof st); if (out) x.e->free_mem(out);
        CHECK("N09d", rd == BBF_E_TIMEOUT, "deadline_ms=5 on a 30 000-word compose -> BBF_E_TIMEOUT", "rc=%d %s after %.1f ms", rd, st, d1 - d0);
        free(heavy); free(dl); free(dl2);
    }
    /* N10 concurrency: 4 host threads, different requests, results identical to serial */
    {
        const char *ids[4] = {"R01_base", "T_alpha_orange", "T_wrap_1920x1080_center", "M_bb.karaoke_1500000"};
        char *rq[4]; char serial[4][2048]; thr_arg ta[4]; HANDLE th[4]; int ok = 1;
        for (int i = 0; i < 4; i++) {
            rq[i] = case_req(ids[i]); snprintf(serial[i], sizeof serial[i], "%s\\n_ser_%d.png", g_out, i);
            const char *pp[1] = {serial[i]}; char *out = NULL, e[256]; int rc = x.e->run(x.m, rq[i], pp, 1, NULL, &out, e, sizeof e); if (out) x.e->free_mem(out); ok &= rc == 0;
        }
        pres before = res_now(); double t0 = now_ms();
        for (int i = 0; i < 4; i++) { memset(&ta[i], 0, sizeof ta[i]); ta[i].x = &x; ta[i].req = rq[i]; ta[i].iters = 15; snprintf(ta[i].path, sizeof ta[i].path, "%s\\n_par_%d.png", g_out, i);
            th[i] = (HANDLE)_beginthreadex(NULL, 0, thr_preview, &ta[i], 0, NULL); }
        WaitForMultipleObjects(4, th, TRUE, INFINITE); double t1 = now_ms();
        int same = 0, bad = 0; for (int i = 0; i < 4; i++) { CloseHandle(th[i]); bad += ta[i].rc_bad; same += same_file(serial[i], ta[i].path); }
        pres after = res_now();
        CHECK("N10", ok && bad == 0 && same == 4 && x.d->active_work(x.m) == 0, "4 host threads x 15 previews of different documents: all OK, bytes identical to serial renders",
              "errors=%d identical=%d/4 wall %.0f ms (60 renders); active_work=%d; threads %d->%d", bad, same, t1 - t0, x.d->active_work(x.m), before.threads, after.threads);
        /* one call cancelled by its own flag while others run */
        volatile int myflag = 1; thr_arg tc; memset(&tc, 0, sizeof tc); tc.x = &x; tc.req = rq[1]; tc.iters = 1; tc.cancel = &myflag; snprintf(tc.path, sizeof tc.path, "%s\\n_canc.png", g_out);
        for (int i = 0; i < 4; i++) { memset(&ta[i], 0, sizeof ta[i]); ta[i].x = &x; ta[i].req = rq[i]; ta[i].iters = 3; snprintf(ta[i].path, sizeof ta[i].path, "%s\\n_par_%d.png", g_out, i);
            th[i] = (HANDLE)_beginthreadex(NULL, 0, thr_preview, &ta[i], 0, NULL); }
        HANDLE hc = (HANDLE)_beginthreadex(NULL, 0, thr_preview, &tc, 0, NULL);
        WaitForMultipleObjects(4, th, TRUE, INFINITE); WaitForSingleObject(hc, INFINITE); CloseHandle(hc);
        bad = 0; same = 0; for (int i = 0; i < 4; i++) { CloseHandle(th[i]); bad += ta[i].rc_bad; same += same_file(serial[i], ta[i].path); }
        CHECK("N11", bad == 0 && same == 4 && tc.rc_last == BBF_CANCELLED && !uexists(tc.path), "a cancelled call does not affect concurrent calls", "others errors=%d identical=%d/4; cancelled rc=%d file=%d", bad, same, tc.rc_last, uexists(tc.path));
        /* cancel_all during concurrent work, then new work proceeds */
        for (int i = 0; i < 4; i++) { memset(&ta[i], 0, sizeof ta[i]); ta[i].x = &x; ta[i].req = rq_long; ta[i].iters = 1; th[i] = (HANDLE)_beginthreadex(NULL, 0, thr_preview, &ta[i], 0, NULL); }
        Sleep(20); x.d->cancel_all(x.m);
        WaitForMultipleObjects(4, th, TRUE, INFINITE);
        int canc = 0; for (int i = 0; i < 4; i++) { CloseHandle(th[i]); canc += ta[i].rc_last == BBF_CANCELLED; }
        char *out = NULL, e[256]; const char *pp[1] = {o2}; int after_rc = x.e->run(x.m, rq_base, pp, 1, NULL, &out, e, sizeof e); if (out) x.e->free_mem(out);
        CHECK("N12", canc >= 1 && after_rc == BBF_OK && x.d->active_work(x.m) == 0, "cancel_all() cancels the calls in flight; calls started afterwards run normally",
              "cancelled %d/4 in-flight composes; next call rc=%d; active_work=%d", canc, after_rc, x.d->active_work(x.m));
        for (int i = 0; i < 4; i++) free(rq[i]);
    }
    /* N13 resources during calls, no module threads */
    {
        pres a = res_now(); char *out = NULL, e[256]; const char *pp[1] = {o1};
        for (int i = 0; i < 5; i++) { x.e->run(x.m, rq_base, pp, 1, NULL, &out, e, sizeof e); if (out) x.e->free_mem(out); out = NULL; }
        pres b = res_now();
        bbf_mod_resources mr; memset(&mr, 0, sizeof mr); mr.abi = 1; mr.size = sizeof mr; x.d->resources(x.m, &mr);
        CHECK("N13", mr.worker_threads == 0 && mr.open_handles == 0 && mr.bytes_reserved == 0 && b.threads == a.threads, "no module-owned threads; idle resources report zero",
              "threads %d->%d resources{threads=%d handles=%d bytes=%llu rendering=%d}", a.threads, b.threads, mr.worker_threads, mr.open_handles, (unsigned long long)mr.bytes_reserved, mr.rendering);
    }
    /* N14 memory: 200 previews in one instance */
    {
        char *out = NULL, e[256]; const char *pp[1] = {o1}; pres m20 = res_now(), m200; double tsum = 0, tmax = 0;
        for (int i = 0; i < 200; i++) {
            double t0 = now_ms(); x.e->run(x.m, rq_base, pp, 1, NULL, &out, e, sizeof e); double dt = now_ms() - t0; tsum += dt; if (dt > tmax) tmax = dt;
            if (out) x.e->free_mem(out); out = NULL;
            if (i == 19) m20 = res_now();
        }
        m200 = res_now();
        CHECK("N14", m200.priv_mb - m20.priv_mb < 4.0 && m200.handles <= m20.handles + 2, "200 previews (1080x1920) in one instance: private bytes and handles plateau",
              "private %.2f MB (after 20) -> %.2f MB (after 200); handles %lu -> %lu; mean %.1f ms max %.1f ms", m20.priv_mb, m200.priv_mb, m20.handles, m200.handles, tsum / 200, tmax);
    }
    int aw_end = x.d->active_work(x.m);
    mod_unload(&x);
    wchar_t *wn = W(dll); wchar_t *base = wcsrchr(wn, L'\\'); HMODULE still = GetModuleHandleW(base ? base + 1 : wn); free(wn);
    CHECK("N15", aw_end == 0 && still == NULL, "destroy + FreeLibrary: module image unmapped", "active_work before destroy=%d, GetModuleHandle after FreeLibrary=%p", aw_end, (void *)still);
    /* N16 25 load/create/compose/preview/export/import/destroy/unload cycles */
    {
        pres a = res_now(), b; int bad = 0, same = 1; char ref[2048]; snprintf(ref, sizeof ref, "%s\\n_cycle_ref.png", g_out);
        for (int i = 0; i < 25; i++) {
            mod y; if (mod_load(&y, dll, err, sizeof err) || mod_create(&y, err, sizeof err)) { bad++; break; }
            char *out = NULL, e[256];
            const char *pp[1] = {o1}; if (y.e->run(y.m, rq_base, pp, 1, NULL, &out, e, sizeof e)) bad++; if (out) y.e->free_mem(out); out = NULL;
            if (y.e->run(y.m, rq_comp, NULL, 0, NULL, &out, e, sizeof e)) bad++; if (out) y.e->free_mem(out); out = NULL;
            char sp[2048]; snprintf(sp, sizeof sp, "%s\\n_cycle.srt", g_out); const char *ps[1] = {sp};
            if (y.e->run(y.m, rq_srt, ps, 1, NULL, &out, e, sizeof e)) bad++; if (out) y.e->free_mem(out); out = NULL;
            char ip[2048]; snprintf(ip, sizeof ip, "%s\\i01_utf8.srt", g_in); const char *pi2[1] = {ip};
            if (y.e->run(y.m, rq_imp, pi2, 1, NULL, &out, e, sizeof e)) bad++; if (out) y.e->free_mem(out); out = NULL;
            if (i == 0) { wchar_t *s1 = W(o1), *s2 = W(ref); CopyFileW(s1, s2, FALSE); free(s1); free(s2); } else same &= same_file(o1, ref);
            if (y.d->active_work(y.m)) bad++;
            mod_unload(&y);
            if (i == 4) a = res_now();
        }
        b = res_now();
        CHECK("N16", bad == 0 && same && b.priv_mb - a.priv_mb < 3.0 && b.handles <= a.handles + 4 && b.threads <= a.threads, "25 load/create/compose/preview/export/import/destroy/FreeLibrary cycles",
              "failures=%d identical frames=%d; after 5 cycles private %.2f MB handles %lu threads %d -> after 25: %.2f MB, %lu, %d (process start %.2f MB)", bad, same,
              a.priv_mb, a.handles, a.threads, b.priv_mb, b.handles, b.threads, r0.priv_mb);
    }
    free(rq_base); free(rq_comp); free(rq_long); free(rq_srt); free(rq_imp);
}

/* ------------------------------------------------------------------ bench (latency distribution, reported only) */
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static void bench(const char *dll) {
    char err[512]; mod x; double tl0 = now_ms();
    if (mod_load(&x, dll, err, sizeof err) || mod_create(&x, err, sizeof err)) { rec("FAIL", "L00", "bench load", "%s", err); return; }
    double tl = now_ms() - tl0;
    struct { const char *id, *path; int np, n; } B[] = {{"R01_base", "{OUT}/b_r01.png", 1, 60}, {"T_wrap_1920x1080_bottom_center", "{OUT}/b_land.png", 1, 60}, {"M_bb.karaoke_1500000", "{OUT}/b_kar.png", 1, 60},
        {"M_bb.neon-glow_1500000", "{OUT}/b_neon.png", 1, 30}, {"C01_news", "", 0, 100}, {"C34_30000_words", "", 0, 5}, {"X_ass_base", "{OUT}/b.ass", 1, 100}, {"I01_utf8", "{IN}/i01_utf8.srt", 1, 100}};
    pres p0 = res_now();
    for (size_t k = 0; k < sizeof B / sizeof B[0]; k++) {
        char *rq = case_req(B[k].id); double *t = (double *)malloc(sizeof(double) * (size_t)B[k].n); double cold = 0;
        for (int i = 0; i < B[k].n; i++) { runres r; exec_req(&x, rq, B[k].path, B[k].np, "run", &r); t[i] = r.ms; if (i == 0) cold = r.ms; free(r.json); }
        qsort(t, (size_t)B[k].n, sizeof(double), cmp_d);
        double s = 0; for (int i = 1; i < B[k].n; i++) s += t[i];
        rec("INFO", "L01", B[k].id, "n=%d first %.2f ms; sorted: p50 %.2f p95 %.2f max %.2f ms; mean(excl. first) %.2f ms", B[k].n, cold, t[B[k].n / 2], t[(int)(B[k].n * 0.95)], t[B[k].n - 1], s / (B[k].n - 1));
        free(t); free(rq);
    }
    pres p1 = res_now();
    rec("INFO", "L02", "module load+create and process memory", "load+create %.2f ms; private %.2f -> %.2f MB, peak WS %.2f MB, threads %d", tl, p0.priv_mb, p1.priv_mb, p1.peak_ws_mb, p1.threads);
    mod_unload(&x);
}

int wmain(int argc, wchar_t **wargv) {
    SetConsoleOutputCP(CP_UTF8);
    InitializeCriticalSection(&g_loglock);
    GetModuleFileNameW(NULL, g_selfw, 2048);
    char **argv = (char **)calloc((size_t)argc + 1, sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = U(wargv[i]);
    if (argc < 3) { fprintf(stderr, "usage: see header\n"); return 2; }
    const char *cmd = argv[1], *dll = argv[2];
    memset(&g_host, 0, sizeof g_host);
    g_host.abi = BBF_MODULE_ABI; g_host.size = sizeof g_host; g_host.core_api = 1; g_host.log = h_log; g_host.require = h_require; g_host.path = h_path;
    g_host.locale = h_locale; g_host.network_available = h_net;
    if (!strcmp(cmd, "probe") && argc >= 6) {
        snprintf(g_pkgroot, sizeof g_pkgroot, "%s", argv[3]); GetTempPathA(sizeof g_tmp, g_tmp); snprintf(g_out, sizeof g_out, "%s", g_tmp);
        return cmd_probe(dll, argv[4], argv[5]);
    }
    if (argc < 6) { fprintf(stderr, "usage\n"); return 2; }
    snprintf(g_pkgroot, sizeof g_pkgroot, "%s", argv[3]); snprintf(g_cases, sizeof g_cases, "%s", argv[4]); snprintf(g_out, sizeof g_out, "%s", argv[5]);
    snprintf(g_in, sizeof g_in, "%s\\inputs", g_cases); snprintf(g_tmp, sizeof g_tmp, "%s\\tmp", g_out);
    umkdir(g_out); umkdir(g_tmp); { char p[2048]; snprintf(p, sizeof p, "%s\\results", g_out); umkdir(p); snprintf(p, sizeof p, "%s\\k", g_out); umkdir(p); snprintf(p, sizeof p, "%s\\k2", g_out); umkdir(p); snprintf(p, sizeof p, "%s\\d", g_out); umkdir(p); /* PH06-I-QA02 delta outputs */
      snprintf(p, sizeof p, "%s\\adir.png", g_out); umkdir(p); }
    { char p[2048]; snprintf(p, sizeof p, "%s\\host_log.txt", g_out); g_log = uopen(p, "ab"); }
    int rc = 0;
    if (!strcmp(cmd, "native")) {
        char p[2048]; snprintf(p, sizeof p, "%s\\native.txt", g_out); g_nat = uopen(p, "wb");
        native_suite(dll); bench(dll);
        printf("native: %d PASS, %d FAIL, %d INFO; host log lines %ld (warnings %ld)\n", g_pass, g_fail, g_info, g_logs, g_logs_warn);
        if (g_nat) { fprintf(g_nat, "native: %d PASS, %d FAIL, %d INFO; host log lines %ld (warnings %ld)\n", g_pass, g_fail, g_info, g_logs, g_logs_warn); fclose(g_nat); }
        rc = g_fail ? 1 : 0;
    } else if (!strcmp(cmd, "plan") && argc >= 7) rc = cmd_plan(dll, argv[6]);
    else if (!strcmp(cmd, "one") && argc >= 11) rc = cmd_one(dll, argv[6], argv[7], argv[8], argv[9], argv[10]);
    else { fprintf(stderr, "bad command\n"); rc = 2; }
    if (g_log) fclose(g_log);
    return rc;
}
