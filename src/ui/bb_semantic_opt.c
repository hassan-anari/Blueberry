/* PH06-SEM-ACT01/ACT03 — optional Semantic FP32 module in Subtitle Studio (engineering Studio build). See bb_semantic_opt.h.
 *
 * Truthful states only (sem.state.*), from the activation controller. Installation is user-initiated from a local folder
 * (no download from the app) and runs as ONE Job Center job through the existing package manager; the identity pins
 * below are the D4 engineering services-route identity and the frozen FP32 content pins (bbsem_pins.h; the CI
 * consistency check compares them). An explicit FP32 request is never routed to Rules.
 *
 * PH06-SEM-ACT03 (Option A, the real engineering provider path; no stand-in): an FP32 request is the Studio's own compose
 * of the open document with provider "model" (bb_ss_set_model_route). The controller
 *   (1) admits it on the main thread through the shared Resource Admission (bbsem_ra_adapter: bbf_adm_reserve, module
 *       bb.subtitle, klass model, 1564 MiB peak, retained account bb.subtitle / semantic.session at 661 MiB),
 *   (2) prepares bb.subtitle (lazy host load on this explicit request only),
 *   (3) submits ONE FP32 job bound to that reservation (bbf_host_submit_admitted: a host job of bb.subtitle),
 * whose worker runs the subtitle@1 compose through the host: the host's signed-feature gate admits provider "model" only
 * for an engine whose signed manifest declares semantic_model (the accepted bb.subtitle 1.1.0 does not: a truthful
 * refusal), and such an engine loads the FP32 session through the host's verified runtime/asset services. The session
 * lives in bb.subtitle; it is released by unloading bb.subtitle on the main thread (retention 0: at the next tick), and
 * an unload by the host for any other reason reaches the controller through RA02's end listener (never a stale Ready). */
#include "bb_semantic_opt.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bb_subtitle.h"
#include "bbsem_act.h"
#include "bbsem_install.h"
#include "bbsem_ra_adapter.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* BB-PRODUCT-INT06: the issued FP32 engineering engine (restricted draft pkg/bb.subtitle/v1.2.0-eng.1; existing subtitle@1 +
 * existing feature semantic_model) is installed from the same folder, after the runtime and the model, by its exact
 * manifest digest; the engineering TEST keys of the runtime and the locally built model are compiled in (this file is only
 * built in the TEST-trust engineering Studio configuration; a production build refuses runtime trust insertion). */
#define BBSEM_ENG_ENGINE_ID "bb.subtitle"
#define BBSEM_ENG_ENGINE_VERSION "1.2.0-eng.1"
#define BBSEM_ENG_ENGINE_MANIFEST_SHA256 "3d1353e9ab9e4aba197cad4106c10b0a6d8ff0c4865767f377ba896e8cc5f9c5"
static const bbsem_install_pins PINS_D4 = {
    "runtime.semantic-ort", "1.32.0-bb.2", "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d",
    "bb.semantic.shenavasanj-fp32", "1.0.0-bb.1", "shenavasanj_fp32.onnx",
    "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2", "8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c",
    BBSEM_ENG_ENGINE_ID, BBSEM_ENG_ENGINE_VERSION, BBSEM_ENG_ENGINE_MANIFEST_SHA256,
    "test-j-semantic-runtime", "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2",
    "test-j-semantic-model", "ffd2c15259d9fd734b98f9994d4b298034c28b2edd67eb71dce40497ba37039b" };
static const bbsem_install_pins *PINS = &PINS_D4;
/* PRV-R09: the locally PREPARED model package (src/prep, Packages > Models prepared on this device) is signed with the same
 * engineering TEST key as the folder-built one; the same compiled-in public key is trusted before its import. A production
 * build refuses the insertion (F-04) and the import then fails truthfully as untrusted. */
void bb_semopt_engineering_model_trust(void *pm);
void bb_semopt_engineering_model_trust(void *pm) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (pm) (void)bbf_pkg_trust_add((bbf_pkgmgr *)pm, PINS->model_key_id, PINS->model_key_pub, "model", &e);   /* CONFLICT = present */
}
#define SEM_HOST_MODULE "bb.subtitle"

typedef struct inst_job { void *pm; char dir[1024], root[1024]; bbsem_install_plan plan; int rc; char msg[600]; double frac; } inst_job;
/* the FP32 request handed over by the Studio's compose route */
typedef struct sem_req { int (*work)(void *arg, volatile int *cancel, char *msg, size_t cap); void *arg; } sem_req;

static struct {
    bbsem_act *act; bbsem_ra_adapter *ra; bbf_jobs *jobs; bbf_settings *settings; void *pm; bbf_host *host; bb_shell *sh;
    char folder[1024]; int plan_rc; bbsem_install_plan plan; char plan_msg[600];
    bbf_job *ij; inst_job *ia; int inst_rc; char inst_msg[600];
    int remove_rc; char remove_msg[600];
    sem_req req; int req_live;
    bool opt, open;
} S;

/* ---- controller wiring */
/* the settings handle is read when used (the shell may attach its settings after the card was first drawn) */
static bbf_settings *cur_settings(void) { if (S.sh && S.sh->st->svc.settings) S.settings = (bbf_settings *)S.sh->st->svc.settings; return S.settings; }
static int g_mem_settings; static char g_mem_opt[8];   /* test seam only (bb_semopt__test_memory_settings) */
static char *s_get(void *u, const char *k) {
    bbf_settings *st = cur_settings(); char *v; (void)u;
    if (g_mem_settings) { (void)k; return g_mem_opt[0] ? bbf_strdup(g_mem_opt) : NULL; }
    v = st ? bbf_settings_get(st, k, "") : NULL;
    if (v && !v[0]) { bbf_free(v); v = NULL; }
    return v;
}
static int s_set(void *u, const char *k, const char *v) {
    bbf_error e; bbf_settings *st = cur_settings(); (void)u; memset(&e, 0, sizeof e);
    if (g_mem_settings) { (void)k; snprintf(g_mem_opt, sizeof g_mem_opt, "%s", v); return BBF_OK; }
    return st ? bbf_settings_set(st, k, v, &e) : BBF_E_UNAVAILABLE;
}
static void s_free(char *p) { bbf_free(p); }
static int be_installed(void *u, char *d, size_t cap) { (void)u; return S.pm ? bbsem_install_status((bbf_pkgmgr *)S.pm, PINS, d, cap) : 0; }
/* MAIN thread: bb.subtitle available for the explicit request (lazy host load; never at launch or restore) */
static int be_prepare(void *u, char *msg, size_t cap) {
    bbf_error e; int rc;
    (void)u; memset(&e, 0, sizeof e);
    if (!S.host) { snprintf(msg, cap, "the native host is not available"); return BBF_E_UNAVAILABLE; }
    if (bbf_host_is_loaded(S.host, SEM_HOST_MODULE)) return BBF_OK;
    rc = bbf_host_load(S.host, SEM_HOST_MODULE, &e);
    if (rc != BBF_OK) snprintf(msg, cap, "%s", e.message[0] ? e.message : bbf_status_name(rc));
    return rc;
}
/* job worker: the job is a host job of bb.subtitle (loaded by prepare, kept loaded by the host while the job runs); the
 * FP32 session itself is created by the engine inside the compose (run), through the host's verified services */
static int be_load(void *u, volatile int *c, int *memref, char *msg, size_t cap) { (void)u; (void)memref; (void)msg; (void)cap; return *c ? BBF_CANCELLED : BBF_OK; }
static int be_run(void *u, void *r, volatile int *c, char *msg, size_t cap) {
    sem_req *q = (sem_req *)r; (void)u;
    if (!q || !q->work) { snprintf(msg, cap, "no FP32 request"); return BBF_E_ARG; }
    return q->work(q->arg, c, msg, cap);
}
/* MAIN thread only (release_on_main): the session ends with the module instance */
static int be_unload(void *u) {
    bbf_error e; (void)u; memset(&e, 0, sizeof e);
    if (!S.host || !bbf_host_is_loaded(S.host, SEM_HOST_MODULE)) return BBF_OK;
    return bbf_host_unload_if_idle(S.host, SEM_HOST_MODULE, &e);
}
static int be_cunload(void *u, int t) {
    bbf_error e; (void)u; memset(&e, 0, sizeof e);
    if (!S.host || !bbf_host_is_loaded(S.host, SEM_HOST_MODULE)) return BBF_OK;
    return bbf_host_unload(S.host, SEM_HOST_MODULE, t, &e);
}

/* ---- the Studio's FP32 compose route */
static int route_submit(void *u, int (*work)(void *, volatile int *, char *, size_t), void *arg, char *msg, size_t cap) {
    int rc; (void)u;
    if (!S.act) { snprintf(msg, cap, "the optional Semantic module is not available"); return BBF_E_UNAVAILABLE; }
    S.req.work = work; S.req.arg = arg;
    rc = bbsem_act_request(S.act, &S.req, msg, cap);
    S.req_live = rc == BBF_OK;
    return rc;
}
static int route_done(void *u) {
    int r = 0; char m[8];
    (void)u;
    if (!S.act || !S.req_live) return 1;
    if (bbsem_act_wait(S.act, 0, &r, m, sizeof m)) { S.req_live = 0; return 1; }
    return 0;
}
static void route_cancel(void *u) { (void)u; if (S.act) bbsem_act_cancel(S.act); }

static void ensure(bb_shell *sh) {
    const bb_pkg_service *ps = bb_services_pkg();
    S.pm = ps ? ps->pm : NULL;
    S.sh = sh;
    if (S.act || !sh->st->svc.jobs) return;
    {   bbsem_act_config c; char err[200]; bb_ss_model_route rt;
        memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c;
        S.jobs = (bbf_jobs *)sh->st->svc.jobs; S.settings = (bbf_settings *)sh->st->svc.settings; S.host = (bbf_host *)sh->st->svc.host;
        c.jobs = S.jobs;
        c.backend.installed = be_installed; c.backend.load = be_load; c.backend.run = be_run; c.backend.unload_if_idle = be_unload;
        c.backend.cancel_and_unload = be_cunload; c.backend.prepare = be_prepare;
        c.settings.get = s_get; c.settings.set = s_set; c.settings.free_str = s_free;
        c.retain_ms = 0;   /* release after work: no universal idle timeout is decided (PR #31) */
        c.release_on_main = 1;
        /* RA-1 (BB-CORE-RA01/RA02): reservation before any heavy step, admitted submit, idempotent release, D3 listener.
         * Without a host there is no real path: the controller is still created (metadata, truthful states) but every
         * request is refused by prepare. */
        if (S.host && (S.ra = bbsem_ra_adapter_new(S.host, SEM_HOST_MODULE)) != NULL) bbsem_ra_adapter_bind(S.ra, &c);
        S.act = bbsem_act_new(&c, err, sizeof err);
        bbsem_ra_adapter_attach(S.ra, S.act);
        S.opt = S.act && bbsem_act_opted_in(S.act);
        memset(&rt, 0, sizeof rt); rt.submit = route_submit; rt.done = route_done; rt.cancel = route_cancel;
        if (S.act) bb_ss_set_model_route(&rt);
    }
}

int bb_semopt_created(void) { return S.act != NULL; }
int bb_semopt_fp32_selectable(void) { return S.act && bbsem_act_installed(S.act) && bbsem_act_opted_in(S.act); }

static const char *const TOK[] = { "NOT_INSTALLED", "INSTALLED_INACTIVE", "LOADING", "READY", "PROCESSING", "INSUFFICIENT_RESOURCES", "ERROR" };
const char *bb_semopt_state_token(void) { return S.act ? TOK[bbsem_act_get_state(S.act, NULL, 0)] : "NOT_CREATED"; }

/* explicit FP32 request from the provider choice: the same pre-checks the controller applies, then the Studio composes the
 * open document with provider "model" through the route (admission, prepare and submit happen there) */
int bb_semopt_request_fp32(bb_shell *sh) {
    ensure(sh);
    if (!S.act) return BBF_E_UNAVAILABLE;
    if (!bbsem_act_opted_in(S.act)) return BBF_E_STATE;
    if (!bbsem_act_installed(S.act)) return BBF_E_UNAVAILABLE;
    return bb_ss_compose_now();
}

#if defined(BB_ENG_SUBTITLE_STUDIO)
/* engineering Studio builds only (TEST trust, BB_ENG_SUBTITLE_STUDIO) and their tests: other package pins (the fixture identities) */
void bb_semopt__test_pins(const bbsem_install_pins *p) { PINS = p ? p : &PINS_D4; if (S.act) bbsem_act_refresh(S.act); }
/* the headless Studio test shell has no settings store (svc.settings NULL): the persisted opt-in then lives in memory */
void bb_semopt__test_memory_settings(int on) { g_mem_settings = on != 0; if (!on) g_mem_opt[0] = 0; }
int bb_semopt__test_opt_in(int on) { if (!S.act) return BBF_E_STATE; S.opt = on != 0; return bbsem_act_set_opt_in(S.act, on); }
int bb_semopt__ra_stats(int *reserves, int *submits, int *release_calls, int *listener_calls) {
    bbsem_ra_adapter_stats st; memset(&st, 0, sizeof st);
    if (!S.ra) return BBF_E_STATE;
    bbsem_ra_adapter_stats_get(S.ra, &st);
    if (reserves) *reserves = st.reserves;
    if (submits) *submits = st.submits;
    if (release_calls) *release_calls = st.release_calls;
    if (listener_calls) *listener_calls = st.listener_calls;
    return BBF_OK;
}
#endif

/* ---- install job (Job Center row "sem.job.install", cancellable there) */
static void inst_report(void *u, double f, const char *s) { (void)s; ((inst_job *)u)->frac = f; }
static int inst_fn(bbf_job *j, void *arg) {
    inst_job *a = (inst_job *)arg; bbf_progress pr;
    pr.user = a; pr.report = inst_report; pr.cancel = bbf_job_cancel_flag(j);
    bbf_job_progress(j, 0, "sem.stage.install");
    a->rc = bbsem_install_run((bbf_pkgmgr *)a->pm, a->root, a->dir, PINS, &a->plan, &pr, a->msg, sizeof a->msg);
    bbf_job_progress(j, 1, a->rc == BBF_OK ? "sem.install.done" : "sem.stage.failed");
    return a->rc;
}
static uint64_t S_reg_seen;
static void reap(void) {
    if (S.ij && bbf_job_done(S.ij)) {
        S.inst_rc = S.ia->rc ? S.ia->rc : bbf_job_result(S.ij); snprintf(S.inst_msg, sizeof S.inst_msg, "%s", S.ia->msg);
        bbf_job_release(S.ij); S.ij = NULL; free(S.ia); S.ia = NULL;
        if (S.act) bbsem_act_refresh(S.act);
        bb_pkg_notify_changed("semantic-optional-install");   /* PRV-008 */
    }
    /* PRV-008: a change made elsewhere (central Package Manager) is reflected in the card's installed state */
    if (!S.ij && bb_pkg_registry_revision() != S_reg_seen) { S_reg_seen = bb_pkg_registry_revision(); if (S.act) bbsem_act_refresh(S.act); }
}

static cui_tone tone_of(bbsem_act_state s) {
    switch (s) {
    case BBSEM_ACT_READY: return CUI_TONE_SUCCESS;
    case BBSEM_ACT_LOADING: case BBSEM_ACT_PROCESSING: return CUI_TONE_INFO;
    case BBSEM_ACT_INSUFFICIENT_RESOURCES: return CUI_TONE_WARNING;
    case BBSEM_ACT_ERROR: return CUI_TONE_DANGER;
    default: return CUI_TONE_NEUTRAL;
    }
}

static void small(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
/* catalog strings carry %s slots; substituted here without a caller-supplied printf format (-Wformat=2) */
static void fill(char *out, size_t cap, const char *tmpl, const char *const *args, int n) {
    size_t o = 0; int k = 0;
    if (!cap) return;
    while (*tmpl && o + 1 < cap) {
        if (tmpl[0] == '%' && tmpl[1] == 's' && k < n) { const char *a = args[k++]; while (*a && o + 1 < cap) out[o++] = *a++; tmpl += 2; }
        else out[o++] = *tmpl++;
    }
    out[o] = 0;
}
static const char *mb(char *b, size_t n, int64_t bytes) { snprintf(b, n, "%.1f", (double)bytes / 1e6); return b; }

void bb_semopt_card(bb_shell *sh) {
    char detail[600] = "", b1[32], b2[32], b3[32], line[700]; bbsem_act_state st; int installed, busy;
    ensure(sh);
    reap();
    st = S.act ? bbsem_act_get_state(S.act, detail, sizeof detail) : BBSEM_ACT_ERROR;
    installed = S.act && bbsem_act_installed(S.act);
    busy = S.ij != NULL || st == BBSEM_ACT_LOADING || st == BBSEM_ACT_PROCESSING;
    if (S.act) bbsem_act_tick(S.act);
    /* ACT02 (B1): the state row carries its OWN id and is annotated by it. An id-less annotation (bb_a11y id 0) takes
     * cui's last_id, and none of the icon / text / badge in this row has an id: the note landed on the last control
     * with an id drawn before this card, the Import card's "Import sample transcript" button, renaming it to a TEXT
     * node "Semantic emphasis model" (SS_DEBUG tree, run 49037203020: node 64, rect 1250,841 212x36), so U023 found
     * no control of that name (run 49035165554). */
    cui_row(sh->ui, .id = "sem-model-row", .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_icon(sh->ui, CUI_ICON_SPARKLES, 15, bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_text(sh->ui, bb_t(sh, "ss.model_title"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        cui_badge(sh->ui, bb_t(sh, S.act ? bbsem_act_state_key(st) : "sem.state.error"), .tone = tone_of(st));
    }
    bb_a11y(sh, cui_make_id(sh->ui, "sem-model-row"), CUI_A11Y_TEXT, bb_t(sh, "ss.model_title"), bb_semopt_state_token(), 0);
    if ((st == BBSEM_ACT_ERROR || st == BBSEM_ACT_INSUFFICIENT_RESOURCES) && detail[0]) S.open = true;   /* a refusal is shown, not hidden */
    if (!bb_details_begin(sh, "sem-details", &S.open)) return;   /* collapsed by default: one state row */
    cui_text(sh->ui, bb_t(sh, "sem.disclosure"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    if (S.act) {
        bool before = S.opt;
        cui_checkbox(sh->ui, bb_t(sh, "sem.opt_in"), &S.opt, .description = bb_t(sh, "sem.opt_in_desc"), .disabled = busy);
        if (S.opt != before && bbsem_act_set_opt_in(S.act, S.opt ? 1 : 0) != BBF_OK) S.opt = before;
    }
    if ((st == BBSEM_ACT_ERROR || st == BBSEM_ACT_INSUFFICIENT_RESOURCES) && detail[0])
        cui_alert(sh->ui, bb_t(sh, bbsem_act_state_key(st)), .description = !strncmp(detail, "sem.", 4) ? bb_t(sh, detail) : detail,
                  .tone = st == BBSEM_ACT_ERROR ? CUI_TONE_DANGER : CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
    if (!installed) {
#ifdef BB_HAVE_PREP
        /* PRV-INT01 (Issue #136 D): the FP32 model is prepared by the one preparation workflow (R09, Packages > Models
         * prepared on this device); this card never prepares or downloads. The digest-pinned engine/runtime folder install
         * below stays: R02's planner does not carry the Semantic engineering keys, and it is the accepted INT06 path. */
        small(sh, bb_t(sh, "sem.prepare_model_note"));
        if (cui_button(sh->ui, bb_t(sh, "sem.prepare_model"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_DOWNLOAD, .disabled = busy)) {
            bbf_error pe; memset(&pe, 0, sizeof pe);
            bb_models_request_focus();
            bb_router_navigate_id(&sh->st->router, "SET-02", NULL, 0, &pe);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "sem.prepare_model"), "", busy ? CUI_A11Y_DISABLED : 0u);
#endif
        cui_input(sh->ui, "sem-folder", S.folder, sizeof S.folder, .label = bb_t(sh, "sem.folder"), .placeholder = "D:\\blueberry-semantic", .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "sem.folder"), S.folder, CUI_A11Y_FOCUSABLE);
        cui_row(sh->ui, .gap = 8, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "sem.check_folder"), .icon = CUI_ICON_FILE_TEXT, .disabled = !S.folder[0] || busy)) {
                S.plan_rc = bbsem_install_plan_from(S.folder, PINS, &S.plan, S.plan_msg, sizeof S.plan_msg);
                if (S.plan_rc == BBF_OK) S.plan_msg[0] = 0;
                S.inst_rc = 0;
            }
            if (cui_button(sh->ui, bb_t(sh, "sem.install"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD,
                           .disabled = busy || S.plan_rc != BBF_OK || !S.plan.required_bytes || !S.pm)) {
                bbf_error e; memset(&e, 0, sizeof e);
                /* BB-PRODUCT-INT06: the engine package becomes the active bb.subtitle; an idle loaded instance is unloaded
                 * first on this (main) thread so the package manager can activate it (an engine in use is refused truthfully) */
                if (PINS->engine_id) (void)be_unload(NULL);
                S.ia = (inst_job *)calloc(1, sizeof *S.ia);
                if (S.ia) {
                    char v[64] = "", root[1024] = "";
                    S.ia->pm = S.pm; S.ia->plan = S.plan;
                    snprintf(S.ia->dir, sizeof S.ia->dir, "%s", S.folder);
                    /* free-space preflight on the package store's volume (the installed Studio engine package lives there) */
                    if (bbf_pkg_active((bbf_pkgmgr *)S.pm, "bb.subtitle", v, sizeof v, root, sizeof root) != 1) snprintf(root, sizeof root, "%s", S.folder);
                    snprintf(S.ia->root, sizeof S.ia->root, "%s", root);
                    S.ij = bbf_job_submit(S.jobs, BBSEM_ACT_JOB_OWNER, "sem.job.install", inst_fn, S.ia, &e);
                    if (!S.ij) { free(S.ia); S.ia = NULL; S.inst_rc = e.code ? e.code : BBF_E_BUSY; snprintf(S.inst_msg, sizeof S.inst_msg, "%s", e.message); }
                }
            }
            if (S.ij && cui_button(sh->ui, bb_t(sh, "sem.cancel"), .icon = CUI_ICON_X)) bbf_job_cancel(S.ij);
        }
        if (S.plan_rc == BBF_OK && S.plan.required_bytes) {
            const char *args[3]; args[0] = mb(b1, sizeof b1, S.plan.download_bytes); args[1] = mb(b2, sizeof b2, S.plan.installed_bytes); args[2] = mb(b3, sizeof b3, S.plan.required_bytes);
            fill(line, sizeof line, bb_t(sh, "sem.plan_sizes"), args, 3);
            small(sh, line);
        } else if (S.plan_rc && S.plan_msg[0]) cui_alert(sh->ui, bb_t(sh, "sem.plan_refused"), .description = S.plan_msg, .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        if (S.ij) bb_thinking(sh, bb_t(sh, "sem.installing"));
        else if (S.inst_rc == BBF_CANCELLED) small(sh, bb_t(sh, "sem.install_cancelled"));
        else if (S.inst_rc && S.inst_rc != BBF_OK) cui_alert(sh->ui, bb_t(sh, "sem.install_failed"), .description = S.inst_msg[0] ? S.inst_msg : bbf_status_name(S.inst_rc), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
    } else {
        if (cui_button(sh->ui, bb_t(sh, "sem.remove"), .icon = CUI_ICON_TRASH_2, .disabled = busy || !S.pm)) {
            if (PINS->engine_id) (void)be_unload(NULL);   /* BB-PRODUCT-INT06: idle engine unloaded on the main thread first */
            S.remove_rc = bbsem_install_remove((bbf_pkgmgr *)S.pm, S.act, PINS, S.remove_msg, sizeof S.remove_msg);
            bb_pkg_notify_changed("semantic-optional-remove");   /* PRV-008 */
        }
        if (S.remove_rc && S.remove_rc != BBF_OK) cui_alert(sh->ui, bb_t(sh, "sem.remove_failed"), .description = S.remove_msg, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
    }
    small(sh, bb_t(sh, "sem.rules_default"));
    bb_details_end(sh);
}

int bb_semopt_quiesce(int timeout_ms) {
    if (S.ij) { bbf_job_cancel(S.ij); bbf_job_wait(S.ij, timeout_ms); reap(); }
    if (S.ij) return BBF_E_BUSY;
    bb_ss_set_model_route(NULL);
    if (S.act) { bbsem_act_free(S.act); S.act = NULL; }
    if (S.ra) { bbsem_ra_adapter_free(S.ra); S.ra = NULL; }
    S.req_live = 0;
    return BBF_OK;
}
