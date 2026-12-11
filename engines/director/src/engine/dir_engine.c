/* bb.director native module: director@1 through bbf_engine_v1 (contracts/v1/native/bbf_interop_v1.h, frozen).
 * Exports exactly one symbol, bbf_module_entry (module ABI 1). Everything else is internal.
 *   describe()  blueberry.engine_manifest.v1, equal to the descriptor (id, version, provides)
 *   run()       blueberry.engine_request.v1 -> blueberry.engine_result.v1 for validate_scene / render_preview /
 *               export_shot_list; result memory is module-owned and released with free_mem()
 * Threading: run() is reentrant ("any" thread, max_concurrent_jobs 2 declared); no module thread is ever started.
 * Cancellation: bbf_progress.cancel and cancel_all() are polled between stages and inside the rasteriser (strip /
 * 8 instances), well under the 250 ms contract bound for the supported sizes (measured, TEST_EVIDENCE.md). A cancelled
 * render leaves nothing under the final output name. */
#include "dir_engine.h"
#include "dir_assets.h"
#include "dir_view.h"
#include "dir_gpu.h"
#include "dir_gpu_rt.h"
#include "dir_render.h"
#include "../core/bb3d_json.h"
#include "../core/bb3d_sys.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

#ifndef DIR_ENGINE_VERSION
#define DIR_ENGINE_VERSION "0.7.0"
#endif
#ifndef DIR_BUILD_INFO
#define DIR_BUILD_INFO "dev"
#endif

static int atomic_add(volatile int *p, int d) {
#if defined(_MSC_VER)
    return (int)InterlockedExchangeAdd((volatile LONG *)p, d) + d;
#else
    return __sync_add_and_fetch(p, d);
#endif
}

/* F5 (interop Lifecycle: "active_work() counts open readers, retained buffers and running calls; the host unloads only at
 * zero"): every result / manifest buffer handed out and not yet released through free_mem is counted module-wide (the
 * buffers belong to this DLL image, whichever instance produced them), and active_work() reports it, so a host that
 * follows the contract never unloads the DLL while it still holds a buffer whose free_mem lives in it. */
static volatile int g_outstanding_buffers;

struct bbf_module_inst {
    const bbf_host_api *host;
    char package_dir[520];
    dir_catalog *cat;               /* DIR_HOST_LEGACY only: explicit development pack roots */
    int mode;                       /* DIR_HOST_* (fixed at create) */
    dir_asset_src src;              /* DIR_HOST_SERVICES: this load generation's services + module_ctx */
    volatile int running;           /* calls in flight (active_work) */
    volatile int cancel_all_flag;   /* set by cancel_all(), cleared when no call runs */
};

/* ------------------------------------------------------------------ manifest
 * PH05-DS-I01: with DIR_ADVERTISE_VIEW the signed manifest and the descriptor also declare director_view@1 (struct table:
 * no operations; since 0.8.2 feature frame_info and table_min_size = 8 + 8 pointers, A1). Without it both are
 * byte-identical to 0.6.0. */
#ifdef DIR_ADVERTISE_VIEW
/* bb.director 0.8.2 (native 1.6.0 admission, amendment A1, ABI-06): the 72-byte table is signed as such - table_min_size
 * = 8 + 8 pointers together with feature frame_info. 0.8.1 (64, no feature, 72-byte table) is non-conformant under
 * ABI-06 and stays an engineering identity; it is never re-emitted. */
#define DIR_VIEW_PROVIDES ",{\"id\":\"director_view@1\",\"table_abi\":1,\"table_min_size\":" DIR_VIEW_INFO_SIZE_STR ",\"features\":[\"frame_info\"],\"operations\":[]}"
#define DIR_PROVIDES_LIST "director@1,director_view@1"
#else
#define DIR_VIEW_PROVIDES ""
#define DIR_PROVIDES_LIST BBF_CAP_DIRECTOR_V1
#endif
/* R-5 (QA01): the combined engine (director_view@1 with the optional GPU runtime route) says it may use the GPU */
#ifdef DIR_ADVERTISE_VIEW
#define DIR_USES_GPU "true"
#else
#define DIR_USES_GPU "false"
#endif
static const char *const OPS[] = BBF_DIRECTOR_OPS;
static char *make_manifest(void) {
    dir_buf b; dir_buf_init(&b);
    dir_buf_printf(&b, "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"%s\",\"module_abi\":1,"
                       "\"core_api\":{\"min\":%d,\"max\":%d},\"provides\":[{\"id\":\"%s\",\"table_abi\":%d,\"table_min_size\":%d,"
                       "\"features\":[\"preview\",\"shot_list\",\"cancel\",\"progress\",\"preview_warnings\"],\"operations\":[\"%s\",\"%s\",\"%s\"]}"
                       DIR_VIEW_PROVIDES "],"
                       "\"requires\":[],\"optional_packages\":[{\"package_id\":\"bb.materials.core\",\"purpose\":\"assets\"},"
                       "{\"package_id\":\"bb.assets.interior\",\"purpose\":\"assets\"},{\"package_id\":\"" DIR_GPU_RUNTIME_ID "\",\"purpose\":\"runtime\",\"version\":\"" DIR_GPU_RUNTIME_VERSION "\"}],"
                       "\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":" DIR_USES_GPU "},\"license\":\"MIT\",\"consumes\":[\"asset-pack\"]}",
                   DIR_MODULE_ID, DIR_ENGINE_VERSION, BBF_CORE_API_VERSION, BBF_CORE_API_VERSION, BBF_CAP_DIRECTOR_V1, BBF_INTEROP_ABI,
                   (int)BBF_ENGINE_V1_MIN_SIZE, OPS[0], OPS[1], OPS[2]);
    return dir_buf_take(&b);
}

#define NIL_UUID "00000000-0000-0000-0000-000000000000"

/* ------------------------------------------------------------------ result writer */
typedef struct {
    char request_id[37]; char operation[49]; int have_op;
} req_ident;

/* drop a UTF-8 sequence cut by truncation so the message stays valid UTF-8 */
static void utf8_clip(char *m) {
    size_t n = strlen(m), i = n, need;
    while (i > 0 && ((unsigned char)m[i - 1] & 0xC0) == 0x80) i--;
    if (i == 0) return;
    { unsigned char c = (unsigned char)m[i - 1];
      need = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4; }
    if (n - (i - 1) < need) m[i - 1] = 0;
}
static char *make_result(const req_ident *id, int status, const char *output_json, const char *msg) {
    dir_buf b; char m[513];
    dir_buf_init(&b);
    snprintf(m, sizeof m, "%s", msg ? msg : "");
    utf8_clip(m);
    dir_buf_put(&b, "{\"schema\":\"blueberry.engine_result.v1\",\"request_id\":"); dir_buf_jstr(&b, id->request_id);
    dir_buf_put(&b, ",\"capability\":\"director@1\",\"operation\":"); dir_buf_jstr(&b, id->have_op ? id->operation : "validate_scene");
    dir_buf_put(&b, ",\"status\":"); dir_buf_jstr(&b, dir_status_name(status));
    dir_buf_put(&b, ",\"output\":"); dir_buf_put(&b, output_json ? output_json : "null");
    dir_buf_put(&b, ",\"message\":"); dir_buf_jstr(&b, m);
    dir_buf_put(&b, "}");
    return dir_buf_take(&b);
}

const char *dir_status_name(int st) {   /* every bbf_status (bbf_core.h): the result's status must name the returned code */
    switch (st) {
    case BBF_OK: return "BBF_OK"; case BBF_CANCELLED: return "BBF_CANCELLED"; case BBF_E_ARG: return "BBF_E_ARG";
    case BBF_E_IO: return "BBF_E_IO"; case BBF_E_NOT_FOUND: return "BBF_E_NOT_FOUND"; case BBF_E_FORMAT: return "BBF_E_FORMAT";
    case BBF_E_VERIFY: return "BBF_E_VERIFY"; case BBF_E_UNTRUSTED: return "BBF_E_UNTRUSTED"; case BBF_E_INCOMPATIBLE: return "BBF_E_INCOMPATIBLE";
    case BBF_E_DEPENDENCY: return "BBF_E_DEPENDENCY"; case BBF_E_UNSAFE: return "BBF_E_UNSAFE"; case BBF_E_BUSY: return "BBF_E_BUSY";
    case BBF_E_STATE: return "BBF_E_STATE"; case BBF_E_NETWORK: return "BBF_E_NETWORK"; case BBF_E_INTERRUPTED: return "BBF_E_INTERRUPTED";
    case BBF_E_CONFLICT: return "BBF_E_CONFLICT"; case BBF_E_FORBIDDEN: return "BBF_E_FORBIDDEN"; case BBF_E_OFFLINE: return "BBF_E_OFFLINE";
    case BBF_E_UNKNOWN_OUTCOME: return "BBF_E_UNKNOWN_OUTCOME"; case BBF_E_DB: return "BBF_E_DB"; case BBF_E_MODULE: return "BBF_E_MODULE";
    case BBF_E_UNSUPPORTED: return "BBF_E_UNSUPPORTED"; case BBF_E_TIMEOUT: return "BBF_E_TIMEOUT"; case BBF_E_DISK_FULL: return "BBF_E_DISK_FULL";
    case BBF_E_NOT_IMPLEMENTED: return "BBF_E_NOT_IMPLEMENTED"; case BBF_E_UNAVAILABLE: return "BBF_E_UNAVAILABLE"; default: return "BBF_E_INTERNAL";
    }
}

/* ------------------------------------------------------------------ helpers */
typedef struct {
    bbf_module_inst *m; const bbf_progress *pg; double t0; int64_t deadline_ms;
} run_ctx;
static int stop_reason(const run_ctx *c) {
    if ((c->pg && c->pg->cancel && *c->pg->cancel) || c->m->cancel_all_flag) return BBF_CANCELLED;
    if (c->deadline_ms > 0 && bb3d_now_ms() - c->t0 > (double)c->deadline_ms) return BBF_E_TIMEOUT;
    return BBF_OK;
}
static void progress(const run_ctx *c, double f, const char *stage) { if (c->pg && c->pg->report) c->pg->report(c->pg->user, f, stage); }

static int safe_file_name(const char *s) {
    size_t n = s ? strlen(s) : 0, i, chars = 0; const char *dev[] = { "con", "prn", "aux", "nul" }; char low[8];
    if (n < 1) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || strchr("\\/:*?\"<>|", c)) return 0;
        if ((c & 0xC0) != 0x80) chars++;
    }
    if (chars > 255 || s[n - 1] == '.' || s[n - 1] == ' ') return 0;
    for (i = 0; i < 4 && i < n; i++) low[i] = (char)((s[i] >= 'A' && s[i] <= 'Z') ? s[i] + 32 : s[i]);
    low[i < 4 ? i : 4] = 0;
    for (i = 0; i < 4; i++) { size_t L = 3; if (n >= L && !strncmp(low, dev[i], L) && (n == L || s[L] == '.')) return 0; }
    if (n >= 4 && (!strncmp(low, "com", 3) || !strncmp(low, "lpt", 3)) && s[3] >= '0' && s[3] <= '9' && (n == 4 || s[4] == '.')) return 0;
    return 1;
}

static void first_issue(const dir_issues *is, char *out, size_t cap) {
    if (is->n) snprintf(out, cap, "scene invalid (%d issue%s): %.200s %.48s: %.200s", is->n, is->n == 1 ? "" : "s", is->v[0].pointer, is->v[0].code, is->v[0].message);
    else snprintf(out, cap, "scene invalid");
}

/* strict check of an operation input object's members */
static int input_members(const bj_doc *d, const bj_node *in, const char *const *allowed, const char *const *required, char *msg, size_t cap) {
    const bj_node *m; int i;
    for (m = in->first >= 0 ? bj_at(d, in->first) : NULL; m; m = m->next >= 0 ? bj_at(d, m->next) : NULL) {
        int ok = 0; for (i = 0; allowed[i]; i++) if (!strcmp(allowed[i], m->key)) ok = 1;
        if (!ok) { snprintf(msg, cap, "input: member '%.64s' not allowed", m->key); return -1; }
    }
    for (i = 0; required[i]; i++) if (!bj_get(d, in, required[i])) { snprintf(msg, cap, "input: required member '%s' missing", required[i]); return -1; }
    return 0;
}
static int input_schema(const bj_doc *d, const bj_node *in, const char *want, char *msg, size_t cap) {
    const bj_node *s = bj_get(d, in, "schema");
    if (!s || s->type != BJ_STR || strcmp(s->str, want)) { snprintf(msg, cap, "input.schema must be \"%s\"", want); return -1; }
    return 0;
}

/* ------------------------------------------------------------------ asset resolution (PH05-M-ADOPT01) */
/* request-scoped: leases (DIR_HOST_SERVICES) are released by the caller with dir_leases_release before run() returns */
static int resolve_assets(run_ctx *c, const dir_scene *s, dir_resolution *r, dir_leases **ls, char *msg, size_t mc) {
    *ls = NULL;
    if (c->m->mode == DIR_HOST_SERVICES) return dir_leases_resolve(&c->m->src, s, ls, r, msg, mc);
    if (c->m->mode == DIR_HOST_NO_SERVICES && s->n_packages) {
        memset(r, 0, sizeof *r);
        snprintf(msg, mc, "host offers no asset services: pinned asset packages cannot be resolved");
        return BBF_E_UNAVAILABLE;
    }
    return dir_catalog_resolve(c->m->mode == DIR_HOST_LEGACY ? c->m->cat : NULL, s, r) ? BBF_E_INTERNAL : BBF_OK;
}

/* ------------------------------------------------------------------ operations */
static int op_validate(run_ctx *c, const bj_doc *d, const bj_node *in, char **out_json, char *msg, size_t mc) {
    static const char *const allowed[] = { "schema", "scene", NULL };
    dir_scene s; dir_issues is; dir_buf b; int i;
    if (input_members(d, in, allowed, allowed, msg, mc) || input_schema(d, in, "blueberry.director_validate_request.v1", msg, mc)) return BBF_E_FORMAT;
    if (dir_issues_init(&is)) return BBF_E_INTERNAL;
    dir_scene_init(&s);
    progress(c, 0.1, "validate");
    dir_scene_from_node(&s, d, bj_get(d, in, "scene"), "", &is);
    if (is.n == 0) {   /* catalogue check: unknown asset ids are errors only when every pinned package is installed */
        dir_resolution r; dir_leases *ls = NULL; int st;
        if ((st = resolve_assets(c, &s, &r, &ls, msg, mc)) != BBF_OK) { dir_scene_free(&s); dir_issues_free(&is); return st; }
        {
            for (i = 0; i < s.n_objects; i++) if (r.kind[i] == DIR_ASSET_PLACEHOLDER && r.complete) {
                char p[64]; snprintf(p, sizeof p, "/objects/%d/asset", i);
                dir_issue_add(&is, p, "unknown_asset", "asset '%s' is not provided by the pinned packages or the built-in library", s.objects[i].asset);
            }
            for (i = 0; i < r.n_pins; i++) if (r.pin_state[i] == DIR_PIN_HASH_MISMATCH) {
                char p[64]; snprintf(p, sizeof p, "/asset_packages/%d/sha256", i);
                dir_issue_add(&is, p, "package_hash_mismatch", "installed %s@%s differs from the pinned revision", s.packages[i].package_id, s.packages[i].version);
            }
            dir_resolution_free(&r);
            dir_leases_release(ls);          /* validation holds nothing beyond the call */
        }
    }
    dir_buf_init(&b);
    dir_buf_printf(&b, "{\"schema\":\"blueberry.director_validation.v1\",\"valid\":%s,\"issues\":[", is.n ? "false" : "true");
    for (i = 0; i < is.n; i++) {
        if (i) dir_buf_put(&b, ",");
        dir_buf_put(&b, "{\"pointer\":"); dir_buf_jstr(&b, is.v[i].pointer); dir_buf_put(&b, ",\"code\":"); dir_buf_jstr(&b, is.v[i].code);
        dir_buf_put(&b, ",\"message\":"); dir_buf_jstr(&b, is.v[i].message); dir_buf_put(&b, "}");
    }
    dir_buf_put(&b, "]}");
    if (is.truncated) snprintf(msg, mc, "more than %d issues; first %d reported", DIR_MAX_ISSUES, DIR_MAX_ISSUES);
    dir_scene_free(&s); dir_issues_free(&is);
    *out_json = dir_buf_take(&b);
    progress(c, 1.0, "done");
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}

static int load_valid_scene(run_ctx *c, const bj_doc *d, const bj_node *in, dir_scene *s, char *msg, size_t mc) {
    dir_issues is; int st = BBF_OK;
    (void)c;
    if (dir_issues_init(&is)) return BBF_E_INTERNAL;
    if (dir_scene_from_node(s, d, bj_get(d, in, "scene"), "", &is)) { first_issue(&is, msg, mc); st = BBF_E_FORMAT; }
    dir_issues_free(&is);
    return st;
}

static void shot_description(const dir_shot *sh, char *out, size_t cap) {
    double dx = sh->cam_target[0] - sh->cam_pos[0], dy = sh->cam_target[1] - sh->cam_pos[1], dz = sh->cam_target[2] - sh->cam_pos[2];
    double dist = sqrt(dx * dx + dy * dy + dz * dz); char dur[48], ref[300];
    if (sh->has_duration) snprintf(dur, sizeof dur, "%.3f s", (double)sh->duration_us / 1e6); else snprintf(dur, sizeof dur, "duration unset");
    if (sh->has_script_ref) snprintf(ref, sizeof ref, "script anchor %s (rev %lld)", sh->sr_anchor, (long long)sh->sr_rev); else snprintf(ref, sizeof ref, "no script anchor");
    snprintf(out, cap, "shot %s: camera at (%.2f, %.2f, %.2f) m, height %.2f m, %.2f m to target, vertical FOV %.1f deg; %s; %s",
             sh->id, sh->cam_pos[0], sh->cam_pos[1], sh->cam_pos[2], sh->cam_pos[2], dist, sh->fov_deg, dur, ref);
}

static int op_shot_list(run_ctx *c, const bj_doc *d, const bj_node *in, char **out_json, char *msg, size_t mc) {
    static const char *const allowed[] = { "schema", "scene", NULL };
    dir_scene s; dir_buf b; int i, st, *idx = NULL;
    if (input_members(d, in, allowed, allowed, msg, mc) || input_schema(d, in, "blueberry.director_shot_list_request.v1", msg, mc)) return BBF_E_FORMAT;
    dir_scene_init(&s);
    progress(c, 0.1, "validate");
    if ((st = load_valid_scene(c, d, in, &s, msg, mc)) != BBF_OK) { dir_scene_free(&s); return st; }
    if ((st = stop_reason(c)) != BBF_OK) { dir_scene_free(&s); return st; }
    if (s.n_shots && !(idx = (int *)malloc(sizeof(int) * (size_t)s.n_shots))) { dir_scene_free(&s); return BBF_E_INTERNAL; }
    dir_scene_shot_order(&s, idx);
    dir_buf_init(&b);
    dir_buf_put(&b, "{\"schema\":\"blueberry.director_shot_list.v1\",\"scene_id\":"); dir_buf_jstr(&b, s.scene_id);
    dir_buf_printf(&b, ",\"revision\":%lld,\"shots\":[", (long long)s.revision);
    for (i = 0; i < s.n_shots; i++) {
        const dir_shot *sh = &s.shots[idx[i]]; char desc[700];
        if (i) dir_buf_put(&b, ",");
        dir_buf_put(&b, "{\"shot_id\":"); dir_buf_jstr(&b, sh->id);
        dir_buf_printf(&b, ",\"order\":%d,\"camera\":{\"pos\":[", sh->order);
        dir_buf_jnum(&b, sh->cam_pos[0]); dir_buf_put(&b, ","); dir_buf_jnum(&b, sh->cam_pos[1]); dir_buf_put(&b, ","); dir_buf_jnum(&b, sh->cam_pos[2]);
        dir_buf_put(&b, "],\"target\":[");
        dir_buf_jnum(&b, sh->cam_target[0]); dir_buf_put(&b, ","); dir_buf_jnum(&b, sh->cam_target[1]); dir_buf_put(&b, ","); dir_buf_jnum(&b, sh->cam_target[2]);
        dir_buf_put(&b, "],\"fov_deg\":"); dir_buf_jnum(&b, sh->fov_deg);
        shot_description(sh, desc, sizeof desc);
        dir_buf_put(&b, "},\"description\":"); dir_buf_jstr(&b, desc); dir_buf_put(&b, "}");
    }
    dir_buf_put(&b, "]}");
    free(idx); dir_scene_free(&s);
    *out_json = dir_buf_take(&b);
    progress(c, 1.0, "done");
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}

static int op_render_preview(run_ctx *c, const bj_doc *d, const bj_node *in, const char *const *paths, int npaths, char **out_json, char *msg, size_t mc) {
    static const char *const allowed[] = { "schema", "scene", "shot_id", "width", "height", "output", NULL };
    static const char *const out_allowed[] = { "kind", "display_name", "handle", NULL };
    const bj_node *e, *o; dir_scene s; dir_resolution r; dir_render_ctx rc; bb3d_frame f; int w, h, si, st, rr; dir_leases *ls = NULL;
    unsigned char *png = NULL; size_t plen = 0; char hex[65], hex2[65], handle[37], shot_id[49]; long long fsz;
    if (input_members(d, in, allowed, allowed, msg, mc) || input_schema(d, in, "blueberry.director_preview_request.v1", msg, mc)) return BBF_E_FORMAT;
    e = bj_get(d, in, "shot_id");
    if (e->type != BJ_STR || !dir_is_ident(e->str, 47)) { snprintf(msg, mc, "input.shot_id must match ^[a-z][a-z0-9_]{0,47}$"); return BBF_E_FORMAT; }
    snprintf(shot_id, sizeof shot_id, "%s", e->str);
    e = bj_get(d, in, "width");
    if (e->type != BJ_NUM || e->num != (double)(int)e->num || e->num < 16 || e->num > 8192) { snprintf(msg, mc, "input.width must be an integer in [16, 8192]"); return BBF_E_FORMAT; }
    w = (int)e->num;
    e = bj_get(d, in, "height");
    if (e->type != BJ_NUM || e->num != (double)(int)e->num || e->num < 16 || e->num > 8192) { snprintf(msg, mc, "input.height must be an integer in [16, 8192]"); return BBF_E_FORMAT; }
    h = (int)e->num;
    o = bj_get(d, in, "output");
    if (o->type != BJ_OBJ || input_members(d, o, out_allowed, out_allowed, msg, mc)) { if (!msg[0]) snprintf(msg, mc, "input.output must be an OutputRef"); return BBF_E_FORMAT; }
    if (!(e = bj_get(d, o, "kind")) || e->type != BJ_STR || strcmp(e->str, "local_file")) { snprintf(msg, mc, "output.kind must be local_file"); return BBF_E_FORMAT; }
    if (!(e = bj_get(d, o, "display_name")) || e->type != BJ_STR || !safe_file_name(e->str)) { snprintf(msg, mc, "output.display_name must be a safe file name (never a path)"); return BBF_E_FORMAT; }
    if (!(e = bj_get(d, o, "handle")) || e->type != BJ_STR || !dir_is_uuid(e->str) || !strcmp(e->str, NIL_UUID)) { snprintf(msg, mc, "output.handle must be a canonical UUID"); return BBF_E_FORMAT; }
    snprintf(handle, sizeof handle, "%s", e->str);
    if (npaths != 1 || !paths || !paths[0] || !paths[0][0]) { snprintf(msg, mc, "render_preview needs exactly one host-validated local path (output)"); return BBF_E_ARG; }
    dir_scene_init(&s);
    progress(c, 0.05, "validate");
    if ((st = load_valid_scene(c, d, in, &s, msg, mc)) != BBF_OK) { dir_scene_free(&s); return st; }
    if ((si = dir_scene_find_shot(&s, shot_id)) < 0) { snprintf(msg, mc, "shot '%s' not in scene", shot_id); dir_scene_free(&s); return BBF_E_NOT_FOUND; }
    if ((st = stop_reason(c)) != BBF_OK) { dir_scene_free(&s); return st; }
    progress(c, 0.15, "resolve assets");
    if ((st = resolve_assets(c, &s, &r, &ls, msg, mc)) != BBF_OK) { dir_scene_free(&s); return st; }
    /* OD-9 (owner decision, Amendment B): an explicitly pinned pack that is missing or different fails the render
     * truthfully (BBF_E_NOT_FOUND / BBF_E_VERIFY); placeholders are drawn only for unpinned content */
    if (c->m->mode != DIR_HOST_LEGACY && (st = dir_leases_pin_status(ls, &r, msg, mc)) != BBF_OK) {
        dir_resolution_free(&r); dir_leases_release(ls); dir_scene_free(&s); return st;
    }
    if (dir_render_build(&rc, &s, &r)) { dir_resolution_free(&r); dir_leases_release(ls); dir_scene_free(&s); snprintf(msg, mc, "scene too large for renderer"); return BBF_E_INTERNAL; }
    if ((st = dir_leases_read_status(ls, msg, mc)) != BBF_OK) goto done;   /* verified bytes only, never a silent fallback */
    if ((st = stop_reason(c)) != BBF_OK) goto done;
    progress(c, 0.3, "render");
    memset(&f, 0, sizeof f);
    /* F7: the request deadline is polled inside the rasteriser together with the cancel flags (same 8-instance /
     * strip granularity), so a long render stops within the cancel bound once deadline_ms has passed */
    rr = dir_render_shot_deadline(&rc, &s, si, w, h, 1, c->pg ? c->pg->cancel : NULL, &c->m->cancel_all_flag,
                                  c->deadline_ms > 0 ? c->t0 + (double)c->deadline_ms : 0, &f);
    if (rr == 1 || rr == 2 || (st = stop_reason(c)) != BBF_OK) {
        bb3d_frame_free(&f);
        if (st == BBF_OK) st = stop_reason(c);          /* cancel wins over timeout when both apply */
        if (st == BBF_OK) st = rr == 2 ? BBF_E_TIMEOUT : BBF_CANCELLED;
        goto done;
    }
    if (rr < 0) { bb3d_frame_free(&f); snprintf(msg, mc, "out of memory for %dx%d frame", w, h); st = BBF_E_INTERNAL; goto done; }
    if ((st = dir_leases_read_status(ls, msg, mc)) != BBF_OK) { bb3d_frame_free(&f); goto done; }   /* lazy model loads */
    progress(c, 0.8, "encode");
    rr = dir_png_encode(&f, &png, &plen);
    bb3d_frame_free(&f);
    if (rr) { st = BBF_E_INTERNAL; snprintf(msg, mc, "PNG encoding failed"); goto done; }
    if ((st = stop_reason(c)) != BBF_OK) goto done;
    bb3d_sha256(png, plen, hex);
    progress(c, 0.9, "write");
    if (bb3d_write_file(paths[0], png, plen)) { st = BBF_E_IO; snprintf(msg, mc, "could not write output (temporary name + rename)"); goto done; }
    fsz = bb3d_file_size(paths[0]);
    if (fsz != (long long)plen || bb3d_sha256_file(paths[0], hex2) || strcmp(hex, hex2)) { bb3d_remove(paths[0]); st = BBF_E_IO; snprintf(msg, mc, "output verification failed"); goto done; }
    {
        dir_buf b; dir_buf_init(&b);
        dir_buf_put(&b, "{\"schema\":\"blueberry.preview_result.v1\",\"output\":{\"handle\":"); dir_buf_jstr(&b, handle);
        dir_buf_printf(&b, ",\"sha256\":\"%s\",\"size\":%lld,\"media_type\":\"image/png\"},\"width\":%d,\"height\":%d", hex, fsz, w, h);
        /* IR-08 (feature preview_warnings, signed manifest): only toward a native contract 1.5.0 host, whose result
         * schema (operations 1.1.0) carries the member; legacy harness hosts keep the frozen 1.0.0 result shape */
        if (c->m->mode != DIR_HOST_LEGACY && r.n_placeholder) {
            int k, nw = 0;
            dir_buf_put(&b, ",\"warnings\":[");
            for (k = 0; k < r.n_objects && nw < 64; k++) if (r.kind[k] == DIR_ASSET_PLACEHOLDER)
                dir_buf_printf(&b, "%s{\"code\":\"placeholder_drawn\",\"ref\":\"/objects/%d/asset\"}", nw++ ? "," : "", k);
            dir_buf_put(&b, "]");
        }
        dir_buf_put(&b, "}");
        *out_json = dir_buf_take(&b);
        if (!*out_json) st = BBF_E_INTERNAL;
        if (r.n_placeholder) snprintf(msg, mc, "%d missing asset%s drawn as placeholder%s", r.n_placeholder, r.n_placeholder == 1 ? "" : "s", r.n_placeholder == 1 ? "" : "s");
    }
    progress(c, 1.0, "done");
done:
    free(png);
    dir_render_free(&rc); dir_resolution_free(&r); dir_leases_release(ls); dir_scene_free(&s);
    return st;
}

/* ------------------------------------------------------------------ bbf_engine_v1 */
static int run(bbf_module_inst *m, const char *request_json, const char *const *local_paths, int32_t local_path_count,
               const bbf_progress *pg, char **out_result_json, char *err, size_t errcap) {
    bj_doc d; bj_limits lim; const bj_node *root, *e, *in; req_ident id; run_ctx c; char msg[513]; char *output = NULL; int st = BBF_OK;
    static const char *const env_allowed[] = { "schema", "request_id", "capability", "operation", "input", "deadline_ms", NULL };
    const bj_node *mm; int i, op = -1;
    if (out_result_json) *out_result_json = NULL;
    if (err && errcap) err[0] = 0;
    if (!m || !request_json || !out_result_json || local_path_count < 0) { if (err && errcap) snprintf(err, errcap, "NULL argument"); return BBF_E_ARG; }
    atomic_add(&m->running, 1);
    memset(&id, 0, sizeof id); msg[0] = 0;
    memset(&d, 0, sizeof d);
    bj_default_limits(&lim); lim.max_bytes = DIR_JSON_MAX_BYTES; lim.max_string = 16384; lim.max_nodes = 1 << 20;
    if (bj_parse(&d, request_json, strlen(request_json), &lim)) {
        if (err && errcap) snprintf(err, errcap, "request is not valid JSON: %s", d.error);
        bj_free(&d); atomic_add(&m->running, -1); return BBF_E_FORMAT;
    }
    root = bj_root(&d);
    /* F6: the nil UUID is not a valid request_id (common.v1 Uuid: "not const 00000000-…"); refused like any
     * non-canonical id: BBF_E_FORMAT and no result, so a schema-invalid EngineResult is never produced */
    if (root->type != BJ_OBJ || !(e = bj_get(&d, root, "request_id")) || e->type != BJ_STR || !dir_is_uuid(e->str) || !strcmp(e->str, NIL_UUID)) {
        if (err && errcap) snprintf(err, errcap, "request has no canonical request_id");
        bj_free(&d); atomic_add(&m->running, -1); return BBF_E_FORMAT;
    }
    snprintf(id.request_id, sizeof id.request_id, "%s", e->str);
    if ((e = bj_get(&d, root, "operation")) != NULL && e->type == BJ_STR && dir_is_ident(e->str, 47)) { snprintf(id.operation, sizeof id.operation, "%s", e->str); id.have_op = 1; }
    memset(&c, 0, sizeof c); c.m = m; c.pg = pg; c.t0 = bb3d_now_ms();
    for (mm = root->first >= 0 ? bj_at(&d, root->first) : NULL; mm; mm = mm->next >= 0 ? bj_at(&d, mm->next) : NULL) {
        int ok = 0; for (i = 0; env_allowed[i]; i++) if (!strcmp(env_allowed[i], mm->key)) ok = 1;
        if (!ok) { snprintf(msg, sizeof msg, "request: member '%.64s' not allowed", mm->key); st = BBF_E_FORMAT; goto out; }
    }
    if (!(e = bj_get(&d, root, "schema")) || e->type != BJ_STR || strcmp(e->str, "blueberry.engine_request.v1")) { snprintf(msg, sizeof msg, "request.schema must be blueberry.engine_request.v1"); st = BBF_E_FORMAT; goto out; }
    if (!(e = bj_get(&d, root, "capability")) || e->type != BJ_STR) { snprintf(msg, sizeof msg, "request.capability missing"); st = BBF_E_FORMAT; goto out; }
    if (strcmp(e->str, BBF_CAP_DIRECTOR_V1)) { snprintf(msg, sizeof msg, "capability %.40s not provided by this module", e->str); st = BBF_E_UNSUPPORTED; goto out; }
    if (!id.have_op) { snprintf(msg, sizeof msg, "request.operation missing or malformed"); st = BBF_E_FORMAT; goto out; }
    for (i = 0; i < 3; i++) if (!strcmp(OPS[i], id.operation)) op = i;
    if (op < 0) { snprintf(msg, sizeof msg, "operation %.48s not supported by director@1", id.operation); st = BBF_E_UNSUPPORTED; goto out; }
    if (!(e = bj_get(&d, root, "deadline_ms"))) { snprintf(msg, sizeof msg, "request.deadline_ms missing"); st = BBF_E_FORMAT; goto out; }
    if (e->type == BJ_NUM) {
        if (e->num != (double)(int64_t)e->num || e->num < 1 || e->num > 86400000) { snprintf(msg, sizeof msg, "deadline_ms must be an integer in [1, 86400000] or null"); st = BBF_E_FORMAT; goto out; }
        c.deadline_ms = (int64_t)e->num;
    } else if (e->type != BJ_NULL) { snprintf(msg, sizeof msg, "deadline_ms must be an integer or null"); st = BBF_E_FORMAT; goto out; }
    if (!(in = bj_get(&d, root, "input")) || in->type != BJ_OBJ) { snprintf(msg, sizeof msg, "request.input must be an object"); st = BBF_E_FORMAT; goto out; }
    if ((st = stop_reason(&c)) != BBF_OK) goto out;
    if (op == 0) st = op_validate(&c, &d, in, &output, msg, sizeof msg);
    else if (op == 1) st = op_render_preview(&c, &d, in, local_paths, local_path_count, &output, msg, sizeof msg);
    else st = op_shot_list(&c, &d, in, &output, msg, sizeof msg);
    if (st == BBF_OK && (i = stop_reason(&c)) != BBF_OK && op != 1) { st = i; }   /* late cancel: discard (render already committed its file) */
out:
    if (st != BBF_OK) { free(output); output = NULL; }
    if (st == BBF_CANCELLED && !msg[0]) snprintf(msg, sizeof msg, "cancelled");
    if (st == BBF_E_TIMEOUT && !msg[0]) snprintf(msg, sizeof msg, "deadline_ms exceeded");
    /* native contract 1.5.0 host (bbf_host_engine_call): a cancelled or timed-out call returns its status and NO result
     * (a result there is an invalid result and quarantines the module); legacy harness hosts keep the 1.0.0 shape */
    if ((st == BBF_CANCELLED || st == BBF_E_TIMEOUT) && m->mode != DIR_HOST_LEGACY) {
        free(output); bj_free(&d);
        if (err && errcap) snprintf(err, errcap, "%s", msg);
        if (atomic_add(&m->running, -1) == 0) m->cancel_all_flag = 0;
        return st;
    }
    *out_result_json = make_result(&id, st, output, msg);
    free(output);
    bj_free(&d);
    if (*out_result_json) atomic_add(&g_outstanding_buffers, 1);
    if (err && errcap && st != BBF_OK) snprintf(err, errcap, "%s", msg);
    if (atomic_add(&m->running, -1) == 0) m->cancel_all_flag = 0;
    if (!*out_result_json) return BBF_E_INTERNAL;
    return st;
}

static int describe(bbf_module_inst *m, char **out_json) {
    if (!m || !out_json) return BBF_E_ARG;
    *out_json = make_manifest();
    if (*out_json) atomic_add(&g_outstanding_buffers, 1);
    return *out_json ? BBF_OK : BBF_E_INTERNAL;
}
/* producer-owned results: always released through this module; NULL is a no-op and is not counted */
static void free_mem(void *p) { if (!p) return; free(p); atomic_add(&g_outstanding_buffers, -1); }

static const bbf_engine_v1 DIRECTOR_TABLE = { BBF_INTEROP_ABI, (uint32_t)sizeof(bbf_engine_v1), describe, run, free_mem };

/* ------------------------------------------------------------------ module descriptor */
static int create(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t el) {
#if defined(DIR_TEST_HOOKS)
    {   const char *dg = getenv("BB_DIR_GPU_DIAG");   /* test-hook build only (never produced): F4 diagnosis switches */
        if (dg && strstr(dg, "reuse_precheck")) dir_gpu_diag_set(DIR_GPU_DIAG_REUSE_PRECHECK); }
#endif
    bbf_module_inst *m; char root[600];
    if (!out) return BBF_E_ARG;
    *out = NULL;
    /* F11: the host table follows the {abi,size} rule of bbf_module.h (abi = major: a different abi is a different,
     * incompatible layout; size covers at least the fields this module reads). A NULL host means "no host services"
     * (this engine needs none: log is optional, pack roots come from package_dir) and stays accepted. */
    if (host && (host->abi != BBF_MODULE_ABI || host->size < (uint32_t)(offsetof(bbf_host_api, path) + sizeof host->path))) {
        if (err && el) snprintf(err, el, "host table abi %u size %u not supported (module ABI %d)", (unsigned)host->abi, (unsigned)host->size, BBF_MODULE_ABI);
        return BBF_E_INCOMPATIBLE;
    }
    m = (bbf_module_inst *)calloc(1, sizeof *m);
    if (!m) { if (err && el) snprintf(err, el, "out of memory"); return BBF_E_INTERNAL; }
    m->host = host;
    snprintf(m->package_dir, sizeof m->package_dir, "%s", package_dir ? package_dir : "");
    m->cat = dir_catalog_create();
    if (!m->cat) { free(m); return BBF_E_INTERNAL; }
    if (host && host->size >= (uint32_t)BBF_HOST_API_V1_1_SIZE) {
        /* native contract 1.5.0: module_ctx/services are this load generation's own (host-owned, valid until destroy()
         * returns). Packs come only from asset leases; package_dir is this module's own payload and is never walked;
         * path(BBF_ROOT_PACKAGES) is not used (OD-10: NULL for signed engine modules). */
        m->src.svc = host->services; m->src.module_ctx = host->module_ctx;
        m->mode = dir_asset_src_usable(&m->src) ? DIR_HOST_SERVICES : DIR_HOST_NO_SERVICES;
    } else if (package_dir && package_dir[0]) {
        /* DIR_HOST_LEGACY (engineering harnesses of the accepted suites): development layouts <package_dir>/../.. and
         * <package_dir>/packs. The PH05-M02 F3 package-store scan is removed (CR-002 R-6/T5). */
        bb3d_join(root, sizeof root, package_dir, "../.."); dir_catalog_add_root(m->cat, root);
        bb3d_join(root, sizeof root, package_dir, "packs"); dir_catalog_add_root(m->cat, root);
    }
    if (host && host->log) host->log(1, DIR_MODULE_ID, m->mode == DIR_HOST_SERVICES ? "director engine created (CPU renderer; verified asset leases; GPU not used by director@1)" : "director engine created (CPU renderer; no host asset services; GPU not used by director@1)");
    *out = m;
    return BBF_OK;
}
static void destroy(bbf_module_inst *m) {
    if (!m) return;
    /* a Studio session left open is closed here (its leases are released before destroy() returns: Amendment A) */
    if (dir_view_open_sessions(m)) {
        if (m->host && m->host->log) m->host->log(2, DIR_MODULE_ID, "destroy() with open director_view sessions: closed (contract violation by the caller)");
        dir_view_close_all(m);
    }
    dir_view_release_runtime(m);    /* PH05-DS-I02: the generation's GPU runtime lease (the host unmaps it on its reaper) */
    dir_catalog_free(m->cat); free(m);
}
static const void *query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (cap && !strcmp(cap, BBF_CAP_DIRECTOR_V1)) return &DIRECTOR_TABLE;
#ifdef DIR_ADVERTISE_VIEW
    /* PH05-DS-I02: the ONE director_view@1 engineering switch (replaces PH05-M-GPU01 DIR_ENGINEERING_VIEW); admission candidate (CONTRACT_DELTA §9, contracts/proposals/director_view_v1): only a build
     * with -DDIR_ADVERTISE_VIEW=ON (bb.director >= 0.8.0 for the combined engine) hands out the Studio table; 0.6.0 is never rebuilt this way */
    if (cap && !strcmp(cap, BBF_CAP_DIRECTOR_VIEW_V1)) return dir_view_v1();
#endif
    return NULL;
}
/* PH05-M-GPU01: a GPU backend still referenced (open Studio GPU session, or an abandoned hung GPU thread that has not
 * returned) keeps the module loaded: its runtime lease and this module's thread code must outlive the backend call */
static int active_work(bbf_module_inst *m) { return m ? m->running + g_outstanding_buffers + dir_view_open_sessions(m) + dir_view_live_frames() + dir_gpu_backends_held() : 0; }
static void cancel_all(bbf_module_inst *m) { if (m && m->running) m->cancel_all_flag = 1; }
static void resources(bbf_module_inst *m, bbf_mod_resources *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->abi = 1; out->size = (uint32_t)sizeof *out;
    if (!m) return;
    out->worker_threads = dir_gpu_threads_alive();   /* only the optional GPU backend thread (Studio GPU sessions) */
    out->open_handles = m->running + g_outstanding_buffers + dir_view_open_sessions(m) + dir_view_live_frames() + dir_gpu_backends_held();
    out->bytes_reserved = 0;                 /* frames and scenes live only for the duration of a call */
    out->rendering = 0;                      /* never renders continuously */
}

static const bbf_module_desc DESC = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), DIR_MODULE_ID, DIR_ENGINE_VERSION, BBF_CORE_API_VERSION, BBF_CORE_API_VERSION,
    DIR_PROVIDES_LIST, "", create, destroy, query, active_work, cancel_all, resources
};

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &DESC : NULL; }

/* internal (static library) access for harnesses */
const bbf_module_desc *dir_engine_desc(void) { return &DESC; }
int dir_engine_add_pack_root(bbf_module_inst *m, const char *root) { return m ? dir_catalog_add_root(m->cat, root) : 0; }
const dir_catalog *dir_engine_catalog(bbf_module_inst *m) { return m ? m->cat : NULL; }
const char *dir_engine_build_info(void) { return DIR_BUILD_INFO; }
int dir_engine_host_mode(bbf_module_inst *m) { return m ? m->mode : DIR_HOST_LEGACY; }
const struct dir_asset_src *dir_engine_asset_src(bbf_module_inst *m) { return m && m->mode == DIR_HOST_SERVICES ? &m->src : NULL; }
const bbf_host_api *dir_engine_host(bbf_module_inst *m) { return m ? m->host : NULL; }
const char *dir_engine_manifest_json(void) { static char *s; if (!s) s = make_manifest(); return s ? s : ""; }
