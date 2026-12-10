/* PH05-M-QA03 (QA-owned) - final targeted Director CPU adoption acceptance probes.
 *
 * Independent of the author's dir_host suite: this program does NOT compile or link any Director engine source. The engine
 * is reached only as the CANONICAL bb_director.dll of bb.director 0.6.0 (CI run 48560765718, archive 1dde7de8...,
 * dll 0ba9d9e3...), which the REAL package manager (src/packages, test-trust build, unmodified) imports into its store
 * and the REAL native host (bbf_core: bbf_host_load / bbf_host_engine_call, v1.5 trust gate src/app/bbf_pkg_gate.c,
 * unmodified) loads. The legacy preservation mode loads the accepted 0.5.2 DLL (run 48372999699, 3bb1853f...) and the
 * canonical 0.6.0 DLL side by side through bbf_dl_open, with no package manager, and compares bytes.
 *
 *   qa03_probe main   ROOT CANON OLDCANON OUTD      admission, identity, immutability, real native load, director_view@1
 *                                                  not advertised, pins NOT_FOUND vs VERIFY, lease ownership, BUSY,
 *                                                  cancel (pre / job-level / unload), deadlines, concurrency, safe unload
 *   qa03_probe tamper ROOT CANON OUTD               texture / GLB / substituted GLB / engine DLL in the store; tampered
 *                                                  archive and manifest at import (fresh package roots each)
 *   qa03_probe legacy LROOT OUTD                    0.5.2 (accepted) vs 0.6.0 (candidate) outputs, same process, no host
 *
 * Output: "PASS|FAIL|INFO id - details" lines, "SUMMARY qa03 <mode> pass=N fail=M"; exit 0 only when fail == 0. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_interop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"
#define DV "0.6.0"
#define PV "1.0.1"
/* accepted identities (PR #49 brief / QA02 DELTA_REVIEW) */
#define DLL060 "0ba9d9e37cbb1965fca8cd5348e78f8b68da76254ed473286df3483ae5b5233f"
#define DLL052 "3bb1853fafc9bb81300d478c01698812496afa9914163e0c3392f7c25d82f96d"
#define MAN060 "060b8ea62ff79d522fc4c897c2bfaa7cec27213390c540a4d43a4d4126e08d27"
#define PIN_MAT "7ff54f913f56d9114df5e8c01f8ac4b6a35022da6580807365e0ab93c04c100c"
#define PIN_AST "1728aa42f84d2b2eedf4d6de9092da47d7c246ad869b4a4b6d0f9fe2be3a4159"
/* author evidence, run 48560765718: host render == legacy == Studio shot (host_report_*.json) */
#define GOLD_WIDE "fdb66729d0911ad3b88f24a1e1ff7c5cdd76f72636a8d92d9dc87e3302756941"
#define ZERO64 "0000000000000000000000000000000000000000000000000000000000000000"

static int n_pass, n_fail;
static char *dupstr(const char *s) { char *d; size_t n; if (!s) return NULL; n = strlen(s) + 1; d = (char *)malloc(n); if (d) memcpy(d, s, n); return d; }
static FILE *g_log;
static void out(const char *kind, const char *id, const char *fmt, ...) {
    char b[3000]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt ? fmt : "", ap); va_end(ap);
    printf("%s %s - %s\n", kind, id, b); fflush(stdout);
    if (g_log) { fprintf(g_log, "%s %s - %s\n", kind, id, b); fflush(g_log); }
}
#define CHECK(id, cond, ...) do { if (cond) { n_pass++; out("PASS", id, __VA_ARGS__); } else { n_fail++; out("FAIL", id, __VA_ARGS__); } } while (0)
#define INFO(id, ...) out("INFO", id, __VA_ARGS__)

static void sha_of(const char *p, char o[65]) { uint64_t b; o[0] = 0; if (bbf_sha256_file(p, o, &b) != BBF_OK) o[0] = 0; }
static int exists(const char *p) { return bbf_exists(p) == 1; }
static int flip(const char *path, int at_frac) {   /* flip one bit at n*at_frac/100 */
    char *b = NULL; size_t n = 0; int r;
    if (bbf_read_file(path, &b, &n) != BBF_OK || n < 64) { bbf_free(b); return -1; }
    b[(n * (size_t)at_frac) / 100] ^= 0x01; r = bbf_write_file_atomic(path, b, n); bbf_free(b); return r == BBF_OK ? 0 : -1;
}
static int copy_file(const char *src, const char *dst) {
    char *b = NULL; size_t n = 0; int r;
    if (bbf_read_file(src, &b, &n) != BBF_OK) return -1;
    r = bbf_write_file_atomic(dst, b, n); bbf_free(b); return r == BBF_OK ? 0 : -1;
}
static int count_tmp(const char *dir) {   /* leftovers *.part / *.tmp in an output dir (best effort, Windows only) */
#if defined(_WIN32)
    wchar_t w[1200], q[1300]; WIN32_FIND_DATAW fd; HANDLE h; int n = 0; const wchar_t *pat[2] = { L"*.part", L"*.tmp" }; int k;
    MultiByteToWideChar(CP_UTF8, 0, dir, -1, w, 1200);
    for (k = 0; k < 2; k++) { swprintf(q, 1300, L"%ls\\%ls", w, pat[k]); h = FindFirstFileW(q, &fd); if (h == INVALID_HANDLE_VALUE) continue; do n++; while (FindNextFileW(h, &fd)); FindClose(h); }
    return n;
#else
    (void)dir; return 0;
#endif
}

/* ------------------------------------------------------------------ scenes / requests (same scene text as dir_host so
 * the render can be compared with the author's recorded golden; written here independently) */
static char *scene_json(const char *mat_ver, const char *mat, const char *ast_id, const char *ast_ver, const char *ast, const char *extra_obj) {
    char *s = (char *)malloc(8192);
    snprintf(s, 8192, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\","
        "\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"host\",\"fa\":\"\\u0635\\u062d\\u0646\\u0647\"},\"units\":\"m\",\"up_axis\":\"z\","
        "\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},{\"id\":\"chair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.6,0.8,0],\"rot\":[0,0,-30],\"scale\":[1,1,1]}%s],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}},{\"id\":\"close\",\"order\":1,\"camera\":{\"pos\":[0.8,-0.6,1.2],\"target\":[0,1,0.5],\"fov_deg\":40}}],"
        "\"asset_packages\":[{\"package_id\":\"%s\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        extra_obj ? extra_obj : "", ast_id, ast_ver, ast, mat_ver, mat);
    return s;
}
static char *pinned(void) { return scene_json(PV, PIN_MAT, "bb.assets.interior", PV, PIN_AST, NULL); }
static char *unpinned_extra(void) { return scene_json(PV, PIN_MAT, "bb.assets.interior", PV, PIN_AST, ",{\"id\":\"mystery\",\"asset\":\"not_in_any_pack\",\"pos\":[-1.5,0.5,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}"); }
static int g_rid = 5000;
/* a refused call: the 1.5 host returns the engine's validated ERROR result (status names the returned code, output null)
 * - only cancel / timeout carry no result. Either no result or such an error result is accepted; never an output. */
static int refusal_ok(const char *res, const char *status_name) {
    char want[64]; if (!res) return 1;
    snprintf(want, sizeof want, "\"status\":\"%s\"", status_name);
    return strstr(res, "\"output\":null") != NULL && strstr(res, want) != NULL;
}
static char *request(const char *op, const char *scene, const char *shot, int w, int h, const char *deadline) {
    size_t cap = strlen(scene) + 1024; char *r = (char *)malloc(cap), id[40];
    snprintf(id, sizeof id, "b2c3d4e5-0000-4000-8000-%012d", ++g_rid);
    if (!strcmp(op, "render_preview"))
        snprintf(r, cap, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"render_preview\","
                 "\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"%s\",\"width\":%d,\"height\":%d,"
                 "\"output\":{\"kind\":\"local_file\",\"display_name\":\"preview.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}},\"deadline_ms\":%s}",
                 id, scene, shot, w, h, deadline ? deadline : "null");
    else
        snprintf(r, cap, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"director@1\",\"operation\":\"%s\","
                 "\"input\":{\"schema\":\"blueberry.director_%s_request.v1\",\"scene\":%s},\"deadline_ms\":null}",
                 id, op, !strcmp(op, "validate_scene") ? "validate" : "shot_list", scene);
    return r;
}

/* ------------------------------------------------------------------ real package manager + real host */
typedef struct { bbf_pkgmgr *pm; bbf_host *h; bbf_jobs *js; char pk[1200]; } env_t;
static env_t E;
static bbf_pkgmgr *open_pm(const char *root, char *pk, size_t cap, bbf_error *e) {
    char tmp[1200], u[1200], b[1200]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(pk, cap, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root); snprintf(u, sizeof u, "%s/user", root); snprintf(b, sizeof b, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, e))) return NULL;
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int imp(const char *dir, const char *id, const char *ver, char *msg, size_t mc) {
    bbf_error e; int r; memset(&e, 0, sizeof e);
    r = bbf_pkg_import(E.pm, dir, id, ver, NULL, &e);
    if (msg) snprintf(msg, mc, "%s", e.message);
    return r;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static int env_host(int workers) {
    bbf_error e; bbf_jobs_config jc; bbf_trust_gate g; bbf_host_config hc;
    memset(&e, 0, sizeof e);
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = workers;
    E.js = bbf_jobs_new(&jc, &e);
    if (bbf_pkg_trust_gate(E.pm, &g, &e) != BBF_OK) { INFO("ENV", "gate: %s", e.message); return -1; }
    memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = E.js; hc.trust = &g; hc.locale = "fa";
    if (!(E.h = bbf_host_new(&hc, &e))) { INFO("ENV", "host: %s", e.message); return -1; }
    bbf_pkg_set_loaded_query(E.pm, is_loaded_cb, E.h);
    bbf_host_declare(E.h, "bb.director", "bb.director", NULL);
    return 0;
}
/* install: import the canonical packages and create the host; otherwise only the package manager (host via env_host) */
static int env_open(const char *root, const char *canon, int workers, int install) {
    bbf_error e; char m[600];
    memset(&E, 0, sizeof E); memset(&e, 0, sizeof e);
    if (!(E.pm = open_pm(root, E.pk, sizeof E.pk, &e))) { INFO("ENV", "pm open failed under %s: %s", root, e.message); return -1; }
    if (bbf_pkg_trust_add(E.pm, TEST_KEY_ID, TEST_PUB, "native,asset", &e) != BBF_OK) { INFO("ENV", "trust add: %s", e.message); return -1; }
    if (!install) return 0;
    if (imp(canon, "bb.director", DV, m, sizeof m) != BBF_OK || imp(canon, "bb.materials.core", PV, m, sizeof m) != BBF_OK || imp(canon, "bb.assets.interior", PV, m, sizeof m) != BBF_OK) { INFO("ENV", "install: %s", m); return -1; }
    return env_host(workers);
}
static void env_close(void) {
    if (E.h) bbf_host_free(E.h);
    if (E.pm) bbf_pkg_close(E.pm);
    if (E.js) bbf_jobs_free(E.js);
    memset(&E, 0, sizeof E);
}
static int host_load(char *msg, size_t mc) {
    bbf_error e; bbf_module_inst *inst = NULL; int rc; memset(&e, 0, sizeof e);
    bbf_host_refresh(E.h);   /* the host was created before the imports: re-read the package states */
    rc = bbf_host_load(E.h, "bb.director", &e);
    if (rc == BBF_OK && !bbf_host_require(E.h, "director@1", &inst, &e)) rc = BBF_E_STATE;
    if (msg) snprintf(msg, mc, "%s", e.message);
    return rc;
}
static int leases(const char *id) { return bbf_pkg_lease_count(E.pm, id); }
static int quarantined(void) { return bbf_host_is_quarantined(E.h, "bb.director"); }

/* engine call on a module-owned host job; optional hold point at the "render" stage */
typedef struct {
    const char *req, *path; int st; char *res; char msg[600];
    volatile int cancel; int use_job_flag; int precancel;
    volatile int in_render, go, hold; volatile int *flag;
    int peak_interior;   /* max bb.assets.interior leases seen at render (concurrency) */
} call_t;
static volatile int g_peak;
static void report_cb(void *u, double f, const char *stage) {
    call_t *c = (call_t *)u; int n; (void)f;
    if (!stage || strcmp(stage, "render")) return;
    n = bbf_pkg_lease_count(E.pm, "bb.assets.interior"); if (n > c->peak_interior) c->peak_interior = n; if (n > g_peak) g_peak = n;
    if (!c->in_render) c->in_render = 1;
    while (c->hold && !c->go && !(c->flag && *c->flag)) bbf_sleep_ms(5);
}
static int call_job(bbf_job *j, void *arg) {
    call_t *c = (call_t *)arg; bbf_engine_call ec; bbf_progress pg; bbf_error e; const char *paths[1];
    memset(&ec, 0, sizeof ec); memset(&e, 0, sizeof e);
    c->flag = c->use_job_flag ? bbf_job_cancel_flag(j) : &c->cancel;
    if (c->precancel) *c->flag = 1;
    pg.user = c; pg.report = report_cb; pg.cancel = c->flag;
    ec.abi = 1; ec.size = (uint32_t)sizeof ec; ec.cap_id = "director@1"; ec.request_json = c->req; ec.progress = &pg;
    if (c->path) { paths[0] = c->path; ec.local_paths = paths; ec.local_path_count = 1; }
    c->st = bbf_host_engine_call(E.h, &ec, &c->res, &e);
    snprintf(c->msg, sizeof c->msg, "%s", e.message);
    return c->st;
}
static bbf_job *submit(call_t *c) {
    bbf_error e; bbf_job *j; memset(&e, 0, sizeof e);
    c->st = -999; c->res = NULL; c->msg[0] = 0;
    j = bbf_host_submit(E.h, "bb.director", "qa03 call", call_job, c, &e);
    if (!j) snprintf(c->msg, sizeof c->msg, "submit refused: %s", e.message);
    return j;
}
static int call(call_t *c) {
    bbf_job *j = submit(c);
    if (!j) return c->st = BBF_E_STATE;
    bbf_job_wait(j, 300000); bbf_job_release(j);
    return c->st;
}
static int simple(const char *op, const char *scene, const char *shot, int w, int h, const char *png, const char *deadline, char **res, char *msg, size_t mc) {
    call_t c; char *req = request(op, scene, shot, w, h, deadline);
    memset(&c, 0, sizeof c); c.req = req; c.path = png;
    call(&c); free(req);
    if (msg) snprintf(msg, mc, "%s", c.msg);
    if (res) *res = c.res; else bbf_free(c.res);
    return c.st;
}
static int wait_flag(volatile int *f, int ms) {
    if (!f) return 0; int t = 0; while (!*f && t < ms) { bbf_sleep_ms(5); t += 5; } return *f; }

/* ================================================================== mode main */
static int mode_main(const char *ROOT, const char *CANON, const char *OLDCANON, const char *OUTD) {
    char msg[700], v[64], p[1400], dllp[1400], h1[65], h2[65], *res = NULL, *scene, *lj; bbf_error e; int rc, i;
    memset(&e, 0, sizeof e);
    if (env_open(ROOT, CANON, 4, 0)) { CHECK("A00.env", 0, "environment"); return 1; }
    CHECK("A00.env", 1, "real pm under %s, contract %s, platform %s", E.pk, BBF_CONTRACT_VERSION, bbf_platform_tag());

    /* ---- A: admission + identity + immutability */
    rc = imp(CANON, "bb.director", DV, msg, sizeof msg);
    CHECK("A01.import_canonical_engine_0.6.0", rc == BBF_OK && bbf_pkg_active(E.pm, "bb.director", v, sizeof v, NULL, 0) == 1 && !strcmp(v, DV), "rc %d active %s %s", rc, v, msg);
    lj = bbf_pkg_list_json(E.pm, &e);
    CHECK("A02.registry_records_signed_manifest_identity", lj && strstr(lj, MAN060) != NULL, "manifest %s %s in list_json", MAN060, lj && strstr(lj, MAN060) ? "present" : "ABSENT");
    bbf_free(lj);
    {   char ne[1400] = ""; int nr = bbf_pkg_native_entry(E.pm, "bb.director", ne, sizeof ne, &e);
        INFO("A03.native_entry", "bbf_pkg_native_entry rc %d \"%s\" path \"%s\" (engine packages are bound through the trust gate)", nr, e.message, ne); }
    snprintf(dllp, sizeof dllp, "%s/store/bb.director/%s/payload/bb_director.dll", E.pk, DV); sha_of(dllp, h1);
    CHECK("A03.store_payload_is_canonical_dll", !strcmp(h1, DLL060), "sha %s (want %s) path %s", h1, DLL060, dllp);
    {   int a = imp(CANON, "bb.materials.core", PV, msg, sizeof msg), b = imp(CANON, "bb.assets.interior", PV, msg, sizeof msg);
        CHECK("A04.import_canonical_packs_1.0.1", a == BBF_OK && b == BBF_OK, "materials %d interior %d %s", a, b, msg); }
    {   char pj[1400], hm[65], ha[65];
        snprintf(pj, sizeof pj, "%s/store/bb.materials.core/%s/payload/pack.json", E.pk, PV); sha_of(pj, hm);
        snprintf(pj, sizeof pj, "%s/store/bb.assets.interior/%s/payload/pack.json", E.pk, PV); sha_of(pj, ha);
        CHECK("A05.installed_pack_json_equals_accepted_pins", !strcmp(hm, PIN_MAT) && !strcmp(ha, PIN_AST), "materials %.16s interior %.16s", hm, ha); }
    if (OLDCANON && OLDCANON[0] && strcmp(OLDCANON, "-")) {
        rc = imp(OLDCANON, "bb.director", DV, msg, sizeof msg);
        lj = bbf_pkg_list_json(E.pm, &e); sha_of(dllp, h2);
        CHECK("A06.second_0.6.0_build_refused_immutable", rc == BBF_E_CONFLICT && lj && strstr(lj, MAN060) && !strcmp(h2, DLL060),
              "import of the run-48558976976 bb.director 0.6.0 (3a30ac8, different bytes) -> %d \"%s\"; installed dll still %.16s", rc, msg, h2);
        bbf_free(lj);
    } else INFO("A06.second_0.6.0_build_refused_immutable", "not run (no OLDCANON)");
    if (env_host(4)) { CHECK("A06b.host", 0, "host creation"); env_close(); return 1; }

    /* ---- real native load */
    rc = host_load(msg, sizeof msg);
    {   int mapped = bbf_dl_is_loaded("bb_director.dll");
        CHECK("A07.real_host_loads_store_dll_via_v15_gate", rc == BBF_OK && mapped == 1 && bbf_host_is_loaded(E.h, "bb.director"), "load rc %d, bb_director.dll mapped %d %s", rc, mapped, msg); }
    {   char *d = bbf_host_diag_json(E.h); INFO("A08.host_diag", "%.1500s", d ? d : "(null)"); bbf_free(d); }
    {   bbf_module_inst *inst = NULL; const void *t; char prov[200] = "", prov2[200] = ""; int r1, r2;
        memset(&e, 0, sizeof e);
        t = bbf_host_require(E.h, "director_view@1", &inst, &e);
        r1 = bbf_pkg_provider(E.pm, "director_view@1", prov, sizeof prov);
        r2 = bbf_pkg_provider(E.pm, "director@1", prov2, sizeof prov2);
        CHECK("A09.director_view@1_not_advertised", t == NULL && prov[0] == 0, "host_require -> %s (%s); pm provider(director_view@1) rc %d \"%s\"; provider(director@1) rc %d \"%s\"",
              t ? "TABLE" : "NULL", e.message, r1, prov, r2, prov2);
        CHECK("A10.director@1_provider_is_bb.director", !strcmp(prov2, "bb.director"), "\"%s\"", prov2); }

    /* ---- B: pinned assets through the host */
    scene = pinned();
    snprintf(p, sizeof p, "%s/qa_host_wide.png", OUTD);
    rc = simple("render_preview", scene, "wide", 640, 360, p, "120000", &res, msg, sizeof msg); sha_of(p, h1);
    CHECK("B01.render_pinned_through_host", rc == BBF_OK && res && !strstr(res, "warnings") && h1[0], "rc %d sha %s %s", rc, h1, msg);
    CHECK("B02.render_equals_accepted_golden_fdb66729", !strcmp(h1, GOLD_WIDE), "qa %s gold %s", h1, GOLD_WIDE);
    bbf_free(res); res = NULL;
    rc = simple("validate_scene", scene, NULL, 0, 0, NULL, NULL, &res, msg, sizeof msg);
    CHECK("B03.validate_through_host", rc == BBF_OK && res && strstr(res, "\"valid\":true"), "rc %d", rc); if (res) INFO("B03.result", "%.600s", res); bbf_free(res); res = NULL;
    rc = simple("export_shot_list", scene, NULL, 0, 0, NULL, NULL, &res, msg, sizeof msg);
    CHECK("B04.shot_list_through_host", rc == BBF_OK && res && strstr(res, "\"wide\"") && strstr(res, "\"close\""), "rc %d", rc); if (res) INFO("B04.result", "%.600s", res); bbf_free(res); res = NULL;
    {   struct { const char *id, *what; char *sc; int want; } pc[] = {
            { "B05.pin_absent_version_NOT_FOUND", "interior 7.7.7 (never installed)", scene_json(PV, PIN_MAT, "bb.assets.interior", "7.7.7", PIN_AST, NULL), BBF_E_NOT_FOUND },
            { "B06.pin_absent_package_NOT_FOUND", "bb.assets.qa_absent 1.0.1", scene_json(PV, PIN_MAT, "bb.assets.qa_absent", PV, PIN_AST, NULL), BBF_E_NOT_FOUND },
            { "B07.pin_swapped_identity_VERIFY", "interior 1.0.1 pinned with materials' pack.json digest (real digest, wrong pack)", scene_json(PV, PIN_MAT, "bb.assets.interior", PV, PIN_MAT, NULL), BBF_E_VERIFY },
            { "B08.pin_dependency_identity_VERIFY", "materials 1.0.1 pinned with interior's digest", scene_json(PV, PIN_AST, "bb.assets.interior", PV, PIN_AST, NULL), BBF_E_VERIFY },
            { "B09.pin_zero_digest_VERIFY", "interior with zero digest", scene_json(PV, PIN_MAT, "bb.assets.interior", PV, ZERO64, NULL), BBF_E_VERIFY },
        };
        int k;
        for (k = 0; k < 5; k++) {
            snprintf(p, sizeof p, "%s/qa_must_not_exist_%d.png", OUTD, k);
            rc = simple("render_preview", pc[k].sc, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
            CHECK(pc[k].id, rc == pc[k].want && refusal_ok(res, pc[k].want == BBF_E_VERIFY ? "BBF_E_VERIFY" : "BBF_E_NOT_FOUND") && !exists(p) && !quarantined() && leases(NULL) == 0,
                  "%s -> %d (want %d) file %d leases %d result %.400s", pc[k].what, rc, pc[k].want, exists(p), leases(NULL), res ? res : msg);
            bbf_free(res); res = NULL; free(pc[k].sc);
        }
        /* lease ownership: a scene that names the engine package itself as an asset pack must not be granted */
        {   char *own = scene_json(PV, PIN_MAT, "bb.director", DV, MAN060, NULL);
            snprintf(p, sizeof p, "%s/qa_must_not_exist_own.png", OUTD);
            rc = simple("render_preview", own, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
            CHECK("B10.non_asset_package_never_leased", rc != BBF_OK && !exists(p) && !quarantined() && leases(NULL) == 0, "pin bb.director@0.6.0 as an asset pack -> %d \"%s\"", rc, msg);
            bbf_free(res); res = NULL; free(own); }
    }
    {   char *u = unpinned_extra();
        snprintf(p, sizeof p, "%s/qa_unpinned_placeholder.png", OUTD);
        rc = simple("render_preview", u, "wide", 640, 360, p, NULL, &res, msg, sizeof msg);
        CHECK("B11.unpinned_asset_placeholder_with_IR08_warning", rc == BBF_OK && res && strstr(res, "placeholder_drawn") && strstr(res, "/objects/2/asset") && !quarantined(), "rc %d %.300s", rc, res ? res : msg);
        bbf_free(res); res = NULL; free(u); }

    /* ---- C: lease ownership, BUSY, cancellation, deadlines, concurrency, safe unload */
    {   call_t c; bbf_job *j; char *req = request("render_preview", scene, "wide", 1280, 720, NULL); int jobs = -1, work = -1, deps = -1, chk, uif, imb, rmb, during_i, during_m, loaded;
        char impact[256]; char *d = NULL;
        snprintf(p, sizeof p, "%s/qa_busy.png", OUTD);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.hold = 1;
        j = submit(&c);
        if (j) wait_flag(&c.in_render, 60000);
        during_i = leases("bb.assets.interior"); during_m = leases("bb.materials.core");
        chk = bbf_host_unload_check(E.h, "bb.director", &jobs, &work, &deps);
        memset(&e, 0, sizeof e); uif = bbf_host_unload_if_idle(E.h, "bb.director", &e);
        loaded = bbf_host_is_loaded(E.h, "bb.director");
        imb = imp(CANON, "bb.assets.interior", PV, msg, sizeof msg);
        memset(&e, 0, sizeof e); rmb = bbf_pkg_remove(E.pm, "bb.materials.core", PV, 0, impact, sizeof impact, &e);
        d = bbf_host_diag_json(E.h);
        c.go = 1;
        if (j) { bbf_job_wait(j, 300000); bbf_job_release(j); }
        CHECK("C01.packs_leased_by_the_running_call", during_i > 0 && during_m > 0, "interior %d materials %d inside the call", during_i, during_m);
        CHECK("C02.unload_if_idle_BUSY_while_call_runs", uif == BBF_E_BUSY && loaded, "unload_check rc %d jobs %d work %d deps %d; unload_if_idle -> %d (want %d), still loaded %d", chk, jobs, work, deps, uif, BBF_E_BUSY, loaded);
        CHECK("C03.import_of_leased_pack_BUSY", imb == BBF_E_BUSY, "re-import interior while leased -> %d \"%s\"", imb, msg);
        CHECK("C04.remove_of_leased_dependency_BUSY", rmb == BBF_E_BUSY && bbf_pkg_active(E.pm, "bb.materials.core", v, sizeof v, NULL, 0) == 1, "remove materials while leased -> %d", rmb);
        INFO("C05.host_diag_during_call", "%.1500s", d ? d : "(null)"); bbf_free(d);
        sha_of(p, h2);
        CHECK("C06.held_call_completes_identically_and_releases", c.st == BBF_OK && leases(NULL) == 0 && h2[0], "rc %d leases after %d sha %.16s", c.st, leases(NULL), h2);
        bbf_free(c.res); free(req); }
    {   call_t c; char *req = request("render_preview", scene, "wide", 640, 360, NULL);
        snprintf(p, sizeof p, "%s/qa_precancel.png", OUTD);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.precancel = 1;
        call(&c);
        CHECK("C07.precancelled_call_CANCELLED_no_result", c.st == BBF_CANCELLED && !c.res && !exists(p) && !quarantined() && leases(NULL) == 0, "rc %d result %s file %d leases %d", c.st, c.res ? "PRESENT" : "none", exists(p), leases(NULL));
        bbf_free(c.res); free(req); }
    {   call_t c; bbf_job *j; char *req = request("render_preview", scene, "wide", 2048, 2048, NULL);
        snprintf(p, sizeof p, "%s/qa_jobcancel.png", OUTD);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.use_job_flag = 1; c.hold = 1;
        j = submit(&c);
        if (j) wait_flag(&c.in_render, 60000);
        if (j) { bbf_job_cancel(j); bbf_job_wait(j, 300000); }
        CHECK("C08.job_level_cancel_mid_render_CANCELLED", j && c.st == BBF_CANCELLED && !c.res && !exists(p) && !quarantined() && leases(NULL) == 0 && count_tmp(OUTD) == 0,
              "in_render %d rc %d job result %d file %d leases %d tmp %d \"%s\"", c.in_render, c.st, j ? bbf_job_result(j) : -1, exists(p), leases(NULL), count_tmp(OUTD), c.msg);
        if (j) bbf_job_release(j);
        bbf_free(c.res); free(req); }
    {   const char *dl[3] = { "1", "150", "600" }; int k;
        for (k = 0; k < 3; k++) {
            char id[64]; snprintf(id, sizeof id, "C09.deadline_%sms_TIMEOUT_no_result", dl[k]);
            snprintf(p, sizeof p, "%s/qa_deadline_%s.png", OUTD, dl[k]);
            rc = simple("render_preview", scene, "wide", 4096, 4096, p, dl[k], &res, msg, sizeof msg);
            CHECK(id, rc == BBF_E_TIMEOUT && !res && !exists(p) && !quarantined() && leases(NULL) == 0, "4096x4096 deadline %s -> %d file %d leases %d \"%s\"", dl[k], rc, exists(p), leases(NULL), msg);
            bbf_free(res); res = NULL;
        }
        snprintf(p, sizeof p, "%s/qa_deadline_ok.png", OUTD);
        rc = simple("render_preview", scene, "wide", 640, 360, p, "600000", &res, msg, sizeof msg); sha_of(p, h2);
        CHECK("C10.generous_deadline_ok_and_not_sticky", rc == BBF_OK && !strcmp(h1, h2), "rc %d sha %.16s (= B01 %.16s)", rc, h2, h1); bbf_free(res); res = NULL; }
    {   call_t c[3]; bbf_job *j[3]; char *rq[3], pp[3][1400]; int k, ok = 1, same = 1; char hs[3][65];
        g_peak = 0;
        for (k = 0; k < 3; k++) { snprintf(pp[k], sizeof pp[k], "%s/qa_conc_%d.png", OUTD, k); rq[k] = request("render_preview", scene, "wide", 640, 360, NULL); memset(&c[k], 0, sizeof c[k]); c[k].req = rq[k]; c[k].path = pp[k]; c[k].hold = 1; }
        for (k = 0; k < 3; k++) j[k] = submit(&c[k]);
        for (k = 0; k < 3; k++) if (j[k]) wait_flag(&c[k].in_render, 60000);
        for (k = 0; k < 3; k++) c[k].go = 1;
        for (k = 0; k < 3; k++) if (j[k]) { bbf_job_wait(j[k], 300000); bbf_job_release(j[k]); }
        for (k = 0; k < 3; k++) { sha_of(pp[k], hs[k]); ok = ok && c[k].st == BBF_OK && c[k].in_render; same = same && !strcmp(hs[k], h1); bbf_free(c[k].res); free(rq[k]); }
        CHECK("C11.three_concurrent_calls_own_their_leases", ok && g_peak >= 3 && leases(NULL) == 0, "all OK %d, peak interior leases %d (one per call), after %d", ok, g_peak, leases(NULL));
        CHECK("C12.concurrent_outputs_identical_to_B01", same, "%.12s %.12s %.12s vs %.12s", hs[0], hs[1], hs[2], h1); }
    {   call_t c; bbf_job *j; char *req = request("render_preview", scene, "wide", 2048, 2048, NULL); int urc, mapped, jr;
        snprintf(p, sizeof p, "%s/qa_unload_inflight.png", OUTD);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.use_job_flag = 1; c.hold = 1;
        j = submit(&c);
        if (j) wait_flag(&c.in_render, 60000);
        memset(&e, 0, sizeof e); urc = bbf_host_unload(E.h, "bb.director", 30000, &e);
        if (j) { bbf_job_wait(j, 300000); jr = bbf_job_result(j); bbf_job_release(j); } else jr = -999;
        mapped = bbf_dl_is_loaded("bb_director.dll");
        CHECK("C13.cancel_and_unload_with_call_in_flight", urc == BBF_OK && c.st == BBF_CANCELLED && !c.res && !exists(p) && !bbf_host_is_loaded(E.h, "bb.director") && mapped == 0 && leases(NULL) == 0 && !quarantined(),
              "unload -> %d \"%s\"; call rc %d job %d; file %d; dll mapped %d; leases %d", urc, e.message, c.st, jr, exists(p), mapped, leases(NULL));
        bbf_free(c.res); free(req); }
    rc = host_load(msg, sizeof msg);
    snprintf(p, sizeof p, "%s/qa_after_reload.png", OUTD);
    i = rc == BBF_OK ? simple("render_preview", scene, "wide", 640, 360, p, NULL, NULL, msg, sizeof msg) : rc; sha_of(p, h2);
    CHECK("C14.reload_after_unload_renders_identically", rc == BBF_OK && i == BBF_OK && !strcmp(h1, h2), "load %d render %d sha %.16s", rc, i, h2);
    memset(&e, 0, sizeof e); rc = bbf_host_unload_if_idle(E.h, "bb.director", &e);
    CHECK("C15.idle_unload_unmaps_dll_nothing_leased", rc == BBF_OK && bbf_dl_is_loaded("bb_director.dll") == 0 && leases(NULL) == 0, "unload_if_idle -> %d mapped %d leases %d", rc, bbf_dl_is_loaded("bb_director.dll"), leases(NULL));
    /* real uninstall turns a pin into NOT_FOUND (distinct from tamper VERIFY) */
    {   char impact[256]; int r1;
        memset(&e, 0, sizeof e); r1 = bbf_pkg_remove(E.pm, "bb.assets.interior", PV, 0, impact, sizeof impact, &e);
        rc = host_load(msg, sizeof msg);
        snprintf(p, sizeof p, "%s/qa_must_not_exist_removed.png", OUTD);
        i = simple("render_preview", scene, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        CHECK("C16.removed_pinned_pack_NOT_FOUND", r1 == BBF_OK && i == BBF_E_NOT_FOUND && !exists(p) && !quarantined() && leases(NULL) == 0, "remove -> %d (\"%s\"); render -> %d \"%s\"", r1, e.message, i, msg);
        bbf_free(res); res = NULL; }
    free(scene);
    env_close();
    {   char rep[400]; snprintf(p, sizeof p, "%s/qa03_main_report.json", OUTD);
        snprintf(rep, sizeof rep, "{\"host_wide_sha256\":\"%s\",\"pass\":%d,\"fail\":%d}\n", h1, n_pass, n_fail);
        bbf_write_file_atomic(p, rep, strlen(rep)); }
    return 0;
}

/* ================================================================== mode tamper */
static void tamper_render(const char *ROOT, const char *CANON, const char *OUTD, const char *id, const char *what, const char *rel, int how) {
    char r[1300], f[1500], p[1400], msg[700], *res = NULL, *sc; int rc, t;
    snprintf(r, sizeof r, "%s/%s", ROOT, id);
    if (env_open(r, CANON, 2, 1)) { CHECK(id, 0, "environment"); return; }
    snprintf(f, sizeof f, "%s/store/bb.assets.interior/%s/payload/%s", E.pk, PV, rel);
    if (how == 0) t = flip(f, 50);
    else { char src[1500]; snprintf(src, sizeof src, "%s/store/bb.assets.interior/%s/payload/models/chair_arm_modern.glb", E.pk, PV); t = copy_file(src, f); }
    rc = host_load(msg, sizeof msg);
    sc = pinned(); snprintf(p, sizeof p, "%s/qa_tamper_%s.png", OUTD, id);
    rc = rc == BBF_OK ? simple("render_preview", sc, "wide", 320, 180, p, NULL, &res, msg, sizeof msg) : rc;
    CHECK(id, t == 0 && rc == BBF_E_VERIFY && refusal_ok(res, "BBF_E_VERIFY") && !exists(p) && !quarantined() && leases(NULL) == 0, "%s: tamper %d -> render %d (want %d BBF_E_VERIFY), file %d, leases %d, result %.420s", what, t, rc, BBF_E_VERIFY, exists(p), leases(NULL), res ? res : msg);
    bbf_free(res); free(sc);
    { bbf_error ue; memset(&ue, 0, sizeof ue); bbf_host_unload(E.h, "bb.director", 5000, &ue); }
    env_close();
}
static int mode_tamper(const char *ROOT, const char *CANON, const char *OUTD) {
    char r[1300], f[1500], msg[700], cp[1300], src[1500], dst[1500], v[64]; int rc, t, k;
    tamper_render(ROOT, CANON, OUTD, "T01.texture_bit_flip_VERIFY", "one bit of installed textures/sofa_two_seat_m0_albedo.jpg", "textures/sofa_two_seat_m0_albedo.jpg", 0);
    tamper_render(ROOT, CANON, OUTD, "T02.glb_bit_flip_VERIFY", "one bit of installed models/sofa_two_seat.glb", "models/sofa_two_seat.glb", 0);
    tamper_render(ROOT, CANON, OUTD, "T03.glb_substituted_by_valid_model_VERIFY", "models/sofa_two_seat.glb replaced by the pack's own valid chair_arm_modern.glb", "models/sofa_two_seat.glb", 1);
    tamper_render(ROOT, CANON, OUTD, "T04.materials_json_bit_flip_VERIFY", "one bit of installed materials.json (interior)", "materials.json", 0);
    /* T05 engine DLL in the store */
    snprintf(r, sizeof r, "%s/T05", ROOT);
    if (env_open(r, CANON, 2, 1) == 0) {
        char dllp[1400];
        snprintf(dllp, sizeof dllp, "%s/store/bb.director/%s/payload/bb_director.dll", E.pk, DV);
        t = flip(dllp, 60);
        rc = host_load(msg, sizeof msg);
        CHECK("T05.tampered_store_dll_refused_by_host", t == 0 && rc != BBF_OK && bbf_dl_is_loaded("bb_director.dll") == 0 && !bbf_host_is_loaded(E.h, "bb.director"), "flip %d -> load %d \"%s\" mapped %d", t, rc, msg, bbf_dl_is_loaded("bb_director.dll"));
        env_close();
    } else CHECK("T05.tampered_store_dll_refused_by_host", 0, "environment");
    /* T06/T07 tampered archive / signed manifest at import */
    for (k = 0; k < 2; k++) {
        const char *files[5] = { "bb.director-0.6.0.zip", "bb.director-0.6.0.manifest.json", "bb.director-0.6.0.manifest.json.sig", "packages.json", "SHA256SUMS.txt" }; int j;
        snprintf(r, sizeof r, "%s/T0%d", ROOT, 6 + k); snprintf(cp, sizeof cp, "%s/T0%d/canon", ROOT, 6 + k); bbf_mkdirs(cp);
        for (j = 0; j < 5; j++) { snprintf(src, sizeof src, "%s/%s", CANON, files[j]); snprintf(dst, sizeof dst, "%s/%s", cp, files[j]); copy_file(src, dst); }
        snprintf(f, sizeof f, "%s/%s", cp, k == 0 ? "bb.director-0.6.0.zip" : "bb.director-0.6.0.manifest.json");
        if (k == 0) t = flip(f, 50);
        else {   /* change the manifest's declared title without re-signing (valid JSON, signature must fail) */
            char *b = NULL; size_t n = 0; char *q; t = -1;
            if (bbf_read_file(f, &b, &n) == BBF_OK && (q = strstr(b, "(CPU)")) != NULL) { q[1] = 'Q'; t = bbf_write_file_atomic(f, b, n) == BBF_OK ? 0 : -1; }
            bbf_free(b);
        }
        if (env_open(r, CANON, 1, 0) == 0) {
            rc = imp(cp, "bb.director", DV, msg, sizeof msg);
            CHECK(k == 0 ? "T06.tampered_archive_import_refused" : "T07.unsigned_manifest_edit_import_refused", t == 0 && rc != BBF_OK && bbf_pkg_active(E.pm, "bb.director", v, sizeof v, NULL, 0) != 1,
                  "tamper %d -> import %d \"%s\"", t, rc, msg);
            env_close();
        } else CHECK(k == 0 ? "T06.tampered_archive_import_refused" : "T07.unsigned_manifest_edit_import_refused", 0, "environment");
    }
    return 0;
}

/* ================================================================== mode legacy (preservation 0.5.2 -> 0.6.0) */
typedef struct { void *lib; const bbf_module_desc *d; bbf_module_inst *m; const bbf_engine_v1 *t; char mapped[1200]; } leg_t;
static int leg_open(leg_t *L, const char *lroot, const char *ver) {
    char dll[1400], pkg[1300]; bbf_error e; bbf_module_entry_fn fn; char err[300];
    memset(L, 0, sizeof *L); memset(&e, 0, sizeof e);
    snprintf(pkg, sizeof pkg, "%s/bb.director/%s", lroot, ver); snprintf(dll, sizeof dll, "%s/bb_director.dll", pkg);
    if (!(L->lib = bbf_dl_open(dll, &e))) { INFO("LEG", "dl_open %s: %s", dll, e.message); return -1; }
    bbf_dl_path(L->lib, "bbf_module_entry", L->mapped, sizeof L->mapped);
    fn = (bbf_module_entry_fn)bbf_dl_sym(L->lib, "bbf_module_entry");
    if (!fn || !(L->d = fn(BBF_MODULE_ABI))) return -1;
    if (L->d->create(NULL, pkg, &L->m, err, sizeof err) != BBF_OK) { INFO("LEG", "create: %s", err); return -1; }
    L->t = (const bbf_engine_v1 *)L->d->query(L->m, "director@1");
    return L->t ? 0 : -1;
}
static void leg_close(leg_t *L) { if (L->m) L->d->destroy(L->m); if (L->lib) bbf_dl_close(L->lib); memset(L, 0, sizeof *L); }
static int leg_run(leg_t *L, const char *req, const char *png, char **res) {
    const char *pp[1]; char err[400]; pp[0] = png; *res = NULL;
    return L->t->run(L->m, req, png ? pp : NULL, png ? 1 : 0, NULL, res, err, sizeof err);
}
static int mode_legacy(const char *LROOT, const char *OUTD) {
    leg_t L; const char *vers[2] = { "0.5.2", "0.6.0" }; char *sc[2]; char hx[2][4][65]; char *js[2][2]; int st[2][6]; int k, i; char p[1400], h[65];
    struct { const char *shot; int w, hgt; int scene; const char *name; } R[4] = { { "wide", 640, 360, 0, "wide" }, { "close", 1080, 1920, 0, "vertical" }, { "wide", 640, 360, 1, "unpinned" }, { "close", 640, 360, 0, "close" } };
    sc[0] = pinned(); sc[1] = unpinned_extra();
    memset(hx, 0, sizeof hx); memset(js, 0, sizeof js); memset(st, 0, sizeof st);
    for (k = 0; k < 2; k++) {
        char dllp[1400];
        snprintf(dllp, sizeof dllp, "%s/bb.director/%s/bb_director.dll", LROOT, vers[k]); sha_of(dllp, h);
        CHECK(k == 0 ? "L01.accepted_0.5.2_dll_identity" : "L02.candidate_0.6.0_dll_identity", !strcmp(h, k == 0 ? DLL052 : DLL060), "%s", h);
        if (leg_open(&L, LROOT, vers[k])) { CHECK(k == 0 ? "L03.load_0.5.2" : "L04.load_0.6.0", 0, "legacy load failed"); continue; }
        CHECK(k == 0 ? "L03.load_0.5.2" : "L04.load_0.6.0", !strcmp(L.d->version, vers[k]), "desc version %s mapped %s", L.d->version, L.mapped);
        if (k == 1) CHECK("L05.binary_query_director_view@1_NULL", L.d->query(L.m, "director_view@1") == NULL, "query(director_view@1) on the canonical 0.6.0 DLL");
        for (i = 0; i < 4; i++) {
            char *req = request("render_preview", sc[R[i].scene], R[i].shot, R[i].w, R[i].hgt, NULL), *res = NULL;
            snprintf(p, sizeof p, "%s/legacy_%s_%s.png", OUTD, vers[k], R[i].name);
            st[k][i] = leg_run(&L, req, p, &res); sha_of(p, hx[k][i]);
            L.t->free_mem(res); free(req);
        }
        {   char *req = request("validate_scene", sc[0], NULL, 0, 0, NULL), *res = NULL;
            st[k][4] = leg_run(&L, req, NULL, &res); js[k][0] = dupstr(res); L.t->free_mem(res); free(req);
            req = request("export_shot_list", sc[0], NULL, 0, 0, NULL); res = NULL;
            st[k][5] = leg_run(&L, req, NULL, &res); js[k][1] = dupstr(res); L.t->free_mem(res); free(req); }
        leg_close(&L);
    }
    g_rid = 0;   /* (request ids differ per call; results are compared without the request_id member below) */
    for (i = 0; i < 4; i++) {
        char id[80]; snprintf(id, sizeof id, "L1%d.render_%s_0.5.2_eq_0.6.0", i, R[i].name);
        CHECK(id, st[0][i] == BBF_OK && st[1][i] == BBF_OK && hx[0][i][0] && !strcmp(hx[0][i], hx[1][i]), "rc %d/%d 0.5.2 %s 0.6.0 %s", st[0][i], st[1][i], hx[0][i], hx[1][i]);
    }
    CHECK("L20.legacy_0.6.0_wide_equals_accepted_golden", !strcmp(hx[1][0], GOLD_WIDE), "%s vs %s", hx[1][0], GOLD_WIDE);
    for (i = 0; i < 2; i++) {
        char id[80]; const char *a = js[0][i], *b = js[1][i]; int eq = 0;
        if (a && b) { const char *pa = strstr(a, "\"capability\""), *pb = strstr(b, "\"capability\""); eq = pa && pb && !strcmp(pa, pb); }
        snprintf(id, sizeof id, i == 0 ? "L21.validate_result_0.5.2_eq_0.6.0" : "L22.shot_list_result_0.5.2_eq_0.6.0");
        CHECK(id, st[0][4 + i] == BBF_OK && st[1][4 + i] == BBF_OK && eq, "rc %d/%d; results (after request_id) %s", st[0][4 + i], st[1][4 + i], eq ? "identical" : "DIFFER");
        if (!eq) { INFO(id, "0.5.2: %.700s", a ? a : "(null)"); INFO(id, "0.6.0: %.700s", b ? b : "(null)"); }
        free(js[0][i]); free(js[1][i]);
    }
    free(sc[0]); free(sc[1]);
    return 0;
}

int main(int argc, char **argv) {
    bbf_error e; char p[1400]; const char *mode, *outd;
#if defined(_WIN32)
    {   int n = 0, i; LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n); char **a = (char **)calloc((size_t)n + 1, sizeof *a);
        for (i = 0; i < n; i++) { int L = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL); a[i] = (char *)malloc((size_t)L); WideCharToMultiByte(CP_UTF8, 0, w[i], -1, a[i], L, NULL, NULL); }
        LocalFree(w); argc = n; argv = a; }
#endif
    if (argc < 2) { fprintf(stderr, "usage: qa03_probe main|tamper|legacy ...\n"); return 2; }
    memset(&e, 0, sizeof e); bbf_platform_init(&e);
    mode = argv[1];
    if (!strcmp(mode, "main") && argc == 6) outd = argv[5];
    else if (!strcmp(mode, "tamper") && argc == 5) outd = argv[4];
    else if (!strcmp(mode, "legacy") && argc == 4) outd = argv[3];
    else { fprintf(stderr, "bad arguments for %s\n", mode); return 2; }
    bbf_mkdirs(outd);
    snprintf(p, sizeof p, "%s/qa03_%s.log", outd, mode);
#if defined(_WIN32)
    {   wchar_t w[1400]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1400); g_log = _wfopen(w, L"w"); }
#else
    g_log = fopen(p, "w");
#endif
    printf("INFO qa03 mode=%s platform=%s contract=%s\n", mode, bbf_platform_tag(), BBF_CONTRACT_VERSION);
    if (!strcmp(mode, "main")) mode_main(argv[2], argv[3], argv[4], argv[5]);
    else if (!strcmp(mode, "tamper")) mode_tamper(argv[2], argv[3], argv[4]);
    else mode_legacy(argv[2], argv[3]);
    out("SUMMARY", "qa03", "%s pass=%d fail=%d", mode, n_pass, n_fail);
    if (g_log) fclose(g_log);
    return n_fail ? 1 : 0;
}
