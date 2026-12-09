/* PH05-M-QA02 (QA-owned) - focused independent delta checks on the EXACT remediated bb_director.dll (bb.director 0.5.2,
 * archive 8b0d47e2..., dll sha256 3bb1853f...; run 48372999699, tested executable 757e2da). Compiled with MSVC against the
 * FROZEN headers only (include/bbf/bbf_module.h, contracts/v1/native/bbf_interop_v1.h). The engine is never rebuilt.
 * Reuses the helpers of the original PH05-M-QA01 host (qa/phase05/director/host/qa_dir_host.c, unchanged) by inclusion.
 *
 *   qa_delta_host checks DLL PKGDIR ARTDIR OUT     F1 / F5 / F6 / F7 / F11 targeted cases (PASS|FAIL|INFO id - details)
 *   qa_delta_host res    DLL PKGDIR OUT N          bounded L001/L002 experiment in a fresh process: clean baseline (threads
 *                                                  settled first), heap attribution (HeapSummary of the process heap the
 *                                                  UCRT malloc uses), thread attribution (start module + CPU per thread)
 * Criteria are the original QA criteria where a check re-runs one (L001: < 4 MB private growth 200->600, threads equal,
 * handles <= +4; L002: < 30 ms CPU in 3 s idle and 1 thread); nothing here relaxes a PH05-M-QA01 threshold. */
#define main qa01_host_main_unused
#include "../host/qa_dir_host.c"
#undef main
#include "bbf/bbf_platform.h"   /* BBF_ROOT_PACKAGES (frozen header) */

/* --------------------------------------------------------------- attribution helpers */
typedef LONG (WINAPI *dq_ntqit_fn)(HANDLE, int, PVOID, ULONG, PULONG);
typedef struct { size_t allocated, committed; int ok; } heapsum;
static heapsum heap_now(void) {
    heapsum r = {0, 0, 0}; HEAP_SUMMARY hs; memset(&hs, 0, sizeof hs); hs.cb = sizeof hs;
    if (HeapSummary(GetProcessHeap(), 0, &hs)) { r.allocated = hs.cbAllocated; r.committed = hs.cbCommitted; r.ok = 1; }
    return r;
}
/* every thread other than the caller: id, start module+offset, user+kernel CPU ms */
static int thread_report(char *out, size_t cap, double *cpu_other) {
    DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId(); THREADENTRY32 te; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    dq_ntqit_fn q = (dq_ntqit_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread"); size_t n = 0; int k = 0;
    out[0] = 0; if (cpu_other) *cpu_other = 0; if (s == INVALID_HANDLE_VALUE) return -1;
    te.dwSize = sizeof te;
    if (Thread32First(s, &te)) do {
        HANDLE h; void *start = NULL; HMODULE mod = NULL; char path[MAX_PATH] = "?", *base; FILETIME a, b, kt, ut; double ms = 0;
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        k++;
        h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (h && q) q(h, 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof start, NULL);
        if (h && GetThreadTimes(h, &a, &b, &kt, &ut)) { ULARGE_INTEGER x, y; x.LowPart = kt.dwLowDateTime; x.HighPart = kt.dwHighDateTime; y.LowPart = ut.dwLowDateTime; y.HighPart = ut.dwHighDateTime; ms = (double)(x.QuadPart + y.QuadPart) / 10000.0; }
        if (h) CloseHandle(h);
        if (cpu_other) *cpu_other += ms;
        if (start && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)start, &mod)) GetModuleFileNameA(mod, path, sizeof path);
        base = strrchr(path, '\\'); base = base ? base + 1 : path;
        if (n + 1 < cap) n += (size_t)snprintf(out + n, cap - n, "%s[tid %lu %s+0x%llx cpu %.1f ms]", n ? " " : "", (unsigned long)te.th32ThreadID, base,
                                               (unsigned long long)(mod ? (ULONG_PTR)start - (ULONG_PTR)mod : (ULONG_PTR)start), ms);
    } while (Thread32Next(s, &te));
    CloseHandle(s);
    return k;
}
static double thread_cpu_self(void) { FILETIME a, b, k, u; ULARGE_INTEGER x, y; GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u); x.LowPart = k.dwLowDateTime; x.HighPart = k.dwHighDateTime; y.LowPart = u.dwLowDateTime; y.HighPart = u.dwHighDateTime; return (double)(x.QuadPart + y.QuadPart) / 10000.0; }

static void u8w(const char *u8, wchar_t *w, int cap) { MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, cap); }
static int wexists(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static unsigned char *wread(const wchar_t *p, size_t *n) {
    FILE *f = _wfopen(p, L"rb"); unsigned char *b; long L; *n = 0; if (!f) return NULL;
    fseek(f, 0, SEEK_END); L = ftell(f); fseek(f, 0, SEEK_SET); b = (unsigned char *)malloc((size_t)L + 1);
    if (b && fread(b, 1, (size_t)L, f) != (size_t)L) { free(b); b = NULL; } fclose(f); if (b) *n = (size_t)L; return b;
}
static int wcount_part(const wchar_t *dir) { wchar_t q[1100]; WIN32_FIND_DATAW fd; HANDLE h; int n = 0; swprintf(q, 1100, L"%ls\\*.part", dir); h = FindFirstFileW(q, &fd); if (h == INVALID_HANDLE_VALUE) return 0; do n++; while (FindNextFileW(h, &fd)); FindClose(h); return n; }
static void wmkdirs(const wchar_t *p) { wchar_t t[1100]; size_t i; wcsncpy(t, p, 1099); t[1099] = 0; for (i = 3; t[i]; i++) if (t[i] == L'\\') { t[i] = 0; CreateDirectoryW(t, NULL); t[i] = L'\\'; } CreateDirectoryW(t, NULL); }

#define PIN_OK "{\"package_id\":\"bb.assets.interior\",\"version\":\"1.0.1\",\"sha256\":\"1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159\"},{\"package_id\":\"bb.materials.core\",\"version\":\"1.0.1\",\"sha256\":\"7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c\"}"
static char *pinned_scene(void) {
    qroom r = {6, 5, 3, "measured", "indoor", 1, NULL, PIN_OK};
    qobj o[2] = { {"sofa", "sofa_two_seat", {0, 1, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"lamp", "lamp_ceiling_dome", {0, 1, 2.2}, {0, 0, 0}, {1, 1, 1}, 0, {0}} };
    qshot s = {"wide", 0, {0, -2.5, 1.5}, {0, 1, 0.6}, 55};
    return scene_json(&r, o, 2, &s, 1);
}
static char *heavy_scene(void) {
    qroom r = {6, 5, 3, "estimated", "indoor", 2, "1", NULL};
    qobj o[2] = { {"counter", "counter", {0, 0.9, 0}, {0, 0, 0}, {1, 1, 1}, 0, {0}}, {"box", "product_box", {0.2, 0.8, 1}, {-15, 0, 0}, {1, 1, 1}, 1, {0.8, 0.3, 0.2}} };
    qshot s[1] = { {"wide", 0, {0, -3, 1.6}, {0, 0.8, 1}, 50} };
    return scene_json(&r, o, 2, s, 1);
}
static int run_wpath(const char *req, const char *u8out, char **res) { const char *pp[1]; pp[0] = u8out; return runp(req, pp, 1, NULL, res, NULL, 0); }

/* --------------------------------------------------------------- F11 host table */
typedef struct { bbf_host_api h; unsigned char pad[64]; } host_big;
static const char *g_pathroot = "";
static const char *hpath_root(int k) { return k == BBF_ROOT_PACKAGES ? g_pathroot : ""; }
static void f11(void) {
    bbf_module_inst *m; char e[300]; int rc; host_big hb; bbf_host_api h; size_t through_path = offsetof(bbf_host_api, path) + sizeof(void *);
    struct { const char *id; uint32_t abi, size; int want_ok; const char *what; } c[] = {
        { "Q11-01", 0, (uint32_t)sizeof(bbf_host_api), 0, "abi 0" },
        { "Q11-02", 2, (uint32_t)sizeof(bbf_host_api), 0, "abi 2 (different major)" },
        { "Q11-03", 0xFFFFFFFFu, (uint32_t)sizeof(bbf_host_api), 0, "abi ~0" },
        { "Q11-04", 1, 0, 0, "abi 1 size 0" },
        { "Q11-05", 1, 8, 0, "abi 1 size 8 ({abi,size} only)" },
        { "Q11-06", 1, (uint32_t)(through_path - 1), 0, "abi 1 size one byte short of path" },
        { "Q11-07", 1, (uint32_t)through_path, 1, "abi 1 size exactly through path (fields beyond poisoned)" },
        { "Q11-08", 1, (uint32_t)sizeof(host_big), 1, "abi 1 size larger than this header's table (+64)" },
    };
    int i;
    for (i = 0; i < (int)(sizeof c / sizeof c[0]); i++) {
        memset(&hb, 0, sizeof hb); hb.h = g_host; hb.h.abi = c[i].abi; hb.h.size = c[i].size;
        if (c[i].size == through_path) { hb.h.locale = (const char *(*)(void))(uintptr_t)0x10; hb.h.network_available = (int (*)(void))(uintptr_t)0x10; }  /* must never be called */
        memset(hb.pad, 0xCC, sizeof hb.pad);
        m = NULL; e[0] = 0; rc = D->create(&hb.h, g_pkg, &m, e, sizeof e);
        if (c[i].want_ok) {
            int ok = rc == BBF_OK && m != NULL;
            if (m) { const bbf_engine_v1 *t = (const bbf_engine_v1 *)D->query(m, BBF_CAP_DIRECTOR_V1); char *res = NULL; const bbf_engine_v1 *se = E; bbf_module_inst *sm = M;
                     if (t) { E = t; M = m; { char *rq = wrap("validate_scene", "{}", NULL, NULL); runp(rq, NULL, 0, NULL, &res, NULL, 0); free(rq); } fr(res); E = se; M = sm; }
                     ok = ok && t != NULL; D->destroy(m); }
            CHECK(c[i].id, ok, "create with host %s -> rc %d, instance %s (accepted, usable)", c[i].what, rc, m ? "yes" : "no");
        } else
            CHECK(c[i].id, rc == BBF_E_INCOMPATIBLE && m == NULL && e[0], "create with host %s -> rc %d (want %d BBF_E_INCOMPATIBLE), instance %s, err \"%.80s\"", c[i].what, rc, BBF_E_INCOMPATIBLE, m ? "CREATED" : "none", e);
    }
    m = NULL; rc = D->create(NULL, g_pkg, &m, e, sizeof e);
    CHECK("Q11-09", rc == BBF_OK && m, "create with NULL host -> rc %d (documented: no host services; accepted)", rc); if (m) D->destroy(m);
    h = g_host; h.log = NULL; h.path = NULL; h.require = NULL; m = NULL; rc = D->create(&h, g_pkg, &m, e, sizeof e);
    CHECK("Q11-10", rc == BBF_OK && m, "create with a full abi-1 table whose log/path/require are NULL -> rc %d", rc); if (m) D->destroy(m);
    rc = D->create(&g_host, g_pkg, NULL, e, sizeof e);
    CHECK("Q11-11", rc == BBF_E_ARG, "create with out == NULL -> rc %d (want BBF_E_ARG)", rc);
    CHECK("Q11-12", D->active_work(M) == 0, "after the refused/accepted creates: active_work %d on the main instance", D->active_work(M));
}

/* --------------------------------------------------------------- F5 retained buffers */
static void res_now(bbf_module_inst *m, bbf_mod_resources *r) { memset(r, 0, sizeof *r); r->abi = 1; r->size = (uint32_t)sizeof *r; D->resources(m, r); }
typedef struct { char **p; int n; } fa_arg;
static unsigned __stdcall free_worker(void *a) { fa_arg *f = (fa_arg *)a; int i; for (i = 0; i < f->n; i++) E->free_mem(f->p[i]); return 0; }
static void f5(void) {
    char *b[6] = {0}; int rc, aw0, aw, i; bbf_mod_resources r0, r; bbf_module_inst *M2 = NULL; char e[300];
    char *req = wrap("validate_scene", "{}", NULL, NULL); char *bad = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-00000000000a\",\"capability\":\"media@1\",\"operation\":\"probe\",\"input\":{},\"deadline_ms\":null}";
    aw0 = D->active_work(M); res_now(M, &r0);
    CHECK("Q05-01", aw0 == 0, "baseline: active_work %d, open_handles %d", aw0, r0.open_handles);
    for (i = 0; i < 3; i++) { rc = E->describe(M, &b[i]); if (rc != BBF_OK) b[i] = NULL; }
    aw = D->active_work(M); res_now(M, &r);
    CHECK("Q05-02", aw == 3 && r.open_handles >= r0.open_handles + 3, "3 describe() buffers held: active_work %d (want 3), open_handles %d (baseline %d)", aw, r.open_handles, r0.open_handles);
    rc = runp(req, NULL, 0, NULL, &b[3], NULL, 0);
    rc = runp(bad, NULL, 0, NULL, &b[4], NULL, 0);
    aw = D->active_work(M);
    CHECK("Q05-03", b[3] && b[4] && aw == 5, "+ one operation result and one error result held: active_work %d (want 5; last rc %d)", aw, rc);
    rc = D->create(&g_host, g_pkg, &M2, e, sizeof e);
    CHECK("Q05-04", rc == BBF_OK && M2 && D->active_work(M2) == 5, "module-wide: a second instance reports active_work %d while the first instance's 5 buffers are held", M2 ? D->active_work(M2) : -1);
    E->free_mem(b[0]); b[0] = NULL; aw = D->active_work(M);
    CHECK("Q05-05", aw == 4, "free_mem of one buffer -> active_work %d (want 4)", aw);
    E->free_mem(NULL); E->free_mem(NULL); aw = D->active_work(M);
    CHECK("Q05-06", aw == 4, "free_mem(NULL) x2 does not change the count -> %d", aw);
    {   /* buffers outlive the instance that produced them: the module must still not be unloadable */
        bbf_module_inst *M3 = NULL; char *x = NULL; const bbf_engine_v1 *t; rc = D->create(&g_host, g_pkg, &M3, e, sizeof e);
        t = M3 ? (const bbf_engine_v1 *)D->query(M3, BBF_CAP_DIRECTOR_V1) : NULL; if (t) t->describe(M3, &x); if (M3) D->destroy(M3);
        aw = D->active_work(M);
        CHECK("Q05-07", x && aw == 5, "a buffer from an instance already destroyed is still counted: active_work %d (want 5)", aw);
        if (x) E->free_mem(x); }
    for (i = 0; i < 6; i++) if (b[i]) { E->free_mem(b[i]); b[i] = NULL; }
    aw = D->active_work(M); res_now(M, &r);
    CHECK("Q05-08", aw == 0 && D->active_work(M2) == 0 && r.open_handles == r0.open_handles, "all freed: active_work %d / %d, open_handles %d (baseline %d)", aw, M2 ? D->active_work(M2) : -1, r.open_handles, r0.open_handles);
    {   /* a buffer released from another thread is accounted (atomic) */
        enum { N = 64 }; char *bb[N]; int k;
        for (k = 0; k < N; k++) { bb[k] = NULL; E->describe(M, &bb[k]); }
        aw = D->active_work(M);
        { HANDLE th[4]; int t; fa_arg fa[4];
          for (t = 0; t < 4; t++) { fa[t].p = bb + t * (N / 4); fa[t].n = N / 4; th[t] = (HANDLE)_beginthreadex(NULL, 0, free_worker, &fa[t], 0, NULL); }
          WaitForMultipleObjects(4, th, TRUE, INFINITE); for (t = 0; t < 4; t++) CloseHandle(th[t]); }
        CHECK("Q05-09", aw == N && D->active_work(M) == 0, "%d buffers -> active_work %d; released from 4 other threads concurrently -> %d", N, aw, D->active_work(M)); }
    if (M2) D->destroy(M2);
    free(req);
}

/* --------------------------------------------------------------- F6 nil UUID */
static void f6(void) {
    char *res = NULL, err[200], p[900]; int rc; const char *pp[1]; char *sc = heavy_scene();
    const char *nil = "00000000-0000-0000-0000-000000000000";
    {   char rq[600]; snprintf(rq, sizeof rq, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", nil);
        res = NULL; err[0] = 0; rc = runp(rq, NULL, 0, NULL, &res, err, sizeof err);
        CHECK("Q06-01", rc == BBF_E_FORMAT && !res, "request_id nil UUID -> rc %d, %s, err \"%.60s\"", rc, res ? "RESULT RETURNED" : "no result", err); fr(res); }
    {   /* nil output handle on render_preview: refused, nothing written */
        char x[400], *rq; snprintf(x, sizeof x, ",\"shot_id\":\"wide\",\"width\":64,\"height\":64,\"output\":{\"kind\":\"local_file\",\"display_name\":\"preview.png\",\"handle\":\"%s\"}", nil);
        rq = wrap("render_preview", sc, x, NULL); imgpath(p, sizeof p, "q06_nilhandle"); DeleteFileA(p); pp[0] = p; res = NULL;
        rc = runp(rq, pp, 1, NULL, &res, err, sizeof err); save_res("Q06-02", res);
        CHECK("Q06-02", rc == BBF_E_FORMAT && !file_exists(p) && (!res || strstr(res, "\"request_id\":\"a1b2c3d4")), "output.handle nil UUID -> rc %d, output %s, %s", rc, file_exists(p) ? "WRITTEN" : "absent", res ? "error result with the request's id" : "no result"); fr(res); free(rq); }
    {   char rq[600]; snprintf(rq, sizeof rq, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", "a1b2c3d4-0000-4000-8000-00000000000b");
        res = NULL; rc = runp(rq, NULL, 0, NULL, &res, NULL, 0);
        CHECK("Q06-03", res && strstr(res, "a1b2c3d4-0000-4000-8000-00000000000b"), "control: a non-nil v4 request_id is accepted and echoed (rc %d)", rc); fr(res); }
    {   char rq[600]; snprintf(rq, sizeof rq, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", "ffffffff-ffff-ffff-ffff-ffffffffffff");
        res = NULL; rc = runp(rq, NULL, 0, NULL, &res, NULL, 0);
        rec("Q06-04", "INFO", "max UUID (RFC 9562) as request_id -> rc %d, %s (not part of F6; recorded for IR review)", rc, res ? "result" : "no result"); fr(res); }
    {   char rq[600]; snprintf(rq, sizeof rq, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"validate_scene\",\"input\":{},\"deadline_ms\":null}", "00000000-0000-0000-0000-00000000000g");
        res = NULL; rc = runp(rq, NULL, 0, NULL, &res, NULL, 0);
        CHECK("Q06-05", rc == BBF_E_FORMAT && !res, "near-nil non-hex id -> rc %d, %s", rc, res ? "result" : "no result"); fr(res); }
    free(sc);
}

/* --------------------------------------------------------------- F7 deadlines */
typedef struct { const char *req; char path[900]; int st; double ms; } djob;
static unsigned __stdcall djob_run(void *a) { djob *j = (djob *)a; char *res = NULL; const char *p[1]; double t0 = now_ms(); p[0] = j->path; j->st = runp(j->req, p, 1, NULL, &res, NULL, 0); j->ms = now_ms() - t0; fr(res); return 0; }
static void f7(void) {
    char *sc = heavy_scene(), *full = preview(sc, "wide", 4096, 4096, NULL), *res, p[900], dir[900]; int i, st; double t0, tfull;
    const char *pp[1]; static const char sentinel[] = "QA-SENTINEL previous output must survive";
    snprintf(dir, sizeof dir, "%s\\img", g_out);
    imgpath(p, sizeof p, "q07_full"); pp[0] = p; t0 = now_ms(); res = NULL; st = runp(full, pp, 1, NULL, &res, NULL, 0); tfull = now_ms() - t0; fr(res); DeleteFileA(p);
    rec("Q07-00", st == BBF_OK ? "INFO" : "FAIL", "uncapped 4096x4096 render: rc %d in %.0f ms", st, tfull);
    {   int dl[] = { 1, 50, 100, 400, 1500, 3000 }; char ds[16], id[12];
        for (i = 0; i < (int)(sizeof dl / sizeof dl[0]); i++) {
            char *rq; size_t n; char *back; snprintf(ds, sizeof ds, "%d", dl[i]); rq = preview(sc, "wide", 4096, 4096, ds);
            snprintf(id, sizeof id, "Q07-%02d", i + 1); { char nm[32]; snprintf(nm, sizeof nm, "q07_dl%d", dl[i]); imgpath(p, sizeof p, nm); }
            write_file(p, sentinel, sizeof sentinel - 1);
            res = NULL; t0 = now_ms(); st = runp(rq, pp, 1, NULL, &res, NULL, 0); { double el = now_ms() - t0; save_res(id, res);
                back = read_file(p, &n);
                CHECK(id, (dl[i] < tfull - 300 ? st == BBF_E_TIMEOUT && el <= dl[i] + 250 : 1) && back && n == sizeof sentinel - 1 && !memcmp(back, sentinel, n) && count_glob(dir, "*.part") == 0 && status_is(res, "BBF_E_TIMEOUT") == (st == BBF_E_TIMEOUT),
                      "deadline_ms %d on a %.0f ms render: rc %d after %.0f ms (bound deadline + 250 ms), previous output byte-identical %s, .part files %d, result status %s",
                      dl[i], tfull, st, el, back && n == sizeof sentinel - 1 && !memcmp(back, sentinel, n) ? "yes" : "NO", count_glob(dir, "*.part"), status_is(res, "BBF_E_TIMEOUT") ? "BBF_E_TIMEOUT" : "other"); }
            free(back); fr(res); free(rq); DeleteFileA(p);
        }
    }
    {   char *rq = preview(sc, "wide", 4096, 4096, "120000"); imgpath(p, sizeof p, "q07_long"); DeleteFileA(p); res = NULL; t0 = now_ms(); st = runp(rq, pp, 1, NULL, &res, NULL, 0);
        CHECK("Q07-10", st == BBF_OK && file_exists(p), "deadline_ms 120000 (generous) -> rc %d in %.0f ms, output written (deadline state not sticky)", st, now_ms() - t0); fr(res); free(rq); DeleteFileA(p); }
    {   /* two concurrent renders: the deadline is per request */
        djob a, b; HANDLE ta, tb; char *ra = preview(sc, "wide", 4096, 4096, "200"), *rb = preview(sc, "wide", 2048, 2048, NULL);
        a.req = ra; imgpath(a.path, sizeof a.path, "q07_cc_dl"); b.req = rb; imgpath(b.path, sizeof b.path, "q07_cc_free"); DeleteFileA(a.path); DeleteFileA(b.path);
        ta = (HANDLE)_beginthreadex(NULL, 0, djob_run, &a, 0, NULL); tb = (HANDLE)_beginthreadex(NULL, 0, djob_run, &b, 0, NULL);
        WaitForSingleObject(ta, INFINITE); WaitForSingleObject(tb, INFINITE); CloseHandle(ta); CloseHandle(tb);
        CHECK("Q07-11", a.st == BBF_E_TIMEOUT && a.ms <= 450 && !file_exists(a.path) && b.st == BBF_OK && file_exists(b.path), "concurrent: 4096^2 with deadline 200 -> rc %d in %.0f ms (no file %s); 2048^2 without deadline -> rc %d in %.0f ms (file %s)",
              a.st, a.ms, file_exists(a.path) ? "NO" : "yes", b.st, b.ms, file_exists(b.path) ? "yes" : "NO");
        free(ra); free(rb); }
    {   char *rq = wrap("validate_scene", sc, NULL, "1"); res = NULL; st = runp(rq, NULL, 0, NULL, &res, NULL, 0);
        rec("Q07-12", "INFO", "validate_scene with deadline_ms 1 -> rc %d (fast operation; completion before the first deadline poll is acceptable)", st); fr(res); free(rq); }
    CHECK("Q07-13", D->active_work(M) == 0, "after the deadline cases active_work %d", D->active_work(M));
    free(full); free(sc);
}

/* --------------------------------------------------------------- F1 Unicode Windows paths */
static void f1(const char *artdir) {
    static const char *names[] = {
        "ascii root",
        "\xD9\xBE\xD9\x88\xD8\xB4\xD9\x87\xE2\x80\x8C\xD9\x87\xD8\xA7 \xD9\x81\xD8\xA7\xDB\x8C\xD9\x84",   /* Persian with ZWNJ + space */
        "\xF0\x9F\x93\x81 emoji \xF0\x9F\x98\x80",                                                   /* astral plane (surrogate pairs) */
        "\xE3\x83\x95\xE3\x82\xA9\xE3\x83\xAB\xE3\x83\x80",                                          /* CJK */
        "e\xCC\x81t\xC3\xA9 \xC3\xBC\xE2\x9C\x93",                                                   /* combining mark, precomposed, symbol */
    };
    wchar_t wsrc[700], wroot[700], w1[900], w2[900]; char u8[700], pkgdir[900], out[900], *sc = pinned_scene(); int i; unsigned char *ref = NULL; size_t refn = 0;
    u8w(g_pkg, wsrc, 700); { wchar_t *q = wcsstr(wsrc, L"\\bb.director\\0.5.2"); if (q) *q = 0; }
    CreateDirectoryW(L"C:\\qa2", NULL);
    for (i = 0; i < (int)(sizeof names / sizeof names[0]); i++) {
        char id[12], *req, *res = NULL; int st; unsigned char *img; size_t n; wchar_t wout[900];
        snprintf(id, sizeof id, "Q01-%02d", i + 1);
        snprintf(u8, sizeof u8, "C:\\qa2\\%s", names[i]); u8w(u8, wroot, 700);
        swprintf(w1, 900, L"%ls\\packages\\bb.director\\0.5.2", wroot); wmkdirs(w1);
        swprintf(w1, 900, L"%ls\\bb.assets.interior", wsrc); swprintf(w2, 900, L"%ls\\packages\\bb.assets.interior", wroot); wcopy_tree(w1, w2);
        swprintf(w1, 900, L"%ls\\bb.materials.core", wsrc); swprintf(w2, 900, L"%ls\\packages\\bb.materials.core", wroot); wcopy_tree(w1, w2);
        swprintf(w1, 900, L"%ls\\out \x0645\x062E\x0631\x062C", wroot); wmkdirs(w1);
        snprintf(pkgdir, sizeof pkgdir, "%s\\packages\\bb.director\\0.5.2", u8);
        snprintf(out, sizeof out, "%s\\out \xD9\x85\xD8\xAE\xD8\xB1\xD8\xAC\\\xD9\xBE\xDB\x8C\xD8\xB4\xE2\x80\x8C\xD9\x86\xD9\x85\xD8\xA7\xDB\x8C\xD8\xB4.png", u8);
        u8w(out, wout, 900);
        inst_down(); if (inst_up(pkgdir)) { rec(id, "FAIL", "create with package_dir under \"%s\"", names[i]); continue; }
        req = preview(sc, "wide", 320, 180, NULL); st = run_wpath(req, out, &res); save_res(id, res);
        img = wread(wout, &n);
        if (i == 0) { ref = img; refn = n; img = NULL; }
        CHECK(id, st == BBF_OK && (i == 0 ? ref != NULL : img && n == refn && !memcmp(img, ref, n)) && res && !strstr(res, "placeholder") && wcount_part(w1) == 0,
              "root \"%s\": package_dir + output (Unicode dir + Unicode file name) -> rc %d, pinned packs used %s, PNG %s", names[i], st, res && !strstr(res, "placeholder") ? "yes" : "NO",
              i == 0 ? (ref ? "written (reference)" : "MISSING") : img ? (n == refn && !memcmp(img, ref, n) ? "byte-identical to the ASCII reference" : "DIFFERS") : "MISSING");
        free(img); fr(res); free(req);
    }
    {   /* store layout under a Unicode packages root, reached only through host->path(BBF_ROOT_PACKAGES) (package_dir empty) */
        static char root[700]; const char *ids[2] = { "bb.assets.interior", "bb.materials.core" }; int k; char *req, *res = NULL; int st; char o2[900];
        snprintf(root, sizeof root, "C:\\qa2\\%s\\pm root", names[1]);
        for (k = 0; k < 2; k++) {
            wchar_t wr[900], src[900], dst[900]; char a[900];
            u8w(root, wr, 900);
            swprintf(dst, 900, L"%ls\\store\\%hs\\1.0.1\\payload", wr, ids[k]); wmkdirs(dst);
            swprintf(src, 900, L"%ls\\%hs\\1.0.1", wsrc, ids[k]); wcopy_tree(src, dst);
            snprintf(a, sizeof a, "%s\\%s-1.0.1.manifest.json", artdir, ids[k]); u8w(a, src, 900); swprintf(dst, 900, L"%ls\\store\\%hs\\1.0.1\\manifest.json", wr, ids[k]); CopyFileW(src, dst, FALSE);
            snprintf(a, sizeof a, "%s\\%s-1.0.1.manifest.json.sig", artdir, ids[k]); u8w(a, src, 900); swprintf(dst, 900, L"%ls\\store\\%hs\\1.0.1\\manifest.sig", wr, ids[k]); CopyFileW(src, dst, FALSE);
        }
        g_pathroot = root; g_host.path = hpath_root;
        inst_down(); { char e[300] = ""; M = NULL; st = D->create(&g_host, "", &M, e, sizeof e); E = M ? (const bbf_engine_v1 *)D->query(M, BBF_CAP_DIRECTOR_V1) : NULL; }
        snprintf(o2, sizeof o2, "%s\\store-render.png", root);
        if (E) { req = preview(sc, "wide", 320, 180, NULL); st = run_wpath(req, o2, &res); save_res("Q01-06", res); { wchar_t wo[900]; size_t n; unsigned char *img; u8w(o2, wo, 900); img = wread(wo, &n);
            CHECK("Q01-06", st == BBF_OK && res && !strstr(res, "placeholder") && img && n == refn && !memcmp(img, ref, n), "store layout (manifest.json + manifest.sig + payload) under the Unicode packages root via host->path(BBF_ROOT_PACKAGES): rc %d, packs used %s, PNG %s",
                  st, res && !strstr(res, "placeholder") ? "yes" : "NO", img ? (n == refn && !memcmp(img, ref, n) ? "byte-identical" : "DIFFERS") : "MISSING"); free(img); } fr(res); free(req); }
        else rec("Q01-06", "FAIL", "create with host->path under a Unicode root failed (%d)", st);
        g_host.path = hpath; g_pathroot = "";
    }
    {   /* malformed UTF-8 in the output path is refused without writing anything */
        char *req = preview(sc, "wide", 64, 64, NULL), *res = NULL; int st; char bad[200]; snprintf(bad, sizeof bad, "C:\\qa2\\bad\xC3\x28name.png");
        inst_down(); inst_up(g_pkg); st = run_wpath(req, bad, &res);
        CHECK("Q01-07", st != BBF_OK, "output path with invalid UTF-8 (C3 28) -> rc %d (refused)", st); fr(res); free(req); }
    {   /* > MAX_PATH output path: recorded only (long-path support is not part of F1) */
        char lp[1200], *req = preview(sc, "wide", 64, 64, NULL), *res = NULL; int st; wchar_t wl[1200]; size_t L;
        snprintf(lp, sizeof lp, "C:\\qa2\\%s\\", names[1]); L = strlen(lp); while (L < 300) { lp[L++] = 'x'; } lp[L] = 0; u8w(lp, wl, 1200); CreateDirectoryW(wl, NULL);
        strcat(lp, "\\p.png"); st = run_wpath(req, lp, &res);
        rec("Q01-08", "INFO", "output path of %zu bytes (> MAX_PATH) -> rc %d (long paths are outside F1; recorded only)", strlen(lp), st); fr(res); free(req); }
    inst_down(); inst_up(g_pkg); free(ref); free(sc);
}

static int cmd_checks(const char *dll, const char *pkg, const char *artdir, const char *out) {
    char p[900];
    snprintf(g_out, sizeof g_out, "%s", out); snprintf(g_pkg, sizeof g_pkg, "%s", pkg);
    CreateDirectoryA(out, NULL); snprintf(p, sizeof p, "%s\\res", out); CreateDirectoryA(p, NULL); snprintf(p, sizeof p, "%s\\img", out); CreateDirectoryA(p, NULL);
    snprintf(p, sizeof p, "%s\\delta_results.jsonl", out); g_jl = fopen(p, "w");
    host_init();
    if (load(dll)) { rec("Q00-00", "FAIL", "cannot load %s", dll); return 1; }
    rec("Q00-00", "INFO", "descriptor %s %s abi %u size %u", D->id, D->version, D->abi, D->size);
    if (strcmp(D->version, "0.5.2")) { rec("Q00-01", "FAIL", "not the reviewed version"); return 1; }
    if (inst_up(pkg)) { rec("Q00-01", "FAIL", "create"); return 1; }
    f11();
    f5();
    f6();
    f7();
    f1(artdir);
    inst_down(); FreeLibrary(g_lib);
    CHECK("Q00-99", GetModuleHandleA("bb_director.dll") == NULL, "image unmapped after destroy + FreeLibrary");
    printf("qa_delta_host checks: %d PASS, %d FAIL, %d INFO\n", g_pass, g_fail, g_info);
    fclose(g_jl);
    return g_fail ? 1 : 0;
}

/* --------------------------------------------------------------- bounded L001/L002 experiment */
static int cmd_res(const char *dll, const char *pkg, const char *out, int n) {
    char who[4000], p[900], *sc = heavy_scene(), *req, *res; const char *pp[1]; int i, k = 0, settled_threads; double t0, tw, oth0, oth1, self0, self1, c0, c1;
    procmem m0, m; heapsum h0, h; double pv[64], hv[64]; int th[64];
    snprintf(g_out, sizeof g_out, "%s", out); snprintf(g_pkg, sizeof g_pkg, "%s", pkg); CreateDirectoryA(out, NULL);
    host_init();
    { procmem s = pm_now(); thread_report(who, sizeof who, NULL); printf("INFO R000 process start: threads %d private %.2f MB; other threads: %s\n", s.threads, s.priv_mb, who[0] ? who : "none"); }
    if (load(dll) || inst_up(pkg)) { printf("FAIL R000 load/create\n"); return 1; }
    req = preview(sc, "wide", 640, 360, NULL); snprintf(p, sizeof p, "%s\\res_loop.png", out); pp[0] = p;
    res = NULL; runp(req, pp, 1, NULL, &res, NULL, 0); fr(res);   /* warm-up render */
    thread_report(who, sizeof who, NULL); { procmem s = pm_now(); printf("INFO R001 after load + create + 1 render: threads %d; other threads: %s\n", s.threads, who[0] ? who : "none"); }
    tw = now_ms(); while (thread_count() > 1 && now_ms() - tw < 60000) Sleep(100);
    settled_threads = thread_count();
    printf("INFO R002 clean baseline: thread count %d after %.0f ms with no engine call (QA baseline rule: settle to 1 before measuring)\n", settled_threads, now_ms() - tw);
    m0 = pm_now(); h0 = heap_now();
    printf("render,private_mb,heap_allocated_mb,heap_committed_mb,threads,handles\n");
    printf("0,%.2f,%.2f,%.2f,%d,%lu\n", m0.priv_mb, h0.allocated / 1048576.0, h0.committed / 1048576.0, m0.threads, m0.handles);
    pv[k] = m0.priv_mb; hv[k] = h0.allocated / 1048576.0; th[k] = m0.threads; k++;
    for (i = 1; i <= n; i++) {
        res = NULL; runp(req, pp, 1, NULL, &res, NULL, 0); fr(res);
        if (i % 50 == 0 && k < 64) { m = pm_now(); h = heap_now(); pv[k] = m.priv_mb; hv[k] = h.allocated / 1048576.0; th[k] = m.threads; k++;
            printf("%d,%.2f,%.2f,%.2f,%d,%lu\n", i, m.priv_mb, h.allocated / 1048576.0, h.committed / 1048576.0, m.threads, m.handles);
            if (m.threads > 1) { thread_report(who, sizeof who, NULL); printf("INFO R010 at render %d extra threads: %s\n", i, who); } }
    }
    m = pm_now();
    /* the original L001 criterion, unchanged, on a clean baseline: renders 200 -> 600 */
    {   int a = 200 / 50, b = 600 / 50; double minpost = 1e9, maxpost = 0, hmin = 1e9, hmax = 0; int j;
        printf("%s R020 [L001 criterion, clean baseline] private %.2f MB at 200 -> %.2f MB at 600 (bound < 4 MB), threads %d -> %d, handles %lu -> %lu (bound +4)\n",
               b < k && pv[b] - pv[a] < 4 && m.threads == m0.threads && m.handles <= m0.handles + 4 ? "PASS" : "FAIL", pv[a], b < k ? pv[b] : -1, m0.threads, m.threads, m0.handles, m.handles);
        for (j = a; j < k; j++) { if (pv[j] < minpost) minpost = pv[j]; if (pv[j] > maxpost) maxpost = pv[j]; if (hv[j] < hmin) hmin = hv[j]; if (hv[j] > hmax) hmax = hv[j]; }
        printf("INFO R021 renders 200..%d: private min %.2f max %.2f MB (range %.2f); live heap allocations min %.2f max %.2f MB (range %.2f); last-sample private %.2f, live heap %.2f MB\n",
               n, minpost, maxpost, maxpost - minpost, hmin, hmax, hmax - hmin, pv[k - 1], hv[k - 1]);
        {   double lo = 1e9; int first = -1, high = 0; for (j = 1; j < k; j++) if (pv[j] < lo) lo = pv[j];
            for (j = 1; j < k; j++) if (pv[j] >= lo + 3) { high++; if (first < 0) first = j * 50; }
            printf("INFO R022 private-bytes states: lowest %.2f MB; first sample >= lowest + 3 MB at render %d; samples in that high state %d of %d\n", lo, first, high, k - 1); } }
    /* idle: the original L002 criterion, with per-thread attribution */
    c0 = cpu_ms(); self0 = thread_cpu_self(); thread_report(who, sizeof who, &oth0); t0 = now_ms(); Sleep(3000); c1 = cpu_ms(); self1 = thread_cpu_self(); { char w2[4000]; int nt = thread_report(w2, sizeof w2, &oth1);
        printf("%s R030 [L002 criterion] idle 3 s after work: process CPU %.1f ms over %.0f ms (bound < 30), threads %d (bound 1); main thread CPU %.1f ms, other threads %.1f ms; others: %s\n",
               c1 - c0 < 30 && nt + 1 == 1 ? "PASS" : "FAIL", c1 - c0, now_ms() - t0, nt + 1, self1 - self0, oth1 - oth0, w2[0] ? w2 : "none"); }
    tw = now_ms(); while (thread_count() > 1 && now_ms() - tw < 60000) Sleep(250);
    thread_report(who, sizeof who, NULL); printf("INFO R031 thread count %d after %.0f ms more idle; remaining: %s\n", thread_count(), now_ms() - tw, who[0] ? who : "none");
    {   bbf_mod_resources r; memset(&r, 0, sizeof r); r.abi = 1; r.size = sizeof r; D->resources(M, &r); printf("INFO R032 engine resources: worker_threads %d open_handles %d bytes_reserved %llu rendering %d; active_work %d\n", r.worker_threads, r.open_handles, (unsigned long long)r.bytes_reserved, r.rendering, D->active_work(M)); }
    inst_down(); FreeLibrary(g_lib); free(req); free(sc);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 6 && !strcmp(argv[1], "checks")) return cmd_checks(argv[2], argv[3], argv[4], argv[5]);
    if (argc >= 6 && !strcmp(argv[1], "res")) return cmd_res(argv[2], argv[3], argv[4], atoi(argv[5]));
    fprintf(stderr, "usage: qa_delta_host checks DLL PKGDIR ARTDIR OUT | res DLL PKGDIR OUT N\n");
    return 2;
}
