/* PH05-DS-I01 — Director Studio lifecycle suite through the REAL native host (DS-01 candidate, DS-03, DS-04 frame
 * ownership, DS-05). Author tests of the Director Studio task, NOT independent acceptance.
 *
 * The REAL package manager (src/packages, test-trust build; with -DBB_ENG_DIRECTOR_STUDIO=ON it carries the
 * director_view@1 candidate row), the REAL trust gate (src/app/bbf_pkg_gate.c) and the REAL native host load the
 * CANONICAL packaged bb.director (0.7.x, DIR_ADVERTISE_VIEW) from the package store. The Studio table is the one
 * bbf_host_require("director_view@1") returns from the loaded DLL; every session call runs inside a host job of the
 * module (bbf_host_submit). No adapter (AD_SVC) and no static engine instance is used for any session: the engine's
 * static library is linked ONLY for its PNG encoder (dir_png_encode) so a Studio frame can be compared byte-for-byte
 * with the host's director@1 render (X002).
 *
 * usage: ds_lifecycle MODE ROOT CANON OUTDIR DIR_VERSION PACK_VERSION [REFUSED_VERSION]
 *   MODE  "engineering": full suite (director_view@1 admitted by the native 1.6.0 APPROVED row, A1)
 *         "baseline":    shared-baseline build (Studio option OFF): the SAME APPROVED row admits the A1-conformant package
 *                        (PH05-DS-INT01; before it this mode expected a refusal of the engineering-only candidate)
 *   REFUSED_VERSION      optional: an earlier bb.director identity that A1 must refuse (0.8.1: 72-byte table signed as
 *                        table_min_size 64 without feature frame_info, DV-05): imported into a separate root and refused
 *                        when the host resolves director_view@1
 * Output: "CASE id PASS|FAIL details" lines and "SUMMARY ds_lifecycle pass=N fail=M". */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_module.h"
#include "dir_render.h"
#include "dir_testlib.h"
#include "../../src/core/bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#endif

#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"
#ifdef _WIN32
#define DLL_NAME "bb_director.dll"
#else
#define DLL_NAME "bb_director.so"
#endif

static const char *ROOT, *CANON, *OUTDIR, *DV, *PV;
static bbf_pkgmgr *g_pm;
static bbf_host *g_h;
static bbf_jobs *g_js;
static char g_mat[65], g_ast[65];
static const bbf_director_view_v1 *V;
static bbf_module_inst *g_inst;

static long proc_handles(void) {
#ifdef _WIN32
    DWORD n = 0; return GetProcessHandleCount(GetCurrentProcess(), &n) ? (long)n : -1;
#else
    long n = 0; DIR *d = opendir("/proc/self/fd"); struct dirent *e;
    if (!d) return -1;
    while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') n++;
    closedir(d); return n;
#endif
}

/* ------------------------------------------------------------------ scenes / requests (as dir_host) */
static char *scene_json(const char *mat_ver, const char *mat, const char *ast_ver, const char *ast) {
    char *s = (char *)malloc(8192);
    snprintf(s, 8192, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\","
        "\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"host\",\"fa\":\"\\u0635\\u062d\\u0646\\u0647\"},\"units\":\"m\",\"up_axis\":\"z\","
        "\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},{\"id\":\"chair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.6,0.8,0],\"rot\":[0,0,-30],\"scale\":[1,1,1]}],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}},{\"id\":\"close\",\"order\":1,\"camera\":{\"pos\":[0.8,-0.6,1.2],\"target\":[0,1,0.5],\"fov_deg\":40}}],"
        "\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        ast_ver, ast, mat_ver, mat);
    return s;
}
static char *pinned(void) { return scene_json(PV, g_mat, PV, g_ast); }
static const char *ZERO = "0000000000000000000000000000000000000000000000000000000000000000";

/* ------------------------------------------------------------------ host job running a Studio step */
typedef void (*step_fn)(void *arg);
typedef struct { step_fn fn; void *arg; } job_t;
static int job_fn(bbf_job *j, void *a) { job_t *t = (job_t *)a; (void)j; t->fn(t->arg); return BBF_OK; }
static int on_host_job(step_fn fn, void *arg) {
    job_t t; bbf_error e; bbf_job *j; memset(&e, 0, sizeof e);
    t.fn = fn; t.arg = arg;
    if (!(j = bbf_host_submit(g_h, "bb.director", "ds_lifecycle step", job_fn, &t, &e))) { printf("INFO submit refused: %s\n", e.message); return e.code ? e.code : BBF_E_STATE; }
    bbf_job_wait(j, 300000); bbf_job_release(j);
    return BBF_OK;
}

/* host director@1 render_preview of the pinned scene (X002 reference) */
typedef struct { const char *req, *path; int st; char *res; char msg[400]; volatile int cancel; } call_t;
static int call_job(bbf_job *j, void *arg) {
    call_t *c = (call_t *)arg; bbf_engine_call ec; bbf_progress pg; bbf_error e; const char *paths[1];
    (void)j; memset(&ec, 0, sizeof ec); memset(&e, 0, sizeof e);
    pg.user = c; pg.report = NULL; pg.cancel = &c->cancel;
    ec.abi = 1; ec.size = (uint32_t)sizeof ec; ec.cap_id = "director@1"; ec.request_json = c->req; ec.progress = &pg;
    paths[0] = c->path; ec.local_paths = paths; ec.local_path_count = 1;
    c->st = bbf_host_engine_call(g_h, &ec, &c->res, &e);
    snprintf(c->msg, sizeof c->msg, "%s", e.message);
    return BBF_OK;
}
static int host_render(const char *scene, const char *shot, int w, int h, const char *png) {
    call_t c; bbf_error e; bbf_job *j; size_t cap = strlen(scene) + 1024; char *r = (char *)malloc(cap);
    snprintf(r, cap, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"a1b2c3d4-0000-4000-8000-000000000077\",\"capability\":\"director@1\",\"operation\":\"render_preview\","
             "\"input\":{\"schema\":\"blueberry.director_preview_request.v1\",\"scene\":%s,\"shot_id\":\"%s\",\"width\":%d,\"height\":%d,"
             "\"output\":{\"kind\":\"local_file\",\"display_name\":\"preview.png\",\"handle\":\"0e1f2a3b-4c5d-4e6f-8a7b-8c9d0e1f2a3b\"}},\"deadline_ms\":60000}", scene, shot, w, h);
    memset(&c, 0, sizeof c); memset(&e, 0, sizeof e); c.req = r; c.path = png; c.st = -999;
    if ((j = bbf_host_submit(g_h, "bb.director", "director call", call_job, &c, &e)) != NULL) { bbf_job_wait(j, 300000); bbf_job_release(j); }
    bbf_free(c.res); free(r);
    return c.st;
}

/* BGRA premultiplied frame -> PNG through the engine's encoder (comparison tool only) */
static int frame_png(const bbf_video_frame *f, const char *path, char hex[65]) {
    bb3d_frame fr; int i; unsigned char *png = NULL; size_t n = 0; int rc;
    memset(&fr, 0, sizeof fr); hex[0] = 0;
    if (bb3d_frame_alloc(&fr, f->width, f->height)) return -1;
    for (i = 0; i < f->width * f->height; i++) {
        const uint8_t *p = f->planes[0] + (size_t)(i / f->width) * (size_t)f->strides[0] + (size_t)(i % f->width) * 4; uint8_t *q = (uint8_t *)fr.rgba + (size_t)i * 4;
        q[0] = p[2]; q[1] = p[1]; q[2] = p[0]; q[3] = p[3];
    }
    rc = dir_png_encode(&fr, &png, &n);
    bb3d_frame_free(&fr);
    if (rc || bb3d_write_file(path, png, n)) { free(png); return -1; }
    bb3d_sha256(png, n, hex); free(png);
    return 0;
}
/* premultiplication check: every pixel's colour channels <= alpha (BGRA8 premultiplied invariant) */
static int premul_ok(const bbf_video_frame *f) {
    int x, y;
    for (y = 0; y < f->height; y++) for (x = 0; x < f->width; x++) {
        const uint8_t *p = f->planes[0] + (size_t)y * (size_t)f->strides[0] + (size_t)x * 4;
        if (p[0] > p[3] || p[1] > p[3] || p[2] > p[3]) return 0;
    }
    return 1;
}
/* the module's own accounting as the host reports it (bbf_mod_info.res.open_handles = running calls + result buffers +
 * open Studio sessions + undelivered frames); read while the UI/main thread waits on the job */
static int active_work(void) {
    bbf_mod_info mi; memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi;
    return bbf_host_info_by_id(g_h, "bb.director", &mi) == BBF_OK ? mi.res.open_handles : -1;
}
static void fresh(bbf_video_frame *f) { memset(f, 0, sizeof *f); f->abi = 1; f->size = (uint32_t)sizeof *f; }


/* ------------------------------------------------------------------ S022 (original DS-05 requirement): ENGINE destroy() with an open session
 * DS-05's original exit criterion ("destroy() closes any open session and releases every lease") is an ENGINE contract
 * requirement. The real host never reaches it (S022H: unload refuses while a session is open), so it is verified
 * separately here, on the CANONICAL installed DLL (not dir_host_engine): the test loads that exact file, creates an
 * instance whose host services are a thin adapter over the REAL package manager's leases (as the accepted dir_host
 * Studio adapter does), opens a session on a worker thread, calls destroy() with the session still open, and checks
 * that every lease is released and the DLL can be unmapped. This is NOT the host path and is labelled so. */
typedef struct { bbf_pkg_lease *l; char id[129], ver[65], msha[65], kind[48]; } ad_lease;
typedef struct { uint8_t *data; uint64_t n; } ad_file;
static void ad_free(void *ctx, void *p) { (void)ctx; bbf_free(p); }
static const char *jfield(const char *j, const char *k, char *out, size_t cap) {
    char pat[80]; const char *p, *q; snprintf(pat, sizeof pat, "\"%s\":\"", k); out[0] = 0;
    if (!j || !(p = strstr(j, pat))) return out;
    p += strlen(pat); q = strchr(p, '"'); if (!q) return out;
    snprintf(out, cap, "%.*s", (int)(q - p), p); return out;
}
static int ad_acquire(void *ctx, const bbf_asset_ref *ref, bbf_asset_lease **out, bbf_asset_info *info, bbf_error *err) {
    ad_lease *a; char *ij = NULL; int st;
    (void)ctx;
    if (!ref || !out || ref->abi != 1 || !ref->package_id || (ref->flags == BBF_ASSET_PIN_EXACT) != (ref->version != NULL)) return BBF_E_ARG;
    if (!(a = (ad_lease *)calloc(1, sizeof *a))) return BBF_E_INTERNAL;
    st = bbf_pkg_lease_asset(g_pm, "bb.director", ref->package_id, ref->version, ref->manifest_sha256, &a->l, &ij, err);
    if (st != BBF_OK) { free(a); return st; }
    jfield(ij, "package_id", a->id, sizeof a->id); jfield(ij, "version", a->ver, sizeof a->ver);
    jfield(ij, "manifest_sha256", a->msha, sizeof a->msha); jfield(ij, "kind", a->kind, sizeof a->kind); bbf_free(ij);
    if (ref->content_path) {
        char *inv = bbf_pkg_lease_inventory_json(g_pm, a->l, err), pat[300]; const char *p;
        snprintf(pat, sizeof pat, "\"path\":\"%s\"", ref->content_path);
        st = BBF_E_NOT_FOUND;
        if (inv && (p = strstr(inv, pat)) != NULL) { const char *q = strstr(p, "\"sha256\":\""); st = q && ref->content_sha256 && strlen(ref->content_sha256) == 64 && !strncmp(q + 10, ref->content_sha256, 64) ? BBF_OK : BBF_E_VERIFY; }
        bbf_free(inv);
        if (st != BBF_OK) { bbf_pkg_lease_release(g_pm, a->l); free(a); return st; }
    }
    if (info && info->size >= (uint32_t)sizeof *info) { info->package_id = a->id; info->version = a->ver; info->manifest_sha256 = a->msha; info->kind = a->kind; info->pkg_class = 0; info->file_count = 0; }
    *out = (bbf_asset_lease *)a;
    return BBF_OK;
}
static int ad_open(bbf_asset_lease *lh, const char *rel, bbf_asset_file **out, bbf_asset_view *view, bbf_error *err) {
    ad_lease *a = (ad_lease *)lh; bbf_file *held = NULL; char sha[65], h2[65]; uint64_t bytes = 0; size_t got = 0, tot = 0; ad_file *f; int st;
    if ((st = bbf_pkg_lease_file(g_pm, a->l, rel, &held, sha, &bytes, err)) != BBF_OK) return st;
    if (!(f = (ad_file *)calloc(1, sizeof *f)) || !(f->data = (uint8_t *)malloc(bytes ? (size_t)bytes : 1))) { free(f); bbf_file_close(held); return BBF_E_INTERNAL; }
    bbf_file_rewind(held);
    while (tot < (size_t)bytes && bbf_file_read(held, f->data + tot, (size_t)bytes - tot, &got, err) == BBF_OK && got) tot += got;
    bbf_file_close(held);
    if (tot != (size_t)bytes || bbf_sha256_hex(f->data, tot, h2) != BBF_OK || strcmp(h2, sha)) { free(f->data); free(f); return BBF_E_VERIFY; }
    f->n = bytes;
    if (view) { view->data = f->data; view->bytes = bytes; snprintf(view->sha256, sizeof view->sha256, "%s", sha); }
    *out = (bbf_asset_file *)f;
    return BBF_OK;
}
static int ad_read(bbf_asset_file *fh, uint64_t off, void *dst, size_t cap, size_t *got, bbf_error *err) {
    ad_file *f = (ad_file *)fh; (void)err;
    if (off > f->n) return BBF_E_ARG;
    *got = (size_t)(f->n - off) < cap ? (size_t)(f->n - off) : cap; memcpy(dst, f->data + off, *got); return BBF_OK;
}
static void ad_close(bbf_asset_file *fh) { ad_file *f = (ad_file *)fh; if (f) { free(f->data); free(f); } }
static int ad_inv(bbf_asset_lease *lh, char **j, bbf_error *err) { *j = bbf_pkg_lease_inventory_json(g_pm, ((ad_lease *)lh)->l, err); return *j ? BBF_OK : BBF_E_INTERNAL; }
static int ad_list(void *ctx, const char *kind, char **j, bbf_error *err) { (void)ctx; *j = bbf_pkg_lease_list_json(g_pm, "bb.director", kind, err); return *j ? BBF_OK : BBF_E_INTERNAL; }
static int ad_rt(void *ctx, const char *id, bbf_runtime_lease **out, bbf_runtime_info *info, bbf_error *err) { (void)ctx; (void)id; (void)out; (void)info; (void)err; return BBF_E_UNAVAILABLE; }
static void *ad_sym(bbf_runtime_lease *l, const char *b, const char *s) { (void)l; (void)b; (void)s; return NULL; }
static void ad_release(bbf_asset_lease *lh) { ad_lease *a = (ad_lease *)lh; if (a) { bbf_pkg_lease_release(g_pm, a->l); free(a); } }
static void ad_rt_release(bbf_runtime_lease *l) { (void)l; }
static const bbf_host_services_v1 AD_SVC = { 1, (uint32_t)BBF_HOST_SERVICES_V1_SIZE, ad_free, ad_acquire, ad_open, ad_read, ad_close, ad_inv, ad_list, ad_rt, ad_sym, ad_release, ad_rt_release };
static void ad_log(int l, const char *m, const char *s) { (void)l; (void)m; (void)s; }
static const char *ad_path(int k) { (void)k; return NULL; }
typedef struct { const bbf_director_view_v1 *v; bbf_module_inst *m; bbf_director_session *s; int st; int leases_open; } e022_t;
static void e022_open(void *arg) {
    e022_t *t = (e022_t *)arg; char err[400], *sc = pinned();
    t->st = t->v->open(t->m, sc, &t->s, err, sizeof err);
    t->leases_open = bbf_pkg_lease_count(g_pm, NULL);
    free(sc);
}
static void engine_destroy_with_open_session(void) {
    char ver[64] = "", dir[1024] = "", dll[1200], err[300]; void *lib; bbf_error e; bbf_module_entry_fn entry; const bbf_module_desc *D = NULL;
    static bbf_host_api ha; e022_t t; bbf_thread *th; int st, mapped_before, leases_after, unmapped;
    memset(&e, 0, sizeof e); memset(&t, 0, sizeof t);
    if (bbf_pkg_active(g_pm, "bb.director", ver, sizeof ver, dir, sizeof dir) != 1) { t_case("S022.engine_destroy_closes_open_session_and_releases_every_lease", 0, "bb.director not installed"); return; }
    snprintf(dll, sizeof dll, "%s/%s", dir, DLL_NAME);
    lib = bbf_dl_open(dll, &e);
    entry = lib ? (bbf_module_entry_fn)bbf_dl_sym(lib, BBF_MODULE_ENTRY_SYMBOL) : NULL;
    D = entry ? entry(BBF_MODULE_ABI) : NULL;
    memset(&ha, 0, sizeof ha);
    ha.abi = BBF_MODULE_ABI; ha.size = (uint32_t)sizeof ha; ha.core_api = BBF_CORE_API_VERSION;
    ha.log = ad_log; ha.path = ad_path; ha.module_ctx = (void *)&ha; ha.services = &AD_SVC;
    st = D ? D->create(&ha, dir, &t.m, err, sizeof err) : BBF_E_UNAVAILABLE;
    t.v = st == BBF_OK ? (const bbf_director_view_v1 *)D->query(t.m, BBF_CAP_DIRECTOR_VIEW_V1) : NULL;
    if (t.v) { th = bbf_thread_start(e022_open, &t); bbf_thread_join(th); }
    mapped_before = bbf_dl_is_loaded(DLL_NAME);
    t_case("S022.pre.canonical_dll_session_open_with_leases", t.v && t.st == BBF_OK && t.s && t.leases_open > 0 && D->active_work(t.m) >= 1 && mapped_before,
           "dll %s version %s create %d open %d leases %d active_work %d", DLL_NAME, ver, st, t.st, t.leases_open, t.m ? D->active_work(t.m) : -1);
    if (D && t.m) D->destroy(t.m);          /* destroy() with the session still open: the engine must close it */
    leases_after = bbf_pkg_lease_count(g_pm, NULL);
    if (lib) bbf_dl_close(lib);
    unmapped = !bbf_dl_is_loaded(DLL_NAME);
    t_case("S022.engine_destroy_closes_open_session_and_releases_every_lease", t.st == BBF_OK && leases_after == 0 && unmapped,
           "engine-contract probe (NOT the host path): leases after destroy %d, dll unmapped %d", leases_after, unmapped);
}

/* ------------------------------------------------------------------ S: Studio path through the real host */
typedef struct { bbf_director_session *s; int ok; char shot_sha[65]; int release_calls; } studio_t;
static void studio_main(void *arg) {
    studio_t *t = (studio_t *)arg; bbf_director_session *s = NULL; char err[400], *j = NULL, p[1300], h1[65], h2[65], h3[65];
    char *scene = pinned(); bbf_video_frame f; int st, x, y, found = -1, during, busy; bbf_error e;
    fresh(&f);
    st = V->open(g_inst, scene, &s, err, sizeof err);
    t_case("S002.open_session_verified_host_leases", st == BBF_OK && s && bbf_pkg_lease_count(g_pm, "bb.assets.interior") > 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") > 0,
           "st %d leases interior %d materials %d %s", st, bbf_pkg_lease_count(g_pm, "bb.assets.interior"), bbf_pkg_lease_count(g_pm, "bb.materials.core"), st ? err : "");
    if (!s) { free(scene); return; }
    {   /* A1 / QA02-F2 (0.8.2): frame_info answers BBF_E_STATE with *out_json NULL before the first successful render */
        char *fi = (char *)&st; int fs = V->size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE && V->frame_info ? V->frame_info(s, &fi) : -999;
        t_case("S002b.frame_info_before_first_render_is_state", fs == BBF_E_STATE && fi == NULL, "table %u B frame_info -> %d out %s", (unsigned)V->size, fs, fi ? "set" : "NULL");
        if (fs == BBF_OK && fi && fi != (char *)&st) V->free_mem(fi); }
    st = V->render(s, "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0}", 960, 540, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_orbit.png", OUTDIR);
    t_case("S003.render_orbit_bgra8_premultiplied", st == BBF_OK && f.width == 960 && f.height == 540 && f.pixel_format == BBF_PIX_BGRA8_PREMUL && f.strides[0] >= 960 * 4 && f.release && premul_ok(&f) && frame_png(&f, p, h1) == 0,
           "st %d %dx%d stride %d premul %d", st, f.width, f.height, f.strides[0], st == BBF_OK ? premul_ok(&f) : -1);
    for (y = 40; y < 520 && found < 0; y += 12) for (x = 40; x < 920 && found < 0; x += 12) {
        if (V->pick(s, "{}", x, y, &j) == BBF_OK && j) { if (strstr(j, "\"object_id\":\"sofa\"")) found = x * 10000 + y; V->free_mem(j); j = NULL; }
    }
    {   char *fi = NULL; int fs = V->size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE && V->frame_info ? V->frame_info(s, &fi) : -999;
        t_case("S003b.frame_info_after_render", fs == BBF_OK && fi && strstr(fi, "\"backend\""), "frame_info -> %d %.80s", fs, fi ? fi : "");
        if (fi) V->free_mem(fi); }
    t_case("S004.pick_on_last_orbit_frame", found >= 0, "sofa picked at %d,%d of the 960x540 orbit frame", found / 10000, found % 10000);
    if (f.release) { f.release(&f); t->release_calls++; }
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[-1.2,1.4,0],\"rot\":[0,0,25]}", &j);
    t_case("S005.edit_move_object", st == BBF_OK && j && strstr(j, "\"applied\":true"), "st %d %s", st, j ? j : ""); V->free_mem(j); j = NULL;
    fresh(&f);
    st = V->render(s, "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0}", 960, 540, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_orbit_after_edit.png", OUTDIR);
    t_case("S006.redraw_after_edit_differs", st == BBF_OK && frame_png(&f, p, h2) == 0 && strcmp(h1, h2), "before %.12s after %.12s", h1, h2);
    {   /* picking refers to the frame just rendered: the sofa's first hit on the same scan grid moved with it */
        int after = -1;
        for (y = 40; y < 520 && after < 0; y += 12) for (x = 40; x < 920 && after < 0; x += 12) {
            if (V->pick(s, "{}", x, y, &j) == BBF_OK && j) { if (strstr(j, "\"object_id\":\"sofa\"")) after = x * 10000 + y; V->free_mem(j); j = NULL; }
        }
        t_case("S006b.pick_uses_the_current_frame_not_a_stale_one", found >= 0 && after >= 0 && after != found, "sofa first hit %d,%d before the move, %d,%d after",
               found / 10000, found % 10000, after / 10000, after % 10000); }
    if (f.release) { f.release(&f); t->release_calls++; }
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[1e9,0,0],\"rot\":[0,0,0]}", &j);
    t_case("S007.edit_out_of_range_refused", st == BBF_E_ARG && !j, "st %d", st);
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[0,1,0],\"rot\":[0,0,0]}", &j); V->free_mem(j); j = NULL;
    fresh(&f);
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"wide\",\"quality\":1}", 640, 360, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_shot_wide.png", OUTDIR);
    t_case("S008.render_shot_quality", st == BBF_OK && frame_png(&f, p, h3) == 0, "st %d", st);
    snprintf(t->shot_sha, sizeof t->shot_sha, "%s", h3);
    if (f.release) { f.release(&f); t->release_calls++; }
    fresh(&f);
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"wide\",\"quality\":0}", 1080, 1920, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_vertical_9x16.png", OUTDIR);
    t_case("S009.vertical_preview_1080x1920", st == BBF_OK && f.width == 1080 && f.height == 1920 && frame_png(&f, p, h3) == 0, "st %d", st);
    t_case("S010.undelivered_frame_is_module_work", st == BBF_OK && active_work() >= 2, "module_work %d (session + frame)", active_work());
    if (f.release) { f.release(&f); t->release_calls++; }
    t_case("S011.frame_released_exactly_once", active_work() == 1, "module_work %d after release (session only)", active_work());
    fresh(&f);
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"nope\"}", 64, 64, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    t_case("S012.unknown_shot_not_found", st == BBF_E_NOT_FOUND && !f.release, "st %d", st);
    fresh(&f);
    st = V->render(s, "{\"view\":\"orbit\"}", 64, 64, BBF_PIX_RGBA8, NULL, &f);
    t_case("S013.other_pixel_format_unsupported", st == BBF_E_UNSUPPORTED && !f.release, "st %d", st);
    st = V->commit(s, "{\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"revision\":1}", &j);
    t_case("S014.commit_new_revision", st == BBF_OK && j && strstr(j, "\"revision\":2") && strstr(j, "\"parent_revision\":1"), "st %d", st);
    V->free_mem(j); j = NULL;
    st = V->commit(s, "{\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"revision\":1}", &j);
    t_case("S015.stale_base_revision_conflict", st == BBF_E_CONFLICT && !j, "st %d", st);
    {   char impact[256]; memset(&e, 0, sizeof e);
        during = bbf_pkg_lease_count(g_pm, "bb.assets.interior");
        busy = bbf_pkg_remove(g_pm, "bb.assets.interior", PV, 0, impact, sizeof impact, &e);
        t_case("S016.leased_pack_remove_busy_while_session_open", during > 0 && busy == BBF_E_BUSY, "leases %d remove -> %d (%s)", during, busy, e.message); }
    t_case("S017.open_session_counts_as_active_work", active_work() >= 1, "module_work %d", active_work());
    V->close(s);
    t_case("S018.close_releases_every_lease", bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") == 0 && active_work() == 0,
           "leases %d/%d module_work %d", bbf_pkg_lease_count(g_pm, "bb.assets.interior"), bbf_pkg_lease_count(g_pm, "bb.materials.core"), active_work());
    free(scene);
    {   char *bad = scene_json(PV, g_mat, PV, ZERO), *miss = scene_json(PV, g_mat, "9.9.9", g_ast);
        s = NULL; st = V->open(g_inst, bad, &s, err, sizeof err);
        t_case("S019.mismatched_pin_open_verify", st == BBF_E_VERIFY && !s, "st %d %s", st, err);
        s = NULL; st = V->open(g_inst, miss, &s, err, sizeof err);
        t_case("S020.missing_pinned_version_open_not_found", st == BBF_E_NOT_FOUND && !s, "st %d %s", st, err);
        t_case("S021.refusals_hold_nothing", bbf_pkg_lease_count(g_pm, NULL) == 0 && active_work() == 0, "leases %d module_work %d", bbf_pkg_lease_count(g_pm, NULL), active_work());
        free(bad); free(miss); }
}

typedef struct { bbf_director_session *s; bbf_video_frame f; int st; char err[300]; } keep_t;
static void open_keep(void *arg) { keep_t *k = (keep_t *)arg; char *sc = pinned(); k->s = NULL; k->st = V->open(g_inst, sc, &k->s, k->err, sizeof k->err); free(sc); }
static void render_keep(void *arg) { keep_t *k = (keep_t *)arg; fresh(&k->f); k->st = V->render(k->s, "{\"view\":\"orbit\",\"yaw_deg\":20,\"pitch_deg\":25,\"dist_m\":0}", 320, 180, BBF_PIX_BGRA8_PREMUL, NULL, &k->f); }
static void close_keep(void *arg) { keep_t *k = (keep_t *)arg; V->close(k->s); k->s = NULL; }
typedef struct { int st; } cyc_t;
static void cycle_step(void *arg) {
    cyc_t *c = (cyc_t *)arg; bbf_director_session *s = NULL; char err[300], *sc = pinned(), *j = NULL; bbf_video_frame f;
    c->st = V->open(g_inst, sc, &s, err, sizeof err); free(sc);
    if (c->st != BBF_OK) return;
    fresh(&f);
    c->st = V->render(s, "{\"view\":\"orbit\",\"yaw_deg\":10,\"pitch_deg\":30,\"dist_m\":0}", 240, 135, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    if (c->st == BBF_OK) { if (f.release) f.release(&f); if (V->pick(s, "{}", 120, 70, &j) == BBF_OK) V->free_mem(j); }
    V->close(s);
}

/* ------------------------------------------------------------------ package manager + host */
static bbf_pkgmgr *open_pm(const char *root, bbf_error *e, char *pkroot, size_t cap) {
    char pk[1200], tmp[1200], u[1200], b[1200]; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm;
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root); snprintf(u, sizeof u, "%s/user", root); snprintf(b, sizeof b, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(b);
    snprintf(pkroot, cap, "%s", pk);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, e))) return NULL;
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = b; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int imp(const char *id, const char *ver, char *msg, size_t mc) {
    bbf_error e; int r; memset(&e, 0, sizeof e);
    r = bbf_pkg_import(g_pm, CANON, id, ver, NULL, &e);
    snprintf(msg, mc, "%s", e.message);
    return r;
}
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static bbf_host *mk_host(const bbf_trust_gate *g) {
    bbf_host_config hc; bbf_error e; memset(&hc, 0, sizeof hc); memset(&e, 0, sizeof e);
    hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = g_js; hc.trust = g; hc.locale = "fa";
    return bbf_host_new(&hc, &e);
}
static void sha_of(const char *p, char out[65]) { uint64_t b; out[0] = 0; if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0; }
static int require_view(bbf_error *e) {
    memset(e, 0, sizeof *e);
    V = (const bbf_director_view_v1 *)bbf_host_require(g_h, BBF_CAP_DIRECTOR_VIEW_V1, &g_inst, e);
    return V != NULL;
}

/* PH05-DS-INT01 (DV-05 through the real product path): an earlier identity whose signed manifest declares the base size
 * (0.8.1: table_min_size 64, no frame_info) but whose binary returns the 72-byte A1 table is a VALID manifest (DV-01, the
 * import succeeds) and is refused when the host resolves director_view@1 (table check, ABI-06b). Separate package root,
 * jobs and host, all freed before the main suite: the earlier identity is never the active package of the suite's root. */
static void a1_refusal(const char *ver) {
    bbf_error e; bbf_trust_gate g; bbf_jobs_config jc; bbf_host_config hc; bbf_pkgmgr *pm; bbf_jobs *js = NULL; bbf_host *h = NULL;
    char r2[1200], pk[1200], v[64]; int imp_rc = -1, act = 0; const void *t = NULL; bbf_module_inst *mi = NULL;
    memset(&e, 0, sizeof e); v[0] = 0;
    snprintf(r2, sizeof r2, "%s/a1_refusal", ROOT);
    pm = open_pm(r2, &e, pk, sizeof pk);
    if (pm && bbf_pkg_trust_add(pm, TEST_KEY_ID, TEST_PUB, "native,asset", &e) == BBF_OK) {
        imp_rc = bbf_pkg_import(pm, CANON, "bb.director", ver, NULL, &e);
        act = bbf_pkg_active(pm, "bb.director", v, sizeof v, NULL, 0) == 1 && !strcmp(v, ver);
        memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 1;
        js = bbf_jobs_new(&jc, &e);
        if (js && imp_rc == BBF_OK && bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK) {
            memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = &g; hc.locale = "en";
            h = bbf_host_new(&hc, &e);
            if (h) { bbf_pkg_set_loaded_query(pm, is_loaded_cb, h); bbf_host_declare(h, "bb.director", "bb.director", NULL);
                     memset(&e, 0, sizeof e); t = bbf_host_require(h, BBF_CAP_DIRECTOR_VIEW_V1, &mi, &e); }
        }
    }
    t_case("A00R.a1_refuses_earlier_director_identity_at_table_check", pm && imp_rc == BBF_OK && act && h && t == NULL,
           "import %s -> %d (manifest valid, DV-01) active %d; require director_view@1 -> %s (%s)", ver, imp_rc, act, t ? "TABLE RETURNED" : "refused", e.message);
    if (h) { bbf_pkg_set_loaded_query(pm, NULL, NULL); bbf_host_free(h); }
    if (pm) bbf_pkg_close(pm);
    if (js) bbf_jobs_free(js);
}

int main(int argc, char **argv) {
    bbf_error e; bbf_jobs_config jc; bbf_trust_gate g; char msg[700], pkroot[1200], v[64], p[1400], hhost[65];
    int rc, i, baseline;
    t_utf8_args(&argc, &argv);
    if (argc != 7 && argc != 8) { fprintf(stderr, "usage: ds_lifecycle engineering|baseline ROOT CANON OUTDIR DIR_VERSION PACK_VERSION [REFUSED_VERSION]\n"); return 2; }
    baseline = !strcmp(argv[1], "baseline");
    ROOT = argv[2]; CANON = argv[3]; OUTDIR = argv[4]; DV = argv[5]; PV = argv[6];
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    bbf_mkdirs(OUTDIR);
    snprintf(p, sizeof p, "%s/ds_lifecycle_%s.log", OUTDIR, argv[1]); t_open_log(p);
    printf("INFO mode=%s root=%s platform=%s contract=%s\n", argv[1], ROOT, bbf_platform_tag(), BBF_CONTRACT_VERSION);
    g_pm = open_pm(ROOT, &e, pkroot, sizeof pkroot);
    t_case("H001.real_pm_opens_under_root", g_pm != NULL, "%s %s", pkroot, e.message);
    if (!g_pm) return t_summary("ds_lifecycle");
    rc = bbf_pkg_trust_add(g_pm, TEST_KEY_ID, TEST_PUB, "native,asset", &e);
    t_case("H002.test_trust_key_added", rc == BBF_OK, "%s", e.message);
    if (argc == 8) {
        /* PH05-DS-INT01 (DV-05 through the real package manager and host): see a1_refusal() */
        a1_refusal(argv[7]);
    }
    rc = imp("bb.director", DV, msg, sizeof msg);
    if (baseline) {
        /* PH05-DS-INT01: the shared baseline (Studio option OFF, no engineering row) admits director_view@1 only through
         * the native 1.6.0 APPROVED row - the same admission as the engineering configuration, no second path */
        t_case("A000.baseline_admits_director_view_by_approved_row", rc == BBF_OK && bbf_pkg_active(g_pm, "bb.director", v, sizeof v, NULL, 0) == 1 && !strcmp(v, DV),
               "import bb.director %s -> %d (%s) active %s", DV, rc, msg, v);
        bbf_pkg_close(g_pm);
        return t_summary("ds_lifecycle");
    }
    t_case("A001.engineering_admits_director_view_by_approved_row", rc == BBF_OK && bbf_pkg_active(g_pm, "bb.director", v, sizeof v, NULL, 0) == 1 && !strcmp(v, DV),
           "bb.director %s (engine.manifest.json provides director@1 + director_view@1) -> %d %s", DV, rc, msg);
    rc = imp("bb.materials.core", PV, msg, sizeof msg);
    i = imp("bb.assets.interior", PV, msg, sizeof msg);
    t_case("H003.import_canonical_packs", rc == BBF_OK && i == BBF_OK, "materials %d interior %d %s", rc, i, msg);
    {   char pj[1400]; snprintf(pj, sizeof pj, "%s/store/bb.materials.core/%s/payload/pack.json", pkroot, PV); sha_of(pj, g_mat);
        snprintf(pj, sizeof pj, "%s/store/bb.assets.interior/%s/payload/pack.json", pkroot, PV); sha_of(pj, g_ast); }
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    rc = bbf_pkg_trust_gate(g_pm, &g, &e);
    g_h = mk_host(&g);
    t_case("H004.host_with_v15_gate", rc == BBF_OK && g.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE && g_h != NULL, "gate size %u", (unsigned)g.size);
    if (!g_h) return t_summary("ds_lifecycle");
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    bbf_host_declare(g_h, "bb.director", "bb.director", NULL);
    {   bbf_mod_info mi; int ok = require_view(&e);
        memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_info_by_id(g_h, "bb.director", &mi);
        t_case("S001.host_resolves_director_view_from_canonical_dll", ok && V->abi == 1 && V->size >= BBF_DIRECTOR_VIEW_V1_MIN_SIZE && g_inst && strstr(mi.provides, "director_view@1") && !strcmp(mi.version, DV),
               "require -> %s; table %u B; module %s %s provides \"%s\" binary %s", ok ? "OK" : e.message, ok ? (unsigned)V->size : 0u, mi.id, mi.version, mi.provides, DLL_NAME);
        if (!ok) return t_summary("ds_lifecycle"); }
    {   bbf_error e2; const void *t1 = bbf_host_require(g_h, "director@1", NULL, &e2);
        t_case("S001b.director_at_1_unchanged_on_the_same_module", t1 != NULL, "%s", t1 ? "" : e2.message); }

    /* S: the Studio sequence inside a host job of the module */
    {   studio_t t; char *sc = pinned(); memset(&t, 0, sizeof t);
        on_host_job(studio_main, &t);
        snprintf(p, sizeof p, "%s/host_wide.png", OUTDIR);
        rc = host_render(sc, "wide", 640, 360, p); sha_of(p, hhost);
        t_case("X002.studio_shot_equals_host_render_byte_identical", rc == BBF_OK && hhost[0] && !strcmp(hhost, t.shot_sha), "host %.16s studio %.16s", hhost, t.shot_sha);
        {   char rep[300]; snprintf(p, sizeof p, "%s/studio_shot_wide.sha256", OUTDIR); snprintf(rep, sizeof rep, "%s", t.shot_sha); bbf_write_file_atomic(p, rep, strlen(rep)); }
        free(sc); }

    /* L: DS-05 lifecycle through the host's own unload paths */
    {   keep_t k; int ja, mw, dp, st;
        memset(&k, 0, sizeof k);
        on_host_job(open_keep, &k);
        st = bbf_host_unload_check(g_h, "bb.director", &ja, &mw, &dp);
        t_case("L001.unload_check_busy_with_open_session", k.st == BBF_OK && st == BBF_E_BUSY && mw >= 1, "open %d check %d jobs %d work %d", k.st, st, ja, mw);
        on_host_job(render_keep, &k);
        on_host_job(close_keep, &k);
        st = bbf_host_unload_check(g_h, "bb.director", &ja, &mw, &dp);
        t_case("L002.unload_check_busy_with_undelivered_frame", k.st == BBF_OK && st == BBF_E_BUSY && mw == 1 && bbf_pkg_lease_count(g_pm, NULL) == 0,
               "session closed, frame outstanding: check %d work %d leases %d", st, mw, bbf_pkg_lease_count(g_pm, NULL));
        if (k.f.release) k.f.release(&k.f);
        st = bbf_host_unload_check(g_h, "bb.director", &ja, &mw, &dp);
        t_case("L003.idle_after_release", st == BBF_OK && mw == 0, "check %d work %d", st, mw);
        st = bbf_host_unload(g_h, "bb.director", 5000, &e);
        t_case("L004.unload_ok_zero_leases_dll_unmapped", st == BBF_OK && !bbf_host_is_loaded(g_h, "bb.director") && bbf_pkg_lease_count(g_pm, NULL) == 0 && !bbf_dl_is_loaded(DLL_NAME),
               "unload %d loaded %d leases %d mapped %d", st, bbf_host_is_loaded(g_h, "bb.director"), bbf_pkg_lease_count(g_pm, NULL), bbf_dl_is_loaded(DLL_NAME));
    }
    {   /* repeated session creation / destruction and load / unload cycles: no lease, module or handle growth */
        long h0 = -1, h1 = -1; int k, ok = 1, n_sessions = 0, loads0 = 0; bbf_mod_info mi;
        for (k = 0; k < 40 && ok; k++) {
            cyc_t c; bbf_error e3;
            if (!bbf_host_is_loaded(g_h, "bb.director") && !require_view(&e3)) { ok = 0; break; }
            memset(&c, 0, sizeof c);
            on_host_job(cycle_step, &c);
            ok = c.st == BBF_OK && bbf_pkg_lease_count(g_pm, NULL) == 0; n_sessions++;
            if (k % 8 == 7) ok = ok && bbf_host_unload(g_h, "bb.director", 5000, &e3) == BBF_OK;
            if (k == 7) { h0 = proc_handles(); memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_info_by_id(g_h, "bb.director", &mi); loads0 = mi.loads; }
        }
        h1 = proc_handles();
        /* diagnostics (no criterion): handles across 4 load/unload cycles WITHOUT sessions, then 8 sessions in one load */
        {   long a0, a1, s0, s1; int q; bbf_error e5; cyc_t c2;
            a0 = proc_handles();
            for (q = 0; q < 4; q++) { if (require_view(&e5)) bbf_host_unload(g_h, "bb.director", 5000, &e5); }
            a1 = proc_handles();
            require_view(&e5); s0 = proc_handles();
            for (q = 0; q < 8; q++) { memset(&c2, 0, sizeof c2); on_host_job(cycle_step, &c2); }
            s1 = proc_handles(); bbf_host_unload(g_h, "bb.director", 5000, &e5);
            printf("INFO L005d handles: 4 load/unload cycles without sessions %ld -> %ld; 8 sessions in one load %ld -> %ld; after unload %ld\n", a0, a1, s0, s1, proc_handles()); }
        memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_info_by_id(g_h, "bb.director", &mi);
        t_case("L005.repeated_sessions_and_loads_no_growth", ok && n_sessions == 40 && h0 > 0 && h1 <= h0 && bbf_pkg_lease_count(g_pm, NULL) == 0 && !bbf_host_is_loaded(g_h, "bb.director"),
               "%d sessions, loads %d->%d, process handles %ld -> %ld (after warm-up), leases %d", n_sessions, loads0, mi.loads, h0, h1, bbf_pkg_lease_count(g_pm, NULL));
    }
    {   /* S022H (host path, a SEPARATE finding, not a redefinition of S022): the host never destroys a module whose Studio session is open: unload drains and refuses
         * (TIMEOUT, still loaded, session intact); after the owner closes it the unload succeeds and nothing is leased.
         * (The engine's destroy()-closes-sessions guard is defence in depth that the real host never reaches.) */
        keep_t k; bbf_error e4; int st, st2, loaded;
        memset(&k, 0, sizeof k);
        require_view(&e4);
        on_host_job(open_keep, &k);
        st = bbf_host_unload(g_h, "bb.director", 300, &e4);
        loaded = bbf_host_is_loaded(g_h, "bb.director");
        t_case("S022H.a.host_unload_refused_while_session_open", k.st == BBF_OK && st != BBF_OK && loaded && bbf_pkg_lease_count(g_pm, NULL) > 0,
               "unload -> %d (%s) loaded %d leases %d", st, e4.message, loaded, bbf_pkg_lease_count(g_pm, NULL));
        on_host_job(render_keep, &k);
        t_case("S022H.b.session_still_usable_after_refused_unload", k.st == BBF_OK && k.f.width == 320, "render %d", k.st);
        if (k.f.release) k.f.release(&k.f);
        on_host_job(close_keep, &k);
        bbf_host_refresh(g_h);
        st2 = bbf_host_unload(g_h, "bb.director", 5000, &e4);
        t_case("S022H.c.host_close_then_unload_releases_everything", st2 == BBF_OK && bbf_pkg_lease_count(g_pm, NULL) == 0 && !bbf_dl_is_loaded(DLL_NAME),
               "unload %d leases %d mapped %d", st2, bbf_pkg_lease_count(g_pm, NULL), bbf_dl_is_loaded(DLL_NAME));
        bbf_host_free(g_h); g_h = NULL;
    }
    engine_destroy_with_open_session();
    bbf_pkg_close(g_pm);
    bbf_jobs_free(g_js);
    {   char rep[600]; snprintf(p, sizeof p, "%s/ds_lifecycle_report.json", OUTDIR);
        snprintf(rep, sizeof rep, "{\"host_wide_sha256\":\"%s\",\"pass\":%d,\"fail\":%d}\n", hhost, t_pass, t_fail);
        bbf_write_file_atomic(p, rep, strlen(rep)); }
    return t_summary("ds_lifecycle");
}
