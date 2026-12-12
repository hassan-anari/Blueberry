/* PH05-M-GPU01 — Director GPU runtime route on the native contract 1.5.0 product host (M-DIRECTOR author tests; NOT
 * independent acceptance) + the product-path GPU memory experiments of the frozen criterion GPU_MEMORY_ACCEPTANCE_M02.md.
 *
 * The REAL package manager (bb_packages_testtrust), the REAL trust gate (src/app/bbf_pkg_gate.c, unchanged) and the REAL
 * native host (bbf_core) install and load the ENGINEERING bb.director package (same engine sources, built with
 * DIR_ADVERTISE_VIEW (PH05-DS-I02: the one director_view@1 switch; the combined engine declares the table) so the test drives the
 * Studio path of the HOST-LOADED instance) and lease the GPU runtime package bb.director.gpu.r3d through
 * services->runtime_acquire: the host re-verifies the signed runtime, maps it with System32-only search, audits the
 * mapping, and the engine resolves bb3d_gpu_get_backend through runtime_symbol. All Studio calls run on host jobs owned
 * by bb.director (the host's rule for services); unmapping happens on this (main) thread in bbf_host_refresh.
 *
 * usage:
 *   dir_host_gpu suite  ROOT CANON GPUPKG OUTD GL           GL = mesa (a GL >= 3.3 driver is expected: GPU frames)
 *                                                                | sysgl (system GL refused by precheck: CPU fallback)
 *   dir_host_gpu hang   ROOT CANON FAKEPKG OUTD              FAKEPKG = test-double runtime (BB3D_FAKE_MODE=hang set by CI)
 *   dir_host_gpu mem    ROOT CANON GPUPKG OUTD EXP N         EXP = switch | cpu | switch_phases (diagnostic)
 * CANON holds bb.director-<ENG>.* and the packs; GPUPKG / FAKEPKG hold bb.director.gpu.r3d-<RT>.* (and for the suite the
 * test identities bb.director.gpu.r3d-0.7.1-test.1 for the version-binding refusal).
 * Output: "CASE id PASS|FAIL details" + "SUMMARY dir_host_gpu pass=N fail=M"; mem: mem_<EXP>.csv + mem_<EXP>.json. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_interop.h"
#include "dir_engine.h"
#include "dir_view.h"
#include "dir_render.h"
#include "director_3d_gpu.h"
#include "dir_testlib.h"
#include "../../src/core/bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#endif

#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"
#define RT_ID "bb.director.gpu.r3d"
#define RT_VER "0.7.0"
/* PH05-DS-I02: the engine identity under test (canonical combined 0.8.0, or its test-hook identity) from the environment */
static const char *eng_ver(void) { const char *v = getenv("BB_DIR_ENG_VER"); return v && v[0] ? v : "0.8.1"; }
#define ENG_VER eng_ver()
#define PV "1.0.1"

static const char *ROOT, *CANON, *GPUPKG, *OUTD;
static bbf_pkgmgr *g_pm;
static bbf_host *g_h;
static bbf_jobs *g_js;
static bbf_module_inst *g_inst;
static const bbf_director_view_v1 *V;
static char g_mat[65], g_ast[65], g_pkroot[1200];

static char *pinned(void) {
    char *s = (char *)malloc(8192);
    snprintf(s, 8192, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\","
        "\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"gpu\",\"fa\":\"\\u0635\\u062d\\u0646\\u0647\"},\"units\":\"m\",\"up_axis\":\"z\","
        "\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},{\"id\":\"chair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.6,0.8,0],\"rot\":[0,0,-30],\"scale\":[1,1,1]}],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}},{\"id\":\"close\",\"order\":1,\"camera\":{\"pos\":[0.8,-0.6,1.2],\"target\":[0,1,0.5],\"fov_deg\":40}}],"
        "\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        PV, g_ast, PV, g_mat);
    return s;
}
static void sha_of(const char *p, char out[65]) { uint64_t b; out[0] = 0; if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0; }

/* ------------------------------------------------------------------ process probes */
static int mapped(const char *base) {
#if defined(_WIN32)
    return GetModuleHandleA(base) != NULL;
#else
    (void)base; return 0;
#endif
}
static long handles(void) {   /* OS handles (Windows) / open descriptors (Linux) of this process */
#if defined(_WIN32)
    DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return (long)n;
#else
    long n = 0; char p[64]; int i; for (i = 0; i < 4096; i++) { snprintf(p, sizeof p, "/proc/self/fd/%d", i); if (t_exists(p)) n++; } return n;
#endif
}
static int gpu_leases(void) { return bbf_pkg_lease_count(g_pm, RT_ID); }
static int modules_loaded(void) {   /* modules mapped in this process (Windows); 0 elsewhere */
#if defined(_WIN32)
    HMODULE mods[1024]; DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return -1;
    return (int)(need / sizeof(HMODULE));
#else
    return 0;
#endif
}
static int dir_gpu_threads_of_host(void);
static int dir_gpu_threads_of_host(void) {   /* the engine's GPU threads as the host reports them (resources.worker_threads) */
    bbf_mod_info mi; memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi;
    bbf_host_refresh(g_h);   /* main thread: re-reads module resources (and reaps) */
    if (bbf_host_info_by_id(g_h, "bb.director", &mi) != BBF_OK) return -1;
    return (int)mi.res.worker_threads;
}
static void reap(void) { bbf_host_refresh(g_h); }   /* main thread: released runtime sets are unmapped here (Amendment A) */

/* ------------------------------------------------------------------ jobs owned by bb.director */
typedef void (*job_fn)(void *arg);
typedef struct { job_fn fn; void *arg; } job_t;
static int job_tramp(bbf_job *j, void *a) { job_t *t = (job_t *)a; (void)j; t->fn(t->arg); return BBF_OK; }
static int on_job(job_fn fn, void *arg) {
    bbf_error e; bbf_job *j; job_t t; memset(&e, 0, sizeof e); t.fn = fn; t.arg = arg;
    if (!(j = bbf_host_submit(g_h, "bb.director", "director studio", job_tramp, &t, &e))) { fprintf(stderr, "submit: %s\n", e.message); return -1; }
    bbf_job_wait(j, 600000); bbf_job_release(j);
    return 0;
}

/* ------------------------------------------------------------------ Studio ops */
typedef struct { bbf_director_session *s; const char *view; int w, h, st; char hex[65]; int nonflat; const char *png; volatile int cancel; } rq_t;
static void frame_info(const bbf_video_frame *f, rq_t *r) {
    bb3d_frame fr; int i; unsigned char *png = NULL; size_t n = 0; uint32_t first;
    memset(&fr, 0, sizeof fr); r->hex[0] = 0; r->nonflat = 0;
    first = *(const uint32_t *)f->planes[0];
    for (i = 0; i < f->width * f->height; i++) if (((const uint32_t *)f->planes[0])[i] != first) { r->nonflat = 1; break; }
    if (bb3d_frame_alloc(&fr, f->width, f->height)) return;
    for (i = 0; i < f->width * f->height; i++) {
        const uint8_t *p = f->planes[0] + (size_t)i * 4; uint8_t *q = (uint8_t *)fr.rgba + (size_t)i * 4;
        q[0] = p[2]; q[1] = p[1]; q[2] = p[0]; q[3] = p[3];
    }
    if (!dir_png_encode(&fr, &png, &n)) { bb3d_sha256(png, n, r->hex); if (r->png) bb3d_write_file(r->png, png, n); }
    free(png); bb3d_frame_free(&fr);
}
static void j_render(void *a) {
    rq_t *r = (rq_t *)a; bbf_video_frame f; bbf_progress pg;
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    memset(&pg, 0, sizeof pg); pg.cancel = &r->cancel;
    r->st = V->render(r->s, r->view, r->w, r->h, BBF_PIX_BGRA8_PREMUL, &pg, &f);
    if (r->st == BBF_OK) { frame_info(&f, r); f.release(&f); }
}
/* PH05-DS-I02 (C2): what the engine reports it REALLY used for the session's last frame (director_view@1 amendment A1) */
typedef struct { bbf_director_session *s; char be[8], req[8], why[240]; int status, budget, st; } bi_t;
static void j_info(void *a) {
    bi_t *b = (bi_t *)a; char *j = NULL; const char *p;
    b->be[0] = b->req[0] = b->why[0] = 0; b->status = -999; b->budget = 0;
    if (V->size < 8u + 8u * sizeof(void (*)(void)) || !V->frame_info) { b->st = BBF_E_UNSUPPORTED; return; }
    b->st = V->frame_info(b->s, &j);
    if (b->st != BBF_OK || !j) return;
    if ((p = strstr(j, "\"backend\":\""))) snprintf(b->be, sizeof b->be, "%.3s", p + 11);
    if ((p = strstr(j, "\"requested\":\""))) snprintf(b->req, sizeof b->req, "%.3s", p + 13);
    if ((p = strstr(j, "\"status\":"))) b->status = atoi(p + 9);
    if ((p = strstr(j, "\"budget_ms\":"))) b->budget = atoi(p + 12);
    if ((p = strstr(j, "\"reason\":"))) snprintf(b->why, sizeof b->why, "%s", p + 9);
    V->free_mem(j);
}
static bi_t binfo(bbf_director_session *s) { bi_t b; memset(&b, 0, sizeof b); b.s = s; on_job(j_info, &b); return b; }
#define BI_FMT " | reported backend %s (asked %s) status %d budget %d ms"
#define BI_ARGS(b) (b).be, (b).req, (b).status, (b).budget
static int render(bbf_director_session *s, const char *view, int w, int h, const char *png, char hex[65], int *nonflat) {
    rq_t r; memset(&r, 0, sizeof r); r.s = s; r.view = view; r.w = w; r.h = h; r.png = png;
    on_job(j_render, &r);
    if (hex) memcpy(hex, r.hex, 65);
    if (nonflat) *nonflat = r.nonflat;
    return r.st;
}
typedef struct { bbf_director_session *s; int st; char err[400]; char *scene; } op_t;
static void j_open(void *a) { op_t *o = (op_t *)a; o->st = V->open(g_inst, o->scene, &o->s, o->err, sizeof o->err); }
static void j_close(void *a) { op_t *o = (op_t *)a; V->close(o->s); o->s = NULL; }
static bbf_director_session *open_session(int *st, char *err, size_t ec) {
    op_t o; memset(&o, 0, sizeof o); o.scene = pinned();
    on_job(j_open, &o); free(o.scene);
    if (st) *st = o.st;
    if (err) snprintf(err, ec, "%s", o.err);
    return o.s;
}
static void close_session(bbf_director_session *s) { op_t o; memset(&o, 0, sizeof o); o.s = s; on_job(j_close, &o); }

#define ORBIT_GPU "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0,\"backend\":\"gpu\"}"
#define ORBIT_CPU "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0,\"backend\":\"cpu\"}"
#define SHOT_GPU(id) "{\"view\":\"shot\",\"shot_id\":\"" id "\",\"backend\":\"gpu\"}"

/* ------------------------------------------------------------------ package manager / host */
static bbf_pkgmgr *open_pm(const char *root, bbf_error *e) {
    char pk[1200], tmp[1200], u[1200], b[1200]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root); snprintf(u, sizeof u, "%s/user", root); snprintf(b, sizeof b, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    snprintf(g_pkroot, sizeof g_pkroot, "%s", pk);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, e))) return NULL;
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int imp(const char *dir, const char *id, const char *ver, char *msg, size_t mc) {
    bbf_error e; int r; memset(&e, 0, sizeof e);
    r = bbf_pkg_import(g_pm, dir, id, ver, NULL, &e);
    if (msg) snprintf(msg, mc, "%s", e.message);
    return r;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
typedef const bbf_module_desc *(*entry_fn)(uint32_t);
#if !defined(_WIN32)
#define __USE_GNU 1
#include <dlfcn.h>
#include <link.h>
static entry_fn g_found;
static int phdr_cb(struct dl_phdr_info *i, size_t n, void *u) {
    void *h; (void)n; (void)u;
    if (g_found || !i->dlpi_name || !i->dlpi_name[0]) return 0;
    if ((h = dlopen(i->dlpi_name, RTLD_NOW | RTLD_NOLOAD))) { g_found = (entry_fn)dlsym(h, BBF_MODULE_ENTRY_SYMBOL); dlclose(h); }
    return 0;
}
static const bbf_module_desc *find_entry_desc(void) { g_found = NULL; dl_iterate_phdr(phdr_cb, NULL); return g_found ? g_found(BBF_MODULE_ABI) : NULL; }
#endif
static int setup(int with_runtime, char *msg, size_t mc) {
    bbf_error e; bbf_jobs_config jc; static bbf_trust_gate g; int rc; char m2[600];
    memset(&e, 0, sizeof e);
    if (!(g_pm = open_pm(ROOT, &e))) { snprintf(msg, mc, "pm: %s", e.message); return -1; }
    if (bbf_pkg_trust_add(g_pm, TEST_KEY_ID, TEST_PUB, "native,asset", &e) != BBF_OK) { snprintf(msg, mc, "trust: %s", e.message); return -1; }
    if ((rc = imp(CANON, "bb.director", ENG_VER, m2, sizeof m2)) || (rc = imp(CANON, "bb.materials.core", PV, m2, sizeof m2)) || (rc = imp(CANON, "bb.assets.interior", PV, m2, sizeof m2))) {
        snprintf(msg, mc, "import engine/packs %d: %s", rc, m2); return -1;
    }
    if (with_runtime && (rc = imp(GPUPKG, RT_ID, RT_VER, m2, sizeof m2))) { snprintf(msg, mc, "import runtime %d: %s", rc, m2); return -1; }
    {   char pj[1400]; snprintf(pj, sizeof pj, "%s/store/bb.materials.core/%s/payload/pack.json", g_pkroot, PV); sha_of(pj, g_mat);
        snprintf(pj, sizeof pj, "%s/store/bb.assets.interior/%s/payload/pack.json", g_pkroot, PV); sha_of(pj, g_ast); }
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    if (bbf_pkg_trust_gate(g_pm, &g, &e) != BBF_OK) { snprintf(msg, mc, "gate: %s", e.message); return -1; }
    {   bbf_host_config hc; memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = g_js; hc.trust = &g; hc.locale = "fa";
        if (!(g_h = bbf_host_new(&hc, &e))) { snprintf(msg, mc, "host: %s", e.message); return -1; } }
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    bbf_host_declare(g_h, "bb.director", "bb.director", NULL);
    snprintf(msg, mc, "ok");
    return 0;
}
/* the HOST-loaded instance + its own director_view@1 table (engineering build only; see header) */
static int load_engine(char *msg, size_t mc) {
    bbf_error e; const void *tab; memset(&e, 0, sizeof e); g_inst = NULL; V = NULL;
    if (bbf_host_load(g_h, "bb.director", &e) != BBF_OK) { snprintf(msg, mc, "load: %s", e.message); return -1; }
    if (!(tab = bbf_host_require(g_h, "director@1", &g_inst, &e)) || !g_inst) { snprintf(msg, mc, "require: %s", e.message); return -1; }
#if defined(_WIN32)
    {   HMODULE m = GetModuleHandleA("bb_director.dll"); entry_fn ent = m ? (entry_fn)(void *)GetProcAddress(m, BBF_MODULE_ENTRY_SYMBOL) : NULL;
        const bbf_module_desc *d = ent ? ent(BBF_MODULE_ABI) : NULL;
        V = d ? (const bbf_director_view_v1 *)d->query(g_inst, "director_view@1") : NULL; }
#else
    {   const bbf_module_desc *d = find_entry_desc();   /* local Linux engineering runs */
        V = d ? (const bbf_director_view_v1 *)d->query(g_inst, "director_view@1") : NULL; }
#endif
    if (!V) { snprintf(msg, mc, "the loaded bb.director is not the engineering build (no director_view@1)"); return -1; }
    snprintf(msg, mc, "ok");
    return 0;
}
static int unload_engine(char *msg, size_t mc) { bbf_error e; int r; memset(&e, 0, sizeof e); r = bbf_host_unload(g_h, "bb.director", 5000, &e); reap(); snprintf(msg, mc, "%s", e.message); return r; }
static int wait_until(int (*pred)(void), int ms) { double t0 = t_now_ms(); while (!pred() && t_now_ms() - t0 < ms) { reap(); t_sleep_ms(20); } return pred(); }
static int no_backend(void) { return !mapped("bb3d_gpu_r3d.dll") && !mapped("bb3d_gpu_fake.dll"); }
static int no_lease(void) { return gpu_leases() == 0; }
static int file_flip(const char *path) {
    char *b = NULL; size_t n = 0; int r;
    if (bbf_read_file(path, &b, &n) != BBF_OK || n < 64) { bbf_free(b); return -1; }
    b[n / 2] ^= 0x01; r = bbf_write_file_atomic(path, b, n); bbf_free(b); return r == BBF_OK ? 0 : -1;
}

/* ================================================================== suite */
static int suite(const char *gl) {
    char msg[700], p[1400], hc[65], hg[65], hs[65], v[64]; int st, nf = 0, fake = !strcmp(gl, "fake"), mesa = !strcmp(gl, "mesa") || fake, i;
    bbf_director_session *s;
    t_case("G001.setup_real_pm_engine_packs_runtime", setup(1, msg, sizeof msg) == 0, "%s", msg);
    if (!g_h) return t_summary("dir_host_gpu");
    t_case("G002.runtime_package_is_a_1_5_runtime_library", bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0) == 1 && !strcmp(v, RT_VER), "active %s", v);
    {   char d[1400], *j = NULL; size_t n = 0; int nomesa;
        snprintf(d, sizeof d, "%s/store/%s/%s/payload/runtime.manifest.json", g_pkroot, RT_ID, RT_VER);
        bbf_read_file(d, &j, &n);
        snprintf(d, sizeof d, "%s/store/%s/%s/payload/opengl32.dll", g_pkroot, RT_ID, RT_VER); nomesa = !t_exists(d);
        snprintf(d, sizeof d, "%s/store/%s/%s/payload/libgallium_wgl.dll", g_pkroot, RT_ID, RT_VER); nomesa = nomesa && !t_exists(d);
        t_case("G003.runtime_manifest_interface_bb3d_gpu_v2_no_mesa", j && strstr(j, "\"abi\": \"bb3d_gpu@2\"") && strstr(j, "\"symbol\": \"bb3d_gpu_get_backend\"") && strstr(j, "\"shadows_system\": []") && nomesa,
               "interface bb3d_gpu@2 / bb3d_gpu_get_backend, no opengl32/libgallium in the package: %s", nomesa ? "yes" : "NO");
        bbf_free(j); }
    t_case("G004.host_loads_engineering_engine_view_reachable", load_engine(msg, sizeof msg) == 0, "%s", msg);
    if (!V) return t_summary("dir_host_gpu");
    s = open_session(&st, msg, sizeof msg);
    t_case("G005.studio_session_on_host_job", st == BBF_OK && s && gpu_leases() == 0 && no_backend(), "st %d %s (GPU not touched yet)", st, msg);
    if (!s) return t_summary("dir_host_gpu");
    snprintf(p, sizeof p, "%s/gpu_cpu_orbit.png", OUTD);
    st = render(s, ORBIT_CPU, 960, 540, p, hc, &nf);
    {   bi_t b = binfo(s);
        t_case("G006.cpu_orbit_reference", st == BBF_OK && hc[0] && nf && gpu_leases() == 0 && !strcmp(b.be, "cpu") && b.status == 0, "st %d %.16s" BI_FMT, st, hc, BI_ARGS(b)); }
    snprintf(p, sizeof p, "%s/gpu_orbit.png", OUTD);
    st = render(s, ORBIT_GPU, 960, 540, p, hg, &nf);
    if (mesa) {
        bi_t b = binfo(s);
        t_case("G007.gpu_orbit_through_verified_runtime_lease", st == BBF_OK && gpu_leases() == 1 && mapped("bb3d_gpu_r3d.dll") && nf && (fake || strcmp(hg, hc)) && !strcmp(b.be, "gpu") && b.status == 0 && b.budget >= 2000,
               "st %d lease %d backend mapped %d gpu %.16s cpu %.16s" BI_FMT, st, gpu_leases(), mapped("bb3d_gpu_r3d.dll"), hg, hc, BI_ARGS(b));
        snprintf(p, sizeof p, "%s/gpu_shot_wide_16x9.png", OUTD);
        st = render(s, SHOT_GPU("wide"), 1280, 720, p, hs, &nf);
        t_case("G008.gpu_shot_16x9", st == BBF_OK && nf && gpu_leases() == 1, "st %d", st);
        snprintf(p, sizeof p, "%s/gpu_shot_close_9x16.png", OUTD);
        st = render(s, SHOT_GPU("close"), 720, 1280, p, hs, &nf);
        t_case("G009.gpu_shot_9x16", st == BBF_OK && nf && gpu_leases() == 1, "st %d", st);
        {   char impact[256]; bbf_error e; int r, aw, jobs, mw, dep; memset(&e, 0, sizeof e);
            r = bbf_pkg_remove(g_pm, RT_ID, RT_VER, 0, impact, sizeof impact, &e);
            bbf_host_unload_check(g_h, "bb.director", &jobs, &mw, &dep); aw = mw;
            t_case("G010.leased_runtime_remove_busy_and_module_work_counted", r == BBF_E_BUSY && aw > 0, "remove -> %d (%s), module work %d", r, e.message, aw); }
    } else {
        bi_t b = binfo(s);
        t_case("G007.system_gl_refused_cpu_fallback", st == BBF_OK && nf && !strcmp(hg, hc) && wait_until(no_lease, 3000) && wait_until(no_backend, 3000) && !strcmp(b.be, "cpu") && !strcmp(b.req, "gpu") && b.status != 0,
               "st %d frame == CPU frame %d, lease %d, backend mapped %d (precheck refused the system OpenGL; nothing held)" BI_FMT " %.120s", st, !strcmp(hg, hc), gpu_leases(), mapped("bb3d_gpu_r3d.dll"), BI_ARGS(b), b.why);
    }
    /* F4 correction (a): "cpu" closes the GPU renderer (context, thread, GPU resources) but the verified runtime stays
     * leased for the Studio session; the session's end releases it and the host unmaps backend + opengl32 */
    st = render(s, ORBIT_CPU, 960, 540, NULL, hs, &nf);
    {   int l = gpu_leases(), th = dir_gpu_threads_of_host();
        t_case("G011.switch_to_cpu_closes_renderer_runtime_session_scoped", st == BBF_OK && !strcmp(hs, hc) && (mesa ? l == 1 && mapped("bb3d_gpu_r3d.dll") && th == 0 : l == 0),
               "st %d cpu frame identical %d, lease %d (session-held), backend mapped %d, GPU worker threads %d", st, !strcmp(hs, hc), l, mapped("bb3d_gpu_r3d.dll"), th); }
    {   int ok = 1; char h1[65]; long h0 = handles(), hN;
        for (i = 0; i < 10 && ok; i++) {
            ok = render(s, ORBIT_GPU, 640, 360, NULL, h1, &nf) == BBF_OK && nf && (!mesa || gpu_leases() == 1);
            ok = ok && render(s, ORBIT_CPU, 640, 360, NULL, h1, &nf) == BBF_OK && (!mesa || (gpu_leases() == 1 && dir_gpu_threads_of_host() == 0)) && (mesa || wait_until(no_lease, 3000));
        }
        hN = handles();
        t_case("G012.ten_gpu_cpu_switch_cycles_clean", ok && hN - h0 <= 3, "cycles %d, lease %d, handles %ld -> %ld (%+ld)", i, gpu_leases(), h0, hN, hN - h0); }
    if (mesa) render(s, ORBIT_GPU, 640, 360, NULL, NULL, NULL);   /* close while a GPU renderer is open */
    close_session(s); s = NULL;
    /* PH05-DS-I02 (C3): the runtime is held per engine LOAD GENERATION: a session close closes its renderer (no GPU thread)
     * but keeps the verified lease for the next session; the engine unload (G014) releases it and the host unmaps */
    {   int th = dir_gpu_threads_of_host(); reap();
        t_case("G013.session_close_closes_renderer_runtime_generation_held", th == 0 && (mesa ? gpu_leases() == 1 : wait_until(no_lease, 3000) && wait_until(no_backend, 3000)),
               "GPU threads %d lease %d backend %d opengl32 %d", th, gpu_leases(), mapped("bb3d_gpu_r3d.dll"), mapped("opengl32.dll")); }
    {   int u = unload_engine(msg, sizeof msg), a = wait_until(no_lease, 3000), b = wait_until(no_backend, 3000);
        t_case("G014.unload_engine_releases_runtime_and_unmaps", u == BBF_OK && !bbf_host_is_loaded(g_h, "bb.director") && a && b && (!mesa || fake || !mapped("opengl32.dll")),
               "%s | lease %d backend %d opengl32 %d", msg, gpu_leases(), mapped("bb3d_gpu_r3d.dll"), mapped("opengl32.dll")); }
    /* generation-scoped authority: a new load generation acquires its own runtime lease; nothing of the old one survives */
    t_case("G015.reload_new_generation", load_engine(msg, sizeof msg) == 0, "%s", msg);
    s = open_session(&st, msg, sizeof msg);
    st = s ? render(s, ORBIT_GPU, 640, 360, NULL, hg, &nf) : -1;
    {   bi_t b = s ? binfo(s) : (bi_t){ 0 };
        t_case("G016.new_generation_gpu_route", st == BBF_OK && nf && (!mesa || gpu_leases() == 1) && !strcmp(b.be, mesa ? "gpu" : "cpu"), "st %d lease %d" BI_FMT, st, gpu_leases(), BI_ARGS(b)); }
    if (s) { render(s, ORBIT_CPU, 640, 360, NULL, NULL, NULL); close_session(s); s = NULL; }
    wait_until(no_lease, 3000);
    /* PH05-DS-I02 (C3): 50 Studio session cycles open -> GPU frame -> close (Mesa: GPU; sysgl: refusal path), with the
     * established budget: OS handles <= +8 and loaded modules +0 at the end (the first cycle warms up, then measured) */
    {   int ok = 1, k, g = 0; long h0, hN; int m0, mN; bbf_director_session *c;
        c = open_session(&st, msg, sizeof msg); if (c) { render(c, ORBIT_GPU, 320, 180, NULL, NULL, NULL); close_session(c); } reap();
        h0 = handles(); m0 = modules_loaded();
        for (k = 0; k < 50 && ok; k++) {
            c = open_session(&st, msg, sizeof msg);
            ok = c && render(c, ORBIT_GPU, 320, 180, NULL, NULL, &nf) == BBF_OK && nf;
            if (c) { bi_t b = binfo(c); g += !strcmp(b.be, "gpu"); close_session(c); }
            ok = ok && dir_gpu_threads_of_host() == 0 && gpu_leases() <= 1;
        }
        reap();
        hN = handles(); mN = modules_loaded();
        t_case("G021.fifty_session_open_gpu_close_cycles_budget", ok && k == 50 && hN - h0 <= 8 && mN - m0 <= 0 && (!mesa || g == 50),
               "cycles %d (GPU frames %d), handles %ld -> %ld (%+ld, budget +8), modules %d -> %d (%+d), lease %d", k, g, h0, hN, hN - h0, m0, mN, mN - m0, gpu_leases()); }
    /* pinned runtime identity: a different installed version is refused by the engine manifest's exact binding */
    {   int r1, r2; char m1[600], m2[600];
        unload_engine(msg, sizeof msg);
        r1 = imp(GPUPKG, RT_ID, "0.7.1-test.1", m1, sizeof m1);
        load_engine(msg, sizeof msg);
        s = open_session(&st, msg, sizeof msg);
        r2 = s ? render(s, ORBIT_GPU, 640, 360, NULL, hg, &nf) : -1;
        bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0);
        {   bi_t b = s ? binfo(s) : (bi_t){ 0 };
            t_case("G017.other_runtime_version_refused_dependency_cpu_fallback", r1 == BBF_OK && !strcmp(v, "0.7.1-test.1") && r2 == BBF_OK && nf && gpu_leases() == 0 && no_backend() && !strcmp(b.be, "cpu") && b.status != 0,
                   "import 0.7.1-test.1 -> %d (%s), active %s; GPU request -> %d on CPU, lease %d (bound to =%s)" BI_FMT, r1, m1, v, r2, gpu_leases(), RT_VER, BI_ARGS(b)); }
        if (s) { close_session(s); s = NULL; }
        unload_engine(msg, sizeof msg);
        (void)m2; }
    /* tampered installed runtime: VERIFY at lease, nothing mapped, CPU fallback, version broken */
    {   char d[1400]; int rc, r2; bbf_error e; char impact[256]; memset(&e, 0, sizeof e);
        rc = bbf_pkg_rollback(g_pm, RT_ID, &e);            /* back to the bound 0.7.0 */
        bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0);
        if (strcmp(v, RT_VER)) { bbf_pkg_remove(g_pm, RT_ID, "0.7.1-test.1", 1, impact, sizeof impact, &e); bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0); }
        snprintf(d, sizeof d, "%s/store/%s/%s/payload/bb3d_gpu_r3d.dll", g_pkroot, RT_ID, RT_VER);
        file_flip(d);
        load_engine(msg, sizeof msg);
        s = open_session(&st, msg, sizeof msg);
        r2 = s ? render(s, ORBIT_GPU, 640, 360, NULL, hg, &nf) : -1;
        {   bi_t b = s ? binfo(s) : (bi_t){ 0 };
            t_case("G018.tampered_runtime_verify_nothing_mapped_cpu_fallback", r2 == BBF_OK && nf && gpu_leases() == 0 && no_backend() && !strcmp(b.be, "cpu") && b.status != 0,
                   "rollback %d active %s, DLL byte flipped in the store; GPU request -> %d on CPU, lease %d backend mapped %d" BI_FMT, rc, v, r2, gpu_leases(), mapped("bb3d_gpu_r3d.dll"), BI_ARGS(b)); }
        if (s) { close_session(s); s = NULL; }
        unload_engine(msg, sizeof msg); }
    /* not installed: UNAVAILABLE -> CPU */
    {   bbf_error e; char impact[256]; int r, r2; memset(&e, 0, sizeof e);
        r = bbf_pkg_remove(g_pm, RT_ID, RT_VER, 1, impact, sizeof impact, &e);
        if (bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0)) r = bbf_pkg_remove(g_pm, RT_ID, v, 1, impact, sizeof impact, &e);
        load_engine(msg, sizeof msg);
        s = open_session(&st, msg, sizeof msg);
        r2 = s ? render(s, ORBIT_GPU, 640, 360, NULL, hg, &nf) : -1;
        {   bi_t b = s ? binfo(s) : (bi_t){ 0 };
            t_case("G019.runtime_not_installed_cpu_fallback", r2 == BBF_OK && nf && bbf_pkg_active(g_pm, RT_ID, v, sizeof v, NULL, 0) == 0 && gpu_leases() == 0 && no_backend() && !strcmp(b.be, "cpu") && b.status == BBF_E_UNAVAILABLE,
                   "remove -> %d (%s); GPU request -> %d on CPU" BI_FMT, r, e.message, r2, BI_ARGS(b)); }
        if (s) { close_session(s); s = NULL; }
        t_case("G020.final_teardown_nothing_held", unload_engine(msg, sizeof msg) == BBF_OK && gpu_leases() == 0 && no_backend() && !bbf_host_is_quarantined(g_h, "bb.director"), "%s", msg); }
    return t_summary("dir_host_gpu");
}

/* ================================================================== hang (test-double runtime) */
static int engine_idle(void) { int j = 0, w = 0, d = 0; bbf_host_unload_check(g_h, "bb.director", &j, &w, &d); return w <= 1; }   /* the open Studio session itself counts 1 */
static int hang(void) {
    char msg[700], hc[65], hg[65]; int st, nf, r; bbf_director_session *s; double t0;
    t_case("K001.setup_fake_runtime", setup(1, msg, sizeof msg) == 0 && load_engine(msg, sizeof msg) == 0, "%s", msg);
    if (!V) return t_summary("dir_host_gpu");
    s = open_session(&st, msg, sizeof msg);
    if (!s) { t_case("K002.session", 0, "%s", msg); return t_summary("dir_host_gpu"); }
    render(s, ORBIT_CPU, 320, 180, NULL, hc, &nf);
    t0 = t_now_ms();
    st = render(s, ORBIT_GPU, 320, 180, NULL, hg, &nf);
    {   bi_t b = binfo(s);
        t_case("K002.hung_backend_bounded_cpu_fallback", st == BBF_OK && !strcmp(hg, hc) && t_now_ms() - t0 < 15000 && !strcmp(b.be, "cpu") && b.status == BBF_E_TIMEOUT,
               "st %d %.0f ms, frame == CPU %d" BI_FMT " %.100s", st, t_now_ms() - t0, !strcmp(hg, hc), BI_ARGS(b), b.why); }
    t_case("K003.abandoned_thread_keeps_lease_and_module", gpu_leases() == 1 && !engine_idle(), "lease %d (code stays mapped while the hung call may return)", gpu_leases());
    {   bbf_error e; memset(&e, 0, sizeof e); r = bbf_host_unload_if_idle(g_h, "bb.director", &e);
        t_case("K004.unload_refused_while_backend_held", r != BBF_OK && bbf_host_is_loaded(g_h, "bb.director"), "-> %d %s", r, e.message); }
    st = render(s, ORBIT_GPU, 320, 180, NULL, hg, &nf);
    t_case("K005.gpu_disabled_after_hang_engine_quarantine", st == BBF_OK && gpu_leases() <= 1, "st %d, no new acquisition (leases %d)", st, gpu_leases());
    {   int b = wait_until(engine_idle, 20000), j = 0, w = 0, d = 0; bbf_host_unload_check(g_h, "bb.director", &j, &w, &d);
        t_case("K006.hung_call_returns_backend_reference", b && gpu_leases() <= 1, "lease %d (generation-held), module work %d (open session only; the abandoned renderer dropped its reference at its return)", gpu_leases(), w); }
    close_session(s);
    t_case("K007.teardown_after_hang", unload_engine(msg, sizeof msg) == BBF_OK && wait_until(no_lease, 5000) && wait_until(no_backend, 5000), "%s lease %d", msg, gpu_leases());
    return t_summary("dir_host_gpu");
}

/* ================================================================== pin (PH05-DS-I02, C5): the canonical engine binds the exact
 * runtime manifest digest; a validly signed runtime of the bound version with another manifest (the test-double package)
 * is refused BBF_E_VERIFY by the engine, nothing stays leased, the frame is the CPU frame and says so */
static int pin(void) {
    char msg[700], hc[65], hg[65]; int st, nf = 0; bbf_director_session *s;
    t_case("P001.setup_canonical_engine_with_other_runtime_identity", setup(1, msg, sizeof msg) == 0 && load_engine(msg, sizeof msg) == 0, "%s", msg);
    if (!V) return t_summary("dir_host_gpu");
    s = open_session(&st, msg, sizeof msg);
    if (!s) { t_case("P002.session", 0, "%s", msg); return t_summary("dir_host_gpu"); }
    render(s, ORBIT_CPU, 320, 180, NULL, hc, &nf);
    st = render(s, ORBIT_GPU, 320, 180, NULL, hg, &nf);
    {   bi_t b = binfo(s);
        t_case("P002.unpinned_runtime_identity_refused_verify_cpu", st == BBF_OK && nf && !strcmp(hg, hc) && !strcmp(b.be, "cpu") && b.status == BBF_E_VERIFY && wait_until(no_lease, 3000) && wait_until(no_backend, 3000),
               "st %d frame == CPU %d lease %d" BI_FMT " %.120s", st, !strcmp(hg, hc), gpu_leases(), BI_ARGS(b), b.why); }
    close_session(s);
    t_case("P003.teardown", unload_engine(msg, sizeof msg) == BBF_OK && gpu_leases() == 0 && no_backend(), "%s", msg);
    return t_summary("dir_host_gpu");
}

/* ================================================================== memory (product switch path through the host) */
#if defined(_WIN32)
typedef struct { double priv, ws; int threads, modules; DWORD handles, gdi, user; int ogl, be; } snap;
static snap take(void) {
    snap s; PROCESS_MEMORY_COUNTERS_EX c; THREADENTRY32 te; MODULEENTRY32W me; HANDLE h; DWORD pid = GetCurrentProcessId();
    memset(&s, 0, sizeof s); memset(&c, 0, sizeof c); c.cb = sizeof c;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    s.priv = (double)c.PrivateUsage / 1048576.0; s.ws = (double)c.WorkingSetSize / 1048576.0;
    h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); te.dwSize = sizeof te;
    if (h != INVALID_HANDLE_VALUE) { if (Thread32First(h, &te)) do { if (te.th32OwnerProcessID == pid) s.threads++; } while (Thread32Next(h, &te)); CloseHandle(h); }
    h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid); me.dwSize = sizeof me;
    if (h != INVALID_HANDLE_VALUE) { if (Module32FirstW(h, &me)) do { s.modules++; } while (Module32NextW(h, &me)); CloseHandle(h); }
    GetProcessHandleCount(GetCurrentProcess(), &s.handles);
    s.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS); s.user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    s.ogl = GetModuleHandleW(L"opengl32.dll") != NULL; s.be = GetModuleHandleW(L"bb3d_gpu_r3d.dll") != NULL;
    return s;
}
static FILE *CSV; static int OGL_EVER;
static char GL_DLL[1100], GL_ICD[1100], FIRST_FAIL[400];
static void row(const char *phase, int i, double ms) {
    snap s = take(); OGL_EVER |= s.ogl;
    fprintf(CSV, "%s,%d,%.1f,%.2f,%.2f,%d,%lu,%lu,%lu,%d,%d,%d\n", phase, i, ms, s.priv, s.ws, s.threads, (unsigned long)s.handles, (unsigned long)s.gdi, (unsigned long)s.user, s.modules, s.ogl, s.be);
    fflush(CSV);
}
static void modpath(const wchar_t *base, char *out, size_t cap) {
    HMODULE m = GetModuleHandleW(base); wchar_t w[1024]; DWORD n; char *u;
    if (!m || cap == 0 || out[0]) return;
    n = GetModuleFileNameW(m, w, 1023); if (!n) return; w[n] = 0;
    if ((u = bb3d_wide_to_utf8(w)) != NULL) { snprintf(out, cap, "%s", u); free(u); }
}
static void note_gl(void) { modpath(L"opengl32.dll", GL_DLL, sizeof GL_DLL); modpath(L"mesadrv.dll", GL_ICD, sizeof GL_ICD); }
static void jstr(FILE *f, const char *k, const char *v, int last) {
    fprintf(f, " \"%s\": \"", k);
    for (; *v; v++) { if (*v == '\\' || *v == '"') fputc('\\', f); if ((unsigned char)*v >= 0x20) fputc(*v, f); }
    fprintf(f, "\"%s\n", last ? "" : ",");
}
/* renderer string: not exposed through director_view@1; the harness reads it once from the installed backend's own
 * precheck before the series (validity record only, as dir_gpu_mem did) */
static char RENDERER[400];
typedef struct { bbf_director_session *s; int fails; int i; } cyc_t;
static void j_cycle(void *a) {
    cyc_t *c = (cyc_t *)a; bbf_video_frame f; int k;
    static const char *const V4[4] = { ORBIT_GPU, SHOT_GPU("wide"), SHOT_GPU("close"), "{\"view\":\"orbit\",\"yaw_deg\":80,\"pitch_deg\":25,\"dist_m\":0,\"backend\":\"gpu\"}" };
    static const int W[4] = { 1280, 720, 1280, 960 }, H[4] = { 720, 1280, 720, 540 };
    for (k = 0; k < 4; k++) {
        memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
        if (V->render(c->s, V4[k], W[k], H[k], BBF_PIX_BGRA8_PREMUL, NULL, &f) != BBF_OK) c->fails++; else f.release(&f);
        if (k == 0) note_gl();
    }
}
static void j_cpu(void *a) {
    cyc_t *c = (cyc_t *)a; bbf_video_frame f;
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    if (V->render(c->s, "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0,\"backend\":\"cpu\"}", 1280, 720, BBF_PIX_BGRA8_PREMUL, NULL, &f) != BBF_OK) c->fails++; else f.release(&f);
}
static int mem(const char *exp, int n) {
    char msg[700], p[1400]; cyc_t c; int i, recorded = 0, ok_iters = 0, gpu_ok_seen = 0, code; bbf_director_session *s; FILE *f;
    int with_rt = strcmp(exp, "cpu") != 0, phases = !strcmp(exp, "switch_phases"); HMODULE pin = NULL;
    memset(&c, 0, sizeof c);
    if (strcmp(exp, "switch") && strcmp(exp, "cpu") && strcmp(exp, "switch_phases") && strcmp(exp, "switch_pinned") && strcmp(exp, "switch_noprecheck") && strcmp(exp, "switch_fake")) { fprintf(stderr, "unknown experiment %s\n", exp); return 2; }
    if (!strcmp(exp, "switch_noprecheck")) _putenv("BB_DIR_GPU_DIAG=reuse_precheck");   /* engineering build: diagnosis only */
    if (setup(with_rt, msg, sizeof msg) || load_engine(msg, sizeof msg)) { fprintf(stderr, "setup: %s\n", msg); return 2; }
    if (!(s = open_session(&i, msg, sizeof msg))) { fprintf(stderr, "session: %s\n", msg); return 2; }
    c.s = s;
    on_job(j_cpu, &c);   /* warm the CPU path as dir_gpu_mem did */
    if (with_rt) {       /* validity record: renderer of the installed backend (precheck on this thread, before the baseline row) */
        char d[1400]; HMODULE lib; bb3d_gpu_get_backend_fn gb; const bb3d_gpu_backend *be; bb3d_gpu_caps caps; char err[256];
        snprintf(d, sizeof d, "%s/store/%s/%s/payload/bb3d_gpu_r3d.dll", g_pkroot, RT_ID, RT_VER);
        {   wchar_t *w = bb3d_utf8_to_wide(d); lib = w ? LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) : NULL; free(w); }
        if (lib && (gb = (bb3d_gpu_get_backend_fn)(void *)GetProcAddress(lib, BB3D_GPU_GET_BACKEND_SYMBOL)) && (be = gb())) {
            memset(&caps, 0, sizeof caps); err[0] = 0;
            be->precheck(&caps, err, sizeof err);
            snprintf(RENDERER, sizeof RENDERER, "%s | %s | GL %d.%d", caps.vendor, caps.renderer, caps.gl_major, caps.gl_minor);
            note_gl();
        }
        if (lib) FreeLibrary(lib);
        GL_DLL[0] = GL_ICD[0] = 0;   /* recorded again from the product path during the first iteration */
        if (!strcmp(exp, "switch_pinned")) {   /* diagnostic: the harness keeps the backend image mapped (the host's own mapping is still leased/released) */
            wchar_t *w = bb3d_utf8_to_wide(d); pin = w ? LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) : NULL; free(w);
        }
    }
    snprintf(p, sizeof p, "%s/mem_%s.csv", OUTD, exp); CSV = bb3d_fopen(p, "w");
    fprintf(CSV, "phase,i,ms,private_mb,ws_mb,threads,handles,gdi,user,modules,opengl32_mapped,backend_mapped\n");
    row("baseline", -1, 0);
    for (i = 0; i < n; i++) {
        double t0 = t_now_ms(); int f0 = c.fails, lease_seen;
        on_job(j_cycle, &c);                         /* acquire (first GPU request) + 4 GPU frames */
        lease_seen = gpu_leases();
        if (with_rt && lease_seen != 1) { c.fails++; if (!FIRST_FAIL[0]) snprintf(FIRST_FAIL, sizeof FIRST_FAIL, "iteration %d: GPU runtime not in use (lease %d)", i, lease_seen); }
        if (with_rt && lease_seen == 1) gpu_ok_seen = 1;
        if (phases) row("frames", i, t_now_ms() - t0);
        on_job(j_cpu, &c);                           /* switch: GPU closed, runtime lease released, CPU frame */
        if (phases) row("released", i, t_now_ms() - t0);
        reap();                                      /* main thread: unmap (product UI loop calls bbf_host_refresh) */
        if (with_rt && (gpu_leases() != 1 || dir_gpu_threads_of_host() != 0)) { c.fails++; if (!FIRST_FAIL[0]) snprintf(FIRST_FAIL, sizeof FIRST_FAIL, "iteration %d: renderer not closed (threads %d) or runtime not session-held (lease %d)", i, dir_gpu_threads_of_host(), gpu_leases()); }
        if (!with_rt && gpu_leases() != 0) c.fails++;
        if (c.fails != f0 && !FIRST_FAIL[0]) snprintf(FIRST_FAIL, sizeof FIRST_FAIL, "iteration %d: a frame failed", i);
        ok_iters += c.fails == f0;
        row("cycle", i, t_now_ms() - t0); recorded++;
    }
    close_session(s);                                /* session end: the runtime lease is released ... */
    unload_engine(msg, sizeof msg);                  /* ... and unmapped by the reaper (rule 6 is read after this) */
    if (!wait_until(no_lease, 8000) || (!pin && !wait_until(no_backend, 8000))) { c.fails++; if (!FIRST_FAIL[0]) snprintf(FIRST_FAIL, sizeof FIRST_FAIL, "after close: lease/mapping not released"); }
    if (pin) FreeLibrary(pin);
    t_sleep_ms(2000);
    row("after_close", -1, 0);
    fclose(CSV);
    code = c.fails ? 1 : 0;
    snprintf(p, sizeof p, "%s/mem_%s.json", OUTD, exp);
    if ((f = bb3d_fopen(p, "w"))) {
        fprintf(f, "{\n \"experiment\": \"%s\", \"iterations_requested\": %d, \"iterations_recorded\": %d, \"ok_iterations\": %d, \"operation_failures\": %d,\n", exp, n, recorded, ok_iters, c.fails);
        fprintf(f, " \"software\": %d, \"opengl32_ever_mapped\": %d, \"exit_code\": %d, \"path\": \"host runtime lease (dir_host_gpu)\", \"gpu_used\": %d,\n", 1, OGL_EVER, code, gpu_ok_seen);
        jstr(f, "setup", "ran", 0); jstr(f, "renderer", RENDERER, 0); jstr(f, "gl_dll", GL_DLL, 0); jstr(f, "gl_icd", GL_ICD, 0); jstr(f, "first_failure", FIRST_FAIL, 1);
        fprintf(f, "}\n"); fclose(f);
    }
    printf("RENDERER %s\n", RENDERER[0] ? RENDERER : "(none)");
    printf("dir_host_gpu mem %s: %d iterations, %d fully successful, %d operation failures\nGL_DLL %s\nGL_ICD %s\nOPENGL32_EVER_MAPPED %d\n%s%s\n",
           exp, n, ok_iters, c.fails, GL_DLL[0] ? GL_DLL : "(none)", GL_ICD[0] ? GL_ICD : "(none)", OGL_EVER, FIRST_FAIL[0] ? "FIRST_FAILURE " : "", FIRST_FAIL);
    return code;
}
#else
static int mem(const char *exp, int n) { (void)exp; (void)n; fprintf(stderr, "mem: Windows only\n"); return 0; }
#endif

int main(int argc, char **argv) {
    bbf_error e; char p[1400];
    t_utf8_args(&argc, &argv);
    if (argc < 6) { fprintf(stderr, "usage: dir_host_gpu suite|hang|mem ROOT CANON GPUPKG OUTD [GL | EXP N]\n"); return 2; }
    ROOT = argv[2]; CANON = argv[3]; GPUPKG = argv[4]; OUTD = argv[5];
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    bbf_mkdirs(OUTD);
    if (!strcmp(argv[1], "mem")) return argc >= 8 ? mem(argv[6], atoi(argv[7])) : 2;
    snprintf(p, sizeof p, "%s/dir_host_gpu_%s.log", OUTD, argv[1]); t_open_log(p);
    printf("INFO mode=%s root=%s platform=%s contract=%s\n", argv[1], ROOT, bbf_platform_tag(), BBF_CONTRACT_VERSION);
    if (!strcmp(argv[1], "suite")) return suite(argc >= 7 ? argv[6] : "mesa");
    if (!strcmp(argv[1], "hang")) return hang();
    if (!strcmp(argv[1], "pin")) return pin();
    return 2;
}
