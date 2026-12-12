/* PH05-M-ADOPT01 — Director CPU product-host adoption suite (M-DIRECTOR author tests; NOT independent acceptance).
 *
 * The REAL package manager (bb_packages_testtrust: src/packages unmodified, test-trust build), the REAL trust gate
 * (src/app/bbf_pkg_gate.c, compiled in unchanged as the D suites do) and the REAL native host (bbf_core: bbf_host_load,
 * bbf_host_submit, bbf_host_engine_call with strict request/result validation) load the CANONICAL bb.director package
 * (TEST signature test-director-ci) and render scenes pinning the canonical asset packs 1.0.1 that the same package
 * manager installed. Everything runs below ROOT, which CI places under an ASCII and under a Persian / mixed-Unicode
 * directory; the PNGs of both runs must be byte-identical (compared by the workflow).
 *
 *   H  product host  : import + dependency order, admitted engine manifest (consumes / preview_warnings), host load,
 *                      validate / render / shot list through bbf_host_engine_call, leases held only during calls,
 *                      BUSY while leased, OD-9 truthful pin failures, unpinned placeholder warnings, cancel / deadline
 *                      without quarantine, tampered installed bytes -> BBF_E_VERIFY, unload/reload cycles, old gate.
 *   S  Studio path   : director_view@1 (CONTRACT_DELTA §9 declarations, dir_view.c) on an engine instance whose host
 *                      services are an adapter over the SAME real package manager's verified leases (bbf_pkg_lease_*);
 *                      the product host cannot dispatch director_view@1 until the owner adopts §9 (OD-12 (a)).
 *   X  cross-check   : host render == Studio shot render == legacy development-layout render (same canonical packs).
 *
 * usage: dir_host ROOT CANON DEVPACKS OUT DIR_VERSION PACK_VERSION
 *   ROOT      scratch root (packages root + outputs below it; may be non-ASCII)
 *   CANON     canonical packages dir (bb.director-<v>.*, bb.materials.core-<p>.*, bb.assets.interior-<p>.*)
 *   DEVPACKS  engines/director/packs (legacy reference)
 *   OUT       evidence dir for PNGs (host_*.png, studio_*.png) and host_report.json
 * Output: "CASE id PASS|FAIL details" lines and "SUMMARY dir_host pass=N fail=M". */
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
#include "dir_assets.h"
#include "dir_render.h"
#include "dir_testlib.h"
#include "../../src/core/bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define D_ACTIVE_WORK(m) (dir_engine_desc()->active_work(m))
#define TEST_KEY_ID "test-director-ci"
#define TEST_PUB "93f18842e485e68041a5f1bde914f98daf8396b5f305f7a9d8ce17109a037e00"

static const char *ROOT, *CANON, *DEVPACKS, *OUT, *DV, *PV;
static bbf_pkgmgr *g_pm;
static bbf_host *g_h;
static bbf_jobs *g_js;
static char g_mat[65], g_ast[65];

/* ------------------------------------------------------------------ scenes */
static char *scene_json(const char *mat_ver, const char *mat, const char *ast_ver, const char *ast, const char *extra_obj) {
    char *s = (char *)malloc(8192);
    snprintf(s, 8192, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"content_id\":\"6d1f2b3c-4d5e-4f60-9b7c-8d9e0f1a2b3c\","
        "\"revision\":1,\"parent_revision\":null,\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"host\",\"fa\":\"\\u0635\\u062d\\u0646\\u0647\"},\"units\":\"m\",\"up_axis\":\"z\","
        "\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":[{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},{\"id\":\"chair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.6,0.8,0],\"rot\":[0,0,-30],\"scale\":[1,1,1]}%s],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.5,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}},{\"id\":\"close\",\"order\":1,\"camera\":{\"pos\":[0.8,-0.6,1.2],\"target\":[0,1,0.5],\"fov_deg\":40}}],"
        "\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        extra_obj ? extra_obj : "", ast_ver, ast, mat_ver, mat);
    return s;
}
static char *pinned(void) { return scene_json(PV, g_mat, PV, g_ast, NULL); }
static const char *ZERO = "0000000000000000000000000000000000000000000000000000000000000000";

static char *request(const char *op, const char *scene, const char *shot, int w, int h, const char *deadline, int n) {
    size_t cap = strlen(scene) + 1024; char *r = (char *)malloc(cap), id[40];
    snprintf(id, sizeof id, "a1b2c3d4-0000-4000-8000-%012d", n);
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

/* ------------------------------------------------------------------ engine calls on a module-owned host job */
typedef struct {
    const char *req, *path; int st; char *res; char msg[600];
    volatile int cancel; int cancel_at_render;
    int leased_during;      /* bb.assets.interior lease count seen inside the call */
    int remove_during;      /* bbf_pkg_remove status for bb.materials.core inside the call (BUSY expected) */
    int probe;
} call_t;
static void report_cb(void *u, double f, const char *stage) {
    call_t *c = (call_t *)u; (void)f;
    if (stage && !strcmp(stage, "render")) {
        if (c->probe) {
            char impact[256]; bbf_error e; memset(&e, 0, sizeof e);
            c->leased_during = bbf_pkg_lease_count(g_pm, "bb.assets.interior");
            c->remove_during = bbf_pkg_remove(g_pm, "bb.materials.core", PV, 0, impact, sizeof impact, &e);
        }
        if (c->cancel_at_render) c->cancel = 1;
    }
}
static int call_job(bbf_job *j, void *arg) {
    call_t *c = (call_t *)arg; bbf_engine_call ec; bbf_progress pg; bbf_error e; const char *paths[1];
    (void)j;
    memset(&ec, 0, sizeof ec); memset(&e, 0, sizeof e);
    pg.user = c; pg.report = report_cb; pg.cancel = &c->cancel;
    ec.abi = 1; ec.size = (uint32_t)sizeof ec; ec.cap_id = "director@1"; ec.request_json = c->req; ec.progress = &pg;
    if (c->path) { paths[0] = c->path; ec.local_paths = paths; ec.local_path_count = 1; }
    c->st = bbf_host_engine_call(g_h, &ec, &c->res, &e);
    snprintf(c->msg, sizeof c->msg, "%s", e.message);
    return BBF_OK;
}
static int call(call_t *c) {
    bbf_error e; bbf_job *j; memset(&e, 0, sizeof e);
    c->st = -999; c->res = NULL; c->msg[0] = 0;
    if (!(j = bbf_host_submit(g_h, "bb.director", "director call", call_job, c, &e))) { snprintf(c->msg, sizeof c->msg, "submit: %s", e.message); return c->st = BBF_E_STATE; }
    bbf_job_wait(j, 300000); bbf_job_release(j);
    return c->st;
}
static int simple(const char *op, const char *scene, const char *shot, int w, int h, const char *out_png, const char *deadline, char **res, char *msg, size_t mc) {
    static int n = 100; call_t c; char *req = request(op, scene, shot, w, h, deadline, ++n);
    memset(&c, 0, sizeof c); c.req = req; c.path = out_png;
    call(&c); free(req);
    if (msg) snprintf(msg, mc, "%s", c.msg);
    if (res) *res = c.res; else bbf_free(c.res);
    return c.st;
}
static void sha_of(const char *p, char out[65]) { uint64_t b; out[0] = 0; if (bbf_sha256_file(p, out, &b) != BBF_OK) out[0] = 0; }
static int is_quarantined(void) { return bbf_host_is_quarantined(g_h, "bb.director"); }

/* ------------------------------------------------------------------ package manager */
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

/* ------------------------------------------------------------------ Studio adapter: host services over the real pm */
typedef struct { bbf_pkg_lease *l; char id[129], ver[65], msha[65], kind[48]; } ad_lease;
typedef struct { uint8_t *data; uint64_t n; } ad_file;
static int ad_hex(const char *s) { int i; if (!s || strlen(s) != 64) return 0; for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
static void ad_free(void *ctx, void *p) { (void)ctx; bbf_free(p); }
static const char *jfield(const char *j, const char *k, char *out, size_t cap) {   /* "k":"value" (flat test JSON) */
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
    if (ref->content_path) {   /* content pin against the signed inventory, as the host does */
        char *inv = bbf_pkg_lease_inventory_json(g_pm, a->l, err), pat[300]; const char *p;
        snprintf(pat, sizeof pat, "\"path\":\"%s\"", ref->content_path);
        st = BBF_E_NOT_FOUND;
        if (inv && (p = strstr(inv, pat)) != NULL) { const char *q = strstr(p, "\"sha256\":\""); st = q && ad_hex(ref->content_sha256) && !strncmp(q + 10, ref->content_sha256, 64) ? BBF_OK : BBF_E_VERIFY; }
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
static bbf_host_api g_adapter_host;

/* RGBA <- BGRA premultiplied (opaque frames) and PNG through the engine's own encoder */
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

/* Studio session work runs on a worker thread (asset leases are never taken on the main thread) */
typedef struct { int phase; int ok; char note[900]; } studio_t;
static const bbf_director_view_v1 *V;
static bbf_module_inst *g_sm;
static void studio_thread(void *arg) {
    studio_t *t = (studio_t *)arg; bbf_director_session *s = NULL; char err[400], *j = NULL, p[1300], h1[65], h2[65], h3[65];
    char *scene = pinned(); bbf_video_frame f; int st, x, y, found = -1, during, busy; bbf_error e;
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    st = V->open(g_sm, scene, &s, err, sizeof err);
    t_case("S002.open_session_verified_leases", st == BBF_OK && s && bbf_pkg_lease_count(g_pm, "bb.assets.interior") > 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") > 0,
           "st %d leases interior %d materials %d %s", st, bbf_pkg_lease_count(g_pm, "bb.assets.interior"), bbf_pkg_lease_count(g_pm, "bb.materials.core"), st ? err : "");
    if (!s) { free(scene); return; }
    st = V->render(s, "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0}", 960, 540, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_orbit.png", OUT);
    t_case("S003.render_orbit_bgra_premul", st == BBF_OK && f.width == 960 && f.pixel_format == BBF_PIX_BGRA8_PREMUL && f.release && frame_png(&f, p, h1) == 0, "st %d %dx%d", st, f.width, f.height);
    for (y = 40; y < 520 && found < 0; y += 12) for (x = 40; x < 920 && found < 0; x += 12) {
        if (V->pick(s, "{}", x, y, &j) == BBF_OK && j) { if (strstr(j, "\"object_id\":\"sofa\"")) found = x * 10000 + y; V->free_mem(j); j = NULL; }
    }
    t_case("S004.pick_finds_object", found >= 0, "sofa picked at %d,%d", found / 10000, found % 10000);
    if (f.release) f.release(&f);
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[-1.2,1.4,0],\"rot\":[0,0,25]}", &j);
    t_case("S005.edit_move_object", st == BBF_OK && j && strstr(j, "\"applied\":true"), "st %d %s", st, j ? j : ""); V->free_mem(j); j = NULL;
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    st = V->render(s, "{\"view\":\"orbit\",\"yaw_deg\":35,\"pitch_deg\":32,\"dist_m\":0}", 960, 540, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_orbit_after_edit.png", OUT);
    t_case("S006.redraw_after_edit_differs", st == BBF_OK && frame_png(&f, p, h2) == 0 && strcmp(h1, h2), "before %.12s after %.12s", h1, h2);
    if (f.release) f.release(&f);
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[1e9,0,0],\"rot\":[0,0,0]}", &j);
    t_case("S007.edit_out_of_range_refused", st == BBF_E_ARG && !j, "st %d", st);
    st = V->edit(s, "{\"op\":\"move_object\",\"object_id\":\"sofa\",\"pos\":[0,1,0],\"rot\":[0,0,0]}", &j); V->free_mem(j); j = NULL;
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"wide\",\"quality\":1}", 640, 360, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_shot_wide.png", OUT);
    t_case("S008.render_shot_quality", st == BBF_OK && frame_png(&f, p, h3) == 0, "st %d", st);
    snprintf(t->note, sizeof t->note, "%s", h3);
    if (f.release) f.release(&f);
    memset(&f, 0, sizeof f); f.abi = 1; f.size = (uint32_t)sizeof f;
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"wide\",\"quality\":0}", 1080, 1920, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    snprintf(p, sizeof p, "%s/studio_vertical_9x16.png", OUT);
    t_case("S009.vertical_preview_1080x1920", st == BBF_OK && f.width == 1080 && f.height == 1920 && frame_png(&f, p, h3) == 0, "st %d", st);
    t_case("S010.frame_owned_until_release", dir_view_live_frames() == 1 && D_ACTIVE_WORK(g_sm) >= 2, "live frames %d active_work %d", dir_view_live_frames(), D_ACTIVE_WORK(g_sm));
    if (f.release) f.release(&f);
    t_case("S011.frame_released", dir_view_live_frames() == 0, NULL);
    st = V->render(s, "{\"view\":\"shot\",\"shot_id\":\"nope\"}", 64, 64, BBF_PIX_BGRA8_PREMUL, NULL, &f);
    t_case("S012.unknown_shot_not_found", st == BBF_E_NOT_FOUND, "st %d", st);
    st = V->render(s, "{\"view\":\"orbit\"}", 64, 64, BBF_PIX_RGBA8, NULL, &f);
    t_case("S013.other_pixel_format_unsupported", st == BBF_E_UNSUPPORTED, "st %d", st);
    st = V->commit(s, "{\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"revision\":1}", &j);
    t_case("S014.commit_new_revision", st == BBF_OK && j && strstr(j, "\"revision\":2") && strstr(j, "\"parent_revision\":1"), "st %d", st);
    V->free_mem(j); j = NULL;
    st = V->commit(s, "{\"scene_id\":\"5c0e1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b\",\"revision\":1}", &j);
    t_case("S015.stale_base_revision_conflict", st == BBF_E_CONFLICT && !j, "st %d", st);
    {   char impact[256]; memset(&e, 0, sizeof e);
        during = bbf_pkg_lease_count(g_pm, "bb.assets.interior");
        busy = bbf_pkg_remove(g_pm, "bb.assets.interior", PV, 0, impact, sizeof impact, &e);
        t_case("S016.leased_pack_remove_busy_while_session_open", during > 0 && busy == BBF_E_BUSY, "leases %d remove -> %d (%s)", during, busy, e.message); }
    t_case("S017.open_session_counts_as_active_work", D_ACTIVE_WORK(g_sm) >= 1, "active_work %d", D_ACTIVE_WORK(g_sm));
    V->close(s);
    t_case("S018.close_releases_every_lease_and_mount", bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") == 0 && dir_assets_live() == 0 && bb3d_vfs_count() == 0 && D_ACTIVE_WORK(g_sm) == 0,
           "leases %d/%d live %d mounts %d active_work %d", bbf_pkg_lease_count(g_pm, "bb.assets.interior"), bbf_pkg_lease_count(g_pm, "bb.materials.core"), dir_assets_live(), bb3d_vfs_count(), D_ACTIVE_WORK(g_sm));
    free(scene);
    {   char *bad = scene_json(PV, g_mat, PV, ZERO, NULL), *miss = scene_json(PV, g_mat, "9.9.9", g_ast, NULL);
        s = NULL; st = V->open(g_sm, bad, &s, err, sizeof err);
        t_case("S019.mismatched_pin_open_verify", st == BBF_E_VERIFY && !s, "st %d %s", st, err);
        s = NULL; st = V->open(g_sm, miss, &s, err, sizeof err);
        t_case("S020.missing_pinned_version_open_not_found", st == BBF_E_NOT_FOUND && !s, "st %d %s", st, err);
        t_case("S021.refusals_hold_nothing", bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && dir_assets_live() == 0 && bb3d_vfs_count() == 0, NULL);
        free(bad); free(miss); }
    {   char *sc = pinned(); s = NULL; st = V->open(g_sm, sc, &s, err, sizeof err); free(sc);
        t->ok = st == BBF_OK && s != NULL; }   /* left open on purpose: S022 destroy() must close it */
}

static void run_studio(void) {
    bbf_thread *th; studio_t t; char err[300]; int st;
    memset(&t, 0, sizeof t);
    V = dir_view_v1();
    memset(&g_adapter_host, 0, sizeof g_adapter_host);
    g_adapter_host.abi = BBF_MODULE_ABI; g_adapter_host.size = (uint32_t)sizeof g_adapter_host; g_adapter_host.core_api = BBF_CORE_API_VERSION;
    g_adapter_host.log = ad_log; g_adapter_host.path = ad_path; g_adapter_host.module_ctx = (void *)&g_adapter_host; g_adapter_host.services = &AD_SVC;
    g_sm = NULL; st = dir_engine_desc()->create(&g_adapter_host, "", &g_sm, err, sizeof err);
    t_case("S001.studio_instance_uses_host_services", st == BBF_OK && dir_engine_host_mode(g_sm) == DIR_HOST_SERVICES && V->size == (uint32_t)sizeof(bbf_director_view_v1),
           "st %d mode %d (view table %u B, not advertised by query: %s)", st, dir_engine_host_mode(g_sm), (unsigned)V->size, dir_engine_desc()->query(g_sm, "director_view@1") ? "EXPOSED" : "yes");
    if (st != BBF_OK) return;
    th = bbf_thread_start(studio_thread, &t); bbf_thread_join(th);
    t_case("S022.destroy_closes_open_session_and_releases", t.ok && (dir_engine_desc()->destroy(g_sm), 1) && bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && dir_assets_live() == 0 && bb3d_vfs_count() == 0,
           "leases %d live %d mounts %d", bbf_pkg_lease_count(g_pm, "bb.assets.interior"), dir_assets_live(), bb3d_vfs_count());
    {   char p[1300]; snprintf(p, sizeof p, "%s/studio_shot_wide.sha256", OUT); bbf_write_file_atomic(p, t.note, strlen(t.note)); }   /* UTF-8 path */
}

/* legacy development-layout reference (static engine, explicit pack root, no host): the accepted pre-adoption path */
static void legacy_reference(char hex[65]) {
    bbf_module_inst *m = NULL; const bbf_engine_v1 *t; char err[300], *req, *res = NULL, p[1300], *sc = pinned(); const char *paths[1];
    hex[0] = 0;
    if (dir_engine_desc()->create(NULL, "", &m, err, sizeof err) != BBF_OK) return;
    dir_engine_add_pack_root(m, DEVPACKS);
    t = (const bbf_engine_v1 *)dir_engine_desc()->query(m, "director@1");
    snprintf(p, sizeof p, "%s/legacy_dev_wide.png", OUT); paths[0] = p;
    req = request("render_preview", sc, "wide", 640, 360, "60000", 1);
    if (t->run(m, req, paths, 1, NULL, &res, err, sizeof err) == BBF_OK) sha_of(p, hex);
    t->free_mem(res); free(req); free(sc);
    dir_engine_desc()->destroy(m);
}

static int file_flip(const char *path) {
    char *b = NULL; size_t n = 0; int r;
    if (bbf_read_file(path, &b, &n) != BBF_OK || n < 64) { bbf_free(b); return -1; }
    b[n / 2] ^= 0x01; r = bbf_write_file_atomic(path, b, n); bbf_free(b); return r == BBF_OK ? 0 : -1;
}

int main(int argc, char **argv) {
    bbf_error e; bbf_jobs_config jc; bbf_trust_gate g; char msg[700], pkroot[1200], v[64], p[1400], hhost[65], hlegacy[65], hstudio[65], hcross[65];
    char *scene, *res = NULL; int rc, i;
    t_utf8_args(&argc, &argv);
    if (argc != 7) { fprintf(stderr, "usage: dir_host ROOT CANON DEVPACKS OUT DIR_VERSION PACK_VERSION\n"); return 2; }
    ROOT = argv[1]; CANON = argv[2]; DEVPACKS = argv[3]; OUT = argv[4]; DV = argv[5]; PV = argv[6];
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    bbf_mkdirs(OUT);
    snprintf(p, sizeof p, "%s/dir_host.log", OUT); t_open_log(p);
    printf("INFO root=%s platform=%s contract=%s\n", ROOT, bbf_platform_tag(), BBF_CONTRACT_VERSION);

    /* ---- H: package manager + host */
    g_pm = open_pm(ROOT, &e, pkroot, sizeof pkroot);
    t_case("H001.real_pm_opens_under_root", g_pm != NULL, "%s %s", pkroot, e.message);
    if (!g_pm) return t_summary("dir_host");
    rc = bbf_pkg_trust_add(g_pm, TEST_KEY_ID, TEST_PUB, "native,asset", &e);
    t_case("H002.test_trust_key_added", rc == BBF_OK, "%s", e.message);
    rc = imp("bb.director", DV, msg, sizeof msg);
    t_case("H003.import_engine_admitted_manifest", rc == BBF_OK && bbf_pkg_active(g_pm, "bb.director", v, sizeof v, NULL, 0) == 1 && !strcmp(v, DV),
           "bb.director %s (engine.manifest.json: consumes asset-pack, preview_warnings) -> %d %s", DV, rc, msg);
    rc = imp("bb.assets.interior", PV, msg, sizeof msg);
    t_case("H004.pack_before_its_dependency_refused", rc != BBF_OK && bbf_pkg_active(g_pm, "bb.assets.interior", v, sizeof v, NULL, 0) != 1, "-> %d %s", rc, msg);
    rc = imp("bb.materials.core", PV, msg, sizeof msg);
    i = imp("bb.assets.interior", PV, msg, sizeof msg);
    t_case("H005.import_canonical_packs", rc == BBF_OK && i == BBF_OK, "materials %d interior %d %s", rc, i, msg);
    {   char pj[1400]; snprintf(pj, sizeof pj, "%s/store/bb.materials.core/%s/payload/pack.json", pkroot, PV); sha_of(pj, g_mat);
        snprintf(pj, sizeof pj, "%s/store/bb.assets.interior/%s/payload/pack.json", pkroot, PV); sha_of(pj, g_ast);
        t_case("H006.installed_pack_identities", g_mat[0] && g_ast[0], "materials %.16s interior %.16s", g_mat, g_ast); }
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    rc = bbf_pkg_trust_gate(g_pm, &g, &e);
    g_h = mk_host(&g);
    t_case("H007.host_with_v15_gate", rc == BBF_OK && g.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE && g_h != NULL, "gate size %u", (unsigned)g.size);
    if (!g_h) return t_summary("dir_host");
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    bbf_host_declare(g_h, "bb.director", "bb.director", NULL);
    {   bbf_module_inst *inst = NULL; const void *tab;
        rc = bbf_host_load(g_h, "bb.director", &e);
        tab = rc == BBF_OK ? bbf_host_require(g_h, "director@1", &inst, &e) : NULL;
        t_case("H008.host_loads_engine_from_store", rc == BBF_OK && tab && inst, "-> %d %s", rc, e.message); }
    scene = pinned();
    rc = simple("validate_scene", scene, NULL, 0, 0, NULL, NULL, &res, msg, sizeof msg);
    t_case("H009.validate_through_host", rc == BBF_OK && res && strstr(res, "\"valid\":true"), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
    rc = simple("export_shot_list", scene, NULL, 0, 0, NULL, NULL, &res, msg, sizeof msg);
    t_case("H010.shot_list_through_host", rc == BBF_OK && res && strstr(res, "\"shot_id\":\"close\""), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
    snprintf(p, sizeof p, "%s/host_wide.png", OUT);
    {   call_t c; char *req = request("render_preview", scene, "wide", 640, 360, "60000", 7);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.probe = 1;
        call(&c); sha_of(p, hhost);
        t_case("H011.render_through_host_pinned_packs", c.st == BBF_OK && c.res && !strstr(c.res, "warnings") && hhost[0] && !strstr(c.res, "placeholder"), "-> %d %s", c.st, c.msg);
        t_case("H012.packs_leased_only_during_the_call", c.leased_during > 0 && bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") == 0,
               "inside %d, after %d/%d", c.leased_during, bbf_pkg_lease_count(g_pm, "bb.assets.interior"), bbf_pkg_lease_count(g_pm, "bb.materials.core"));
        t_case("H013.remove_of_leased_pack_busy", c.remove_during == BBF_E_BUSY && bbf_pkg_active(g_pm, "bb.materials.core", v, sizeof v, NULL, 0) == 1, "remove -> %d", c.remove_during);
        bbf_free(c.res); free(req); }
    snprintf(p, sizeof p, "%s/host_vertical_9x16.png", OUT);
    rc = simple("render_preview", scene, "close", 1080, 1920, p, "120000", NULL, msg, sizeof msg);
    t_case("H014.vertical_preview_through_host", rc == BBF_OK && t_exists(p), "-> %d %s", rc, msg);
    {   char *bad = scene_json(PV, g_mat, PV, ZERO, NULL), *miss = scene_json(PV, g_mat, "9.9.9", g_ast, NULL), *nodep = scene_json("9.9.8", g_mat, PV, g_ast, NULL);
        snprintf(p, sizeof p, "%s/host_should_not_exist_verify.png", OUT);
        rc = simple("render_preview", bad, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        t_case("H015.od9_mismatched_pin_verify", rc == BBF_E_VERIFY && !t_exists(p) && !is_quarantined(), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
        snprintf(p, sizeof p, "%s/host_should_not_exist_missing.png", OUT);
        rc = simple("render_preview", miss, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        t_case("H016.od9_missing_pinned_version_not_found", rc == BBF_E_NOT_FOUND && !t_exists(p) && !is_quarantined(), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
        rc = simple("render_preview", nodep, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        t_case("H017.od9_missing_pinned_material_version_not_found", rc == BBF_E_NOT_FOUND && !t_exists(p), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
        rc = simple("validate_scene", bad, NULL, 0, 0, NULL, NULL, &res, msg, sizeof msg);
        t_case("H018.validate_reports_pin_hash_mismatch", rc == BBF_OK && res && strstr(res, "package_hash_mismatch"), "-> %d", rc); bbf_free(res); res = NULL;
        t_case("H019.refusals_hold_no_lease", bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && bbf_pkg_lease_count(g_pm, "bb.materials.core") == 0, NULL);
        free(bad); free(miss); free(nodep); }
    {   char *unp = scene_json(PV, g_mat, PV, g_ast, ",{\"id\":\"mystery\",\"asset\":\"not_in_any_pack\",\"pos\":[-1.5,0.5,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}");
        snprintf(p, sizeof p, "%s/host_unpinned_placeholder.png", OUT);
        rc = simple("render_preview", unp, "wide", 640, 360, p, NULL, &res, msg, sizeof msg);
        t_case("H020.unpinned_unknown_asset_placeholder_with_warning", rc == BBF_OK && res && strstr(res, "\"warnings\":[{\"code\":\"placeholder_drawn\",\"ref\":\"/objects/2/asset\"}]") && !is_quarantined(),
               "-> %d (host-validated result with signed feature preview_warnings)", rc);
        bbf_free(res); res = NULL; free(unp); }
    {   call_t c; char *req = request("render_preview", scene, "wide", 2048, 2048, NULL, 9);
        snprintf(p, sizeof p, "%s/host_cancelled.png", OUT);
        memset(&c, 0, sizeof c); c.req = req; c.path = p; c.cancel_at_render = 1;
        call(&c);
        t_case("H021.cancel_returns_cancelled_no_result_no_quarantine", c.st == BBF_CANCELLED && !c.res && !t_exists(p) && !is_quarantined() && bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0,
               "-> %d %s", c.st, c.msg);
        free(req); }
    snprintf(p, sizeof p, "%s/host_deadline.png", OUT);
    rc = simple("render_preview", scene, "wide", 4096, 4096, p, "1", &res, msg, sizeof msg);
    t_case("H022.deadline_timeout_no_quarantine", rc == BBF_E_TIMEOUT && !res && !t_exists(p) && !is_quarantined(), "-> %d %s", rc, msg); bbf_free(res); res = NULL;

    /* ---- X: cross-path image identity on the same canonical packs */
    legacy_reference(hlegacy);
    run_studio();
    snprintf(p, sizeof p, "%s/studio_shot_wide.png", OUT); sha_of(p, hstudio);
    t_case("X001.host_render_equals_legacy_dev_render", hhost[0] && !strcmp(hhost, hlegacy), "host %.16s legacy %.16s", hhost, hlegacy);
    t_case("X002.host_render_equals_studio_shot_render", hhost[0] && !strcmp(hhost, hstudio), "host %.16s studio %.16s", hhost, hstudio);

    /* ---- H: lifecycle */
    {   int ok = 1, k; bbf_mod_info mi;
        for (k = 0; k < 10 && ok; k++) {
            snprintf(p, sizeof p, "%s/cycle.png", OUT);
            ok = bbf_host_unload(g_h, "bb.director", 5000, &e) == BBF_OK && !bbf_host_is_loaded(g_h, "bb.director") && bbf_host_load(g_h, "bb.director", &e) == BBF_OK
                 && simple("render_preview", scene, "wide", 160, 90, p, NULL, NULL, msg, sizeof msg) == BBF_OK;
        }
        memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi; bbf_host_info_by_id(g_h, "bb.director", &mi);
        t_case("H023.unload_reload_render_cycles", ok && bbf_pkg_lease_count(g_pm, "bb.assets.interior") == 0 && mi.res.open_handles == 0, "%d cycles, loads %d, open_handles %d, %s", k, mi.loads, mi.res.open_handles, e.message);
        rc = bbf_host_unload(g_h, "bb.director", 5000, &e);
        t_case("H024.idle_unload_clean", rc == BBF_OK && bbf_pkg_lease_count(g_pm, NULL) == 0, "-> %d leases %d", rc, bbf_pkg_lease_count(g_pm, NULL)); }

    /* ---- H: tampered installed bytes are never rendered (verify through the held handle) */
    {   char tex[1400]; int flipped;
        snprintf(tex, sizeof tex, "%s/store/bb.assets.interior/%s/payload/pack.json", pkroot, PV);
        flipped = file_flip(tex) == 0;
        bbf_host_load(g_h, "bb.director", &e);
        snprintf(p, sizeof p, "%s/host_tampered.png", OUT);
        rc = simple("render_preview", scene, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        t_case("H025.tampered_installed_pack_verify", flipped && rc == BBF_E_VERIFY && !t_exists(p) && !is_quarantined(), "flip %d -> %d %s", flipped, rc, msg); bbf_free(res); res = NULL;
        rc = simple("render_preview", scene, "wide", 320, 180, p, NULL, &res, msg, sizeof msg);
        t_case("H026.broken_version_stays_refused", rc != BBF_OK && !t_exists(p), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
        bbf_host_unload(g_h, "bb.director", 5000, &e); }
    bbf_host_free(g_h); g_h = NULL;

    /* ---- H: a v1.4-size gate gives the module no services: pinned packs UNAVAILABLE (fail closed) */
    {   bbf_trust_gate g4; bbf_module_inst *inst = NULL;
        bbf_pkg_trust_gate(g_pm, &g4, &e); g4.size = (uint32_t)BBF_TRUST_GATE_V1_4_SIZE;
        g_h = mk_host(&g4);
        if (g_h) { bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h); bbf_host_declare(g_h, "bb.director", "bb.director", NULL); bbf_host_load(g_h, "bb.director", &e); bbf_host_require(g_h, "director@1", &inst, &e); }
        snprintf(p, sizeof p, "%s/host_oldgate.png", OUT);
        rc = g_h ? simple("render_preview", scene, "wide", 320, 180, p, NULL, &res, msg, sizeof msg) : -1;
        t_case("H027.old_gate_no_services_pinned_unavailable", rc == BBF_E_UNAVAILABLE && !t_exists(p), "-> %d %s", rc, msg); bbf_free(res); res = NULL;
        if (g_h) bbf_host_free(g_h); g_h = NULL; }
    free(scene);
    t_case("H028.nothing_leased_at_exit", bbf_pkg_lease_count(g_pm, NULL) == 0 && dir_assets_live() == 0 && bb3d_vfs_count() == 0, NULL);
    bbf_pkg_close(g_pm);
    bbf_jobs_free(g_js);
    {   char rep[600]; snprintf(p, sizeof p, "%s/host_report.json", OUT);   /* UTF-8 path (bbf platform wide API) */
        snprintf(rep, sizeof rep, "{\"host_wide_sha256\":\"%s\",\"legacy_wide_sha256\":\"%s\",\"studio_wide_sha256\":\"%s\",\"pass\":%d,\"fail\":%d}\n", hhost, hlegacy, hstudio, t_pass, t_fail);
        bbf_write_file_atomic(p, rep, strlen(rep)); }
    (void)hcross;
    return t_summary("dir_host");
}
