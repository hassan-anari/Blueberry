/* PH05-M-QA01 — independent native test host for the reviewed bb_director.dll (director@1 through bbf_engine_v1).
 * QA-owned. Written for this review (not derived from engines/director/tests), compiled with MSVC (cl /std:c11 /W4)
 * against the FROZEN headers only: include/bbf/bbf_module.h and contracts/v1/native/bbf_interop_v1.h. The engine is
 * loaded from the exact canonical package payload (bb.director-0.5.0.zip, archive ae6cd525…), never rebuilt.
 * PH05-M02 targeted validation copy: retargeted to bb.director-0.5.2.zip (archive 8b0d47e2…, run 48372999699) and asset
 * packs 1.0.1; every retargeted literal is listed in docs/development/phase05/agents/M-DIRECTOR/CORRECTIONS.md (C-02).
 *
 *   qa_dir_host suite  DLL PKGDIR FIXTURES OUT     one-line results (PASS|FAIL|INFO id — details) + OUT/results.jsonl,
 *                                                  every engine result JSON in OUT/res/, every rendered PNG in OUT/img/
 *   qa_dir_host cycles DLL PKGDIR OUT N            N LoadLibrary/create/run/destroy/FreeLibrary cycles (resources)
 *
 * PKGDIR is passed to create() as package_dir (the engine indexes PKGDIR/../.. and PKGDIR/packs for asset packs). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <process.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wchar.h>
#include "bbf/bbf_module.h"
#include "bbf_interop_v1.h"

/* compile-time layout of the frozen structs on MSVC x64 (the DLL was built with MinGW-w64 gcc: same C ABI) */
_Static_assert(sizeof(void *) == 8, "x64 only");
_Static_assert(sizeof(bbf_engine_v1) == 32, "bbf_engine_v1 x64 size");
_Static_assert(offsetof(bbf_engine_v1, run) == 16, "run offset");
_Static_assert(sizeof(bbf_progress) == 24, "bbf_progress");
_Static_assert(sizeof(bbf_host_api) == 56, "bbf_host_api");
_Static_assert(sizeof(bbf_mod_resources) == 32, "bbf_mod_resources");
_Static_assert(sizeof(bbf_module_desc) == 96, "bbf_module_desc");
_Static_assert(offsetof(bbf_module_desc, resources) == 88, "resources offset");

static FILE *g_jl; static int g_pass, g_fail, g_info; static char g_out[600];
static void rec(const char *id, const char *st, const char *fmt, ...) {
    char d[3000], e[6200]; va_list ap; size_t i, j = 0;
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-5s %s\n", st, id, d); fflush(stdout);
    for (i = 0; d[i] && j + 8 < sizeof e; i++) {
        unsigned char c = (unsigned char)d[i];
        if (c == '"' || c == '\\') { e[j++] = '\\'; e[j++] = (char)c; }
        else if (c < 0x20) { j += (size_t)snprintf(e + j, sizeof e - j, "\\u%04x", c); }
        else e[j++] = (char)c;
    }
    e[j] = 0;
    if (g_jl) { fprintf(g_jl, "{\"id\":\"%s\",\"status\":\"%s\",\"details\":\"%s\"}\n", id, st, e); fflush(g_jl); }
    if (!strcmp(st, "PASS")) g_pass++; else if (!strcmp(st, "FAIL")) g_fail++; else g_info++;
}
#define CHECK(id, cond, ...) rec(id, (cond) ? "PASS" : "FAIL", __VA_ARGS__)

static double now_ms(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
typedef struct { double priv_mb, ws_mb, peak_ws_mb; DWORD handles; int threads; } procmem;
static int thread_count(void) {
    DWORD pid = GetCurrentProcessId(); int n = 0; THREADENTRY32 te; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (s == INVALID_HANDLE_VALUE) return -1;
    te.dwSize = sizeof te;
    if (Thread32First(s, &te)) do { if (te.th32OwnerProcessID == pid) n++; } while (Thread32Next(s, &te));
    CloseHandle(s); return n;
}
static procmem pm_now(void) {
    procmem a = {0}; PROCESS_MEMORY_COUNTERS_EX c; memset(&c, 0, sizeof c); c.cb = sizeof c;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    a.priv_mb = (double)c.PrivateUsage / 1048576.0; a.ws_mb = (double)c.WorkingSetSize / 1048576.0; a.peak_ws_mb = (double)c.PeakWorkingSetSize / 1048576.0;
    GetProcessHandleCount(GetCurrentProcess(), &a.handles); a.threads = thread_count();
    return a;
}
/* PH05-M02 C-10 (diagnostic only, adds no pass criterion): name the module that started each extra thread of this
 * process (ThreadQuerySetWin32StartAddress via ntdll), so a thread count above 1 can be attributed to the engine, the host
 * or the OS (thread pool / loader workers). */
typedef LONG (WINAPI *qa_ntqit_fn)(HANDLE, int, PVOID, ULONG, PULONG);
static void thread_origins(char *out, size_t cap) {
    DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId(); THREADENTRY32 te; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    qa_ntqit_fn q = (qa_ntqit_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread"); size_t n = 0;
    out[0] = 0; if (s == INVALID_HANDLE_VALUE) return;
    te.dwSize = sizeof te;
    if (Thread32First(s, &te)) do {
        HANDLE h; void *start = NULL; HMODULE mod = NULL; char path[MAX_PATH] = "?", *base;
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (h && q) q(h, 9, &start, sizeof start, NULL);
        if (h) CloseHandle(h);
        if (start && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)start, &mod)) GetModuleFileNameA(mod, path, sizeof path);
        base = strrchr(path, '\\'); base = base ? base + 1 : path;
        if (n < cap) n += (size_t)snprintf(out + n, cap - n, "%s tid %lu start %p (%s+0x%llx)", n ? ";" : "", (unsigned long)te.th32ThreadID, start, base,
                                           (unsigned long long)(mod ? (ULONG_PTR)start - (ULONG_PTR)mod : 0));
    } while (Thread32Next(s, &te));
    CloseHandle(s);
}
static double cpu_ms(void) { FILETIME a, b, k, u; ULARGE_INTEGER x, y; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u); x.LowPart = k.dwLowDateTime; x.HighPart = k.dwHighDateTime; y.LowPart = u.dwLowDateTime; y.HighPart = u.dwHighDateTime; return (double)(x.QuadPart + y.QuadPart) / 10000.0; }

/* peak sampler (private bytes / working set every 5 ms) */
static volatile LONG g_samp_run; static volatile double g_pk_priv, g_pk_ws;
static unsigned __stdcall sampler(void *a) { (void)a; while (g_samp_run) { procmem m = pm_now(); if (m.priv_mb > g_pk_priv) g_pk_priv = m.priv_mb; if (m.ws_mb > g_pk_ws) g_pk_ws = m.ws_mb; Sleep(5); } return 0; }
static HANDLE samp_start(void) { procmem m = pm_now(); g_pk_priv = m.priv_mb; g_pk_ws = m.ws_mb; g_samp_run = 1; return (HANDLE)_beginthreadex(NULL, 0, sampler, NULL, 0, NULL); }
static void samp_stop(HANDLE h) { g_samp_run = 0; WaitForSingleObject(h, INFINITE); CloseHandle(h); }

static char *read_file(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); long L; char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); L = ftell(f); fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)L + 1); if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)L, f) != (size_t)L) { fclose(f); free(b); return NULL; }
    b[L] = 0; fclose(f); if (n) *n = (size_t)L; return b;
}
static void write_file(const char *p, const char *s, size_t n) { FILE *f = fopen(p, "wb"); if (f) { fwrite(s, 1, n, f); fclose(f); } }
static int file_exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static int count_glob(const char *dir, const char *pat) { char q[800]; WIN32_FIND_DATAA fd; HANDLE h; int n = 0; snprintf(q, sizeof q, "%s\\%s", dir, pat); h = FindFirstFileA(q, &fd); if (h == INVALID_HANDLE_VALUE) return 0; do n++; while (FindNextFileA(h, &fd)); FindClose(h); return n; }

/* growable string */
typedef struct { char *p; size_t n, cap; } sb;
static void sb_put(sb *b, const char *s) { size_t L = strlen(s); if (b->n + L + 1 > b->cap) { b->cap = (b->n + L + 1) * 2; b->p = (char *)realloc(b->p, b->cap); } memcpy(b->p + b->n, s, L + 1); b->n += L; }
static void sb_printf(sb *b, const char *fmt, ...) { char t[4096]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap); sb_put(b, t); }

/* ------------------------------------------------------------------ module */
static HMODULE g_lib; static const bbf_module_desc *D; static bbf_module_inst *M; static const bbf_engine_v1 *E;
static void hlog(int level, const char *id, const char *msg) { (void)level; (void)id; (void)msg; }
static const char *hpath(int k) { (void)k; return ""; }
static const char *hloc(void) { return "en"; }
static int hnet(void) { return 0; }
static bbf_host_api g_host;
static void host_init(void) { memset(&g_host, 0, sizeof g_host); g_host.abi = 1; g_host.size = (uint32_t)sizeof g_host; g_host.core_api = BBF_CORE_API_VERSION; g_host.log = hlog; g_host.path = hpath; g_host.locale = hloc; g_host.network_available = hnet; }
static int load(const char *dll) {
    bbf_module_entry_fn f;
    g_lib = LoadLibraryA(dll); if (!g_lib) return -1;
    f = (bbf_module_entry_fn)(void *)GetProcAddress(g_lib, BBF_MODULE_ENTRY_SYMBOL); if (!f) return -2;
    D = f(BBF_MODULE_ABI); return D ? 0 : -3;
}
static int inst_up(const char *pkgdir) { char e[300] = ""; M = NULL; if (D->create(&g_host, pkgdir, &M, e, sizeof e) != BBF_OK || !M) return -1; E = (const bbf_engine_v1 *)D->query(M, BBF_CAP_DIRECTOR_V1); return E ? 0 : -2; }
static void inst_down(void) { if (M) D->destroy(M); M = NULL; E = NULL; }

static int g_nres;
static void save_res(const char *tag, const char *json) { char p[900]; if (!json) return; snprintf(p, sizeof p, "%s\\res\\%03d_%s.json", g_out, g_nres++, tag); write_file(p, json, strlen(json)); }
static int status_is(const char *res, const char *st) { char k[80]; snprintf(k, sizeof k, "\"status\":\"%s\"", st); return res && strstr(res, k) != NULL; }

typedef struct { volatile int cancel; double t_cancel, t_report_last; int reports; double last_frac, min_step; int nonmono; DWORD tid, bad_thread; } prog;
static void on_report(void *u, double f, const char *stage) { prog *p = (prog *)u; (void)stage; p->reports++; if (f + 1e-12 < p->last_frac) p->nonmono++; if (f < -1e-9 || f > 1 + 1e-9) p->nonmono++; p->last_frac = f; p->t_report_last = now_ms(); if (GetCurrentThreadId() != p->tid) p->bad_thread++; }
static int runp(const char *req, const char *const *paths, int np, prog *p, char **res, char *err, size_t ec) {
    bbf_progress pg; char e[600];
    memset(&pg, 0, sizeof pg);
    if (p) { pg.user = p; pg.report = on_report; pg.cancel = &p->cancel; p->tid = GetCurrentThreadId(); }
    *res = NULL;
    return E->run(M, req, paths, np, p ? &pg : NULL, res, err ? err : e, err ? ec : sizeof e);
}
static void fr(char *res) { if (res) E->free_mem(res); }

/* ------------------------------------------------------------------ scenes */
#define RID "a1b2c3d4-0000-4000-8000-00000000000a"
#define SID "5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b"
#define CID "6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c"
typedef struct { const char *id, *asset; double pos[3], rot[3], scale[3]; int has_color; double color[3]; } qobj;
typedef struct { const char *id; int order; double pos[3], target[3], fov; } qshot;
typedef struct { double w, d, h; const char *certainty, *type; int revision; const char *parent; const char *pins; } qroom;
static char *scene_json(const qroom *r, const qobj *o, int no, const qshot *s, int ns) {
    sb b = {0}; int i;
    sb_printf(&b, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"%s\",\"content_id\":\"%s\",\"revision\":%d,\"parent_revision\":%s,\"script\":null,"
                  "\"provenance\":\"user\",\"title\":{\"en\":\"QA scene\"},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\","
                  "\"room\":{\"type\":\"%s\",\"width\":%.17g,\"depth\":%.17g,\"height\":%.17g,\"certainty\":\"%s\"},\"objects\":[",
              SID, CID, r->revision, r->parent ? r->parent : "null", r->type ? r->type : "indoor", r->w, r->d, r->h, r->certainty ? r->certainty : "measured");
    for (i = 0; i < no; i++) {
        sb_printf(&b, "%s{\"id\":\"%s\",\"asset\":\"%s\",\"pos\":[%.17g,%.17g,%.17g],\"rot\":[%.17g,%.17g,%.17g],\"scale\":[%.17g,%.17g,%.17g]",
                  i ? "," : "", o[i].id, o[i].asset, o[i].pos[0], o[i].pos[1], o[i].pos[2], o[i].rot[0], o[i].rot[1], o[i].rot[2], o[i].scale[0], o[i].scale[1], o[i].scale[2]);
        if (o[i].has_color) sb_printf(&b, ",\"color\":[%.17g,%.17g,%.17g]", o[i].color[0], o[i].color[1], o[i].color[2]);
        sb_put(&b, "}");
    }
    sb_put(&b, "],\"shots\":[");
    for (i = 0; i < ns; i++)
        sb_printf(&b, "%s{\"id\":\"%s\",\"order\":%d,\"camera\":{\"pos\":[%.17g,%.17g,%.17g],\"target\":[%.17g,%.17g,%.17g],\"fov_deg\":%.17g}}",
                  i ? "," : "", s[i].id, s[i].order, s[i].pos[0], s[i].pos[1], s[i].pos[2], s[i].target[0], s[i].target[1], s[i].target[2], s[i].fov);
    sb_put(&b, "],\"asset_packages\":["); if (r->pins) sb_put(&b, r->pins); sb_put(&b, "]}");
    return b.p;
}
static char *wrap(const char *op, const char *scene, const char *extra, const char *deadline) {
    const char *schema = !strcmp(op, "validate_scene") ? "blueberry.director_validate_request.v1" : !strcmp(op, "export_shot_list") ? "blueberry.director_shot_list_request.v1" : "blueberry.director_preview_request.v1";
    sb b = {0};
    sb_printf(&b, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\",\"input\":{\"schema\":\"%s\",\"scene\":", RID, op, schema);
    sb_put(&b, scene); if (extra) sb_put(&b, extra);
    sb_printf(&b, "},\"deadline_ms\":%s}", deadline ? deadline : "null");
    return b.p;
}
static char *preview(const char *scene, const char *shot, int w, int h, const char *deadline) {
    char x[400];
    snprintf(x, sizeof x, ",\"shot_id\":\"%s\",\"width\":%d,\"height\":%d,\"output\":{\"kind\":\"local_file\",\"display_name\":\"preview.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}", shot, w, h);
    return wrap("render_preview", scene, x, deadline);
}
static void imgpath(char *p, size_t cap, const char *name) { snprintf(p, cap, "%s\\img\\%s.png", g_out, name); }
/* render to OUT/img/<name>.png; returns status, *res kept for caller when wanted */
static int render_to(const char *name, const char *scene, const char *shot, int w, int h, char **res_out, double *ms) {
    char p[900], *req = preview(scene, shot, w, h, NULL), *res = NULL; const char *paths[1]; int st; double t0;
    imgpath(p, sizeof p, name); paths[0] = p;
    t0 = now_ms(); st = runp(req, paths, 1, NULL, &res, NULL, 0); if (ms) *ms = now_ms() - t0;
    save_res(name, res);
    if (res_out) *res_out = res; else fr(res);
    free(req); return st;
}
static void sha_of_res(const char *res, char *out) { const char *p = res ? strstr(res, "\"sha256\":\"") : NULL; out[0] = 0; if (p) { memcpy(out, p + 10, 64); out[64] = 0; } }

/* geometry scene: one coloured box on a large neutral floor (room 20 x 20 x 6 m) */
static const double GREEN[3] = {0.05, 0.85, 0.10};
static char *geo_scene(double ox, double oy, double oz, double rz, double sx, double sy, double sz, double cx, double cy, double cz, double tx, double ty, double tz, double fov) {
    qroom r = {20, 20, 6, "measured", "indoor", 1, NULL, NULL};
    qobj o = {"box", "product_box", {ox, oy, oz}, {0, 0, rz}, {sx, sy, sz}, 1, {0.05, 0.85, 0.10}};
    qshot s = {"cam", 0, {cx, cy, cz}, {tx, ty, tz}, fov};
    (void)GREEN;
    return scene_json(&r, &o, 1, &s, 1);
}

/* ------------------------------------------------------------------ threads */
typedef struct { const char *req; const char *path; int st; char sha[65]; double ms; } job;
static unsigned __stdcall job_run(void *a) { job *j = (job *)a; char *res = NULL; const char *p[1]; double t0 = now_ms(); p[0] = j->path; j->st = runp(j->req, p, 1, NULL, &res, NULL, 0); j->ms = now_ms() - t0; sha_of_res(res, j->sha); fr(res); return 0; }
typedef struct { prog *p; double at; int use_all; double t_set; } canceller;
static unsigned __stdcall cancel_after(void *a) { canceller *c = (canceller *)a; double t0 = now_ms(); while (now_ms() - t0 < c->at) Sleep(1); c->t_set = now_ms(); if (c->use_all) D->cancel_all(M); else c->p->cancel = 1; return 0; }

/* ------------------------------------------------------------------ suite */
static char g_fix[600], g_pkg[600];
static char *fixture(const char *name) { char p[900]; snprintf(p, sizeof p, "%s\\%s", g_fix, name); return read_file(p, NULL); }
static char *scene_of_fixture(const char *name) { return fixture(name); }

static void suite_abi(const char *dll) {
    bbf_module_entry_fn f; const bbf_module_desc *d0, *d2; char e[300]; int rc; bbf_module_inst *mx = NULL; char *man = NULL; bbf_mod_resources rs;
    f = (bbf_module_entry_fn)(void *)GetProcAddress(g_lib, BBF_MODULE_ENTRY_SYMBOL);
    d0 = f(0); d2 = f(2);
    CHECK("D001", f && !d0 && !d2 && f(0xFFFFFFFFu) == NULL && D, "bbf_module_entry(0|2|~0) -> NULL, (1) -> descriptor");
    CHECK("D002", D->abi == BBF_MODULE_ABI && D->size == sizeof(bbf_module_desc) && D->size >= BBF_MODULE_DESC_MIN_SIZE && !strcmp(D->id, "bb.director") && !strcmp(D->version, "0.5.2")
                  && D->core_api_min == 1 && D->core_api_max == 1 && !strcmp(D->provides, "director@1") && D->requires_caps && !D->requires_caps[0]
                  && D->create && D->destroy && D->query && D->active_work && D->cancel_all && D->resources,
          "descriptor abi %u size %u (MSVC sizeof %zu) id %s version %s core %u..%u provides \"%s\" requires \"%s\"", D->abi, D->size, sizeof(bbf_module_desc), D->id, D->version, D->core_api_min, D->core_api_max, D->provides, D->requires_caps ? D->requires_caps : "(null)");
    rc = D->create(&g_host, g_pkg, NULL, e, sizeof e);
    CHECK("D003", rc == BBF_E_ARG, "create(out = NULL) -> %d", rc);
    {   bbf_host_api h2 = g_host; h2.abi = 2; mx = NULL; e[0] = 0;
        rc = D->create(&h2, g_pkg, &mx, e, sizeof e);
        rec("D004", "INFO", "create with host_api abi 2 -> %d (%s); the engine does not negotiate the host table (it only calls host->log)", rc, mx ? "instance created" : "no instance");
        if (mx) D->destroy(mx);
        mx = NULL; rc = D->create(NULL, g_pkg, &mx, e, sizeof e);
        rec("D005", "INFO", "create(host = NULL) -> %d (%s)", rc, mx ? "instance created; NULL host tolerated" : "refused");
        if (mx) D->destroy(mx);
    }
    CHECK("D006", inst_up(g_pkg) == 0, "create + query(director@1)");
    if (!E) return;
    CHECK("D007", E->abi == BBF_INTEROP_ABI && E->size == sizeof(bbf_engine_v1) && E->size >= BBF_ENGINE_V1_MIN_SIZE && E->describe && E->run && E->free_mem,
          "engine table abi %u size %u (min %zu) describe/run/free_mem present", E->abi, E->size, (size_t)BBF_ENGINE_V1_MIN_SIZE);
    {   const char *bad[] = { "director@2", "director@0", "director@1 ", "Director@1", "asr@1", "media@1", "render@1", "", NULL }; int i, ok = 1;
        for (i = 0; i < 8; i++) if (D->query(M, bad[i])) ok = 0;
        if (D->query(M, NULL)) ok = 0;
        CHECK("D008", ok, "query of other / near-miss / empty / NULL capability ids -> NULL");
    }
    rc = E->describe(M, &man);
    save_res("describe", man);
    CHECK("D009", rc == BBF_OK && man && strstr(man, "\"module_id\":\"bb.director\"") && strstr(man, "\"version\":\"0.5.2\"") && strstr(man, "\"id\":\"director@1\""), "describe -> %d, manifest saved for schema check", rc);
    rc = D->active_work(M);
    CHECK("D010", rc >= 1, "active_work() with the describe() manifest still held = %d (bbf_interop_v1.h Lifecycle: \"active_work() counts open readers, retained buffers and running calls; the host unloads only at zero\")", rc);
    E->free_mem(man); E->free_mem(NULL);
    rc = E->describe(NULL, &man); { int rc2 = E->describe(M, NULL); CHECK("D011", rc == BBF_E_ARG && rc2 == BBF_E_ARG, "describe(NULL inst) %d, describe(out NULL) %d", rc, rc2); }
    memset(&rs, 0x5A, sizeof rs); rs.abi = 1; rs.size = sizeof rs; D->resources(M, &rs);
    CHECK("D012", rs.abi == 1 && rs.size == sizeof rs && rs.worker_threads == 0 && rs.open_handles == 0 && rs.bytes_reserved == 0 && rs.rendering == 0, "idle resources: threads %d handles %d bytes %llu rendering %d", rs.worker_threads, rs.open_handles, (unsigned long long)rs.bytes_reserved, rs.rendering);
    D->resources(M, NULL); D->cancel_all(M);
    CHECK("D013", D->active_work(M) == 0 && D->active_work(NULL) == 0, "cancel_all() while idle is harmless; active_work(NULL) = 0");
}

static void suite_envelope(void) {
    char *res = NULL, err[64], big[8]; int rc, i; char *ok_scene = scene_of_fixture("director-scene-cafe.json"); char *req;
    rc = E->run(NULL, "{}", NULL, 0, NULL, &res, err, sizeof err); { int r2 = E->run(M, NULL, NULL, 0, NULL, &res, err, sizeof err); int r3 = E->run(M, "{}", NULL, 0, NULL, NULL, err, sizeof err); int r4 = E->run(M, "{}", NULL, -1, NULL, &res, err, sizeof err);
        CHECK("D020", rc == BBF_E_ARG && r2 == BBF_E_ARG && r3 == BBF_E_ARG && r4 == BBF_E_ARG && !res, "run(NULL inst|NULL request|NULL out|path count -1) -> %d %d %d %d, no result", rc, r2, r3, r4); }
    {   struct { const char *id, *req; int want; int want_result; } c[] = {
            { "D021", "{", BBF_E_FORMAT, 0 }, { "D022", "[1,2]", BBF_E_FORMAT, 0 }, { "D023", "{\"schema\":\"blueberry.engine_request.v1\"}", BBF_E_FORMAT, 0 },
            { "D024", "{\"request_id\":\"A1B2C3D4-0000-4000-8000-00000000000A\"}", BBF_E_FORMAT, 0 },
            { "D025", "\xEF\xBB\xBF{\"request_id\":\"" RID "\"}", BBF_E_FORMAT, 2 },
            { "D026", "{\"request_id\":\"" RID "\"} x", BBF_E_FORMAT, 0 },
            { "D027", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"media@1\",\"operation\":\"probe\",\"input\":{},\"deadline_ms\":null}", BBF_E_UNSUPPORTED, 1 },
            { "D028", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"render_video\",\"input\":{},\"deadline_ms\":null}", BBF_E_UNSUPPORTED, 1 },
            { "D029", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null,\"x\":1}", BBF_E_FORMAT, 1 },
            { "D030", "{\"schema\":\"blueberry.engine_request.v2\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", BBF_E_FORMAT, 1 },
            { "D031", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{}}", BBF_E_FORMAT, 1 },
            { "D032", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":0}", BBF_E_FORMAT, 1 },
            { "D033", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":1.5}", BBF_E_FORMAT, 1 },
            { "D034", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":86400001}", BBF_E_FORMAT, 1 },
            { "D035", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":[],\"deadline_ms\":null}", BBF_E_FORMAT, 1 },
            { "D036", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", BBF_E_FORMAT, 0 },
            { "D037", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"00000000-0000-0000-0000-000000000000\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", BBF_E_FORMAT, 0 },
            { "D038", "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" RID "\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{\"schema\":\"blueberry.director_validate_request.v1\"},\"deadline_ms\":null}", BBF_E_FORMAT, 1 },
        };
        for (i = 0; i < (int)(sizeof c / sizeof c[0]); i++) {
            res = NULL; err[0] = 0;
            rc = runp(c[i].req, NULL, 0, NULL, &res, err, sizeof err);
            save_res(c[i].id, res);
            CHECK(c[i].id, rc == c[i].want && (c[i].want_result == 2 ? 1 : c[i].want_result ? (res && status_is(res, rc == BBF_E_FORMAT ? "BBF_E_FORMAT" : "BBF_E_UNSUPPORTED") && strstr(res, "\"output\":null")) : res == NULL),
                  "%.70s... -> %d (want %d), %s; err \"%.60s\"", c[i].req[0] == '\xEF' ? "<UTF-8 BOM>{...}" : c[i].req, rc, c[i].want, res ? "error result" : "no result", err);
            fr(res);
        }
    }
    /* err buffer bounds */
    memset(big, 'Z', sizeof big); res = NULL;
    rc = E->run(M, "{", NULL, 0, NULL, &res, big, 4);
    CHECK("D039", rc == BBF_E_FORMAT && big[3] == 0 && strlen(big) == 3 && big[4] == 'Z', "errcap 4: \"%s\", canary intact", big);
    memset(big, 'Z', sizeof big); rc = E->run(M, "{", NULL, 0, NULL, &res, big, 1);
    CHECK("D040", rc == BBF_E_FORMAT && big[0] == 0 && big[1] == 'Z', "errcap 1: empty string, canary intact");
    rc = E->run(M, "{", NULL, 0, NULL, &res, NULL, 100);
    CHECK("D041", rc == BBF_E_FORMAT, "err NULL with cap 100 tolerated");
    /* oversized request: > 16 MiB */
    {   size_t n = (16u << 20) + 1024; char *b = (char *)malloc(n + 1); memset(b, ' ', n); memcpy(b, "{\"request_id\":\"" RID "\"", 52); b[n - 1] = '}'; b[n] = 0;
        res = NULL; rc = runp(b, NULL, 0, NULL, &res, err, sizeof err);
        CHECK("D042", rc == BBF_E_FORMAT && !res, "request of %zu bytes (> 16 MiB) -> %d, no result", n, rc); fr(res); free(b); }
    /* operation input strictness */
    req = wrap("validate_scene", ok_scene, ",\"extra\":1", NULL); res = NULL; rc = runp(req, NULL, 0, NULL, &res, NULL, 0); save_res("D043", res);
    CHECK("D043", rc == BBF_E_FORMAT && status_is(res, "BBF_E_FORMAT"), "validate input with an unknown member -> %d", rc); fr(res); free(req);
    req = wrap("export_shot_list", ok_scene, NULL, NULL); { char *p = strstr(req, "director_shot_list_request"); if (p) memcpy(p, "director_preview_requestxx", 26); }
    res = NULL; rc = runp(req, NULL, 0, NULL, &res, NULL, 0); save_res("D044", res);
    CHECK("D044", rc == BBF_E_FORMAT, "export_shot_list with the wrong input schema id -> %d", rc); fr(res); free(req);
    CHECK("D045", D->active_work(M) == 0, "no call in flight after the envelope cases (active_work %d)", D->active_work(M));
    free(ok_scene);
}

static int issue_code(const char *res, const char *code) { char k[120]; snprintf(k, sizeof k, "\"code\":\"%s\"", code); return res && strstr(res, k) != NULL; }
static void vcase_x(const char *id, const char *title, const char *scene, int want_valid, const char *want_code, int allow_refuse);
static void vcase(const char *id, const char *title, const char *scene, int want_valid, const char *want_code) { vcase_x(id, title, scene, want_valid, want_code, 0); }
static void vcase_x(const char *id, const char *title, const char *scene, int want_valid, const char *want_code, int allow_refuse) {
    char *req = wrap("validate_scene", scene, NULL, NULL), *res = NULL; int rc = runp(req, NULL, 0, NULL, &res, NULL, 0); int valid = res && strstr(res, "\"valid\":true") != NULL;
    const char *ip = res ? strstr(res, "\"issues\":[") : NULL;
    save_res(id, res);
    { char q[900]; snprintf(q, sizeof q, "%s\\req\\%s.json", g_out, id); write_file(q, scene, strlen(scene)); }
    if (allow_refuse && rc == BBF_E_FORMAT) { rec(id, "PASS", "%s -> request refused as BBF_E_FORMAT (%s); never accepted", title, res ? "error result" : "no result"); fr(res); free(req); return; }
    CHECK(id, rc == BBF_OK && valid == want_valid && (!want_code || issue_code(res, want_code)), "%s -> rc %d valid %s%s%s; %.180s", title, rc, valid ? "true" : "false", want_code ? " want code " : "", want_code ? want_code : "", ip ? ip : (res ? res : ""));
    fr(res); free(req);
}
static char *subst(const char *s, const char *from, const char *to) { const char *p = strstr(s, from); size_t a, b, c; char *r; if (!p) return _strdup(s); a = (size_t)(p - s); b = strlen(from); c = strlen(to); r = (char *)malloc(strlen(s) - b + c + 1); memcpy(r, s, a); memcpy(r + a, to, c); strcpy(r + a + c, p + b); return r; }

static void suite_scene(void) {
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[2] = { {"counter", "counter", {0, 0.9, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[2] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50}, {"close", 1, {0.3, -0.6, 1.1}, {0.25, 0.8, 1}, 35} };
    char *base = scene_json(&r, o, 2, s, 2), *x; int i;
    vcase("S001", "QA base scene (2 built-in objects, 2 shots, no pins)", base, 1, NULL);
    {   const char *fx[] = { "director-absolute-asset-path.json", "director-axis-convention.json", "director-duplicate-id.json", "director-spike-free-text-id.json" };
        for (i = 0; i < 4; i++) { char id[8], *sc = fixture(fx[i]); snprintf(id, sizeof id, "S%03d", 2 + i); if (sc) vcase(id, fx[i], sc, 0, NULL); else rec(id, "FAIL", "fixture %s missing", fx[i]); free(sc); } }
    x = scene_of_fixture("director-scene-cafe.json"); vcase("S006", "director-scene-cafe.json fixture", x, 1, NULL); free(x);
    /* revision rules */
    { qroom r2 = r; r2.revision = 1; r2.parent = "null"; x = scene_json(&r2, o, 2, s, 2); vcase("S010", "revision 1, parent null", x, 1, NULL); free(x); }
    { qroom r2 = r; r2.revision = 0; r2.parent = "null"; x = scene_json(&r2, o, 2, s, 2); vcase("S011", "revision 0 (Revision minimum 1)", x, 0, NULL); free(x); }
    { qroom r2 = r; r2.revision = 5; r2.parent = "5"; x = scene_json(&r2, o, 2, s, 2); vcase("S012", "parent_revision == revision", x, 0, "revision_chain"); free(x); }
    { qroom r2 = r; r2.revision = 5; r2.parent = "null"; x = scene_json(&r2, o, 2, s, 2); vcase("S013", "revision 5 with parent null (schema allows null)", x, 1, NULL); free(x); }
    x = subst(base, "\"revision\":2", "\"revision\":9007199254740992"); vcase("S014", "revision 2^53 (> Revision maximum)", x, 0, NULL); free(x);
    x = subst(base, "\"revision\":2", "\"revision\":2.0"); vcase("S015", "revision written 2.0 (integer-valued number; JSON Schema 2020-12 integer)", x, 1, NULL); free(x);
    /* numeric bounds (schema vs engine-semantic) */
    { qroom r2 = r; r2.w = 100; r2.d = 100; r2.h = 50; x = scene_json(&r2, o, 2, s, 2); vcase("S020", "room 100 x 100 x 50 (schema maxima, inclusive)", x, 1, NULL); free(x); }
    { qroom r2 = r; r2.w = 100.000001; x = scene_json(&r2, o, 2, s, 2); vcase("S021", "room width 100.000001", x, 0, NULL); free(x); }
    { qroom r2 = r; r2.w = 1e-9; x = scene_json(&r2, o, 2, s, 2); vcase("S022", "room width 1e-9 (> exclusive minimum 0)", x, 1, NULL); free(x); }
    { qshot s2[2]; memcpy(s2, s, sizeof s2); s2[0].fov = 1.0000001; x = scene_json(&r, o, 2, s2, 2); vcase("S023", "fov 1.0000001 (exclusiveMinimum 1)", x, 1, NULL); free(x);
      s2[0].fov = 178.9999; x = scene_json(&r, o, 2, s2, 2); vcase("S024", "fov 178.9999", x, 1, NULL); free(x);
      s2[0].fov = 179; x = scene_json(&r, o, 2, s2, 2); vcase("S025", "fov 179 (exclusiveMaximum)", x, 0, NULL); free(x); }
    { qobj o2[2]; memcpy(o2, o, sizeof o2); o2[1].color[0] = 1.0000001; x = scene_json(&r, o2, 2, s, 2); vcase("S026", "color component 1.0000001", x, 0, NULL); free(x);
      memcpy(o2, o, sizeof o2); o2[1].scale[0] = 100; x = scene_json(&r, o2, 2, s, 2); vcase("S027", "scale 100 (engine bound (0,100])", x, 1, NULL); free(x);
      o2[1].scale[0] = 1e-6; x = scene_json(&r, o2, 2, s, 2); vcase("S028", "scale 1e-6", x, 1, NULL); free(x);
      o2[1].scale[0] = 0; x = scene_json(&r, o2, 2, s, 2); vcase("S029", "scale 0 (schema-valid number, engine invalid_scale)", x, 0, "invalid_scale"); free(x);
      memcpy(o2, o, sizeof o2); o2[1].pos[0] = 1000; x = scene_json(&r, o2, 2, s, 2); vcase("S030", "pos x 1000 (engine bound, inclusive)", x, 1, NULL); free(x);
      o2[1].pos[0] = 1000.001; x = scene_json(&r, o2, 2, s, 2); vcase("S031", "pos x 1000.001 (schema-valid, engine out_of_bounds)", x, 0, "out_of_bounds"); free(x);
      memcpy(o2, o, sizeof o2); o2[1].rot[2] = -3600; x = scene_json(&r, o2, 2, s, 2); vcase("S032", "rot z -3600", x, 1, NULL); free(x);
      memcpy(o2, o, sizeof o2); o2[1].pos[1] = 1e-320; x = scene_json(&r, o2, 2, s, 2); vcase("S033", "pos 1e-320 (subnormal)", x, 1, NULL); free(x); }
    x = subst(base, "\"pos\":[0.20000000000000001", "\"pos\":[-0"); vcase("S034", "pos -0", x, 1, NULL); free(x);
    x = subst(base, "\"pos\":[0.20000000000000001", "\"pos\":[1e-400"); vcase("S035", "pos 1e-400 (underflows to 0 in binary64)", x, 1, NULL); { rec("S035i", "INFO", "1e-400 underflow: accepted=%s (author: 1e999 / -1e400 refused as overflow)", "see S035"); } free(x);
    x = subst(base, "\"pos\":[0.20000000000000001", "\"pos\":[1e308"); vcase("S036", "pos 1e308", x, 0, "out_of_bounds"); free(x);
    /* identifiers and strings */
    x = subst(base, "\"id\":\"box\"", "\"id\":\"b123456789012345678901234567890123456789012345\""); vcase("S040", "object id 48 chars", x, 1, NULL); free(x);
    x = subst(base, "\"id\":\"box\"", "\"id\":\"b\\u0000x\""); vcase_x("S041", "object id with escaped NUL", x, 0, NULL, 1); free(x);
    x = subst(base, "\"en\":\"QA scene\"", "\"en\":\"QA \\ud800 scene\""); vcase_x("S042", "title with a lone surrogate escape \\ud800", x, 0, NULL, 1); free(x);
    x = subst(base, "\"en\":\"QA scene\"", "\"en\":\"\xC0\xAF\""); vcase_x("S043", "title with overlong UTF-8 (C0 AF)", x, 0, NULL, 1); free(x);
    x = subst(base, "\"title\":{\"en\":\"QA scene\"}", "\"title\":{}"); vcase("S044", "title {} (LocalizedText minProperties 1)", x, 0, NULL); free(x);
    x = subst(base, "\"title\":{\"en\":\"QA scene\"}", "\"title\":{\"en\":\"\xD9\x85\xD8\xAD\xD8\xB5\xD9\x88\xD9\x84 \xE2\x80\x8C\"}"); vcase("S045", "Persian title with ZWNJ", x, 1, NULL); free(x);
    x = subst(base, "\"id\":\"close\"", "\"id\":\"box\""); vcase("S046", "shot id equal to an object id (one id space)", x, 0, "duplicate_id"); free(x);
    x = subst(base, "\"order\":1", "\"order\":1000"); vcase("S047", "shot order 1000 (> 999)", x, 0, NULL); free(x);
    x = subst(base, "\"order\":1", "\"order\":0"); vcase("S048", "two shots with equal order 0", x, 1, NULL); free(x);
    x = subst(base, "\"asset\":\"counter\"", "\"asset\":\"https\""); vcase("S049", "asset id 'https' (pattern-valid, unknown asset, no pins)", x, 0, "unknown_asset"); free(x);
    x = subst(base, "\"units\":\"m\"", "\"units\":\"cm\""); vcase("S050", "units cm", x, 0, NULL); free(x);
    x = subst(base, "\"handedness\":\"right\"", "\"handedness\":\"left\""); vcase("S051", "left-handed", x, 0, NULL); free(x);
    x = subst(base, "\"forward_axis\":\"+y\"", "\"forward_axis\":\"-y\""); vcase("S052", "forward -y", x, 0, NULL); free(x);
    x = subst(base, "\"certainty\":\"estimated\"", "\"certainty\":\"inferred\""); vcase("S053", "room.certainty 'inferred' (not in the enum)", x, 0, NULL); free(x);
    x = subst(base, "\"script\":null", "\"script\":{\"kind\":\"document\",\"id\":\"6f7a8b9c-0d1e-4f6a-9b7c-8d9e0f1a2b3c\",\"rev\":2}"); vcase("S054", "script RevisionRef without sha256 (optional in common.v1)", x, 1, NULL); free(x);
    x = subst(base, "\"provenance\":\"user\"", "\"provenance\":\"ai_proposal\""); vcase("S055", "provenance 'ai_proposal' (not in the enum)", x, 0, NULL); free(x);
    /* counts */
    {   qobj *ob = (qobj *)calloc(501, sizeof(qobj)); char (*ids)[16] = (char (*)[16])calloc(501, 16); int k;
        for (k = 0; k < 501; k++) { snprintf(ids[k], 16, "o%d", k); ob[k].id = ids[k]; ob[k].asset = "product_box"; ob[k].pos[0] = (k % 25) * 0.2 - 2.4; ob[k].pos[1] = (k / 25) * 0.2 - 2; ob[k].scale[0] = ob[k].scale[1] = ob[k].scale[2] = 1; }
        x = scene_json(&r, ob, 500, s, 2); vcase("S060", "500 objects (maxItems)", x, 1, NULL);
        {   double ms; char *res = NULL; int st = render_to("s060_500_objects", x, "wide", 640, 360, &res, &ms);
            CHECK("S060r", st == BBF_OK, "render 500 objects 640x360 -> %d in %.0f ms", st, ms); fr(res); }
        free(x);
        x = scene_json(&r, ob, 501, s, 2); vcase("S061", "501 objects", x, 0, NULL); free(x);
        free(ob); free(ids);
    }
    {   sb b = {0}; int k; for (k = 0; k < 33; k++) sb_printf(&b, "%s{\"package_id\":\"qa.pack%d\",\"version\":\"1.0.0\",\"sha256\":\"%064d\"}", k ? "," : "", k, 0);
        { qroom r2 = r; r2.pins = b.p; x = scene_json(&r2, o, 2, s, 2); vcase("S062", "33 asset_packages (maxItems 32)", x, 0, NULL); free(x); } free(b.p); }
    /* determinism + member order + whitespace */
    {   char *req1 = wrap("export_shot_list", base, NULL, NULL), *res1 = NULL, *res2 = NULL, *res3 = NULL, *req2, *ws; int a, b2, c;
        a = runp(req1, NULL, 0, NULL, &res1, NULL, 0); b2 = runp(req1, NULL, 0, NULL, &res2, NULL, 0);
        ws = subst(base, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"" SID "\"", "{ \"scene_id\" : \"" SID "\" ,\n\t\"schema\":\"blueberry.director_scene.v1\"");
        req2 = wrap("export_shot_list", ws, NULL, NULL); c = runp(req2, NULL, 0, NULL, &res3, NULL, 0);
        save_res("S070", res1);
        CHECK("S070", a == 0 && b2 == 0 && c == 0 && res1 && res2 && res3 && !strcmp(res1, res2) && !strcmp(res1, res3), "export_shot_list byte-identical across repeats and member reorder + whitespace");
        CHECK("S071", res1 && strstr(res1, "\"shot_id\":\"wide\"") && strstr(res1, "\"shot_id\":\"close\"") && strstr(res1, "\"shot_id\":\"wide\"") < strstr(res1, "\"shot_id\":\"close\"") && strstr(res1, "\"revision\":2"), "shot order (order 0 then 1), scene revision preserved");
        fr(res1); fr(res2); fr(res3); free(req1); free(req2); free(ws);
        x = subst(base, "\"order\":1", "\"order\":0"); req1 = wrap("export_shot_list", x, NULL, NULL); res1 = NULL; runp(req1, NULL, 0, NULL, &res1, NULL, 0); save_res("S072", res1);
        CHECK("S072", res1 && strstr(res1, "\"shot_id\":\"close\"") && strstr(res1, "\"shot_id\":\"close\"") < strstr(res1, "\"shot_id\":\"wide\""), "equal order -> sorted by id (close before wide)"); fr(res1); free(req1); free(x);
    }
    /* certainty preserved: validate output never upgrades; shot list carries no certainty — check validation output keys only */
    {   char *req1 = wrap("validate_scene", base, NULL, NULL), *res1 = NULL; runp(req1, NULL, 0, NULL, &res1, NULL, 0);
        CHECK("S073", res1 && !strstr(res1, "approv") && !strstr(res1, "consent") && !strstr(res1, "digest"), "validation output carries no approval / consent / digest claim"); fr(res1); free(req1); }
    free(base);
}


static void suite_fixtures(void) {
    /* the frozen operation fixtures as requests: valid ones succeed, invalid ones are refused or report issues */
    const char *f[] = { "op-director-validate-scene-request.json", "op-director-validate-scene-request-invalid.json", "op-director-export-shot-list-request.json",
                        "op-director-export-shot-list-request-invalid.json", "op-director-render-preview-request.json", "op-director-render-preview-request-invalid.json" };
    int i;
    for (i = 0; i < 6; i++) {
        char *rq = fixture(f[i]), *res = NULL, p[900], id[8]; const char *pp[1]; int st, inval = strstr(f[i], "invalid") != NULL, valid_out;
        snprintf(id, sizeof id, "X%03d", 10 + i);
        if (!rq) { rec(id, "FAIL", "fixture %s missing", f[i]); continue; }
        imgpath(p, sizeof p, id); pp[0] = p;
        st = runp(rq, pp, strstr(f[i], "render") ? 1 : 0, NULL, &res, NULL, 0); save_res(id, res);
        valid_out = res && strstr(res, "\"valid\":false") == NULL;
        if (!inval) CHECK(id, st == BBF_OK && valid_out, "%s -> %d", f[i], st);
        else rec(id, (st != BBF_OK || !valid_out) ? "PASS" : "FAIL", "%s -> %d%s", f[i], st, st == BBF_OK ? (valid_out ? " (accepted!)" : " with valid:false issues (DIRECTOR_ENGINE.md: invalid scene reported as issues)") : "");
        fr(res); free(rq);
    }
}

static void suite_render(void) {
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[2] = { {"counter", "counter", {0, 0.9, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[2] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50}, {"close", 1, {0.3, -0.6, 1.1}, {0.25, 0.8, 1}, 35} };
    char *base = scene_json(&r, o, 2, s, 2), *res = NULL, p[900], sha1[65], sha2[65], sha3[65]; int st, i; double ms;
    /* dimensions */
    {   int dims[][2] = { {1920, 1080}, {1080, 1920}, {720, 1280}, {16, 16}, {8192, 16}, {16, 8192}, {1000, 1000} }; char nm[64];
        for (i = 0; i < 7; i++) { snprintf(nm, sizeof nm, "r_dims_%dx%d", dims[i][0], dims[i][1]); st = render_to(nm, base, "wide", dims[i][0], dims[i][1], &res, &ms);
            { char w[40]; snprintf(w, sizeof w, "\"width\":%d,\"height\":%d", dims[i][0], dims[i][1]);
              CHECK(i == 0 ? "R001" : i == 1 ? "R002" : i == 2 ? "R003" : i == 3 ? "R004" : i == 4 ? "R005" : i == 5 ? "R006" : "R007", st == BBF_OK && res && strstr(res, w), "%dx%d -> %d in %.0f ms (PNG checked by qa_images.py)", dims[i][0], dims[i][1], st, ms); }
            fr(res); }
    }
    {   const char *bad[] = { "15,\"height\":100", "8193,\"height\":100", "100.5,\"height\":100", "\"100\",\"height\":100", "-16,\"height\":100" };
        for (i = 0; i < 5; i++) {
            char x[400], *req, id[8]; snprintf(x, sizeof x, ",\"shot_id\":\"wide\",\"width\":%s,\"output\":{\"kind\":\"local_file\",\"display_name\":\"p.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}", bad[i]);
            req = wrap("render_preview", base, x, NULL); imgpath(p, sizeof p, "r_bad"); { const char *pp[1] = { p }; res = NULL; st = runp(req, pp, 1, NULL, &res, NULL, 0); }
            snprintf(id, sizeof id, "R01%d", i); save_res(id, res);
            CHECK(id, st == BBF_E_FORMAT && !file_exists(p), "width %.10s -> %d, nothing written", bad[i], st); fr(res); free(req); }
    }
    /* output reference and paths */
    {   struct { const char *id, *name; int want; } c[] = { {"R020", "a/b.png", BBF_E_FORMAT}, {"R021", "..\\\\p.png", BBF_E_FORMAT}, {"R022", "con.png", BBF_E_FORMAT}, {"R023", "LPT1", BBF_E_FORMAT}, {"R024", "p.png.", BBF_E_FORMAT}, {"R025", "\xD9\xBE\xDB\x8C\xD8\xB4.png", BBF_OK} };
        for (i = 0; i < 6; i++) { char x[400], *req; snprintf(x, sizeof x, ",\"shot_id\":\"wide\",\"width\":64,\"height\":64,\"output\":{\"kind\":\"local_file\",\"display_name\":\"%s\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}", c[i].name);
            req = wrap("render_preview", base, x, NULL); imgpath(p, sizeof p, "r_name"); DeleteFileA(p); { const char *pp[1] = { p }; res = NULL; st = runp(req, pp, 1, NULL, &res, NULL, 0); }
            save_res(c[i].id, res); CHECK(c[i].id, st == c[i].want, "display_name \"%s\" -> %d (want %d)", c[i].name, st, c[i].want); fr(res); free(req); }
        {   char *req = preview(base, "wide", 64, 64, NULL); const char *two[2]; int s0, s2, s3, s4; char p2[900], p3[900];
            imgpath(p, sizeof p, "r_np0"); imgpath(p2, sizeof p2, "r_np2b"); two[0] = p; two[1] = p2;
            res = NULL; s0 = runp(req, NULL, 0, NULL, &res, NULL, 0); fr(res);
            res = NULL; s2 = runp(req, two, 2, NULL, &res, NULL, 0); fr(res);
            snprintf(p3, sizeof p3, "%s\\no_such_dir\\x\\p.png", g_out); { const char *pp[1] = { p3 }; res = NULL; s3 = runp(req, pp, 1, NULL, &res, NULL, 0); save_res("R028", res); fr(res); }
            { const char *pp[1] = { "" }; res = NULL; s4 = runp(req, pp, 1, NULL, &res, NULL, 0); fr(res); }
            CHECK("R026", s0 == BBF_E_ARG && s2 == BBF_E_ARG && s4 == BBF_E_ARG && !file_exists(p) && !file_exists(p2), "render_preview with 0 / 2 / empty paths -> %d %d %d (E_ARG), nothing written", s0, s2, s4);
            { char d[900]; snprintf(d, sizeof d, "%s\\no_such_dir\\x", g_out);
              CHECK("R028", s3 == BBF_E_IO && !file_exists(p3) && !file_exists(d), "output in a missing directory -> %d (E_IO), nothing created (dir created: %s)", s3, file_exists(d) ? "yes" : "no"); }
            free(req);
        }
        {   char *req = preview(base, "nope", 64, 64, NULL); imgpath(p, sizeof p, "r_nf"); { const char *pp[1] = { p }; res = NULL; st = runp(req, pp, 1, NULL, &res, NULL, 0); }
            save_res("R029", res); CHECK("R029", st == BBF_E_NOT_FOUND && status_is(res, "BBF_E_NOT_FOUND") && !file_exists(p), "unknown shot -> %d with result, nothing written", st); fr(res); free(req); }
    }
    /* non-mutation: sentinel file kept on rejection; replaced atomically on success */
    {   char *bad = subst(base, "\"units\":\"m\"", "\"units\":\"ft\""), *req = preview(bad, "wide", 64, 64, NULL); size_t n; char *b;
        imgpath(p, sizeof p, "r_sentinel"); write_file(p, "SENTINEL", 8);
        { const char *pp[1] = { p }; res = NULL; st = runp(req, pp, 1, NULL, &res, NULL, 0); }
        b = read_file(p, &n);
        { char dir[900]; snprintf(dir, sizeof dir, "%s\\img", g_out);
          CHECK("R030", st == BBF_E_FORMAT && b && n == 8 && !memcmp(b, "SENTINEL", 8) && count_glob(dir, "*.part") == 0, "rejected scene: existing output untouched, no .part left (rc %d)", st); }
        free(b); fr(res); free(req); free(bad);
        req = preview(base, "wide", 64, 64, NULL); { const char *pp[1] = { p }; res = NULL; st = runp(req, pp, 1, NULL, &res, NULL, 0); }
        b = read_file(p, &n);
        CHECK("R031", st == BBF_OK && b && n > 8 && !memcmp(b, "\x89PNG", 4), "valid render replaces an existing file (%zu bytes PNG)", n);
        free(b); fr(res); free(req);
    }
    /* determinism: repeat, fresh instance, member order */
    {   char *rs = NULL; render_to("r_det_a", base, "wide", 640, 360, &rs, NULL); sha_of_res(rs, sha1); fr(rs);
        render_to("r_det_b", base, "wide", 640, 360, &rs, NULL); sha_of_res(rs, sha2); fr(rs);
        inst_down(); inst_up(g_pkg);
        render_to("r_det_c", base, "wide", 640, 360, &rs, NULL); sha_of_res(rs, sha3); fr(rs);
        CHECK("R040", sha1[0] && !strcmp(sha1, sha2) && !strcmp(sha1, sha3), "640x360 preview bytes identical: repeat and fresh instance (%.16s…)", sha1);
        {   char *ws = subst(base, "\"objects\":[{\"id\":\"counter\"", "\"objects\":[ {\"id\":\"counter\""); render_to("r_det_d", ws, "wide", 640, 360, &rs, NULL); sha_of_res(rs, sha2); fr(rs); free(ws);
            CHECK("R041", !strcmp(sha1, sha2), "whitespace-different request -> identical bytes"); }
        {   qobj o2[2] = { o[1], o[0] }; char *sw = scene_json(&r, o2, 2, s, 2); render_to("r_det_e", sw, "wide", 640, 360, &rs, NULL); sha_of_res(rs, sha2); fr(rs); free(sw);
            rec("R042", "INFO", "object array order swapped (a different canonical scene): bytes %s", !strcmp(sha1, sha2) ? "identical" : "differ (array order is scene content; not required to match)"); }
    }
    /* concurrency: 2 (declared max_concurrent_jobs) and 4 threads */
    {   job j[4]; HANDLE th[4]; char *req = preview(base, "wide", 640, 360, NULL); char pp[4][900]; int k, ok = 1; double t0;
        for (k = 0; k < 4; k++) { char nm[32]; snprintf(nm, sizeof nm, "r_conc_%d", k); imgpath(pp[k], sizeof pp[k], nm); j[k].req = req; j[k].path = pp[k]; j[k].sha[0] = 0; }
        t0 = now_ms(); for (k = 0; k < 2; k++) th[k] = (HANDLE)_beginthreadex(NULL, 0, job_run, &j[k], 0, NULL);
        WaitForMultipleObjects(2, th, TRUE, INFINITE); for (k = 0; k < 2; k++) CloseHandle(th[k]);
        CHECK("R050", j[0].st == 0 && j[1].st == 0 && !strcmp(j[0].sha, sha1) && !strcmp(j[1].sha, sha1), "2 concurrent renders on 2 threads: OK, bytes identical to the single-thread render (%.0f ms)", now_ms() - t0);
        for (k = 0; k < 4; k++) th[k] = (HANDLE)_beginthreadex(NULL, 0, job_run, &j[k], 0, NULL);
        WaitForMultipleObjects(4, th, TRUE, INFINITE); for (k = 0; k < 4; k++) { CloseHandle(th[k]); ok &= j[k].st == 0 && !strcmp(j[k].sha, sha1); }
        CHECK("R051", ok && D->active_work(M) == 0, "4 concurrent renders (above the declared 2): all OK and identical; active_work back to 0");
        free(req);
    }
    /* placeholders */
    {   qobj o2[2]; char *sc; memcpy(o2, o, sizeof o2); o2[1].asset = "qa_missing_thing"; sc = scene_json(&r, o2, 2, s, 2);
        st = render_to("r_placeholder", sc, "wide", 640, 360, &res, NULL); save_res("R060", res);
        CHECK("R060", st == BBF_OK && res && strstr(res, "1 missing asset drawn as placeholder"), "unknown asset -> OK, placeholder reported in message (image checked by qa_images.py)"); fr(res); free(sc); }
    /* big frames: time + memory */
    {   int sz[] = { 4096, 8192 }; for (i = 0; i < 2; i++) { HANDLE h; procmem a = pm_now(); char nm[40]; snprintf(nm, sizeof nm, "r_big_%d", sz[i]); h = samp_start(); st = render_to(nm, base, "wide", sz[i], sz[i], &res, &ms); samp_stop(h);
            rec(i ? "R071" : "R070", st == BBF_OK ? "PASS" : "FAIL", "%dx%d render -> %d in %.0f ms; private %.0f MB before, sampled peak private %.0f MB / WS %.0f MB", sz[i], sz[i], st, ms, a.priv_mb, g_pk_priv, g_pk_ws); fr(res); { imgpath(p, sizeof p, nm); if (i) DeleteFileA(p); } } }
    free(base);
}

static void suite_cancel(void) {
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[2] = { {"counter", "counter", {0, 0.9, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[1] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50} };
    char *base = scene_json(&r, o, 2, s, 1), *req = preview(base, "wide", 4096, 4096, NULL), *res, p[900], dir[900]; int i, st; double worst = 0, full;
    snprintf(dir, sizeof dir, "%s\\img", g_out);
    {   double t0 = now_ms(); const char *pp[1]; imgpath(p, sizeof p, "c_full"); pp[0] = p; res = NULL; runp(req, pp, 1, NULL, &res, NULL, 0); full = now_ms() - t0; fr(res); DeleteFileA(p); }
    rec("C000", "INFO", "uncancelled 4096x4096 render takes %.0f ms", full);
    {   double at[] = { 5, 50, 200, 600, 1200 }; int use_all[] = { 0, 0, 1, 0, 1 };
        for (i = 0; i < 5; i++) {
            prog pg; canceller c; HANDLE th; const char *pp[1]; char id[8], nm[32]; double t_ret;
            memset(&pg, 0, sizeof pg); c.p = &pg; c.at = at[i]; c.use_all = use_all[i]; c.t_set = 0;
            snprintf(nm, sizeof nm, "c_%d", i); imgpath(p, sizeof p, nm); pp[0] = p; DeleteFileA(p);
            th = (HANDLE)_beginthreadex(NULL, 0, cancel_after, &c, 0, NULL);
            res = NULL; st = runp(req, pp, 1, &pg, &res, NULL, 0); t_ret = now_ms();
            WaitForSingleObject(th, INFINITE); CloseHandle(th);
            snprintf(id, sizeof id, "C%03d", i + 1); save_res(id, res);
            if (st == BBF_CANCELLED && t_ret - c.t_set > worst) worst = t_ret - c.t_set;
            CHECK(id, st == BBF_CANCELLED && status_is(res, "BBF_CANCELLED") && t_ret - c.t_set <= 250 && !file_exists(p) && count_glob(dir, "*.part") == 0 && pg.nonmono == 0 && pg.bad_thread == 0,
                  "%s after %.0f ms: rc %d, return %.1f ms after the flag (contract 250 ms), no output, no .part, progress %d reports monotonic on caller thread", use_all[i] ? "cancel_all" : "progress->cancel", at[i], st, t_ret - c.t_set, pg.reports);
            fr(res);
        }
    }
    rec("C010", worst <= 250 ? "PASS" : "FAIL", "worst cancellation return latency %.1f ms (4096x4096 quality path)", worst);
    {   prog pg; const char *pp[1]; memset(&pg, 0, sizeof pg); pg.cancel = 1; imgpath(p, sizeof p, "c_pre"); pp[0] = p; res = NULL; st = runp(req, pp, 1, &pg, &res, NULL, 0);
        CHECK("C011", st == BBF_CANCELLED && !file_exists(p), "cancel flag set before the call -> %d, nothing written", st); fr(res); }
    {   /* cancel_all is not sticky: next call completes */
        char *small = preview(base, "wide", 64, 64, NULL); const char *pp[1]; imgpath(p, sizeof p, "c_after"); pp[0] = p; D->cancel_all(M); res = NULL; st = runp(small, pp, 1, NULL, &res, NULL, 0);
        CHECK("C012", st == BBF_OK, "call after an idle cancel_all() completes (flag not sticky) -> %d", st); fr(res); free(small); }
    /* deadline */
    {   int dl[] = { 1, 100, 400 }; for (i = 0; i < 3; i++) {
            char d[16], *rq, id[8]; const char *pp[1]; double t0, el; snprintf(d, sizeof d, "%d", dl[i]); rq = preview(base, "wide", 4096, 4096, d);
            imgpath(p, sizeof p, "c_deadline"); DeleteFileA(p); pp[0] = p; res = NULL; t0 = now_ms(); st = runp(rq, pp, 1, NULL, &res, NULL, 0); el = now_ms() - t0;
            snprintf(id, sizeof id, "C02%d", i); save_res(id, res);
            CHECK(id, st == BBF_E_TIMEOUT && !file_exists(p) && el <= dl[i] + 250, "deadline_ms %d on a %.0f ms render: rc %d after %.0f ms (overrun %.0f ms; QA bound deadline + 250 ms), file %s", dl[i], full, st, el, el - dl[i], file_exists(p) ? "WRITTEN" : "absent");
            fr(res); free(rq); } }
    CHECK("C030", D->active_work(M) == 0, "active_work 0 after the cancellation cases");
    free(req); free(base);
}

static void suite_geometry(void) {
    /* rendered for qa_images.py: centroid / extent of the green box vs an independent pinhole projection */
    struct { const char *name; double ox, oy, oz, rz, sx, sy, sz, cx, cy, cz, tx, ty, tz, fov; int w, h; } g[] = {
        { "g_center",   0, 0, 0, 0, 2, 2, 2,      0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_right",    0.8, 0, 0, 0, 2, 2, 2,    0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_left",     -0.8, 0, 0, 0, 2, 2, 2,   0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_far",      0, 2, 0, 0, 2, 2, 2,      0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_up",       0, 0, 0.6, 0, 2, 2, 2,    0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_fov30",    0, 0, 0, 0, 2, 2, 2,      0, -4, 1.2,  0, 0, 0.3, 30, 640, 360 },
        { "g_vertical", 0, 0, 0, 0, 2, 2, 2,      0, -4, 1.2,  0, 0, 0.3, 50, 360, 640 },
        { "g_long0",    0, 0, 0, 0, 10, 1, 1,     0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_long90",   0, 0, 0, 90, 10, 1, 1,    0, -4, 1.2,  0, 0, 0.3, 50, 640, 360 },
        { "g_side",     0, 0, 0, 0, 2, 2, 2,      4, 0, 1.2,   0, 0, 0.3, 50, 640, 360 },
    };
    int i; char *res;
    FILE *f; char p[900]; snprintf(p, sizeof p, "%s\\geometry.json", g_out); f = fopen(p, "w"); fprintf(f, "[\n");
    for (i = 0; i < (int)(sizeof g / sizeof g[0]); i++) {
        char *sc = geo_scene(g[i].ox, g[i].oy, g[i].oz, g[i].rz, g[i].sx, g[i].sy, g[i].sz, g[i].cx, g[i].cy, g[i].cz, g[i].tx, g[i].ty, g[i].tz, g[i].fov);
        int st = render_to(g[i].name, sc, "cam", g[i].w, g[i].h, &res, NULL);
        fprintf(f, "%s{\"name\":\"%s\",\"status\":%d,\"obj\":[%g,%g,%g],\"rz\":%g,\"scale\":[%g,%g,%g],\"cam\":[%g,%g,%g],\"target\":[%g,%g,%g],\"fov\":%g,\"w\":%d,\"h\":%d}\n", i ? "," : "",
                g[i].name, st, g[i].ox, g[i].oy, g[i].oz, g[i].rz, g[i].sx, g[i].sy, g[i].sz, g[i].cx, g[i].cy, g[i].cz, g[i].tx, g[i].ty, g[i].tz, g[i].fov, g[i].w, g[i].h);
        fr(res); free(sc);
    }
    fprintf(f, "]\n"); fclose(f);
    rec("G000", "INFO", "%d geometry renders written for qa_images.py", (int)(sizeof g / sizeof g[0]));
}

static void suite_packs(void) {
    /* pinned asset packs (installed by the workflow from the canonical asset-pack archives beside the engine) */
    char pins_ok[600], pins_bad[600], pins_ver[600], pins_dep[600], *sc, *res; int st;
    qroom r = {6, 5, 3, "measured", "indoor", 1, NULL, NULL};
    qobj o[2] = { {"sofa", "sofa_two_seat", {0, 1, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"lamp", "lamp_ceiling_dome", {0, 1, 2.2}, {0, 0, 0}, {1, 1, 1}, 0, {0}} };
    qshot s = {"wide", 0, {0, -2.5, 1.5}, {0, 1, 0.6}, 55};
    snprintf(pins_ok, sizeof pins_ok, "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"},{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}");
    snprintf(pins_dep, sizeof pins_dep, "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"}");
    snprintf(pins_bad, sizeof pins_bad, "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"%064d\"}", 1);
    snprintf(pins_ver, sizeof pins_ver, "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.0\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"}");
    r.pins = pins_ok; sc = scene_json(&r, o, 2, &s, 1);
    vcase("P001", "pins bb.assets.interior + bb.materials.core 1.0.1 with the installed pack.json identities", sc, 1, NULL);
    st = render_to("p_pinned", sc, "wide", 640, 360, &res, NULL); save_res("P002", res);
    CHECK("P002", st == BBF_OK && res && !strstr(res, "placeholder"), "render with exact pins: OK, no placeholder message (\"%.60s\")", res && strstr(res, "\"message\":") ? strstr(res, "\"message\":") : ""); fr(res); free(sc);
    r.pins = pins_dep; sc = scene_json(&r, o, 2, &s, 1);
    st = render_to("p_pinned_deponly", sc, "wide", 640, 360, &res, NULL); save_res("P003", res);
    rec("P003", st == BBF_OK ? "PASS" : "FAIL", "pin of bb.assets.interior only (dependency bb.materials.core not pinned): rc %d, message \"%.80s\" (closure loaded dependencies-first per DIRECTOR_ENGINE M5)", st, res && strstr(res, "\"message\":") ? strstr(res, "\"message\":") : ""); fr(res); free(sc);
    r.pins = pins_bad; sc = scene_json(&r, o, 2, &s, 1);
    vcase("P004", "pin with a different identity hash", sc, 0, "package_hash_mismatch");
    st = render_to("p_badhash", sc, "wide", 640, 360, &res, NULL); save_res("P005", res);
    CHECK("P005", st == BBF_OK && res && strstr(res, "2 missing assets drawn as placeholders"), "render with a mismatching pin: the installed pack is NOT used (2 placeholders)"); fr(res); free(sc);
    r.pins = pins_ver; sc = scene_json(&r, o, 2, &s, 1);
    vcase("P006", "pin of version 1.0.0 (1.0.1 installed)", sc, 1, NULL);
    st = render_to("p_otherver", sc, "wide", 640, 360, &res, NULL); save_res("P007", res);
    CHECK("P007", st == BBF_OK && res && strstr(res, "2 missing assets drawn as placeholders"), "pinned 1.0.0 not installed: 1.0.1 never substituted (2 placeholders)"); fr(res); free(sc);
    r.pins = NULL; sc = scene_json(&r, o, 2, &s, 1);
    vcase("P008", "pack assets referenced without any pin", sc, 0, "unknown_asset");
    st = render_to("p_nopin", sc, "wide", 640, 360, &res, NULL); save_res("P009", res);
    CHECK("P009", st == BBF_OK && res && strstr(res, "2 missing assets drawn as placeholders"), "no pin: installed pack never used implicitly (2 placeholders)"); fr(res); free(sc);
}


/* ------------------------------------------------------------------ non-ASCII paths (contract: every path is UTF-8) */
static void wcopy_tree(const wchar_t *src, const wchar_t *dst) {
    wchar_t pat[1024], a[1024], b[1024]; WIN32_FIND_DATAW fd; HANDLE h;
    CreateDirectoryW(dst, NULL); swprintf(pat, 1024, L"%ls\\*", src); h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
         swprintf(a, 1024, L"%ls\\%ls", src, fd.cFileName); swprintf(b, 1024, L"%ls\\%ls", dst, fd.cFileName);
         if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) wcopy_tree(a, b); else CopyFileW(a, b, FALSE); } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void suite_unicode(void) {
    /* the same installed packs copied under an ASCII root and under a Persian-named root; the engine gets UTF-8 paths */
    static const char *names[2] = { "ascii", "\xD9\xBE\xD9\x88\xD8\xB4\xD9\x87" };   /* "پوشه" */
    wchar_t wsrc[600], wroot[600], w1[700], w2[700]; char u8root[600], pkgdir[800], out[800]; int i;
    const char *pins = "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"},{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}";
    qroom r = {6, 5, 3, "measured", "indoor", 1, NULL, NULL};
    qobj o[1] = { {"sofa", "sofa_two_seat", {0, 1, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}} };
    qshot s = {"wide", 0, {0, -2.5, 1.5}, {0, 1, 0.6}, 55};
    char *sc; r.pins = pins; sc = scene_json(&r, o, 1, &s, 1);
    MultiByteToWideChar(CP_UTF8, 0, g_pkg, -1, wsrc, 600);
    { wchar_t *q = wcsstr(wsrc, L"\\bb.director\\0.5.2"); if (q) *q = 0; }   /* <root> of the installed layout */
    for (i = 0; i < 2; i++) {
        char *req, *res = NULL; const char *pp[1]; int st, okfile; wchar_t wn[64];
        MultiByteToWideChar(CP_UTF8, 0, names[i], -1, wn, 64);
        swprintf(wroot, 600, L"C:\\qa_u\\%ls", wn); CreateDirectoryW(L"C:\\qa_u", NULL); CreateDirectoryW(wroot, NULL);
        swprintf(w1, 700, L"%ls\\packages", wroot); CreateDirectoryW(w1, NULL);
        swprintf(w1, 700, L"%ls\\packages\\bb.director", wroot); CreateDirectoryW(w1, NULL); swprintf(w1, 700, L"%ls\\packages\\bb.director\\0.5.2", wroot); CreateDirectoryW(w1, NULL);
        swprintf(w1, 700, L"%ls\\bb.assets.interior", wsrc); swprintf(w2, 700, L"%ls\\packages\\bb.assets.interior", wroot); wcopy_tree(w1, w2);
        swprintf(w1, 700, L"%ls\\bb.materials.core", wsrc); swprintf(w2, 700, L"%ls\\packages\\bb.materials.core", wroot); wcopy_tree(w1, w2);
        snprintf(u8root, sizeof u8root, "C:\\qa_u\\%s", names[i]);
        snprintf(pkgdir, sizeof pkgdir, "%s\\packages\\bb.director\\0.5.2", u8root);
        snprintf(out, sizeof out, "%s\\preview.png", u8root);
        inst_down(); if (inst_up(pkgdir)) { rec(i ? "U002" : "U001", "FAIL", "create with package_dir under %s root", names[i]); continue; }
        req = preview(sc, "wide", 320, 180, NULL); pp[0] = out;
        st = runp(req, pp, 1, NULL, &res, NULL, 0); save_res(i ? "U002" : "U001", res);
        swprintf(w2, 700, L"%ls\\preview.png", wroot); okfile = GetFileAttributesW(w2) != INVALID_FILE_ATTRIBUTES;
        CHECK(i ? "U002" : "U001", st == BBF_OK && okfile && res && !strstr(res, "placeholder"),
              "%s root (UTF-8 package_dir + output path): rc %d, output at the UTF-8 path %s, message \"%.70s\"", i ? "Persian-named" : "ASCII", st, okfile ? "exists" : "MISSING", res && strstr(res, "\"message\":") ? strstr(res, "\"message\":") + 10 : "");
        fr(res); free(req);
    }
    inst_down(); inst_up(g_pkg); free(sc);
}

static void suite_resources(void) {
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[2] = { {"counter", "counter", {0, 0.9, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[1] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50} };
    char *base = scene_json(&r, o, 2, s, 1), *req = preview(base, "wide", 640, 360, NULL), *res, p[900]; int i; procmem m0, m50, m100, m200, m; const char *pp[1]; double c0, c1, t0;
    imgpath(p, sizeof p, "res_loop"); pp[0] = p;
    {   double pv[7]; int k = 0; procmem mm; m0 = pm_now(); pv[k++] = m0.priv_mb;
        for (i = 1; i <= 600; i++) { res = NULL; runp(req, pp, 1, NULL, &res, NULL, 0); fr(res); if (i % 100 == 0) { mm = pm_now(); pv[k++] = mm.priv_mb; } }
        m200 = pm_now(); m50 = m0; m100 = m0;
        CHECK("L001", pv[6] - pv[2] < 4 && m200.threads == m0.threads && m200.handles <= m0.handles + 4,
              "600 renders (640x360) in one instance: private MB after 0/100/.../600 = %.1f %.1f %.1f %.1f %.1f %.1f %.1f (QA bound: < 4 MB growth from 200 to 600), threads %d -> %d, handles %lu -> %lu",
              pv[0], pv[1], pv[2], pv[3], pv[4], pv[5], pv[6], m0.threads, m200.threads, m0.handles, m200.handles); }
    /* idle: no thread, no CPU while nothing is asked */
    m = pm_now(); c0 = cpu_ms(); t0 = now_ms(); Sleep(3000); c1 = cpu_ms();
    CHECK("L002", c1 - c0 < 30 && m.threads == 1, "idle 3 s after work: process CPU %.1f ms over %.0f ms; threads %d (host main only)", c1 - c0, now_ms() - t0, m.threads);
    {   char who[2000]; double tw = now_ms(); int nt;   /* C-10 diagnostics: who owns the extra threads, and do they time out */
        thread_origins(who, sizeof who);
        rec("L003", "INFO", "[C-10 diagnostic] threads other than the host main thread at L002: %s", who[0] ? who : "none");
        while ((nt = thread_count()) > 1 && now_ms() - tw < 60000) Sleep(250);
        thread_origins(who, sizeof who);
        rec("L004", "INFO", "[C-10 diagnostic] thread count %d after waiting %.0f ms more (no engine call in between); remaining: %s", nt, now_ms() - tw, who[0] ? who : "none");
    }
    free(req); free(base);
}

static int cmd_suite(const char *dll, const char *pkg, const char *fixdir, const char *out) {
    char p[900];
    snprintf(g_out, sizeof g_out, "%s", out); snprintf(g_fix, sizeof g_fix, "%s", fixdir); snprintf(g_pkg, sizeof g_pkg, "%s", pkg);
    CreateDirectoryA(out, NULL); snprintf(p, sizeof p, "%s\\res", out); CreateDirectoryA(p, NULL); snprintf(p, sizeof p, "%s\\img", out); CreateDirectoryA(p, NULL); snprintf(p, sizeof p, "%s\\req", out); CreateDirectoryA(p, NULL);
    snprintf(p, sizeof p, "%s\\results.jsonl", out); g_jl = fopen(p, "w");
    host_init();
    { procmem m = pm_now(); rec("D000", "INFO", "host start: threads %d handles %lu private %.1f MB", m.threads, m.handles, m.priv_mb); }
    if (load(dll)) { rec("D000", "FAIL", "cannot load %s", dll); return 1; }
    suite_abi(dll);
    if (!E) return 1;
    suite_envelope();
    suite_scene();
    suite_fixtures();
    suite_render();
    suite_cancel();
    suite_geometry();
    suite_packs();
    suite_unicode();
    suite_resources();
    inst_down();
    {   procmem m; FreeLibrary(g_lib); m = pm_now();
        CHECK("D099", GetModuleHandleA("bb_director.dll") == NULL, "image unmapped after destroy + FreeLibrary; threads %d", m.threads); }
    printf("qa_dir_host suite: %d PASS, %d FAIL, %d INFO\n", g_pass, g_fail, g_info);
    fclose(g_jl);
    return g_fail ? 1 : 0;
}

static int cmd_cycles(const char *dll, const char *pkg, const char *out, int n) {
    int i; procmem m1 = {0}, mN; char sha0[65] = "", sha[65], p[900]; int same = 1, unmapped = 1;
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[1] = { {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[1] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50} };
    char *sc = scene_json(&r, o, 1, s, 1), *req = preview(sc, "wide", 320, 180, NULL), *res; const char *pp[1];
    snprintf(g_out, sizeof g_out, "%s", out); snprintf(g_pkg, sizeof g_pkg, "%s", pkg); CreateDirectoryA(out, NULL); host_init();
    snprintf(p, sizeof p, "%s\\cycle.png", out); pp[0] = p;
    printf("cycle,private_mb,ws_mb,threads,handles\n");
    for (i = 0; i < n; i++) {
        if (load(dll) || inst_up(pkg)) { printf("cycle %d load failed\n", i); return 1; }
        res = NULL; runp(req, pp, 1, NULL, &res, NULL, 0); sha_of_res(res, sha); fr(res);
        if (!sha0[0]) snprintf(sha0, sizeof sha0, "%s", sha); else if (strcmp(sha, sha0)) same = 0;
        inst_down(); FreeLibrary(g_lib); if (GetModuleHandleA("bb_director.dll")) unmapped = 0;
        mN = pm_now(); if (i == 1) m1 = mN;
        printf("%d,%.1f,%.1f,%d,%lu\n", i, mN.priv_mb, mN.ws_mb, mN.threads, mN.handles);
    }
    printf("%s L010 %d load/create/render/destroy/FreeLibrary cycles: output identical %s, image unmapped each time %s; private %.1f -> %.1f MB, threads %d -> %d, handles %lu -> %lu (cycle 1 -> last)\n",
           same && unmapped && mN.priv_mb - m1.priv_mb < 4 && mN.threads == m1.threads && mN.handles <= m1.handles + 2 ? "PASS" : "FAIL", n, same ? "yes" : "NO", unmapped ? "yes" : "NO", m1.priv_mb, mN.priv_mb, m1.threads, mN.threads, m1.handles, mN.handles);
    free(req); free(sc);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 6 && !strcmp(argv[1], "suite")) return cmd_suite(argv[2], argv[3], argv[4], argv[5]);
    if (argc >= 6 && !strcmp(argv[1], "cycles")) return cmd_cycles(argv[2], argv[3], argv[4], atoi(argv[5]));
    fprintf(stderr, "usage: qa_dir_host suite DLL PKGDIR FIXTURES OUT | cycles DLL PKGDIR OUT N\n");
    return 2;
}
