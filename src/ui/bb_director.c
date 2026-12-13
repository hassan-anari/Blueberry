/* Director Studio model and host binding (PH05-DS-I01). See bb_director.h. */
#include "bb_director.h"
#include "bb_services.h"
#include "bb_content.h"
#include "bbf/bbf_interop.h"       /* director_view@1: native 1.6.0 (A1), section "native 1.6.0: director_view@1" */
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "../core/bbf_admission.h"             /* BB-CORE-RA01: shared heavy-job admission (internal) */
#include "../core/bbf_admission_estimates.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_ui.h"
#include <cui/cui.h>
#include <cJSON.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DS_MODULE "bb.director"
/* the optional GPU runtime the combined engine binds (exact version in its signed manifest, exact package-manifest digest
 * compiled into the canonical engine) and the install lock's archive pin (QA01 C5) */
#define DS_GPU_RT_ID "bb.director.gpu.r3d"
#define DS_GPU_RT_VERSION "0.7.0"
#define DS_GPU_RT_ARCHIVE_SHA256 "12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b"
#define DS_MAX_RENDER_W 1600
#define DS_MAX_RENDER_H 1100
#define DS_MAX_EDITS 16

static bb_ds g;
static int g_init;

/* ------------------------------------------------------------------ bound services */
static bbf_host *g_host;
static bbf_jobs *g_jobs;
static const bbf_director_view_v1 *V;
static bbf_module_inst *g_inst;
static int g_loads;                      /* module generation the table belongs to */
static int g_engine_checked;             /* engine resolved for this (pm, host) */
static uint64_t g_reg_seen;              /* PRV-008: registry revision the resolution reflects */
static uint64_t g_ctx_gen;
static int g_ctx_have;
static char g_ws[37], g_brand[37];

/* the open session and its source scene */
static bbf_director_session *g_sess;
static char *g_scene_json;               /* scene the session was opened from / last committed (owned) */
/* DS-06 failure atomicity: a scene the engine committed whose storage write (or pin) failed. The engine's session is
 * already at that revision, so the next Save stores exactly these bytes (no second engine commit, no revision gap)
 * unless the user edited after it; nothing is marked saved until the document entity is written. */
static char *g_pending;
static unsigned g_pending_edits;         /* g.edits_ok when g_pending was committed */
static unsigned g_commit_edits;          /* g.edits_ok when the commit job was queued */
#if defined(BBF_FAULT_INJECTION)
static int g_fail_next;                  /* fault injection (bb_ds_test_fail_next): BB_FAULT_INJECTION builds only */
static int g_fail_release;               /* the next pin release fails once (set with what = 4) */
#define FAIL_HIT(n) ((g_fail_next == (n) || ((n) == 3 && g_fail_next == 4)) ? (g_fail_next = 0, 1) : 0)
#define FAIL_RELEASE() (g_fail_release ? (g_fail_release = 0, 1) : 0)
#else                                    /* product builds: no hook state, the branches compile away */
#define FAIL_HIT(n) 0
#define FAIL_RELEASE() 0
#endif
/* pins a failed save could not release (observable, retried) */
static char g_orphan[BB_DS_MAX_PACK * 2][37];
static int g_norphan;
/* hidden-view cleanup */
static int g_shown_frame, g_hidden_parked;
static char g_resume_id[37];
static int q_park;
static int g_unload_when_idle;           /* hidden-view close: unload the idle engine (runtime + driver unmapped) */
static double g_last_refresh;
static int g_hidden_unloaded;           /* unloaded while hidden: resolve (load) again only when the page is shown */

/* requests queued on the UI thread, started one at a time */
static int q_close, q_open, q_vp, q_pv, q_commit, q_pick, q_install;
static int q_pick_x, q_pick_y;
/* PH05-DS-I03 (QA02-F4): the engine picks on the id buffer of its last CPU orbit render; a GPU frame leaves that buffer
 * as it was (in the worst case the 16 x 16 park render). A pick on a displayed GPU frame therefore first renders a CPU
 * orbit reference of the same view and size (not displayed, released at once), then picks on it. */
static int g_vp_gpu;                     /* the displayed viewport frame was rendered on the GPU */
static int g_pick_ref_done;
static uint64_t q_pick_seq;
/* PH05-DS-I04 (QA03-F4): picking corresponds to the frame the user SEES. Each displayed viewport frame carries the
 * camera, working-copy generation and size it was rendered from (g.vp_yaw/pitch/dist, g.vp_gen, g.vp_w/h). A click is
 * accepted only while that stamp equals the current camera, working copy and requested viewport size, with no edit
 * queued or running; it is re-checked when the pick job starts (an edit queued before it runs first) and the CPU
 * reference of a GPU frame renders the STAMPED camera at the STAMPED size. Anything else is refused (never re-targeted
 * at newer state); the next displayed frame makes picking available again. */
#if defined(BBF_FAULT_INJECTION)
static int g_pick_legacy;                /* negative control: PH05-DS-I03 rule (bb_ds_test_pick_legacy) */
static char g_pick_fake_id[72];          /* next pick result's object id (bb_ds_test_pick_result) */
#define PICK_LEGACY() g_pick_legacy
#else
#define PICK_LEGACY() 0
#endif
typedef struct ds_edit { char json[600]; int kind, index; double a[3], b[3], c; int en; int origin; } ds_edit;   /* origin: 0 user, 1 undo, 2 redo */
/* PH05-DS-I03 (DM5): undo / redo of accepted edits; each entry holds the state before and after one edit */
#define DS_UNDO_MAX 64
typedef struct ds_undo { ds_edit before, after; } ds_undo;
static ds_undo g_undo[DS_UNDO_MAX], g_redo[DS_UNDO_MAX];
static ds_edit q_edits[DS_MAX_EDITS];
static int q_nedits;
static char *q_open_scene;               /* scene JSON for the queued open (owned) */
static uint64_t g_seq;

/* the job in flight */
enum { J_NONE = 0, J_OPEN, J_RENDER, J_PICK, J_EDIT, J_COMMIT, J_CLOSE, J_INSTALL };
typedef struct ds_job {
    int op;
    bbf_job *j;
    bbf_director_session *s;
    char *in;                            /* owned input (scene / edit / base ref) */
    char view[256];
    int w, h, x, y, target, is_orbit, shot_index;
    uint64_t seq;
    int st;
    char *out;                           /* engine-owned output (free_mem) */
    char *info;                          /* frame_info of a render (amendment A1; free_mem) */
    bbf_video_frame f;
    char err[400];
    float yaw, pitch, dist;              /* orbit camera a viewport render was asked for (stamp of the frame) */
    uint64_t gen;                        /* working-copy generation it renders */
    volatile int cancel;
    ds_edit edit;
    char kit[1024];
    void *pm;
} ds_job;
static ds_job J;

/* RGBA copies of the textures' contents (tests read the viewport one) */
static uint8_t *g_vp_rgba;
static size_t g_vp_cap;

static void ds_init(void) {
    if (g_init) return;
    memset(&g, 0, sizeof g);
    g.selected = g.selected_shot = g.view_shot = -1;
    g.yaw = 35; g.pitch = 28; g.dist = 0;
    g_init = 1;
}
const bb_ds *bb_ds_get(void) { ds_init(); return &g; }

static void cpy(char *d, size_t cap, const char *s) { if (cap) { snprintf(d, cap, "%s", s ? s : ""); } }
static char *dup(const char *s) { size_t n = s ? strlen(s) + 1 : 1; char *d = (char *)malloc(n); if (d) memcpy(d, s ? s : "", n); return d; }
static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static double jn(const cJSON *o, const char *k, double def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : def; }
static int jv3(const cJSON *o, const char *k, double out[3]) {
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, k); int i;
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != 3) return -1;
    for (i = 0; i < 3; i++) { const cJSON *e = cJSON_GetArrayItem(a, i); if (!cJSON_IsNumber(e)) return -1; out[i] = e->valuedouble; }
    return 0;
}

const char *bb_ds_status_key(int st) {
    switch (st) {
    case BBF_OK: return "ds.st.ok";
    case BBF_E_NOT_FOUND: return "ds.st.not_found";
    case BBF_E_VERIFY: return "ds.st.verify";
    case BBF_E_UNAVAILABLE: return "ds.st.unavailable";
    case BBF_E_BUSY: return "ds.st.busy";
    case BBF_E_CONFLICT: return "ds.st.conflict";
    case BBF_E_FORMAT: return "ds.st.format";
    case BBF_E_ARG: return "ds.st.arg";
    case BBF_E_UNSUPPORTED: return "ds.st.unsupported";
    case BBF_CANCELLED: return "ds.st.cancelled";
    case BBF_E_STATE: return "ds.st.state";
    default: return "ds.st.other";
    }
}

/* ------------------------------------------------------------------ context */
static const bbf_ui_context *ctx(void) { return bb_services_context(); }
static bbf_pkgmgr *pm(void) { const bbf_ui_context *c = ctx(); return c ? c->pkgmgr : NULL; }
static int scope(bbf_scope *sc) {
    const bbf_ui_context *c = ctx();
    memset(sc, 0, sizeof *sc);
    if (!c || !c->workspace || !c->scope.brand_id[0]) return -1;
    *sc = c->scope;
    return 0;
}
static bbf_store *store(void) { const bbf_ui_context *c = ctx(); return c ? c->workspace : NULL; }

/* ------------------------------------------------------------------ pack identity (package manager, now) */
static int pack_sha(const char *dir, char out[65]) {
    char p[1200]; uint64_t n = 0;
    out[0] = 0;
    if (!dir || !dir[0]) return -1;
    snprintf(p, sizeof p, "%s/pack.json", dir);
    if (bbf_sha256_file(p, out, &n) == BBF_OK) return 0;
    snprintf(p, sizeof p, "%s/payload/pack.json", dir);
    return bbf_sha256_file(p, out, &n) == BBF_OK ? 0 : -1;
}
static void packs_refresh(void) {
    int i;
    for (i = 0; i < g.npack; i++) {
        bb_ds_pack *p = &g.pack[i];
        char ver[65] = "", dir[1024] = "", sha[65];
        p->installed_version[0] = 0;
        if (!pm()) { p->state = BB_PACK_UNKNOWN; continue; }
        if (bbf_pkg_active(pm(), p->id, ver, sizeof ver, dir, sizeof dir) != 1) { p->state = BB_PACK_NOT_INSTALLED; continue; }
        cpy(p->installed_version, sizeof p->installed_version, ver);
        if (strcmp(ver, p->version)) { p->state = BB_PACK_OTHER_VERSION; continue; }
        p->state = pack_sha(dir, sha) == 0 && !strcmp(sha, p->sha256) ? BB_PACK_OK : BB_PACK_MISMATCH;
    }
}

/* ------------------------------------------------------------------ scene mirror */
static void lights_default(double w, double d, double h) {
    static const double P[3][3] = { { -0.30, -0.35, 0.72 }, { 0.32, -0.30, 0.60 }, { 0.10, 0.40, 0.85 } };
    static const double I[3] = { 1.0, 0.45, 0.55 }, K[3] = { 5600, 5200, 4800 };
    int i;
    if (h <= 0) h = 3;
    for (i = 0; i < BB_DS_LIGHTS; i++) {
        g.light[i].pos[0] = P[i][0] * w; g.light[i].pos[1] = P[i][1] * d; g.light[i].pos[2] = P[i][2] * h;
        g.light[i].intensity = I[i]; g.light[i].cct = K[i]; g.light[i].enabled = 1; g.light[i].edited = 0;
    }
    g.lights_edited = 0;
}
static int mirror_load(const char *scene_json) {
    cJSON *s = scene_json ? cJSON_Parse(scene_json) : NULL, *a, *e, *room;
    const cJSON *t;
    if (!cJSON_IsObject(s)) { cJSON_Delete(s); return -1; }
    cpy(g.scene_id, sizeof g.scene_id, js(s, "scene_id"));
    cpy(g.content_id, sizeof g.content_id, js(s, "content_id"));
    g.scene_rev = (long long)jn(s, "revision", 0);
    t = cJSON_GetObjectItemCaseSensitive(s, "title");
    g.title[0] = 0;
    if (cJSON_IsObject(t)) cpy(g.title, sizeof g.title, js(t, "en") && js(t, "en")[0] ? js(t, "en") : js(t, "fa"));
    g.title_fa[0] = 0;
    if (cJSON_IsObject(t) && js(t, "fa") && js(t, "fa")[0]) cpy(g.title_fa, sizeof g.title_fa, js(t, "fa"));
    g.nobj = g.nshot = g.npack = 0;
    a = cJSON_GetObjectItemCaseSensitive(s, "objects");
    cJSON_ArrayForEach(e, a) {
        bb_ds_obj *o;
        if (g.nobj >= BB_DS_MAX_OBJ) break;
        o = &g.obj[g.nobj];
        memset(o, 0, sizeof *o);
        cpy(o->id, sizeof o->id, js(e, "id")); cpy(o->asset, sizeof o->asset, js(e, "asset"));
        jv3(e, "pos", o->pos); jv3(e, "rot", o->rot);
        g.nobj++;
    }
    a = cJSON_GetObjectItemCaseSensitive(s, "shots");
    cJSON_ArrayForEach(e, a) {
        const cJSON *cam = cJSON_GetObjectItemCaseSensitive(e, "camera");
        bb_ds_shot *h;
        if (g.nshot >= BB_DS_MAX_SHOT) break;
        h = &g.shot[g.nshot];
        memset(h, 0, sizeof *h);
        cpy(h->id, sizeof h->id, js(e, "id"));
        h->order = (int)jn(e, "order", g.nshot);
        if (cam) { jv3(cam, "pos", h->pos); jv3(cam, "target", h->target); h->fov = jn(cam, "fov_deg", 50); }
        g.nshot++;
    }
    a = cJSON_GetObjectItemCaseSensitive(s, "asset_packages");
    cJSON_ArrayForEach(e, a) {
        bb_ds_pack *p;
        if (g.npack >= BB_DS_MAX_PACK) break;
        p = &g.pack[g.npack];
        memset(p, 0, sizeof *p);
        cpy(p->id, sizeof p->id, js(e, "package_id")); cpy(p->version, sizeof p->version, js(e, "version"));
        cpy(p->sha256, sizeof p->sha256, js(e, "sha256"));
        g.npack++;
    }
    room = cJSON_GetObjectItemCaseSensitive(s, "room");
    lights_default(jn(room, "width", 6), jn(room, "depth", 5), jn(room, "height", 3));
    cJSON_Delete(s);
    packs_refresh();
    return 0;
}
static void mirror_clear(void) {
    g.scene_id[0] = g.content_id[0] = g.title[0] = g.title_fa[0] = 0;
    g.nobj = g.nshot = g.npack = 0;
    g.selected = g.selected_shot = g.view_shot = -1;
    g.dirty = g.lights_edited = 0;
    g.doc_rev = 0; g.doc_sha[0] = 0; g.scene_rev = 0;
    g.pv_shot[0] = 0;
    g.save_status = 0; g.saved_rev = 0; g.pins_status = 0; g.pins_added = 0;
}

/* ------------------------------------------------------------------ worker side */
static void report(void *u, double f, const char *stage) { (void)u; (void)f; (void)stage; }
static int install_kit(ds_job *jb) {
    char p[1200], *txt = NULL; size_t n = 0; cJSON *d, *rows, *r; bbf_error e; int st = BBF_OK, k;
    static const char *const order[] = { DS_MODULE, "bb.materials.core", "bb.assets.interior" };
    snprintf(p, sizeof p, "%s/packages.json", jb->kit);
    if (bbf_read_file(p, &txt, &n) != BBF_OK) { snprintf(jb->err, sizeof jb->err, "engineering kit not found (%.300s)", p); return BBF_E_NOT_FOUND; }
    d = cJSON_Parse(txt); bbf_free(txt);
    if (!cJSON_IsObject(d)) { cJSON_Delete(d); snprintf(jb->err, sizeof jb->err, "kit packages.json unreadable"); return BBF_E_FORMAT; }
    memset(&e, 0, sizeof e);
    /* TEST trust key of the engineering kit (only a test-trust build accepts it; production refuses: F-04) */
    st = bbf_pkg_trust_add((bbf_pkgmgr *)jb->pm, js(d, "test_key_id"), js(d, "test_public_key"), "native,asset", &e);
    if (st != BBF_OK && st != BBF_E_CONFLICT) { snprintf(jb->err, sizeof jb->err, "trust: %.300s", e.message); cJSON_Delete(d); return st; }
    st = BBF_OK;
    rows = cJSON_GetObjectItemCaseSensitive(d, "packages");
    for (k = 0; k < 3 && st == BBF_OK; k++) {
        cJSON_ArrayForEach(r, rows) {
            const char *id = js(r, "id"), *ver = js(r, "version");
            char have[65] = "";
            if (!id || strcmp(id, order[k])) continue;
            if (bbf_pkg_active((bbf_pkgmgr *)jb->pm, id, have, sizeof have, NULL, 0) == 1 && ver && !strcmp(have, ver)) continue;
            memset(&e, 0, sizeof e);
            st = bbf_pkg_import((bbf_pkgmgr *)jb->pm, jb->kit, id, ver, NULL, &e);
            if (st != BBF_OK) snprintf(jb->err, sizeof jb->err, "import %.40s %.20s: %.300s", id, ver ? ver : "?", e.message);
            break;
        }
    }
    /* PH05-DS-I02 (C5): the optional GPU runtime, only when the kit carries it AND its archive is the pinned accepted
     * identity (install lock: archive SHA-256 checked on the file before import); absent or different -> not installed,
     * the Studio renders on the CPU without prompting. Never a reverse dependency of the engine. */
    if (st == BBF_OK) {
        cJSON_ArrayForEach(r, rows) {
            const char *id = js(r, "id"), *ver = js(r, "version"), *arc = js(r, "archive");
            char have[65] = "", path[1300], sha[65] = ""; uint64_t nb = 0;
            if (!id || strcmp(id, DS_GPU_RT_ID) || !ver || !arc) continue;
            if (bbf_pkg_active((bbf_pkgmgr *)jb->pm, id, have, sizeof have, NULL, 0) == 1 && !strcmp(have, ver)) break;
            snprintf(path, sizeof path, "%s/%s", jb->kit, arc);
            if (strcmp(ver, DS_GPU_RT_VERSION) || bbf_sha256_file(path, sha, &nb) != BBF_OK || strcmp(sha, DS_GPU_RT_ARCHIVE_SHA256)) {
                snprintf(jb->err, sizeof jb->err, "optional GPU runtime %.40s %.20s not installed: not the pinned identity (%.16s)", id, ver, sha);
                break;
            }
            memset(&e, 0, sizeof e);
            if (bbf_pkg_import((bbf_pkgmgr *)jb->pm, jb->kit, id, ver, NULL, &e) != BBF_OK)
                snprintf(jb->err, sizeof jb->err, "optional GPU runtime not installed: %.300s", e.message);   /* optional: CPU */
            break;
        }
    }
    cJSON_Delete(d);
    return st;
}
static int job_fn(bbf_job *bj, void *arg) {
    ds_job *jb = (ds_job *)arg;
    bbf_progress pg;
    (void)bj;
    pg.user = jb; pg.report = report; pg.cancel = &jb->cancel;
    switch (jb->op) {
    case J_OPEN: jb->s = NULL; jb->st = V->open(g_inst, jb->in, &jb->s, jb->err, sizeof jb->err); break;
    case J_RENDER:
        memset(&jb->f, 0, sizeof jb->f); jb->f.abi = 1; jb->f.size = (uint32_t)sizeof jb->f;
        jb->st = V->render(jb->s, jb->view, jb->w, jb->h, BBF_PIX_BGRA8_PREMUL, &pg, &jb->f);
        jb->info = NULL;   /* the backend the engine REALLY used for this frame (same job: one thread per session) */
        if (jb->st == BBF_OK && V->size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE && V->frame_info) V->frame_info(jb->s, &jb->info);
        break;
    case J_PICK: jb->st = V->pick(jb->s, "{}", jb->x, jb->y, &jb->out); break;
    case J_EDIT: jb->st = V->edit(jb->s, jb->in, &jb->out); break;
    case J_COMMIT: jb->st = V->commit(jb->s, jb->in, &jb->out); break;
    case J_CLOSE: V->close(jb->s); jb->st = BBF_OK; break;
    case J_INSTALL: jb->st = install_kit(jb); break;
    default: jb->st = BBF_E_ARG;
    }
    return BBF_OK;
}
static int submit(int op, const char *title) {
    bbf_error e; memset(&e, 0, sizeof e);
    J.op = op; J.st = -999; J.out = NULL; J.err[0] = 0; J.cancel = 0;
    if (op == J_INSTALL) J.j = g_jobs ? bbf_job_submit(g_jobs, "director-studio", title, job_fn, &J, &e) : NULL;
    else if (op == J_OPEN) {
        /* BB-CORE-RA01 (RA-1): opening a scene creates the engine's heavy session (GPU backend when selected); it is
         * admitted against OS memory and every other in-flight heavy job BEFORE the engine is asked, and on success it
         * stays accounted as a retained session until close (complete J_CLOSE) or the module's hidden unload. Render,
         * pick, edit and commit run inside that session and stay light. Refusal: OPEN_FAILED with the admission
         * message, plus a Job Center row - never a silent queue. */
        bbf_adm_request aq;
        bbf_adm_ticket *tk = NULL;
        int why = 0;
        memset(&aq, 0, sizeof aq);
        aq.abi = 1; aq.size = (uint32_t)sizeof aq;
        aq.klass = "director";
        aq.mem_mib = BBF_ADM_EST_DIRECTOR_SESSION_MIB;
        aq.retain_module = DS_MODULE;
        aq.retain_key = BBF_ADM_KEY_DIRECTOR_SESSION;
        aq.refusal_title = title;
        J.j = bbf_adm_reserve(g_host, DS_MODULE, &aq, &tk, &why, &e) == BBF_OK
                  ? bbf_host_submit_admitted(g_host, &tk, title, job_fn, &J, &e) : NULL;   /* consumes tk */
    }
    else J.j = bbf_host_submit(g_host, DS_MODULE, title, job_fn, &J, &e);
    if (!J.j) {
        g.last_status = e.code ? e.code : BBF_E_STATE;
        cpy(g.err, sizeof g.err, e.message);
        free(J.in); J.in = NULL; J.op = J_NONE;
        return g.last_status;
    }
    g.busy = 1;
    return BBF_OK;
}

/* ------------------------------------------------------------------ frames -> UI texture (exactly-once release) */
/* B1 (PH05-DS-I02): the textures belong to ONE cui_ctx (g_tex_ui). A frame is DISPLAYED only when it is in a texture of
 * the live context. With no context (headless model use, or between windows) the frame is still released exactly once,
 * but it is counted as undisplayed, the viewport keeps no displayed size / sequence for it (nothing to pick on) and the
 * frame is requested again once a context is attached (g_need_vp / g_need_pv). */
static void *g_tex_ui;
static int g_need_vp, g_need_pv;
static unsigned char g_th_valid[BB_DS_MAX_SHOT];   /* shot strip thumbnail shows the current scene (0: render it) */
#define TH_INVALIDATE() memset(g_th_valid, 0, sizeof g_th_valid)
static void *g_poll_ui;                  /* the context of the current poll (NULL: hidden / headless): thumbnails only when shown */
#define DS_T_PICKREF 1000                /* render target of a CPU pick reference (thumbnails are 3 .. 3 + BB_DS_MAX_SHOT) */
#define DS_TH_W 108
#define DS_TH_H 192
static int take_frame(void *ui, bbf_video_frame *f, int target) {
    int w = f->width, h = f->height, y, x, shown = 0;
    size_t need = (size_t)w * (size_t)h * 4;
    uint8_t *dst = NULL;
    int usable = f->pixel_format == BBF_PIX_BGRA8_PREMUL && f->planes[0] && w > 0 && h > 0;
    g.frames_received++;
    if (ui && usable) {
        if (target == 0) {
            if (g_vp_cap < need) { free(g_vp_rgba); g_vp_rgba = (uint8_t *)malloc(need); g_vp_cap = g_vp_rgba ? need : 0; }
            dst = g_vp_rgba;
        } else dst = (uint8_t *)malloc(need);
    }
    if (dst) {
        for (y = 0; y < h; y++) {
            const uint8_t *s = f->planes[0] + (size_t)y * (size_t)f->strides[0];
            uint8_t *d = dst + (size_t)y * (size_t)w * 4;
            for (x = 0; x < w; x++, s += 4, d += 4) {   /* BGRA premultiplied -> straight RGBA */
                unsigned a = s[3];
                if (a == 255 || a == 0) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; }
                else { d[0] = (uint8_t)((s[2] * 255u + a / 2) / a); d[1] = (uint8_t)((s[1] * 255u + a / 2) / a); d[2] = (uint8_t)((s[0] * 255u + a / 2) / a); }
                d[3] = (uint8_t)a;
            }
        }
    }
    if (f->release) { f->release(f); g.frames_released++; }   /* exactly once, right after the copy (or at once: no context) */
    memset(f, 0, sizeof *f);
    if (dst) {
        cui_ctx *c = (cui_ctx *)ui;
        int ti = target >= 3 ? target - 3 : 0;
        uint64_t *tex = target == 0 ? &g.vp_tex : target == 1 ? &g.pv_tex : &g.th_tex[ti];
        int *tw = target == 0 ? &g.vp_w : target == 1 ? &g.pv_w : &g.th_w, *th = target == 0 ? &g.vp_h : target == 1 ? &g.pv_h : &g.th_h;
        if (*tex && (*tw != w || *th != h)) { cui_image_destroy(c, (cui_texture)*tex); *tex = 0; }
        if (!*tex) *tex = (uint64_t)cui_image_create(c, w, h, dst);
        else cui_image_update(c, (cui_texture)*tex, 0, 0, w, h, dst, w * 4);
        shown = *tex != 0;
        if (shown) { g_tex_ui = ui; cui_request_redraw(c); }
        if (target != 0) free(dst);
    }
    if (shown) {
        g.frames_displayed++;
        if (target == 0) { g.vp_w = w; g.vp_h = h; g_need_vp = 0; } else if (target == 1) { g.pv_w = w; g.pv_h = h; g_need_pv = 0; }
        else { g.th_w = w; g.th_h = h; g.thumbs_rendered++; if (target - 3 < BB_DS_MAX_SHOT) g_th_valid[target - 3] = 1; }
    } else {
        g.frames_undisplayed++;
        if (target == 0) { g.vp_w = g.vp_h = 0; g.vp_seq = 0; g.vp_is_orbit = 0; g_need_vp = 1; }
        else if (target == 1) { g.pv_w = g.pv_h = 0; g_need_pv = 1; }
        else if (target - 3 < BB_DS_MAX_SHOT) g_th_valid[target - 3] = 0;
    }
    return shown;
}
/* the UI context the Studio draws into changed (first window, a window replacing the headless shell, a reopened window):
 * textures of another context are never used again (they are not destroyed here: their context may be gone already);
 * the session's frames are requested for the new context */
static void retired_flush(int destroy);   /* PRV-R08 */
static void attach_ui(void *ui) {
    if (!ui || ui == g_tex_ui) return;
    g.ctx_attaches++;
    retired_flush(0);
    g.vp_tex = g.pv_tex = 0; memset(g.th_tex, 0, sizeof g.th_tex);
    g.vp_w = g.vp_h = g.pv_w = g.pv_h = 0; g.vp_seq = 0; g.vp_is_orbit = 0;
    g_tex_ui = ui;
    if (g_sess || g.state == BB_DS_OPENING) { q_vp = 1; if (g.pv_shot[0] || g_need_pv) q_pv = 1; TH_INVALIDATE(); }
    g_need_vp = g_need_pv = 0;
}

/* ------------------------------------------------------------------ storage (admitted document entity) */
static char *doc_data(const char *scene_json, const char *content_id) {
    cJSON *d = cJSON_CreateObject(), *body = cJSON_Parse(scene_json);
    char *t, *r;
    if (!d || !body) { cJSON_Delete(d); cJSON_Delete(body); return NULL; }
    cJSON_AddStringToObject(d, "content_id", content_id);
    cJSON_AddStringToObject(d, "doc_kind", "director_scene");
    cJSON_AddStringToObject(d, "schema", "blueberry.director_scene.v1");
    cJSON_AddNullToObject(d, "title");
    cJSON_AddItemToObject(d, "body", body);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = t ? dup(t) : NULL;
    cJSON_free(t);
    return r;
}
/* the stored head of a scene document: rev, sha and the body as JSON text (owned) */
static int doc_head(const char *id, long long *rev, char sha[65], char **body, char content_id[37], bbf_error *e) {
    bbf_scope sc; char *j; cJSON *o, *d;
    *rev = 0; sha[0] = 0; if (body) *body = NULL; if (content_id) content_id[0] = 0;
    if (scope(&sc)) return bbf_err(e, BBF_E_UNAVAILABLE, "studio", "no open workspace");
    j = bbf_entity_get_json(store(), &sc, "document", id, e);
    if (!j) return e && e->code ? e->code : BBF_E_NOT_FOUND;
    o = cJSON_Parse(j); bbf_free(j);
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); return bbf_err(e, BBF_E_FORMAT, "studio", "unreadable document"); }
    if (cJSON_GetObjectItemCaseSensitive(o, "deleted_at") && !cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(o, "deleted_at"))) { cJSON_Delete(o); return bbf_err(e, BBF_E_NOT_FOUND, "studio", "scene deleted"); }
    *rev = (long long)jn(o, "rev", 0); cpy(sha, 65, js(o, "sha256"));
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!cJSON_IsObject(d) || !js(d, "doc_kind") || strcmp(js(d, "doc_kind"), "director_scene")) { cJSON_Delete(o); return bbf_err(e, BBF_E_FORMAT, "studio", "not a director scene document"); }
    if (content_id) cpy(content_id, 37, js(d, "content_id"));
    if (body) {
        char *t = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(d, "body"));
        *body = t ? dup(t) : NULL; cJSON_free(t);
    }
    cJSON_Delete(o);
    return BBF_OK;
}
int bb_ds_refresh_scenes(void) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a, *o;
    ds_init();
    g.nscenes = 0;
    memset(&e, 0, sizeof e);
    if (scope(&sc)) return g.scenes_status = BBF_E_UNAVAILABLE;
    j = bbf_entity_list_json(store(), &sc, "document", 0, &e);
    if (!j) return g.scenes_status = e.code ? e.code : BBF_E_DB;
    a = cJSON_Parse(j); bbf_free(j);
    cJSON_ArrayForEach(o, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b, *t;
        bb_ds_scene_row *r;
        if (g.nscenes >= BB_DS_MAX_SCENES) break;
        if (!cJSON_IsObject(d) || !js(d, "doc_kind") || strcmp(js(d, "doc_kind"), "director_scene")) continue;
        r = &g.scenes[g.nscenes];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, js(o, "id")); cpy(r->sha256, sizeof r->sha256, js(o, "sha256"));
        cpy(r->content_id, sizeof r->content_id, js(d, "content_id"));
        r->rev = (long long)jn(o, "rev", 0);
        b = cJSON_GetObjectItemCaseSensitive(d, "body");
        r->scene_rev = (long long)jn(b, "revision", 0);
        t = cJSON_GetObjectItemCaseSensitive(b, "title");
        if (cJSON_IsObject(t)) cpy(r->title, sizeof r->title, js(t, "en") && js(t, "en")[0] ? js(t, "en") : js(t, "fa"));
        g.nscenes++;
    }
    cJSON_Delete(a);
    return g.scenes_status = BBF_OK;
}
/* verified pins (bbf_pin_add_verified) of the scene's packs for its content item; existing live pins are kept */
static int pin_packs(char added[][37], int cap, int *nadded) {
    bbf_scope sc; bbf_error e; char *j; cJSON *a = NULL, *o; int i, st = BBF_OK;
    g.pins_added = 0; *nadded = 0;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    if (FAIL_HIT(2)) { cpy(g.err, sizeof g.err, "test: pin refused"); return BBF_E_STATE; }
    memset(&e, 0, sizeof e);
    j = bbf_pin_list_json(store(), &sc, &e);
    if (j) { a = cJSON_Parse(j); bbf_free(j); }
    for (i = 0; i < g.npack; i++) {
        int have = 0; char pin[37];
        cJSON_ArrayForEach(o, a) {
            const cJSON *rel = cJSON_GetObjectItemCaseSensitive(o, "released_ms");
            if (js(o, "holder_kind") && !strcmp(js(o, "holder_kind"), "content") && js(o, "holder_id") && !strcmp(js(o, "holder_id"), g.content_id) &&
                js(o, "package_id") && !strcmp(js(o, "package_id"), g.pack[i].id) && js(o, "version") && !strcmp(js(o, "version"), g.pack[i].version) &&
                (!rel || cJSON_IsNull(rel))) have = 1;
        }
        if (have) continue;
        memset(&e, 0, sizeof e);
        if (*nadded >= 1 && FAIL_HIT(3)) { st = BBF_E_STATE; cpy(g.err, sizeof g.err, "test: second pin refused (partial pin acquisition)"); break; }
        if (bbf_pin_add_verified(store(), &sc, "content", g.content_id, g.pack[i].id, g.pack[i].version, pin, &e) == BBF_OK) {
            g.pins_added++;
            if (*nadded < cap) cpy(added[(*nadded)++], 37, pin);
        } else { st = e.code ? e.code : BBF_E_STATE; cpy(g.err, sizeof g.err, e.message); break; }
    }
    cJSON_Delete(a);
    return st;
}
/* the committed scene -> the document entity against the exact base the session was opened from */
/* PH05-DS-I03 (QA02-F3): the Content Domain stage of the scene's content item, read through the content service */
static void content_stage_read(char out[24]) {
    const bb_content_service *cs = bb_content_svc(); bbf_error e; char *j; bb_cnt_row r;
    out[0] = 0;
    if (!g.content_id[0] || !cs || !cs->available) return;
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_get_json(cs, g.content_id, &e))) return;
    memset(&r, 0, sizeof r);
    if (bb_cnt_parse(j, &r) == 0) cpy(out, 24, r.stage);
    bbf_free(j);
}
static void content_stage_refresh(void) { content_stage_read(g.content_stage); }
/* the policy reason a refused write names ("publication_active: ..."); "" when none */
static void policy_reason(const char *msg, char out[48]) {
    static const char *const known[] = { "publication_active", "published_content_protected" };
    size_t i;
    out[0] = 0;
    for (i = 0; msg && i < sizeof known / sizeof known[0]; i++) if (strstr(msg, known[i])) { cpy(out, 48, known[i]); return; }
}
static int persist(const char *scene_json) {
    bbf_scope sc; bbf_error e; bbf_rev_ref ref; char op[37], outid[37], *data;
    int st;
    memset(&e, 0, sizeof e);
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    if (!(data = doc_data(scene_json, g.content_id))) return BBF_E_FORMAT;
    if (FAIL_HIT(1)) { free(data); cpy(g.err, sizeof g.err, "test: storage write failed"); return BBF_E_IO; }
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    if (g.doc_rev == 0) st = bbf_entity_create(store(), &sc, "document", g.scene_id, data, outid, &ref, op, &e);
    else st = bbf_entity_update(store(), &sc, "document", g.scene_id, g.doc_rev, g.doc_sha, data, &ref, op, &e);
    free(data);
    if (st != BBF_OK) { cpy(g.err, sizeof g.err, e.message); policy_reason(e.message, g.save_reason); return st; }
    g.doc_rev = ref.rev; cpy(g.doc_sha, sizeof g.doc_sha, ref.sha256);
    g.saved_rev = ref.rev;
    return BBF_OK;
}

/* the pending committed scene -> verified pins first, then the document entity. Either both hold or nothing new does:
 * a pin added by this attempt is released again when the write fails, and a failed pin writes nothing. */
/* releases pins this Studio added; a pin that cannot be released is kept as an orphan (observable: pin_cleanup_pending /
 * pin_cleanup_status / pin_cleanup_failures) and retried on the next save, on close and by bb_ds_retry_pin_cleanup() */
static int release_one(const char *id) {
    bbf_scope sc; bbf_error e;
    if (scope(&sc)) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    if (FAIL_RELEASE()) return BBF_E_IO;
    if (bbf_pin_release(store(), &sc, id, &e) != BBF_OK) return e.code ? e.code : BBF_E_STATE;
    return BBF_OK;
}
static int release_pins(char ids[][37], int n) {
    int i, st = BBF_OK, r;
    for (i = 0; i < n; i++) {
        if ((r = release_one(ids[i])) == BBF_OK) continue;
        st = r; g.pin_cleanup_failures++;
        if (g_norphan < (int)(sizeof g_orphan / sizeof g_orphan[0])) cpy(g_orphan[g_norphan++], 37, ids[i]);
    }
    g.pin_cleanup_pending = g_norphan; if (st != BBF_OK) g.pin_cleanup_status = st;
    return st;
}
int bb_ds_retry_pin_cleanup(void) {
    int i, k = 0, st = BBF_OK, r;
    ds_init();
    if (!g_norphan) { g.pin_cleanup_pending = 0; return BBF_OK; }
    g.pin_cleanup_retries++;
    for (i = 0; i < g_norphan; i++) {
        if ((r = release_one(g_orphan[i])) == BBF_OK) continue;
        st = r; if (k != i) cpy(g_orphan[k], 37, g_orphan[i]); k++;
    }
    g_norphan = k; g.pin_cleanup_pending = k; g.pin_cleanup_status = st;
    return st;
}
static int save_pending(void) {
    char added[BB_DS_MAX_PACK][37]; int nadded = 0, st;
    char stage0[24];
    if (!g_pending) return BBF_E_STATE;
    g.saves++;
    g.save_demoted = 0; g.save_reason[0] = 0;
    content_stage_read(stage0);   /* QA02-F3: to tell the user when this save demoted approved content */
    if (g_norphan) bb_ds_retry_pin_cleanup();
    st = pin_packs(added, BB_DS_MAX_PACK, &nadded);
    g.pins_status = st;
    if (st != BBF_OK) { release_pins(added, nadded); g.pins_added = 0; return g.save_status = st; }
    st = persist(g_pending);
    if (st != BBF_OK) {
        release_pins(added, nadded); g.pins_added = 0;
        if (st == BBF_E_CONFLICT) g.conflicts++;
        content_stage_refresh();
        return g.save_status = st;
    }
    free(g_scene_json); g_scene_json = g_pending; g_pending = NULL;
    content_stage_refresh();
    g.save_demoted = !strcmp(stage0, "approved") && strcmp(g.content_stage, "approved") != 0;
    if (g.edits_ok == g_pending_edits) g.dirty = 0;       /* edits accepted after the commit stay unsaved */
    bb_ds_refresh_scenes();
    return g.save_status = BBF_OK;
}

/* ------------------------------------------------------------------ completion of the finished job (UI thread) */
static void apply_edit(const ds_edit *ed) {
    int i;
    if (ed->kind == 1 && ed->index >= 0 && ed->index < g.nobj) {
        for (i = 0; i < 3; i++) { g.obj[ed->index].pos[i] = ed->a[i]; g.obj[ed->index].rot[i] = ed->b[i]; }
        g.dirty = 1;
    } else if (ed->kind == 2 && ed->index >= 0 && ed->index < g.nshot) {
        for (i = 0; i < 3; i++) { g.shot[ed->index].pos[i] = ed->a[i]; g.shot[ed->index].target[i] = ed->b[i]; }
        g.shot[ed->index].fov = ed->c;
        g.dirty = 1;
    } else if (ed->kind == 3 && ed->index >= 0 && ed->index < BB_DS_LIGHTS) {
        for (i = 0; i < 3; i++) g.light[ed->index].pos[i] = ed->a[i];
        g.light[ed->index].intensity = ed->b[0]; g.light[ed->index].cct = ed->b[1]; g.light[ed->index].enabled = ed->en;
        g.light[ed->index].edited = 1; g.lights_edited = 1;   /* session-only (DS-08): never marked saved */
    }
}
static void jesc(char *out, size_t cap, const char *s);
/* PH05-DS-I03 (DM5): an edit that restores what `ed` is about to change (same kind and target, values as they are now) */
static void capture_state(const ds_edit *ed, ds_edit *out) {
    char id[96]; int i = ed->index;
    memset(out, 0, sizeof *out);
    out->kind = ed->kind; out->index = i;
    if (ed->kind == 1 && i >= 0 && i < g.nobj) {
        memcpy(out->a, g.obj[i].pos, sizeof out->a); memcpy(out->b, g.obj[i].rot, sizeof out->b);
        jesc(id, sizeof id, g.obj[i].id);
        snprintf(out->json, sizeof out->json, "{\"op\":\"move_object\",\"object_id\":\"%s\",\"pos\":[%.9g,%.9g,%.9g],\"rot\":[%.9g,%.9g,%.9g]}",
                 id, out->a[0], out->a[1], out->a[2], out->b[0], out->b[1], out->b[2]);
    } else if (ed->kind == 2 && i >= 0 && i < g.nshot) {
        memcpy(out->a, g.shot[i].pos, sizeof out->a); memcpy(out->b, g.shot[i].target, sizeof out->b); out->c = g.shot[i].fov;
        jesc(id, sizeof id, g.shot[i].id);
        snprintf(out->json, sizeof out->json, "{\"op\":\"set_shot_camera\",\"shot_id\":\"%s\",\"pos\":[%.9g,%.9g,%.9g],\"target\":[%.9g,%.9g,%.9g],\"fov_deg\":%.9g}",
                 id, out->a[0], out->a[1], out->a[2], out->b[0], out->b[1], out->b[2], out->c);
    } else if (ed->kind == 3 && i >= 0 && i < BB_DS_LIGHTS) {
        memcpy(out->a, g.light[i].pos, sizeof out->a); out->b[0] = g.light[i].intensity; out->b[1] = g.light[i].cct; out->en = g.light[i].enabled;
        snprintf(out->json, sizeof out->json, "{\"op\":\"set_light\",\"index\":%d,\"pos\":[%.9g,%.9g,%.9g],\"intensity\":%.9g,\"color_temp_k\":%.9g,\"enabled\":%s}",
                 i, out->a[0], out->a[1], out->a[2], out->b[0], out->b[1], out->en ? "true" : "false");
    }
}
static ds_undo g_ur_inflight;            /* the undo / redo entry whose edit is queued or running */
static int g_ur_busy;                    /* 1 undo, 2 redo in flight */
static void undo_record(const ds_edit *before, const ds_edit *after) {
    ds_undo u;
    if (after->origin == 1 || after->origin == 2) {   /* the entry moves to the other stack (undone -> redoable, redone -> undoable) */
        if (after->origin == 1) { if (g.redo_n < DS_UNDO_MAX) g_redo[g.redo_n++] = g_ur_inflight; g.undos++; }
        else { if (g.undo_n < DS_UNDO_MAX) g_undo[g.undo_n++] = g_ur_inflight; g.redos++; }
        g_ur_busy = 0;
        return;
    }
    if (!before->json[0]) return;
    u.before = *before; u.after = *after;
    g.redo_n = 0;                /* a new edit ends the redo branch */
    if (g.undo_n == DS_UNDO_MAX) { memmove(&g_undo[0], &g_undo[1], sizeof g_undo[0] * (DS_UNDO_MAX - 1)); g.undo_n--; }
    g_undo[g.undo_n++] = u;
}
static void undo_refused(const ds_edit *ed) {   /* the engine refused an undo / redo edit: the entry goes back unchanged */
    if (ed->origin == 1 && g.undo_n < DS_UNDO_MAX) g_undo[g.undo_n++] = g_ur_inflight;
    else if (ed->origin == 2 && g.redo_n < DS_UNDO_MAX) g_redo[g.redo_n++] = g_ur_inflight;
    if (ed->origin) g_ur_busy = 0;
}
static void undo_clear(void) { g.undo_n = g.redo_n = 0; g_ur_busy = 0; }
static void complete(void *ui) {
    int op = J.op;
    g.busy = 0; g.busy_what = NULL;
    switch (op) {
    case J_OPEN:
        g.opens++;
        if (J.st == BBF_OK && J.s) {
            g_sess = J.s;
            g.scene_gen++;
            g.state = BB_DS_READY;
            g.open_status = BBF_OK;
            q_vp = 1; TH_INVALIDATE();
            content_stage_refresh();
        } else {
            g.state = BB_DS_OPEN_FAILED;
            g.open_status = J.st;
            cpy(g.err, sizeof g.err, J.err);
            packs_refresh();
        }
        break;
    case J_RENDER:
        g.renders++;
        g.last_status = J.st;
        if (J.info) {
            cJSON *o = cJSON_Parse(J.info);
            if (o && J.target == 0) {
                const char *be = js(o, "backend");
                g.backend_used = be && !strcmp(be, "gpu") ? 2 : 1;
                if (g.backend_used == 2) g.gpu_frames++; else g.cpu_frames++;
                g.gpu_status = (int)jn(o, "status", 0); g.gpu_budget_ms = (int)jn(o, "budget_ms", 0);
                cpy(g.gpu_reason, sizeof g.gpu_reason, js(o, "reason"));
            }
            cJSON_Delete(o);
            V->free_mem(J.info); J.info = NULL;
        }
        if (J.target == DS_T_PICKREF) {   /* CPU pick reference for a GPU frame: never displayed */
            if (J.f.release) { J.f.release(&J.f); g.frames_released++; }
            if (J.st == BBF_OK) { g.frames_received++; g.frames_undisplayed++; g_pick_ref_done = 1; g.pick_refs++; }
            else { q_pick = 0; g_pick_ref_done = 0; }
            memset(&J.f, 0, sizeof J.f);
        } else if (J.st == BBF_OK && J.target == 2) {   /* hidden-view park: the CPU frame only closed the GPU renderer */
            if (J.f.release) { J.f.release(&J.f); g.frames_released++; }
            g.frames_received++; g.frames_undisplayed++;
            memset(&J.f, 0, sizeof J.f);
            /* QA02-F4: the park render is the engine's newest orbit view (16 x 16), not the displayed frame: no pick on the
             * displayed frame until a viewport frame rendered after the resume is displayed */
            g.pick_guard = 1; g.orbit_seq = 0;
        } else if (J.st == BBF_OK) {
            int shown = take_frame(ui, &J.f, J.target);
            if (J.target == 0) {
                if (J.is_orbit) g.orbit_seq = J.seq;
                if (shown) {   /* only a displayed frame can be picked: stamp it with what it shows */
                    g.vp_seq = J.seq; g.vp_is_orbit = J.is_orbit; g_vp_gpu = g.backend_used == 2; if (J.is_orbit) g.pick_guard = 0;
                    g.vp_yaw = J.yaw; g.vp_pitch = J.pitch; g.vp_dist = J.dist; g.vp_gen = J.gen;
                }
            } else if (J.target == 1) cpy(g.pv_shot, sizeof g.pv_shot, J.shot_index >= 0 && J.shot_index < g.nshot ? g.shot[J.shot_index].id : "");
        } else {
            if (J.f.release) { J.f.release(&J.f); g.frames_released++; }
            if (J.st == BBF_E_NOT_FOUND || J.st == BBF_E_VERIFY) { g.open_status = J.st; packs_refresh(); }
            if (J.target >= 3 && J.target - 3 < BB_DS_MAX_SHOT) g_th_valid[J.target - 3] = 1;   /* not retried: the tile keeps its placeholder */
        }
        break;
    case J_PICK:
        g.picks++;
        g.last_status = J.st;
        if (J.st == BBF_OK && J.out) {
            cJSON *o = cJSON_Parse(J.out);
            const char *id = js(o, "object_id");
            int i, hit = -1;
#if defined(BBF_FAULT_INJECTION)
            char fake[72];
            if (g_pick_fake_id[0]) { cpy(fake, sizeof fake, g_pick_fake_id); g_pick_fake_id[0] = 0; id = fake; }
#endif
            for (i = 0; id && i < g.nobj; i++) if (!strcmp(g.obj[i].id, id)) hit = i;
            if (PICK_LEGACY()) g.selected = hit;
            else if (id && hit < 0) { g.picks_refused_stale_object++; g.last_status = BBF_E_STATE; }   /* QA03-F4: an identity the working copy does not have selects nothing */
            else if (g.vp_gen != g.scene_gen) { g.picks_refused_stale_frame++; g.last_status = BBF_E_STATE; }
            else g.selected = hit;   /* an object of the displayed frame, or empty background (clears the selection) */
            cJSON_Delete(o);
        }
        break;
    case J_EDIT:
        g.last_status = J.st;
        if (J.st == BBF_OK) {
            ds_edit before;
            g.edits_ok++;
            capture_state(&J.edit, &before);   /* the working copy before this edit (jobs run one at a time) */
            apply_edit(&J.edit);
            g.scene_gen++;                     /* QA03-F4: the displayed frame no longer shows the working copy */
            undo_record(&before, &J.edit);
            q_vp = 1; TH_INVALIDATE();
            if (g.pv_shot[0]) q_pv = 1;
        } else { g.edits_refused++; undo_refused(&J.edit); }
        break;
    case J_COMMIT:
        g.last_status = J.st;
        if (J.st == BBF_OK && J.out) {
            /* the engine's session is now at this revision whatever storage does next */
            {   cJSON *o = cJSON_Parse(J.out); g.scene_rev = (long long)jn(o, "revision", g.scene_rev); cJSON_Delete(o); }
            free(g_pending); g_pending = dup(J.out); g_pending_edits = g_commit_edits;
            save_pending();
        } else {
            g.save_status = J.st;
            if (J.st == BBF_E_CONFLICT) g.conflicts++;
        }
        break;
    case J_CLOSE:
        g.closes++;
        g_sess = NULL;
        bbf_adm_retain_release(g_host, DS_MODULE, BBF_ADM_KEY_DIRECTOR_SESSION);   /* BB-CORE-RA01: session released */
        break;
    case J_INSTALL:
        g.install_running = 0;
        g.install_status = J.st;
        if (J.st != BBF_OK) cpy(g.err, sizeof g.err, J.err);
        g_engine_checked = 0;
        bb_pkg_notify_changed("director-kit");   /* PRV-008: the central list and every feature re-read the registry */
        break;
    }
    if (J.out) { if (V && op != J_INSTALL) V->free_mem(J.out); J.out = NULL; }
    free(J.in); J.in = NULL;
    bbf_job_release(J.j); J.j = NULL; J.op = J_NONE;
}

/* ------------------------------------------------------------------ engineering kit (test-trust configuration only) */
static void kit_dir(char *out, size_t cap) {
    const char *env = getenv("BB_ENG_DIRECTOR_KIT");
    if (env && env[0]) cpy(out, cap, env);
    else snprintf(out, cap, "%s/engineering/director", bbf_exe_dir() ? bbf_exe_dir() : ".");
}
/* the engineering kit's TEST signing key is not persisted by a test-trust package manager: it is added again in every
 * run before the host (re)verifies the installed engine at activation. A production build refuses it (F-04). */
static void eng_trust(void) {
#if defined(BB_ENG_DIRECTOR_STUDIO)
    char k[1024], p[1200], *txt = NULL; size_t n = 0; cJSON *d; bbf_error e;
    if (!pm()) return;
    kit_dir(k, sizeof k);
    snprintf(p, sizeof p, "%s/packages.json", k);
    if (bbf_read_file(p, &txt, &n) != BBF_OK) return;
    d = cJSON_Parse(txt); bbf_free(txt);
    memset(&e, 0, sizeof e);
    if (js(d, "test_key_id") && js(d, "test_public_key")) bbf_pkg_trust_add(pm(), js(d, "test_key_id"), js(d, "test_public_key"), "native,asset", &e);
    cJSON_Delete(d);
#endif
}

/* ------------------------------------------------------------------ engine resolution (UI thread) */
static void engine_resolve(void) {
    bbf_error e; bbf_mod_info mi; char ver[64] = "";
    memset(&e, 0, sizeof e);
    if (!g_host || !pm()) { g.state = BB_DS_NO_HOST; return; }
    eng_trust();
    if (bbf_pkg_active(pm(), DS_MODULE, ver, sizeof ver, NULL, 0) != 1) { g.state = BB_DS_NOT_INSTALLED; V = NULL; return; }
    cpy(g.engine_version, sizeof g.engine_version, ver);
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(g_host, DS_MODULE, &mi) == BBF_E_NOT_FOUND) bbf_host_declare(g_host, DS_MODULE, DS_MODULE, NULL);
    V = (const bbf_director_view_v1 *)bbf_host_require(g_host, BBF_CAP_DIRECTOR_VIEW_V1, &g_inst, &e);
    if (!V || V->size < BBF_DIRECTOR_VIEW_V1_MIN_SIZE) {
        V = NULL; g_inst = NULL;
        g.state = BB_DS_ENGINE_UNAVAILABLE;
        g.last_status = e.code ? e.code : BBF_E_UNAVAILABLE;
        cpy(g.err, sizeof g.err, e.message);
        return;
    }
    g.engine_reports_backend = V->size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE && V->frame_info != NULL;
    {   char rv[64] = ""; g.gpu_runtime_installed = bbf_pkg_active(pm(), DS_GPU_RT_ID, rv, sizeof rv, NULL, 0) == 1 && !strcmp(rv, DS_GPU_RT_VERSION); }
    if (!g.gpu_runtime_installed || !g.engine_reports_backend) g.want_gpu = 0;   /* optional runtime absent: CPU, no prompt */
    BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
    if (bbf_host_info_by_id(g_host, DS_MODULE, &mi) == BBF_OK) g_loads = mi.loads;
    if (g.state < BB_DS_NO_WORKSPACE || g.state == BB_DS_ENGINE_UNAVAILABLE) g.state = BB_DS_NO_SCENE;
}

/* PRV-R08: a texture the page may already have handed to this frame's viewport / preview canvas (painted when the frame
 * ends) is retired, not destroyed: bb_ds_frame_end destroys it one shell frame later, in the context that created it.
 * A context change forgets retired textures with the others (that context may be gone); shutdown destroys them. */
static uint64_t g_retired[4];
static int g_nretired, g_retired_age;
static void retire_tex(uint64_t t) {
    if (!t) return;
    if (g_nretired == (int)(sizeof g_retired / sizeof g_retired[0])) {   /* full: the oldest were retired in an earlier frame */
        int i; for (i = 0; i < g_nretired; i++) cui_image_destroy((cui_ctx *)g_tex_ui, (cui_texture)g_retired[i]);
        g_nretired = 0;
    }
    g_retired[g_nretired++] = t; g_retired_age = 0;
}
static void retired_flush(int destroy) {
    int i;
    if (destroy && g_tex_ui) for (i = 0; i < g_nretired; i++) cui_image_destroy((cui_ctx *)g_tex_ui, (cui_texture)g_retired[i]);
    g_nretired = 0; g_retired_age = 0;
}
static void drop_session_state(void) {
    free(g_pending); g_pending = NULL;
    g_need_vp = g_need_pv = 0;
    q_park = 0; g_hidden_parked = 0; g_resume_id[0] = 0;
    g.backend_used = 0; g.gpu_status = 0; g.gpu_reason[0] = 0;
    g.vp_w = g.vp_h = g.pv_w = g.pv_h = 0; g.vp_seq = g.orbit_seq = 0; g.vp_is_orbit = 0;
    q_vp = q_pv = q_commit = q_pick = q_open = q_park = 0; q_nedits = 0;
    free(q_open_scene); q_open_scene = NULL;
    free(g_scene_json); g_scene_json = NULL;
    mirror_clear();
    undo_clear(); TH_INVALIDATE(); g.pick_guard = 0; g_vp_gpu = 0; g_pick_ref_done = 0; g.scene_gen++; g.vp_gen = 0;
    {   int i; for (i = 0; i < BB_DS_MAX_SHOT; i++) { if (g.th_tex[i] && g_tex_ui) cui_image_destroy((cui_ctx *)g_tex_ui, (cui_texture)g.th_tex[i]); g.th_tex[i] = 0; } }   /* no thumbnails of another scene */
    /* PRV-R08 (PRV-021): the viewport / preview textures and the viewport's RGBA staging copy belong to the session as
     * much as the thumbnails do (up to DS_MAX_RENDER_W x DS_MAX_RENDER_H x 4 bytes each). They were kept after a close,
     * after leaving the Studio and after a workspace switch until the process ended; they go with the session now. The
     * next open renders and creates them again (take_frame). Textures of a context that is gone were already forgotten
     * (bb_ds_forget_textures / attach_ui set them to 0 without touching that context). */
    if (g_tex_ui) { retire_tex(g.vp_tex); retire_tex(g.pv_tex); }   /* destroyed after the frame that may still paint them */
    g.vp_tex = g.pv_tex = 0;
    free(g_vp_rgba); g_vp_rgba = NULL; g_vp_cap = 0;
    g.content_stage[0] = 0; g.save_demoted = 0; g.save_reason[0] = 0;
}

/* ------------------------------------------------------------------ scheduler */
static const char *backend_field(void) {   /* only an engine that reports the backend it used is asked for one */
    if (!V || V->size < BBF_DIRECTOR_VIEW_V1_INFO_SIZE || !V->frame_info) return "";
    return g.want_gpu && g.gpu_runtime_installed ? ",\"backend\":\"gpu\"" : ",\"backend\":\"cpu\"";
}
static void view_json(char *out, size_t cap, int shot_index, int quality) {
    if (shot_index >= 0 && shot_index < g.nshot) {
        char id[96]; size_t i, k = 0;
        for (i = 0; g.shot[shot_index].id[i] && k + 2 < sizeof id; i++) if (g.shot[shot_index].id[i] != '"' && g.shot[shot_index].id[i] != '\\') id[k++] = g.shot[shot_index].id[i];
        id[k] = 0;
        snprintf(out, cap, "{\"view\":\"shot\",\"shot_id\":\"%s\",\"quality\":%d%s}", id, quality, backend_field());
    } else snprintf(out, cap, "{\"view\":\"orbit\",\"yaw_deg\":%.3f,\"pitch_deg\":%.3f,\"dist_m\":%.3f%s}", g.yaw, g.pitch, g.dist, backend_field());
}
static void schedule(void) {
    if (J.op != J_NONE) return;
    if (q_install) {
        bbf_pkgmgr *p = pm();
        q_install = 0;
        if (!p) return;
        J.pm = p;
        kit_dir(J.kit, sizeof J.kit);
        g.install_running = 1; g.busy_what = "ds.busy.install";
        if (submit(J_INSTALL, "Director Studio: install engineering packages") != BBF_OK) { g.install_running = 0; g.install_status = g.last_status; }
        return;
    }
    if (!V) return;
    if (q_close) {
        q_close = 0;
        if (!g_sess) return;
        J.s = g_sess; g.busy_what = "ds.busy.close";
        if (submit(J_CLOSE, "Director Studio: close scene") == BBF_OK) g_sess = NULL;   /* the session is gone for every later request */
        return;
    }
    if (q_open && !g_sess) {
        q_open = 0;
        J.in = q_open_scene; q_open_scene = NULL;
        if (!J.in) return;
        g.state = BB_DS_OPENING; g.busy_what = "ds.busy.open";
        if (submit(J_OPEN, "Director Studio: open scene") != BBF_OK) { g.state = BB_DS_OPEN_FAILED; g.open_status = g.last_status; }
        return;
    }
    if (!g_sess) return;
    if (q_nedits) {
        J.edit = q_edits[0];
        memmove(&q_edits[0], &q_edits[1], sizeof q_edits[0] * (size_t)(q_nedits - 1));
        q_nedits--;
        J.s = g_sess; J.in = dup(J.edit.json); g.busy_what = "ds.busy.edit";
        submit(J_EDIT, "Director Studio: edit");
        return;
    }
    if (q_commit) {
        char ref[160];
        q_commit = 0;
        snprintf(ref, sizeof ref, "{\"scene_id\":\"%s\",\"revision\":%lld}", g.scene_id, g.scene_rev);
        g_commit_edits = g.edits_ok;
        J.s = g_sess; J.in = dup(ref); g.busy_what = "ds.busy.save";
        submit(J_COMMIT, "Director Studio: save scene");
        return;
    }
    if (q_pick) {
        q_pick = 0;
        if (PICK_LEGACY()) {   /* negative control only: the PH05-DS-I03 rule */
            if (!(g.vp_is_orbit && g.vp_seq == q_pick_seq && g.orbit_seq == q_pick_seq) || g.pick_guard) { g.stale_picks++; g_pick_ref_done = 0; return; }
            if (g_vp_gpu && !g_pick_ref_done) {
                q_pick = 1;
                J.s = g_sess; J.target = DS_T_PICKREF; J.w = g.vp_w; J.h = g.vp_h; J.shot_index = -1; J.is_orbit = 0; J.seq = ++g_seq;
                snprintf(J.view, sizeof J.view, "{\"view\":\"orbit\",\"yaw_deg\":%.3f,\"pitch_deg\":%.3f,\"dist_m\":%.3f,\"backend\":\"cpu\"}", g.yaw, g.pitch, g.dist);
                g.busy_what = "ds.busy.pick";
                submit(J_RENDER, "Director Studio: pick reference (CPU)");
                return;
            }
        } else {
            /* QA03-F4: the frame the user clicked must still be the displayed frame, the engine's last orbit frame, and
             * show the current working copy (an edit queued before the pick has run first: refuse, never re-target) */
            if (!(g.vp_is_orbit && g.vp_seq == q_pick_seq && g.orbit_seq == q_pick_seq) || g.pick_guard || g.vp_gen != g.scene_gen) {
                g.stale_picks++; g.picks_refused_stale_frame++; g_pick_ref_done = 0; return;
            }
            if (g_vp_gpu && !g_pick_ref_done) {   /* reference = the DISPLAYED frame's camera and size, on the CPU */
                q_pick = 1;
                J.s = g_sess; J.target = DS_T_PICKREF; J.w = g.vp_w; J.h = g.vp_h; J.shot_index = -1; J.is_orbit = 0; J.seq = ++g_seq;
                J.yaw = g.vp_yaw; J.pitch = g.vp_pitch; J.dist = g.vp_dist; J.gen = g.vp_gen;
                snprintf(J.view, sizeof J.view, "{\"view\":\"orbit\",\"yaw_deg\":%.3f,\"pitch_deg\":%.3f,\"dist_m\":%.3f,\"backend\":\"cpu\"}", g.vp_yaw, g.vp_pitch, g.vp_dist);
                g.busy_what = "ds.busy.pick";
                submit(J_RENDER, "Director Studio: pick reference (CPU)");
                return;
            }
        }
        g_pick_ref_done = 0;
        J.s = g_sess; J.x = q_pick_x; J.y = q_pick_y; g.busy_what = "ds.busy.pick";
        submit(J_PICK, "Director Studio: pick");
        return;
    }
    if (q_park) {   /* hidden + unsaved: keep the session, close only the GPU renderer (a 16x16 CPU frame, discarded) */
        q_park = 0;
        J.s = g_sess; J.target = 2; J.w = 16; J.h = 16; J.shot_index = -1; J.is_orbit = 0; J.seq = ++g_seq;
        snprintf(J.view, sizeof J.view, "{\"view\":\"orbit\",\"yaw_deg\":%.3f,\"pitch_deg\":%.3f,\"dist_m\":%.3f,\"backend\":\"cpu\"}", g.yaw, g.pitch, g.dist);
        g.busy_what = "ds.busy.render";
        submit(J_RENDER, "Director Studio: park renderer (hidden)");
        return;
    }
    if (q_vp && g.want_w >= 16 && g.want_h >= 16) {
        q_vp = 0;
        J.s = g_sess; J.target = 0; J.w = g.want_w; J.h = g.want_h; J.shot_index = g.view_shot;
        J.is_orbit = g.view_shot < 0; J.seq = ++g_seq;
        J.yaw = g.yaw; J.pitch = g.pitch; J.dist = g.dist; J.gen = g.scene_gen;   /* the stamp the displayed frame will carry */
        view_json(J.view, sizeof J.view, g.view_shot, 0);
        g.busy_what = "ds.busy.render";
        submit(J_RENDER, "Director Studio: render viewport");
        return;
    }
    if (q_pv && g.selected_shot >= 0) {
        q_pv = 0;
        J.s = g_sess; J.target = 1; J.w = g.pv_want_w >= 16 ? g.pv_want_w : 270; J.h = g.pv_want_h >= 16 ? g.pv_want_h : 480;   /* 9:16 portrait */
        J.shot_index = g.selected_shot; J.is_orbit = 0; J.seq = ++g_seq;
        view_json(J.view, sizeof J.view, g.selected_shot, 1);
        g.busy_what = "ds.busy.preview";
        submit(J_RENDER, "Director Studio: shot preview");
        return;
    }
    if (g_tex_ui && g_poll_ui == g_tex_ui) {   /* shot strip thumbnails, one per poll, after everything the user is looking at */
        int i;
        for (i = 0; i < g.nshot && i < BB_DS_MAX_SHOT; i++) if (!g_th_valid[i]) break;
        if (i >= g.nshot || i >= BB_DS_MAX_SHOT) return;
        J.s = g_sess; J.target = 3 + i; J.w = DS_TH_W; J.h = DS_TH_H; J.shot_index = i; J.is_orbit = 0; J.seq = ++g_seq;
        view_json(J.view, sizeof J.view, i, 0);
        g.busy_what = "ds.busy.preview";
        submit(J_RENDER, "Director Studio: shot thumbnail");
        return;
    }
}

int bb_ds_poll(void *ui, void *host, void *jobs) {
    const bbf_ui_context *c;
    ds_init();
    g_host = (bbf_host *)host;
    g_jobs = (bbf_jobs *)jobs;
    g_poll_ui = ui;
    attach_ui(ui);
    if (ui && (g_need_vp || g_need_pv) && g_sess) { if (g_need_vp) q_vp = 1; if (g_need_pv && g.selected_shot >= 0) q_pv = 1; g_need_vp = g_need_pv = 0; }
    if (J.op != J_NONE && J.j && bbf_job_done(J.j)) complete(ui);
    /* main thread: the host unmaps released runtime sets only in its reaper (bbf_host_refresh, Amendment A) - after a
     * close at once, otherwise at most twice a second while the Studio polls */
    if (g_host && (g_unload_when_idle || bbf_now() - g_last_refresh > 0.5)) {
        g_last_refresh = bbf_now();
        if (g_unload_when_idle && J.op == J_NONE && !g_sess && !q_open) {
            bbf_error ue; memset(&ue, 0, sizeof ue);
            g_unload_when_idle = 0;
            if (bbf_host_is_loaded(g_host, DS_MODULE) && bbf_host_unload_if_idle(g_host, DS_MODULE, &ue) == BBF_OK) { g.hidden_unloads++; V = NULL; g_inst = NULL; g_engine_checked = 0; g_hidden_unloaded = 1; }
        }
        bbf_host_refresh(g_host);
    }
    c = ctx();
    /* the live context changed (workspace switch / close, registry restore): nothing of the old scope survives */
    if ((c != NULL) != g_ctx_have || (c && (c->generation != g_ctx_gen || strcmp(g_ws, c->scope.workspace_id) || strcmp(g_brand, c->scope.brand_id)))) {
        g_ctx_have = c != NULL;
        g_ctx_gen = c ? c->generation : 0;
        cpy(g_ws, sizeof g_ws, c ? c->scope.workspace_id : "");
        cpy(g_brand, sizeof g_brand, c ? c->scope.brand_id : "");
        drop_session_state();
        if (g_sess) q_close = 1;
        g_engine_checked = 0;
        g.nscenes = 0; g.scenes_status = 0;
    }
    if (ui) g_hidden_unloaded = 0;
    /* PRV-008: a registry mutation anywhere (central import/remove, another kit): resolve the engine again, between jobs */
    if (J.op == J_NONE && bb_pkg_registry_revision() != g_reg_seen) { g_reg_seen = bb_pkg_registry_revision(); g_engine_checked = 0; }
    if (!g_engine_checked && J.op == J_NONE && !g_hidden_unloaded) {
        g_engine_checked = 1;
        engine_resolve();
        if (V && scope(&(bbf_scope){ 0 }) == 0) bb_ds_refresh_scenes();
    }
    if (V && g_host) {   /* the module generation must still be the one the table came from */
        bbf_mod_info mi; BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        if (bbf_host_info_by_id(g_host, DS_MODULE, &mi) != BBF_OK || !bbf_host_is_loaded(g_host, DS_MODULE) || mi.loads != g_loads) {
            if (J.op == J_NONE) { V = NULL; g_inst = NULL; g_sess = NULL; drop_session_state(); g_engine_checked = 0; }
        }
    }
    if (V) {
        bbf_scope sc;
        if (scope(&sc)) { if (g.state != BB_DS_OPENING && !g_sess) g.state = BB_DS_NO_WORKSPACE; }
        else if (g.state == BB_DS_NO_WORKSPACE) g.state = BB_DS_NO_SCENE;
        if (!g_sess && g.state == BB_DS_READY) g.state = BB_DS_NO_SCENE;
    }
    if (ui) {
        g_shown_frame = 1;
        if (g_hidden_parked) { g_hidden_parked = 0; if (g_sess) q_vp = 1; }
        if (g_resume_id[0] && !g_sess && J.op == J_NONE && V && g.state != BB_DS_OPENING) {   /* shown again: reopen what was closed */
            char id[37]; cpy(id, sizeof id, g_resume_id); g_resume_id[0] = 0;
            if (bb_ds_open_scene(id) == BBF_OK) g.hidden_resumes++;
        }
    }
    schedule();
    return J.op != J_NONE || q_vp || q_pv || q_nedits || q_commit || q_open || q_close || q_install || q_park;
}

/* PH05-DS-I02 (C3) hidden-view cleanup, once per shell frame after the page: when the Studio page was not drawn this
 * frame, a session that holds nothing unsaved (stored, not dirty, no pending save / edit) is CLOSED - its GPU renderer,
 * the runtime lease (backend + opengl32 + driver unmapped by the host) and the asset leases go - and reopened from the
 * stored head when the page is shown again. A session with unsaved work is never closed behind the user's back: only
 * its GPU renderer is parked (closed) and the session stays. */
int bb_ds_frame_end(void *host, void *jobs) {
    int shown;
    ds_init();
    if (g_nretired && g_retired_age++ >= 1) retired_flush(1);   /* PRV-R08: retired in an earlier, already painted frame */
    shown = g_shown_frame; g_shown_frame = 0;
    if (!host) return 0;
    if (!shown && (g_sess || J.op != J_NONE)) {
        int clean = g_sess && !g.dirty && g.doc_rev > 0 && !q_nedits && !q_commit && !g_pending && J.op == J_NONE;
        if (clean && !g_resume_id[0]) {
            cpy(g_resume_id, sizeof g_resume_id, g.scene_id);
            q_close = 1; g.hidden_closes++; g_unload_when_idle = 1;
            {   char keep[37]; cpy(keep, sizeof keep, g_resume_id); drop_session_state(); cpy(g_resume_id, sizeof g_resume_id, keep); }
            g.state = BB_DS_NO_SCENE;
        } else if (g_sess && !clean && !g_hidden_parked && g.backend_used == 2 && J.op == J_NONE) {
            q_park = 1; g_hidden_parked = 1; g.hidden_parks++;
        }
        bb_ds_poll(NULL, host, jobs);
    } else if (!shown && V && !g_sess && J.op == J_NONE && !q_open && !q_install && !q_close && !g_unload_when_idle && !g_resume_id[0]) {
        /* PRV-R08 (PRV-021): the Studio is not shown and holds no session (left from its scene list, or after Back to
         * scenes): the engine generation the page resolved - and the GPU runtime lease that generation keeps once a GPU
         * frame was rendered - is unloaded through the same existing host path as a hidden clean session
         * (bbf_host_unload_if_idle on the main thread, refused while anything uses the module). It is resolved (loaded)
         * again only when the page is shown. Installed is not loaded: nothing stays mapped for a page nobody looks at. */
        g_unload_when_idle = 1;
        bb_ds_poll(NULL, host, jobs);
    }
    return bb_ds_pending();
}

int bb_ds_set_gpu(int on) {
    ds_init();
    if (on && !g.gpu_runtime_installed) return BBF_E_NOT_FOUND;
    if (on && !g.engine_reports_backend) return BBF_E_UNSUPPORTED;
    if (g.want_gpu != !!on) { g.want_gpu = !!on; if (g_sess) { q_vp = 1; if (g.pv_shot[0]) q_pv = 1; } }
    return BBF_OK;
}

/* ------------------------------------------------------------------ user actions */
int bb_ds_install_engineering(void) {
    ds_init();
#if defined(BB_ENG_DIRECTOR_STUDIO)
    if (!pm()) return BBF_E_UNAVAILABLE;
    if (g.install_running) return BBF_E_BUSY;
    q_install = 1;
    g.install_status = 0;
    return BBF_OK;
#else
    return BBF_E_UNSUPPORTED;
#endif
}

static int queue_open(char *scene_json /* owned */, long long doc_rev, const char *doc_sha) {
    if (!V) { free(scene_json); return BBF_E_UNAVAILABLE; }
    if (g_sess) q_close = 1;
    drop_session_state();
    if (mirror_load(scene_json)) { free(scene_json); return BBF_E_FORMAT; }
    g_scene_json = dup(scene_json);
    q_open_scene = scene_json;
    q_open = 1;
    g.doc_rev = doc_rev; cpy(g.doc_sha, sizeof g.doc_sha, doc_sha);
    g.state = BB_DS_OPENING;
    g.open_status = BBF_OK;
    g.yaw = 35; g.pitch = 28; g.dist = 0;
    return BBF_OK;
}

int bb_ds_open_scene(const char *id) {
    long long rev; char sha[65], cid[37], *body = NULL; bbf_error e; int st;
    ds_init();
    memset(&e, 0, sizeof e);
    if (!id) return BBF_E_ARG;
    if ((st = doc_head(id, &rev, sha, &body, cid, &e)) != BBF_OK) { g.last_status = st; cpy(g.err, sizeof g.err, e.message); return st; }
    return queue_open(body, rev, sha);
}

/* BB-PRODUCT-I01: open the stored head of scene_doc_id only when it is bound to exactly content_id (a route that names a
 * content item and a scene never opens a scene of another item); BBF_E_VERIFY when the stored binding differs */
int bb_ds_open_scene_of(const char *id, const char *content_id) {
    long long rev; char sha[65], cid[37], *body = NULL; bbf_error e; int st;
    ds_init();
    memset(&e, 0, sizeof e);
    if (!id || !content_id || !content_id[0]) return bb_ds_open_scene(id);
    if ((st = doc_head(id, &rev, sha, &body, cid, &e)) != BBF_OK) { g.last_status = st; cpy(g.err, sizeof g.err, e.message); return st; }
    if (strcmp(cid, content_id)) { free(body); return g.last_status = BBF_E_VERIFY; }
    return queue_open(body, rev, sha);
}

/* a populated starting scene on the INSTALLED canonical packs (exact versions and pack.json identities) */
int bb_ds_new_scene(const char *title) { return bb_ds_new_scene_for(NULL, title); }

/* BB-PRODUCT-I01: content_id NULL/"" = the accepted standalone path (a new content item for the scene); otherwise the
 * scene is bound to EXACTLY that content item, which must be live in the current scope (Content Domain read): a
 * deleted item is BBF_E_STATE, another brand's BBF_E_FORBIDDEN, an unknown one BBF_E_NOT_FOUND. No item is created
 * in its place and no other item is chosen. */
static int content_live(const bb_content_service *cs, const char *content_id) {
    bbf_error e; char *j; bb_cnt_row row; int rc;
    memset(&e, 0, sizeof e);
    if (!bb_uuid_valid(content_id)) return BBF_E_ARG;
    if (!(j = bb_content_get_json(cs, content_id, &e))) return e.code ? e.code : BBF_E_IO;
    memset(&row, 0, sizeof row);
    rc = bb_cnt_parse(j, &row) != 0 || strcmp(row.id, content_id) ? BBF_E_FORMAT : row.deleted ? BBF_E_STATE : BBF_OK;
    bbf_free(j);
    return rc;
}

int bb_ds_new_scene_for(const char *content_id, const char *title) {
    char mv[65] = "", md[1024] = "", av[65] = "", ad[1024] = "", ms[65], as[65], sid[37], cid[37], *s;
    const bb_content_service *cs;
    bbf_error e; size_t cap = 8192; int st;
    ds_init();
    memset(&e, 0, sizeof e);
    if (!V) return BBF_E_UNAVAILABLE;
    if (!pm()) return BBF_E_UNAVAILABLE;
    if (bbf_pkg_active(pm(), "bb.materials.core", mv, sizeof mv, md, sizeof md) != 1 || bbf_pkg_active(pm(), "bb.assets.interior", av, sizeof av, ad, sizeof ad) != 1)
        return g.last_status = BBF_E_NOT_FOUND;
    if (pack_sha(md, ms) || pack_sha(ad, as)) return g.last_status = BBF_E_VERIFY;
    cs = bb_content_svc();
    if (!cs->available) return g.last_status = BBF_E_UNAVAILABLE;
    if (content_id && content_id[0]) {
        if ((st = content_live(cs, content_id)) != BBF_OK) return g.last_status = st;
        cpy(cid, sizeof cid, content_id);
    } else if ((st = bb_content_create(cs, title && title[0] ? title : "Director scene", cid, &e)) != BBF_OK) { cpy(g.err, sizeof g.err, e.message); return g.last_status = st; }
    if (bbf_uuid_v4(sid) != BBF_OK) return g.last_status = BBF_E_INTERNAL;
    if (!(s = (char *)malloc(cap))) return BBF_E_INTERNAL;
    snprintf(s, cap,
        "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":\"%s\",\"content_id\":\"%s\",\"revision\":1,\"parent_revision\":null,"
        "\"script\":null,\"provenance\":\"user\",\"title\":{\"en\":\"Living room interview\",\"fa\":\"\\u0645\\u0635\\u0627\\u062d\\u0628\\u0647 \\u062f\\u0631 \\u0646\\u0634\\u06cc\\u0645\\u0646\"},"
        "\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\","
        "\"room\":{\"type\":\"indoor\",\"width\":6,\"depth\":5,\"height\":3,\"certainty\":\"measured\"},"
        "\"objects\":["
        "{\"id\":\"sofa\",\"asset\":\"sofa_two_seat\",\"pos\":[0,1.5,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},"
        "{\"id\":\"coffee_table\",\"asset\":\"table_coffee_round\",\"pos\":[0,0.4,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},"
        "{\"id\":\"armchair\",\"asset\":\"chair_arm_modern\",\"pos\":[1.7,0.5,0],\"rot\":[0,0,-70],\"scale\":[1,1,1]},"
        "{\"id\":\"lounge_chair\",\"asset\":\"chair_lounge_midcentury\",\"pos\":[-1.7,0.5,0],\"rot\":[0,0,70],\"scale\":[1,1,1]},"
        "{\"id\":\"side_table\",\"asset\":\"table_side_oak\",\"pos\":[1.25,1.75,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},"
        "{\"id\":\"plant\",\"asset\":\"plant_potted_succulent\",\"pos\":[-1.25,1.8,0],\"rot\":[0,0,0],\"scale\":[1,1,1]},"
        "{\"id\":\"shelves\",\"asset\":\"shelves_display_oak\",\"pos\":[2.3,2.1,0],\"rot\":[0,0,0],\"scale\":[1,1,1]}],"
        "\"shots\":[{\"id\":\"wide\",\"order\":0,\"camera\":{\"pos\":[0,-2.4,1.5],\"target\":[0,1,0.6],\"fov_deg\":55}},"
        "{\"id\":\"close\",\"order\":1,\"camera\":{\"pos\":[0.8,-0.5,1.2],\"target\":[0,1.4,0.6],\"fov_deg\":40}},"
        "{\"id\":\"side\",\"order\":2,\"camera\":{\"pos\":[-2.6,-0.8,1.3],\"target\":[0,1.2,0.6],\"fov_deg\":48}}],"
        "\"asset_packages\":[{\"package_id\":\"bb.assets.interior\",\"version\":\"%s\",\"sha256\":\"%s\"},{\"package_id\":\"bb.materials.core\",\"version\":\"%s\",\"sha256\":\"%s\"}]}",
        sid, cid, av, as, mv, ms);
    return queue_open(s, 0, "");
}

void bb_ds_orbit(float dyaw, float dpitch, float dzoom) {
    ds_init();
    if (!g_sess && g.state != BB_DS_OPENING) return;
    g.yaw += dyaw;
    while (g.yaw > 360) g.yaw -= 360;
    while (g.yaw < -360) g.yaw += 360;
    g.pitch += dpitch;
    if (g.pitch > 85) g.pitch = 85;
    if (g.pitch < -10) g.pitch = -10;
    if (dzoom != 0) { if (g.dist <= 0) g.dist = 7.5f; g.dist *= dzoom; if (g.dist < 1.5f) g.dist = 1.5f; if (g.dist > 40) g.dist = 40; }
    if (g.view_shot < 0) q_vp = 1;
}
static void want_size(void);
void bb_ds_viewport(int w, int h) {
    ds_init();
    g.canvas_px_w = w; g.canvas_px_h = h;
    want_size();
}
/* the viewport frame: the whole canvas in perspective view, the 9:16 box inside it in a shot view (DM1) */
static void want_size(void) {
    int w = g.canvas_px_w, h = g.canvas_px_h;
    if (g.view_shot >= 0 && !bb_ds_shot_box(w, h, &w, &h)) return;
    if (w > DS_MAX_RENDER_W) { h = (int)((double)h * DS_MAX_RENDER_W / w); w = DS_MAX_RENDER_W; }
    if (h > DS_MAX_RENDER_H) { w = (int)((double)w * DS_MAX_RENDER_H / h); h = DS_MAX_RENDER_H; }
    if (w < 16 || h < 16) return;
    if (w != g.want_w || h != g.want_h) { g.want_w = w; g.want_h = h; q_vp = 1; }
}
void bb_ds_view(int shot_index) {
    ds_init();
    if (shot_index >= g.nshot) shot_index = -1;
    if (g.view_shot != shot_index) { g.view_shot = shot_index; q_vp = 1; want_size(); }
}
/* QA03-F4: 1 while the displayed viewport frame shows exactly the current orbit camera, working copy and viewport size */
static int displayed_frame_current(void) {
    if (!g.vp_is_orbit || g.vp_seq == 0 || g.vp_seq != g.orbit_seq || !g.vp_tex) return 0;
    if (g.vp_yaw != g.yaw || g.vp_pitch != g.pitch || g.vp_dist != g.dist) return 0;   /* orbited / zoomed since */
    if (g.vp_gen != g.scene_gen || q_nedits || J.op == J_EDIT || J.op == J_OPEN) return 0;   /* the scene changed or is changing */
    if (g.vp_w != g.want_w || g.vp_h != g.want_h) return 0;                         /* the viewport was resized since */
    return 1;
}
int bb_ds_pick(float fx, float fy) {
    ds_init();
    if (!g_sess) return BBF_E_STATE;
    if (g.pick_guard) { g.picks_refused_guard++; return BBF_E_STATE; }   /* QA02-F4: not before the first frame after a resume */
    if (!g.vp_is_orbit || g.vp_seq != g.orbit_seq) return BBF_E_STATE;   /* only the displayed orbit frame can be picked */
    if (!PICK_LEGACY() && !displayed_frame_current()) { g.picks_refused_stale_frame++; return BBF_E_STATE; }   /* QA03-F4 */
    if (fx < 0 || fy < 0 || fx >= g.vp_w || fy >= g.vp_h) return BBF_E_ARG;
    q_pick = 1; q_pick_x = (int)fx; q_pick_y = (int)fy; q_pick_seq = g.vp_seq; g_pick_ref_done = 0;
    return BBF_OK;
}
int bb_ds_select(int i) { ds_init(); g.selected = i >= 0 && i < g.nobj ? i : -1; return BBF_OK; }
static int queue_edit(const ds_edit *ed);
int bb_ds_undo(void) {
    ds_edit ed; int st;
    ds_init();
    if (!g_sess || g.state != BB_DS_READY) return BBF_E_STATE;
    if (g_ur_busy || q_nedits || q_commit) return BBF_E_BUSY;     /* one step at a time, never across a save */
    if (!g.undo_n) return BBF_E_NOT_FOUND;
    g_ur_inflight = g_undo[--g.undo_n];
    ed = g_ur_inflight.before; ed.origin = 1;
    if ((st = queue_edit(&ed)) != BBF_OK) { g.undo_n++; return st; }
    g_ur_busy = 1;
    return BBF_OK;
}
int bb_ds_redo(void) {
    ds_edit ed; int st;
    ds_init();
    if (!g_sess || g.state != BB_DS_READY) return BBF_E_STATE;
    if (g_ur_busy || q_nedits || q_commit) return BBF_E_BUSY;
    if (!g.redo_n) return BBF_E_NOT_FOUND;
    g_ur_inflight = g_redo[--g.redo_n];
    ed = g_ur_inflight.after; ed.origin = 2;
    if ((st = queue_edit(&ed)) != BBF_OK) { g.redo_n++; return st; }
    g_ur_busy = 2;
    return BBF_OK;
}
void bb_ds_preview_size(int w, int h) {
    ds_init();
    if (w < 16 || h < 16) return;
    if (w > 720) { h = h * 720 / w; w = 720; }
    if (w != g.pv_want_w || h != g.pv_want_h) { g.pv_want_w = w; g.pv_want_h = h; if (g.pv_shot[0]) q_pv = 1; }
}
int bb_ds_shot_box(int cw, int ch, int *w, int *h) {   /* 9:16 inside cw x ch, even sizes */
    int bw, bh;
    if (cw < 16 || ch < 16) return 0;
    bh = ch; bw = (int)((double)bh * 9.0 / 16.0 + 0.5);
    if (bw > cw) { bw = cw; bh = (int)((double)bw * 16.0 / 9.0 + 0.5); }
    bw &= ~1; bh &= ~1;
    if (bw < 16 || bh < 16) return 0;
    if (w) *w = bw; if (h) *h = bh;
    return 1;
}
static int queue_edit(const ds_edit *ed) {
    if (!g_sess) return BBF_E_STATE;
    if (q_nedits >= DS_MAX_EDITS) return BBF_E_BUSY;
    q_edits[q_nedits++] = *ed;
    return BBF_OK;
}
static void jesc(char *out, size_t cap, const char *s) {
    size_t k = 0;
    for (; s && *s && k + 2 < cap; s++) if (*s != '"' && *s != '\\' && (unsigned char)*s >= 0x20) out[k++] = *s;
    out[k] = 0;
}
int bb_ds_move(int i, const double p[3], const double r[3]) {
    ds_edit ed; char id[96];
    ds_init();
    if (i < 0 || i >= g.nobj) return BBF_E_ARG;
    memset(&ed, 0, sizeof ed);
    jesc(id, sizeof id, g.obj[i].id);
    ed.kind = 1; ed.index = i;
    memcpy(ed.a, p, sizeof ed.a); memcpy(ed.b, r, sizeof ed.b);
    snprintf(ed.json, sizeof ed.json, "{\"op\":\"move_object\",\"object_id\":\"%s\",\"pos\":[%.6g,%.6g,%.6g],\"rot\":[%.6g,%.6g,%.6g]}",
             id, p[0], p[1], p[2], r[0], r[1], r[2]);
    return queue_edit(&ed);
}
int bb_ds_set_shot(int i, const double p[3], const double t[3], double fov) {
    ds_edit ed; char id[96];
    ds_init();
    if (i < 0 || i >= g.nshot) return BBF_E_ARG;
    memset(&ed, 0, sizeof ed);
    jesc(id, sizeof id, g.shot[i].id);
    ed.kind = 2; ed.index = i; ed.c = fov;
    memcpy(ed.a, p, sizeof ed.a); memcpy(ed.b, t, sizeof ed.b);
    snprintf(ed.json, sizeof ed.json, "{\"op\":\"set_shot_camera\",\"shot_id\":\"%s\",\"pos\":[%.6g,%.6g,%.6g],\"target\":[%.6g,%.6g,%.6g],\"fov_deg\":%.6g}",
             id, p[0], p[1], p[2], t[0], t[1], t[2], fov);
    return queue_edit(&ed);
}
int bb_ds_set_light(int i, const double p[3], double inten, double cct, int en) {
    ds_edit ed;
    ds_init();
    if (i < 0 || i >= BB_DS_LIGHTS) return BBF_E_ARG;
    memset(&ed, 0, sizeof ed);
    ed.kind = 3; ed.index = i; ed.en = en != 0;
    memcpy(ed.a, p, sizeof ed.a); ed.b[0] = inten; ed.b[1] = cct;
    snprintf(ed.json, sizeof ed.json, "{\"op\":\"set_light\",\"index\":%d,\"pos\":[%.6g,%.6g,%.6g],\"intensity\":%.6g,\"color_temp_k\":%.6g,\"enabled\":%s}",
             i, p[0], p[1], p[2], inten, cct, en ? "true" : "false");
    return queue_edit(&ed);
}
int bb_ds_preview(int i) {
    ds_init();
    if (i < 0 || i >= g.nshot || !g_sess) return BBF_E_ARG;
    g.selected_shot = i; q_pv = 1;
    return BBF_OK;
}
int bb_ds_save(void) {
    long long rev; char sha[65]; bbf_error e; int st;
    ds_init();
    memset(&e, 0, sizeof e);
    if (!g_sess) return BBF_E_STATE;
    /* exact base: the stored head must still be the revision this session was opened from (or absent for a new scene) */
    st = doc_head(g.scene_id, &rev, sha, NULL, NULL, &e);
    if (g.doc_rev == 0 ? st != BBF_E_NOT_FOUND : (st != BBF_OK || rev != g.doc_rev || strcmp(sha, g.doc_sha))) {
        g.save_status = BBF_E_CONFLICT; g.conflicts++;
        cpy(g.err, sizeof g.err, "the stored scene changed since it was opened (stale base): nothing saved");
        return BBF_E_CONFLICT;
    }
    g.save_status = 0;
    /* a commit the engine already made but storage did not take: store exactly it (no second commit) when nothing was
     * edited since; otherwise commit again (the engine continues from its own revision) */
    if (g_pending && g.edits_ok == g_pending_edits && q_nedits == 0) return save_pending();
    q_commit = 1;
    return BBF_OK;
}
#if defined(BB_ENG_DIRECTOR_STUDIO)
int bb_ds_test_pick_legacy(int on) {
#if defined(BBF_FAULT_INJECTION)
    g_pick_legacy = on != 0;
    return BBF_OK;
#else
    (void)on;
    return BBF_E_UNSUPPORTED;
#endif
}
int bb_ds_test_pick_result(const char *object_id) {
#if defined(BBF_FAULT_INJECTION)
    cpy(g_pick_fake_id, sizeof g_pick_fake_id, object_id);
    return BBF_OK;
#else
    (void)object_id;
    return BBF_E_UNSUPPORTED;
#endif
}
int bb_ds_test_fail_next(int what) {
#if defined(BBF_FAULT_INJECTION)
    g_fail_next = what; g_fail_release = what == 4;
    return BBF_OK;
#else
    (void)what;
    return BBF_E_UNSUPPORTED;
#endif
}
#endif
int bb_ds_reopen(void) {
    ds_init();
    if (!g.scene_id[0]) return BBF_E_STATE;
    if (g.doc_rev == 0) return BBF_E_NOT_FOUND;   /* never saved: nothing to reopen */
    {   char id[37]; cpy(id, sizeof id, g.scene_id); return bb_ds_open_scene(id); }
}
int bb_ds_close(void) {
    ds_init();
    if (g_norphan) bb_ds_retry_pin_cleanup();
    g_resume_id[0] = 0; g_hidden_parked = 0;
    if (g_sess) q_close = 1;
    drop_session_state();
    if (V) g.state = BB_DS_NO_SCENE;
    bb_ds_refresh_scenes();
    return BBF_OK;
}
int bb_ds_quiesce(int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    ds_init();
    if (J.op != J_NONE && J.j) J.cancel = 1;
    for (;;) {
        if (J.op != J_NONE && J.j && bbf_job_done(J.j)) complete(NULL);
        if (J.op == J_NONE) {
            q_vp = q_pv = q_pick = q_commit = q_open = q_install = q_park = 0; q_nedits = 0;
            if (g_sess && V) { q_close = 1; schedule(); continue; }
            drop_session_state();
            if (g_host) bbf_host_refresh(g_host);   /* main thread: reap runtime sets the closed session released */
            return BBF_OK;
        }
        if (bbf_now() > until) return BBF_E_BUSY;
        bbf_job_wait(J.j, 20);
    }
}
int bb_ds_wait_idle(void *ui, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    for (;;) {
        if (!bb_ds_poll(ui, g_host, g_jobs)) return 1;
        if (bbf_now() > until) return 0;
        if (J.j) bbf_job_wait(J.j, 20);
    }
}
const uint8_t *bb_ds_viewport_rgba(int *w, int *h) { if (w) *w = g.vp_w; if (h) *h = g.vp_h; return g_vp_rgba; }
void bb_ds_forget_textures(void) {
    ds_init();
    retired_flush(1);   /* called while the context still exists (shell destroy / run end), after the last frame */
    g.vp_tex = g.pv_tex = 0; memset(g.th_tex, 0, sizeof g.th_tex); g.vp_w = g.vp_h = g.pv_w = g.pv_h = 0; g.vp_seq = 0; g.vp_is_orbit = 0;
    g_tex_ui = NULL;
    TH_INVALIDATE();
    if (g_sess) { g_need_vp = 1; if (g.pv_shot[0]) g_need_pv = 1; }   /* the next context renders its own frames */
}
static int th_needed(void) { int i; for (i = 0; i < g.nshot && i < BB_DS_MAX_SHOT; i++) if (!g_th_valid[i]) return 1; return 0; }
int bb_ds_pending(void) { return J.op != J_NONE || q_vp || q_pv || q_nedits || q_commit || q_open || q_close || q_install || q_pick || q_park || (g_tex_ui && g_sess && g_poll_ui && th_needed()); }
