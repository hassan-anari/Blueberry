/* SET-02 Packages & resources, SET-05 Updates & diagnostics and OV-05 Resource install (owner: B-UI).
 * Layouts: docs/design/layouts/SET-02-Packages-Resources.png, SET-05-Updates-Diagnostics.png,
 * shared/OV-05-Resource-Install-Missing-Pack.png. Phase 02 scope (owner review 2026-12-08, CR-003 §7 B adoption):
 *  - every value comes from the package / update service through the accepted contracts (bb_services.h); a NULL
 *    handle is shown as unavailable with its reason, never as loading and never as an empty success;
 *  - long or blocking calls (registry read, plan, install, import, update check) run as jobs on bbf_jobs: their
 *    pending state is the skeleton + "Thinking…", with cancel and a deadline; they also appear in the Job Center;
 *  - current installation comes only from the registry (package list "state"); a pin's "installed" key is historical
 *    and never read (CR3-03);
 *  - workspace pins are taken with storage's verified pin (bbf_pin_add_verified in the open workspace's scope, CR-003
 *    §7 D3 / CR-C-06, bound in bb_services.c), never while the registry is quarantined (CR3-04), never without an
 *    open workspace;
 *  - reconciled pins: "stale" may be released on the user's decision; "verification_pending" is listed apart and is
 *    never offered for release (CR3-02 / CR3-05);
 *  - network: authorized only for the user's explicit Check / Install, revoked when that action ends (CR-003 §6).
 *    Each action holds its OWN reference-counted grant (PH03-CR-001 N-11, bbf_net_grant_acquire/release), so one action
 *    ending never withdraws the network from another still running; the legacy process-wide bbf_net_authorize() is no
 *    longer used by the UI. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bb_pkg_import.h"
#ifdef BB_ENG_SUBTITLE_STUDIO
#include "bb_subtitle.h"
#include "bb_semantic_opt.h"   /* PRV-INT01: its install job joins the package-manager quiescence */
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
#include "bb_director.h"
#endif
#include "bbf/bbf_net.h"
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>   /* native folder / file dialogs (cui_app_file_dialog) */
#endif
#ifdef BB_HAVE_PROVISION
#include "bb_shell_provision.h"   /* PRV-R03 acquisition card: the one catalogue + download path of the accepted set */
#endif
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OP_TIMEOUT_LIST 30.0
#define OP_TIMEOUT_NET 120.0

typedef struct bb_op {
    bb_pending p;
    bbf_job *job;
    int kind, rc, found;
    uint64_t grant;   /* network grant held for this action (0: none) */
    char *out;                       /* owned JSON result */
    char a[160], b[64];              /* arguments (id, version / path) */
    const bb_pkg_service *pkg;
    const bb_update_service *upd;
    bb_pkg_service pkgv;             /* REQ-9: the job's own copy; the live service struct is refreshed every frame */
    bb_update_service updv;
    uint64_t rev_at_start;           /* PRV-008: registry revision when the job started (a list read before a change is re-read) */
    volatile int cur;                /* PRV-004: index (in plan order) of the package being imported */
    volatile double frac;            /* overall fraction of a batch import (0..1) */
    char msg[320];                   /* the service's failure detail (bbf_error.message) */
    char impact[512];                /* remove: the dependents / pins the registry names when it refuses */
} bb_op;
/* PRV-R02: OP_IMPORT is the planned local import (one Job Center job, packages in dependency order); OP_SCAN the planner;
 * OP_REMOVE / OP_VERIFY / OP_ROLLBACK the registry's lifecycle operations. PRV-R02-D01: no catalogue op here; the one
 * visible catalogue and download path of the accepted set is R03's provisioning card (BB_HAVE_PROVISION) */
enum { OP_LIST = 0, OP_UPDATE_CHECK, OP_PLAN, OP_INSTALL, OP_IMPORT, OP_SCAN, OP_REMOVE, OP_VERIFY, OP_ROLLBACK, OP_COUNT };
static bb_pkgi_plan g_plan;          /* written by OP_SCAN / OP_IMPORT while their job runs, read by the UI only when idle */
static char g_import_path[1024];     /* the folder or manifest the user chose (UI thread) */
static char g_scan_path[1024];       /* the copy the scan job reads */
static char g_confirm_remove[160];   /* "id\tversion" awaiting the user's confirmation ("" none) */
static bb_op g_ops[OP_COUNT];       /* UI thread owns them; a job only writes its own op until DONE */
static double g_timeout_scale = 1.0;   /* tests shorten the deadlines; the product never changes it */
void bb_ops_set_timeout_scale(double s) { g_timeout_scale = s > 0 ? s : 1.0; }

static void report(void *user, double fraction, const char *stage) { bbf_job_progress((bbf_job *)user, fraction, stage); }

/* PRV-004 batch import: every READY package of the plan, dependencies first, through the existing verified import
 * service. Engineering TEST trust: when the registry itself reports test trust, the exact pinned engineering key the
 * package's .sig names is added first (never an unknown key; a production manager refuses fixture keys anyway). Stops at
 * the first refusal (already imported packages stay: each import is its own verified transaction); cancellation is
 * honoured between packages and inside one through the service's cancel flag. */
typedef struct sub_pr { bbf_job *j; bb_op *o; int i, n; } sub_pr;
static void sub_report(void *user, double f, const char *stage) {
    sub_pr *s = (sub_pr *)user;
    double t = s->n > 0 ? ((double)s->i + (f < 0 ? 0 : f > 1 ? 1 : f)) / (double)s->n : 1.0;
    (void)stage;
    s->o->frac = t;
    bbf_job_progress(s->j, t, s->o->b);
}
static int import_batch(bb_op *o, bbf_job *j) {
    int i, rc = BBF_OK, n = g_plan.norder;
    o->found = 0;
    for (i = 0; i < n; i++) {
        bb_pkgi_item *it = &g_plan.items[g_plan.order[i]];
        bbf_error e;
        bbf_progress pr;
        sub_pr sp;
        const char *pub = NULL, *allow = NULL;
        if (bbf_job_cancelled(j)) { rc = BBF_CANCELLED; break; }
        o->cur = i;
        snprintf(o->b, sizeof o->b, "%.40s %.20s", it->id, it->version);
        o->frac = n ? (double)i / n : 0;
        bbf_job_progress(j, o->frac, o->b);
        memset(&e, 0, sizeof e);
        if (g_plan.test_trust && o->pkg->trust_add && bb_pkgi_engineering_key(it->key_id, &pub, &allow)) {
            int t = o->pkg->trust_add(o->pkg->pm, it->key_id, pub, allow, &e);   /* CONFLICT: already present */
            if (t != BBF_OK && t != BBF_E_CONFLICT) {
                it->result = t;
                snprintf(it->result_msg, sizeof it->result_msg, "%.250s", e.message);
                snprintf(o->msg, sizeof o->msg, "%.60s %.30s: %.220s", it->id, it->version, e.message);
                rc = t;
                break;
            }
            memset(&e, 0, sizeof e);
        }
        sp.j = j; sp.o = o; sp.i = i; sp.n = n;
        memset(&pr, 0, sizeof pr);
        pr.user = &sp;
        pr.report = sub_report;
        pr.cancel = bbf_job_cancel_flag(j);
        /* PRV-R02-D01: an accepted pinned identity (R03's set) goes through the ONE pinned provisioning service (exact
         * manifest/archive pins, its signer, rollback); anything else through the package manager's verified import */
        if (o->pkg->import_pinned && o->pkg->is_pinned && o->pkg->is_pinned(it->id, it->version))
            it->result = o->pkg->import_pinned(o->pkg->pm, it->dir, it->id, it->version, &pr, &e);
        else it->result = o->pkg->import_dir(o->pkg->pm, it->dir, it->id, it->version, &pr, &e);
        snprintf(it->result_msg, sizeof it->result_msg, "%.250s", it->result == BBF_OK ? "" : e.message);
        if (it->result != BBF_OK) {
            rc = bbf_job_cancelled(j) ? BBF_CANCELLED : it->result;
            snprintf(o->msg, sizeof o->msg, "%.60s %.30s: %.220s", it->id, it->version, e.message[0] ? e.message : bbf_status_name(it->result));
            break;
        }
        o->found++;
    }
    if (rc == BBF_OK) { o->frac = 1.0; bbf_job_progress(j, 1.0, o->b); }
    return rc;
}

static int op_fn(bbf_job *j, void *arg) {
    bb_op *o = (bb_op *)arg;
    bbf_error e;
    bbf_progress pr;
    memset(&e, 0, sizeof e);
    memset(&pr, 0, sizeof pr);
    pr.user = j;
    pr.report = report;
    pr.cancel = bbf_job_cancel_flag(j);
    switch (o->kind) {
    case OP_LIST:
        o->out = o->pkg->list_json(o->pkg->pm, &e);
        o->rc = o->out ? BBF_OK : (e.code ? e.code : BBF_E_INTERNAL);
        break;
    case OP_UPDATE_CHECK: o->rc = o->upd->check(o->upd->u, 1, &o->found, &e); break;
    case OP_PLAN: o->rc = o->pkg->plan(o->pkg->pm, o->a, o->b[0] ? o->b : NULL, &o->out, &e); break;
    case OP_INSTALL: o->rc = o->pkg->install(o->pkg->pm, o->a, o->b[0] ? o->b : NULL, &pr, &e); break;
    case OP_IMPORT: o->rc = import_batch(o, j); break;
    case OP_SCAN: {
        char *list = o->pkg->list_json ? o->pkg->list_json(o->pkg->pm, &e) : NULL;   /* NULL: the import service decides */
        o->rc = bb_pkgi_plan_build(g_scan_path, list, &g_plan);
        if (o->rc != BBF_OK) snprintf(o->msg, sizeof o->msg, "%.300s", g_plan.scan_detail);
        bbf_free(list);
        break;
    }
    case OP_REMOVE:
        o->impact[0] = 0;
        o->rc = o->pkg->remove ? o->pkg->remove(o->pkg->pm, o->a, o->b, o->impact, sizeof o->impact, &e) : BBF_E_UNAVAILABLE;
        break;
    case OP_VERIFY: o->rc = o->pkg->verify ? o->pkg->verify(o->pkg->pm, o->a, &e) : BBF_E_UNAVAILABLE; break;
    case OP_ROLLBACK: o->rc = o->pkg->rollback ? o->pkg->rollback(o->pkg->pm, o->a, &e) : BBF_E_UNAVAILABLE; break;
    default: o->rc = BBF_E_ARG;
    }
    if (o->rc != BBF_OK && !o->msg[0] && e.message[0]) snprintf(o->msg, sizeof o->msg, "%.300s", e.message);
    if (bbf_job_cancelled(j) && o->rc != BBF_OK) return BBF_CANCELLED;
    return o->rc;
}

/* ends this action's network grant (idempotent; other actions keep theirs) */
static void op_release_net(bb_op *o) {
    if (o->grant) { bbf_net_grant_release(o->grant); o->grant = 0; }
}

/* starts op `kind` as a job; returns 0 when it could not start (the outcome is set then) */
static int op_start(bb_shell *sh, int kind, const char *title, double timeout, int needs_net) {
    bb_op *o = &g_ops[kind];
    bbf_error e;
    if (o->p.state == BB_PEND_PENDING) return 0;
    bbf_free(o->out);
    o->out = NULL;
    o->kind = kind;
    o->rc = BBF_E_STATE;
    o->found = 0;
    o->cur = 0;
    o->frac = 0;
    o->msg[0] = 0;
    o->rev_at_start = bb_pkg_registry_revision();
    o->pkgv = *bb_services_pkg();
    o->updv = *bb_services_update();
    o->pkg = &o->pkgv;
    o->upd = &o->updv;
    o->grant = 0;
    if (needs_net && bbf_net_grant_acquire(title, &o->grant) != BBF_OK) {   /* the user's explicit action; ends with it */
        o->grant = 0;
        bb_pending_begin(&o->p, bbf_now(), timeout * g_timeout_scale, 0);
        bb_pending_finish(&o->p, BBF_E_BUSY);   /* no network could be granted: nothing is shown as running */
        return 0;
    }
    bb_pending_begin(&o->p, bbf_now(), timeout * g_timeout_scale, 0);
    o->job = sh->st->svc.jobs && sh->st->jobs_status == BBF_OK
                 ? bbf_job_submit((bbf_jobs *)sh->st->svc.jobs, "ui", title, op_fn, o, &e) : NULL;
    if (!o->job) {   /* no job service: nothing can run in the background, so nothing is shown as running */
        op_release_net(o);
        bb_pending_finish(&o->p, BBF_E_UNAVAILABLE);
        return 0;
    }
    if (sh->ui) cui_request_redraw(sh->ui);
    return 1;
}

/* workspace pins of the open workspace, reconciled once per context generation (not every frame) */
static struct { uint64_t gen; int valid, rc, dirty; char *report; } g_pins;

/* UI thread, every frame: collect finished jobs, enforce deadlines (a timed-out job is cancelled), end network grants */
static uint64_t g_seen_gen, g_seen_rev;
void bb_ops_poll(bb_shell *sh) {
    int k;
    if (bb_services_generation() != g_seen_gen) {   /* REQ-9: the root replaced a handle or the workspace */
        g_seen_gen = bb_services_generation();
        for (k = 0; k < OP_COUNT; k++)
            if (!g_ops[k].job && (k == OP_LIST || k == OP_PLAN)) memset(&g_ops[k].p, 0, sizeof g_ops[k].p);   /* re-read */
        g_pins.dirty = 1;
        if (sh->ui) cui_request_redraw(sh->ui);
    }
    if (bb_pkg_registry_revision() != g_seen_rev) {   /* PRV-008: a registry mutation ended somewhere (one load per frame) */
        g_seen_rev = bb_pkg_registry_revision();
        /* idle / finished projections are re-read when next shown; an in-flight read is re-read when it completes
         * (rev_at_start below), so a pre-change snapshot is never kept */
        if (!g_ops[OP_LIST].job) memset(&g_ops[OP_LIST].p, 0, sizeof g_ops[OP_LIST].p);
        g_pins.dirty = 1;
        if (sh->ui) cui_request_redraw(sh->ui);
    }
    for (k = 0; k < OP_COUNT; k++) {
        bb_op *o = &g_ops[k];
        if (!o->job) continue;
        if (o->p.state == BB_PEND_PENDING && bb_pending_tick(&o->p, bbf_now()) == BB_PEND_TIMED_OUT) bbf_job_cancel(o->job);
        if (o->p.state == BB_PEND_CANCELLED || o->p.state == BB_PEND_TIMED_OUT) bbf_job_cancel(o->job);
        if (!bbf_job_done(o->job)) {
            if (o->p.state == BB_PEND_PENDING) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.25f ? sh->pending_wake : 0.25f;
            continue;
        }
        bb_pending_finish(&o->p, bbf_job_result(o->job));   /* ignored when it already timed out / was cancelled */
        bbf_job_release(o->job);
        o->job = NULL;
        op_release_net(o);
        /* PRV-008: every mutation attempt that ENDED (done, failed, cancelled, timed out) may have changed the registry */
        if (k == OP_INSTALL || k == OP_IMPORT || k == OP_REMOVE || k == OP_VERIFY || k == OP_ROLLBACK) {
            static const char *const ORIGIN[OP_COUNT] = { 0, 0, 0, "central-install", "central-import", 0, "central-remove", "central-verify", "central-rollback" };
            bb_pkg_notify_changed(ORIGIN[k]);
        }
        if (k == OP_LIST && o->rev_at_start != bb_pkg_registry_revision()) memset(&o->p, 0, sizeof o->p);
        if (sh->ui) cui_request_redraw(sh->ui);
    }
}


void bb_ops_cancel_all(void) {
    int k;
#ifdef BB_HAVE_PROVISION
    bb_prov_ui_quiesce(10000);   /* PRV-INT01: no acquisition/import job outlives the shell */
#endif
#ifdef BB_HAVE_PREP
    bb_models_quiesce(10000);    /* PRV-INT01: no preparation job outlives the shell; its handle is closed */
#endif
    bbf_free(g_pins.report);
    memset(&g_pins, 0, sizeof g_pins);
    for (k = 0; k < OP_COUNT; k++) {
        bb_op *o = &g_ops[k];
        if (o->job) { bbf_job_cancel(o->job); bbf_job_wait(o->job, 10000); bbf_job_release(o->job); o->job = NULL; }
        op_release_net(o);
        bbf_free(o->out);
        memset(o, 0, sizeof *o);
    }
}

int bb_ops_quiesce(int timeout_ms) {
    int k, busy = 0;
    double until = bbf_now() + (timeout_ms > 0 ? timeout_ms : 0) / 1000.0;
    for (k = 0; k < OP_COUNT; k++) if (g_ops[k].job) bbf_job_cancel(g_ops[k].job);
    for (k = 0; k < OP_COUNT; k++) {
        bb_op *o = &g_ops[k];
        int left;
        if (!o->job) continue;
        left = (int)((until - bbf_now()) * 1000.0);
        if (!bbf_job_done(o->job) && bbf_job_wait(o->job, left > 0 ? left : 0) != BBF_OK && !bbf_job_done(o->job)) { busy = 1; continue; }
        bb_pending_finish(&o->p, BBF_CANCELLED);
        bbf_job_release(o->job);
        o->job = NULL;
        op_release_net(o);
        bbf_free(o->out);
        o->out = NULL;
        memset(&o->p, 0, sizeof o->p);   /* idle: the view starts again on the new handles */
    }
#ifdef BB_HAVE_PROVISION
    {   int left = (int)((until - bbf_now()) * 1000.0); if (bb_prov_ui_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1; }
#endif
#ifdef BB_HAVE_PREP
    {   /* PRV-INT01: model preparation imports into the same registry: joined before handles are replaced */
        int left = (int)((until - bbf_now()) * 1000.0);
        if (bb_models_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1;
    }
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    {   /* PH06-SS-I01: no Studio engine job runs while handles are replaced */
        int left = (int)((until - bbf_now()) * 1000.0);
        if (bb_ss_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1;
        /* PRV-INT01: the optional Semantic install job imports through the same package manager; the controller is
         * recreated lazily on the new handles by its card */
        left = (int)((until - bbf_now()) * 1000.0);
        if (bb_semopt_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1;
    }
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
    {   /* PH05-DS-I01: the Studio session (asset leases, frames) is closed before handles are replaced */
        int left = (int)((until - bbf_now()) * 1000.0);
        if (bb_ds_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1;
    }
#endif
    bbf_free(g_pins.report);
    memset(&g_pins, 0, sizeof g_pins);
    g_pins.dirty = 1;
    return busy ? BBF_E_BUSY : BBF_OK;
}

/* PRV-R03's agreed hook name: one registry-change notification for every path (re-reads the list, Media/Subtitle caps,
 * Director/Semantic availability and the models panel through bb_pkg_registry_revision) */
void bb_ops_refresh_list(void) { bb_pkg_notify_changed("provision"); }

int bb_op_state(int kind) { return kind >= 0 && kind < OP_COUNT ? g_ops[kind].p.state : -1; }
const char *bb_op_message(int kind) { return kind >= 0 && kind < OP_COUNT ? g_ops[kind].msg : ""; }
void bb_pkg_import_set_path(const char *path) { snprintf(g_import_path, sizeof g_import_path, "%s", path ? path : ""); }

static void op_cancel(bb_op *o) {
    if (o->p.state != BB_PEND_PENDING) return;
    bb_pending_finish(&o->p, BBF_CANCELLED);
    if (o->job) bbf_job_cancel(o->job);
}

/* ------------------------------------------------------------------ shared bits */
static void fixture_badge(bb_shell *sh, const char *fx) {
    if (fx) cui_badge(sh->ui, fx, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
}

static void unavailable_card(bb_shell *sh, const char *title_key, const char *why_key, const char *body_key) {
    cui_column(sh->ui, .width = CUI_FILL, .pad = 20, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .gap = 10,
               .bg = bb_c(sh, BB_ROLE_SURFACE)) {
        cui_row(sh->ui, .gap = 10) {
            bb_icon(sh, "cloud-off", 20, bb_c(sh, BB_ROLE_TEXT_MUTED));
            cui_text(sh->ui, bb_t(sh, title_key), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        }
        bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, why_key ? why_key : "svc.unavailable"));
        if (body_key) cui_text(sh->ui, bb_t(sh, body_key), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    }
}

static void mb(double bytes, char *out, size_t cap) {
    if (bytes < 0) snprintf(out, cap, "\xE2\x80\x94");   /* unknown: em dash, never 0 */
    else snprintf(out, cap, "%.1f MB", bytes / 1048576.0);
}

static const char *state_key(const char *st) {
    if (!strcmp(st, "installed")) return "pkg.state_installed";
    if (!strcmp(st, "verification_pending")) return "pkg.state_verification_pending";
    if (!strcmp(st, "broken")) return "pkg.state_broken";
    if (!strcmp(st, "removing")) return "pkg.state_removing";
    return "pkg.state_other";
}

/* PRV-R02 lifecycle: one operation at a time per kind; the button that started it shows its progress, the outcome is
 * one status line under the list (with the registry's own reason when it refused) */
static int lifecycle_busy(void) {
    return g_ops[OP_REMOVE].p.state == BB_PEND_PENDING || g_ops[OP_VERIFY].p.state == BB_PEND_PENDING ||
           g_ops[OP_ROLLBACK].p.state == BB_PEND_PENDING || g_ops[OP_IMPORT].p.state == BB_PEND_PENDING ||
           g_ops[OP_INSTALL].p.state == BB_PEND_PENDING;
}
static void lifecycle_start(bb_shell *sh, int kind, const char *id, const char *ver, const char *title_key) {
    bb_op *o = &g_ops[kind];
    snprintf(o->a, sizeof o->a, "%.95s", id);
    snprintf(o->b, sizeof o->b, "%.47s", ver ? ver : "");
    op_start(sh, kind, bb_t(sh, title_key), OP_TIMEOUT_NET * 2, 0);
}
static void lifecycle_outcome(bb_shell *sh) {
    static const int K[3] = { OP_REMOVE, OP_VERIFY, OP_ROLLBACK };
    static const char *const OK[3] = { "pkg.removed", "pkg.verified", "pkg.rolled_back" };
    static const char *const RUN[3] = { "pkg.removing", "pkg.verifying", "pkg.rolling_back" };
    int i;
    for (i = 0; i < 3; i++) {
        bb_op *o = &g_ops[K[i]];
        char line[1200];
        if (o->p.state == BB_PEND_IDLE) continue;
        if (o->p.state == BB_PEND_PENDING) { bb_thinking(sh, bb_t(sh, RUN[i])); continue; }
        if (o->p.state == BB_PEND_DONE) {
            snprintf(line, sizeof line, "%.120s: %.95s %.47s", bb_t(sh, OK[i]), o->a, o->b);
            bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, line);
        } else if (o->p.state == BB_PEND_CANCELLED || o->p.state == BB_PEND_TIMED_OUT) {
            bb_status_line(sh, "circle-x", BB_ROLE_TEXT_MUTED, bb_t(sh, o->p.state == BB_PEND_CANCELLED ? "state.cancelled" : "state.timed_out"));
        } else {
            /* actionable refusal: the registry's reason (dependents, pins, in use) rather than a bare code */
            const char *why = o->impact[0] ? o->impact : o->msg;
            /* a refused removal names who still needs the package (the generic sentence for its status reads as if
             * something were missing) */
            const char *what = K[i] == OP_REMOVE && o->impact[0] ? bb_t(sh, "pkg.remove_needed") : bb_status_sentence_s(sh, o->p.result);
            snprintf(line, sizeof line, "%.120s %.95s %.40s. %.120s %.380s", bb_t(sh, "pkg.op_refused"), o->a, o->b, what, why);
            bb_status_line(sh, "circle-alert", o->p.result == BBF_E_BUSY ? BB_ROLE_WARNING : BB_ROLE_ERROR, line);
        }
    }
}

/* ------------------------------------------------------------------ SET-02 */
/* the row's actions (Pin, Verify, Roll back, Remove); each control carries its own accessible name */
static void row_actions(bb_shell *sh, const bb_pkg_service *svc, const bb_pkg_row *r, int installed, int can_pin, int can_verify,
                        int can_rollback, int can_remove, const char *key) {
    cui_ctx *ui = sh->ui;
    char nm[256];
    if (cui_button(ui, bb_t(sh, "pkg.pin"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !can_pin,
                   .tooltip = bb_t(sh, svc->quarantined ? "pkg.pin_quarantined" : !svc->project_id ? "pkg.pin_no_workspace"
                                            : !installed ? "pkg.pin_not_installed" : "pkg.pin_tip"))) {
        bbf_error e;
        int rc = svc->pin(svc->pm, svc->project_id, r->id, r->version, &e);
        snprintf(sh->pkg_note, sizeof sh->pkg_note, "%.150s", bb_t(sh, rc == BBF_OK ? "pkg.pinned" : "pkg.pin_refused"));
        sh->pkg_pin_calls++;
        g_pins.dirty = 1;
    }
    snprintf(nm, sizeof nm, "%.60s: %.95s %.47s", bb_t(sh, "pkg.pin"), r->id, r->version);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", can_pin ? 0u : CUI_A11Y_DISABLED);
    if (svc->verify) {
        if (cui_button(ui, bb_t(sh, "pkg.verify"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = !can_verify,
                       .tooltip = bb_t(sh, r->active ? "pkg.verify_tip" : "pkg.verify_inactive")))
            lifecycle_start(sh, OP_VERIFY, r->id, r->version, "pkg.verifying");
        snprintf(nm, sizeof nm, "%.60s: %.95s %.47s", bb_t(sh, "pkg.verify"), r->id, r->version);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", can_verify ? 0u : CUI_A11Y_DISABLED);
    }
    if (svc->rollback && r->versions > 1 && r->active) {
        if (cui_button(ui, bb_t(sh, "pkg.rollback"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = !can_rollback,
                       .tooltip = bb_t(sh, r->loaded ? "pkg.in_use_tip" : "pkg.rollback_tip")))
            lifecycle_start(sh, OP_ROLLBACK, r->id, r->version, "pkg.rolling_back");
        snprintf(nm, sizeof nm, "%.60s: %.95s %.47s", bb_t(sh, "pkg.rollback"), r->id, r->version);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", can_rollback ? 0u : CUI_A11Y_DISABLED);
    }
    if (svc->remove) {
        if (cui_button(ui, bb_t(sh, "pkg.remove"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !can_remove,
                       .tooltip = bb_t(sh, r->loaded ? "pkg.in_use_tip" : "pkg.remove_tip")))
            snprintf(g_confirm_remove, sizeof g_confirm_remove, "%s", key);   /* removal needs a second, explicit decision */
        snprintf(nm, sizeof nm, "%.60s: %.95s %.47s", bb_t(sh, "pkg.remove"), r->id, r->version);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", can_remove ? 0u : CUI_A11Y_DISABLED);
    }
}

static void pkg_rows(bb_shell *sh, const bb_pkg_service *svc) {
    cui_ctx *ui = sh->ui;
    bb_op *o = &g_ops[OP_LIST];
    bb_pkg_row rows[48];
    int n, i, vp = 0, busy = lifecycle_busy(), narrow = sh->ui && cui_viewport_size(sh->ui).x < 1280.0f;
    if (o->p.state == BB_PEND_IDLE) op_start(sh, OP_LIST, bb_t(sh, "pkg.reading"), OP_TIMEOUT_LIST, 0);
    if (!bb_pending_surface(sh, &o->p, BB_SKEL_LIST, 4, bb_t(sh, "pkg.reading"))) {
        if (o->p.state == BB_PEND_PENDING) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) op_cancel(o);
        } else if (o->p.state != BB_PEND_IDLE &&
                   cui_button(ui, bb_t(sh, "path.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
            memset(&o->p, 0, sizeof o->p);
        lifecycle_outcome(sh);   /* the outcome of the operation that caused this re-read stays visible */
        return;
    }
    n = bb_pkg_rows(o->out, rows, 48, &vp);
    if (n < 0) { bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "pkg.list_unreadable")); return; }
    if (vp > 0) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "pkg.verification_pending_note"));
    sh->pkg_rows_shown = n;
    if (n == 0) {
        cui_empty_state(ui, bb_t(sh, "pkg.none"), .icon = CUI_ICON_PACKAGE, .description = bb_t(sh, "pkg.none_body_import"));
        lifecycle_outcome(sh);
        return;
    }
    for (i = 0; i < n && i < 48; i++) {
        const bb_pkg_row *r = &rows[i];
        /* current installation = the registry's state now; nothing else (CR3-03) */
        int installed = !strcmp(r->state, "installed");
        int can_pin = installed && !svc->quarantined && svc->project_id && svc->pin;
        /* removal: never while loaded (the registry refuses too), never while quarantined, never a pending version */
        int can_remove = svc->remove && !busy && !svc->quarantined && strcmp(r->state, "verification_pending") && !r->loaded;
        int can_verify = svc->verify && !busy && r->active;
        int can_rollback = svc->rollback && !busy && r->active && r->versions > 1 && !r->loaded;
        char ver[120], size[32], key[160];
        if (i) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
        snprintf(ver, sizeof ver, "%.47s \xC2\xB7 %.31s", r->version, r->kind[0] ? r->kind : "?");
        mb(r->disk_bytes, size, sizeof size);
        snprintf(key, sizeof key, "%.95s\t%.47s", r->id, r->version);
        cui_push_id_int(ui, i);
        cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 8, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, "package", 18, bb_c(sh, installed ? BB_ROLE_ACCENT : BB_ROLE_TEXT_MUTED));
            cui_column(ui, .width = CUI_FILL, .gap = 2) {
                cui_text(ui, r->id, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                cui_text(ui, ver, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                if (r->deps[0]) {
                    char dl[260];
                    snprintf(dl, sizeof dl, "%.40s %.200s", bb_t(sh, "pkg.depends_on"), r->deps);
                    cui_text(ui, dl, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
                }
            }
            cui_text(ui, size, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
            /* three independent facts: installed (registry state), active (the version features use), loaded (host) */
            cui_badge(ui, bb_t(sh, state_key(r->state)), .tone = installed ? CUI_TONE_SUCCESS
                                                               : !strcmp(r->state, "verification_pending") ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL);
            if (r->active) cui_badge(ui, bb_t(sh, "pkg.badge_active"), .tone = CUI_TONE_INFO);
            if (r->loaded) cui_badge(ui, bb_t(sh, "pkg.badge_loaded"), .tone = CUI_TONE_WARNING);
            if (!narrow) row_actions(sh, svc, r, installed, can_pin, can_verify, can_rollback, can_remove, key);
        }
        if (narrow)   /* PRV-R02-D01: below 1280 px the actions take their own wrapping line (beside the badges they overflowed) */
            cui_row(ui, .gap = 8, .wrap = true, .pad_y = 2) {
                cui_box(ui, .width = CUI_PX(18), .height = CUI_PX(1)) {}   /* aligned under the text, past the icon */
                row_actions(sh, svc, r, installed, can_pin, can_verify, can_rollback, can_remove, key);
            }
        if (!strcmp(g_confirm_remove, key)) {
            cui_push_id_int(ui, 7000);   /* own id scope: the confirmation's "Remove" is not the row's "Remove" */
            cui_row(ui, .width = CUI_FILL, .gap = 8, .pad_y = 4, .align = CUI_ALIGN_CENTER) {
                char q[300];
                snprintf(q, sizeof q, "%.120s %.95s %.47s?", bb_t(sh, "pkg.remove_confirm"), r->id, r->version);
                cui_text(ui, q, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                if (cui_button(ui, bb_t(sh, "pkg.remove_yes"), .variant = CUI_BUTTON_DANGER, .size = CUI_SIZE_SM, .disabled = !can_remove)) {
                    lifecycle_start(sh, OP_REMOVE, r->id, r->version, "pkg.removing");
                    g_confirm_remove[0] = 0;
                }
                if (cui_button(ui, bb_t(sh, "pkg.remove_keep"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) g_confirm_remove[0] = 0;
            }
            cui_pop_id(ui);
        }
        cui_pop_id(ui);
    }
    lifecycle_outcome(sh);
    if (sh->pkg_note[0]) bb_status_line(sh, "info", BB_ROLE_INFO, sh->pkg_note);
    if (cui_button(ui, bb_t(sh, "pkg.refresh"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW))
        memset(&o->p, 0, sizeof o->p);   /* explicit re-read (the list also follows every registry change by itself) */
}

/* ------------------------------------------------------------------ PRV-004: add packages from this device */
static void plan_row(bb_shell *sh, const bb_pkgi_item *it, int idx, int pos, int running) {
    cui_ctx *ui = sh->ui;
    static const char *const SK[] = { "pkgi.st_ready", "pkgi.st_present", "pkgi.st_missing_dep", "pkgi.st_invalid", "pkgi.st_unsigned",
                                      "pkgi.st_no_archive", "pkgi.st_duplicate", "pkgi.st_conflict", "pkgi.st_cycle", "pkgi.st_unselected" };
    char nm[200], sz[32], dl[300];
    int st = it->status >= 0 && it->status <= BB_PKGI_UNSELECTED ? it->status : BB_PKGI_INVALID;
    int tone = st == BB_PKGI_READY ? CUI_TONE_INFO : st == BB_PKGI_PRESENT ? CUI_TONE_SUCCESS
             : st == BB_PKGI_DUPLICATE || st == BB_PKGI_UNSELECTED ? CUI_TONE_NEUTRAL : CUI_TONE_DANGER;
    const char *badge = bb_t(sh, SK[st]);
    if (!running && st == BB_PKGI_READY && it->result != 1) {   /* after a run: what actually happened to this package */
        badge = bb_t(sh, it->result == BBF_OK ? "pkgi.res_imported" : it->result == BBF_CANCELLED ? "state.cancelled" : "pkgi.res_failed");
        tone = it->result == BBF_OK ? CUI_TONE_SUCCESS : it->result == BBF_CANCELLED ? CUI_TONE_NEUTRAL : CUI_TONE_DANGER;
    }
    snprintf(nm, sizeof nm, "%.95s %.47s", it->id[0] ? it->id : "?", it->version);
    mb(it->archive_bytes, sz, sizeof sz);
    cui_push_id_int(ui, 5000 + idx);
    cui_row(ui, .width = CUI_FILL, .gap = 10, .pad_y = 4, .align = CUI_ALIGN_CENTER) {
        char p[16];
        snprintf(p, sizeof p, pos > 0 ? "%d." : "", pos);
        cui_text(ui, p, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(24), .tabular = true);
        cui_column(ui, .width = CUI_FILL, .gap = 2) {
            cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
            if (!running && st == BB_PKGI_READY && it->result != 1 && it->result != BBF_OK && it->result_msg[0])
                snprintf(dl, sizeof dl, "%.290s", it->result_msg);
            else snprintf(dl, sizeof dl, "%.31s%s%.250s", it->kind, it->detail[0] ? " \xC2\xB7 " : "", it->detail);
            cui_text(ui, dl, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
        }
        cui_text(ui, sz, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
        cui_badge(ui, badge, .tone = tone);
    }
    cui_pop_id(ui);
}

/* PRV-INT01: one native local import path. R03's card and its first-use offer no longer carry a folder form of their own;
 * "Install from a folder" opens this screen at R02's import section, whose accepted pinned identities run through R03's
 * verified pinned service (bb_pkg_service.import_pinned = bb_prov_plan + bb_prov_run). */
static cui_id g_import_panel_id;
static int g_import_focus;
void bb_pkg_request_import_focus(void) { g_import_focus = 12; }
void bb_pkg_content_after(bb_shell *sh) {
    const bb_location *loc;
    cui_rect r;
    if (!g_import_focus || !sh || !sh->ui) return;
    loc = bb_router_current(&sh->st->router);
    g_import_focus--;
    r = g_import_panel_id ? cui_get_rect(sh->ui, g_import_panel_id) : (cui_rect){ 0, 0, 0, 0 };
    if (!loc || loc->index != bb_router_find_id("SET-02") || r.w <= 0 || r.h <= 0) { if (g_import_focus) cui_request_redraw(sh->ui); return; }
    cui_scroll_reveal(sh->ui, "content", g_import_panel_id);
    cui_request_redraw(sh->ui);
    g_import_focus = 0;
}

static void import_panel(bb_shell *sh, const bb_pkg_service *svc) {
    cui_ctx *ui = sh->ui;
    bb_op *scan = &g_ops[OP_SCAN], *imp = &g_ops[OP_IMPORT];
    int scanning = scan->p.state == BB_PEND_PENDING, importing = imp->p.state == BB_PEND_PENDING, i;
    int can_check = svc->import_dir && !scanning && !importing && !svc->quarantined;
    g_import_panel_id = bb_panel_begin_id(sh, "pkg-import", bb_t(sh, "pkgi.title"), "upload");   /* PRV-INT01: focus target */
    cui_text(ui, bb_t(sh, "pkgi.body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    for (i = 0; ui && i < cui_dropped_file_count(ui); i++)   /* a folder or manifest dropped on the page */
        if (!importing && !scanning) snprintf(g_import_path, sizeof g_import_path, "%s", cui_dropped_file(ui, i));
    cui_input(ui, "pkg-import-path", g_import_path, sizeof g_import_path, .label = bb_t(sh, "pkgi.path"),
              .placeholder = "D:\\blueberry-eng\\engineering", .width = CUI_FILL, .disabled = importing);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pkgi.path"), g_import_path, importing ? CUI_A11Y_DISABLED : 0u);
    /* PRV-R02-D01: actions on their own wrapping row (at 1024 px the labels were truncated beside the field) */
    cui_row(ui, .gap = 8, .wrap = true) {
#if defined(BB_UI_WIN32)
        if (cui_button(ui, bb_t(sh, "pkgi.browse_folder"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_FOLDER_OPEN, .disabled = importing)) {
            char out[1024] = "";
            cui_file_dialog_opts fo;
            memset(&fo, 0, sizeof fo);
            fo.kind = CUI_FILE_FOLDER; fo.title = bb_t(sh, "pkgi.title");
            if (cui_app_file_dialog(sh->app, &fo, out, sizeof out)) { snprintf(g_import_path, sizeof g_import_path, "%s", out); can_check = !scanning; }
        }
        if (cui_button(ui, bb_t(sh, "pkgi.browse_file"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_FILE, .disabled = importing)) {
            char out[1024] = "";
            cui_file_dialog_opts fo;
            memset(&fo, 0, sizeof fo);
            fo.kind = CUI_FILE_OPEN; fo.title = bb_t(sh, "pkgi.title"); fo.filter_name = bb_t(sh, "pkgi.filter"); fo.filter = "json;zip";
            if (cui_app_file_dialog(sh->app, &fo, out, sizeof out)) snprintf(g_import_path, sizeof g_import_path, "%s", out);
        }
#endif
        if (cui_button(ui, bb_t(sh, "pkgi.check"), .variant = CUI_BUTTON_OUTLINE, .disabled = !can_check || !g_import_path[0])) {
            snprintf(g_scan_path, sizeof g_scan_path, "%s", g_import_path);
            memset(&imp->p, 0, sizeof imp->p);
            op_start(sh, OP_SCAN, bb_t(sh, "pkgi.checking"), OP_TIMEOUT_LIST, 0);
        }
    }
    if (!svc->import_dir) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "pkgi.unavailable"));
    if (svc->quarantined) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "pkg.quarantined"));
    if (scan->p.state == BB_PEND_PENDING) {
        bb_thinking(sh, bb_t(sh, "pkgi.checking"));
        if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) op_cancel(scan);
    } else if (scan->p.state == BB_PEND_FAILED) {
        char line[420];
        snprintf(line, sizeof line, "%.100s %.300s", bb_t(sh, "pkgi.nothing_found"), scan->msg);
        bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, line);
    } else if (scan->p.state == BB_PEND_CANCELLED || scan->p.state == BB_PEND_TIMED_OUT) {
        bb_status_line(sh, "circle-x", BB_ROLE_TEXT_MUTED, bb_t(sh, scan->p.state == BB_PEND_CANCELLED ? "state.cancelled" : "state.timed_out"));
    } else if (scan->p.state == BB_PEND_DONE && g_plan.scan_rc == BBF_OK) {
        char a[32], b[32], line[300];
        int pos = 0, k;
        /* the plan: import order first (numbered), then everything that will not be imported, each with its reason */
        for (k = 0; k < g_plan.norder; k++) plan_row(sh, &g_plan.items[g_plan.order[k]], g_plan.order[k], ++pos, importing);
        for (k = 0; k < g_plan.n; k++) if (g_plan.items[k].status != BB_PKGI_READY) plan_row(sh, &g_plan.items[k], k, 0, importing);
        if (g_plan.scan_detail[0]) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, g_plan.scan_detail);
        mb(g_plan.nready ? g_plan.total_archive : -1, a, sizeof a);
        mb(g_plan.nready ? g_plan.total_disk : -1, b, sizeof b);
        snprintf(line, sizeof line, "%.60s %d \xC2\xB7 %.40s %.31s \xC2\xB7 %.40s %.31s", bb_t(sh, "pkgi.to_import"), g_plan.nready,
                 bb_t(sh, "pkgi.archives"), a, bb_t(sh, "ov05.disk"), b);
        cui_text(ui, line, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        sh->pkg_plan_ready = g_plan.nready;
        sh->pkg_plan_refused = g_plan.nrefused;
        if (importing) {
            char st[200];
            snprintf(st, sizeof st, "%.80s %.64s (%d / %d)", bb_t(sh, "pkgi.importing"), imp->b, imp->cur + 1, g_plan.norder);
            cui_progress(ui, (float)imp->frac, .label = st, .show_value = true, .width = CUI_FILL);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) op_cancel(imp);
        } else {
            int can_import = g_plan.nready > 0 && svc->import_dir && !svc->quarantined && !lifecycle_busy();
            if (imp->p.state == BB_PEND_DONE) {
                char ok[200];
                snprintf(ok, sizeof ok, "%.120s %d", bb_t(sh, "pkgi.done"), imp->found);
                bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, ok);
            } else if (imp->p.state == BB_PEND_CANCELLED || imp->p.state == BB_PEND_TIMED_OUT) {
                char c[200];
                snprintf(c, sizeof c, "%.120s %d", bb_t(sh, "pkgi.cancelled_after"), imp->found);
                bb_status_line(sh, "circle-x", BB_ROLE_TEXT_MUTED, c);
            } else if (imp->p.state == BB_PEND_FAILED) {
                char f[500];
                snprintf(f, sizeof f, "%.80s %.80s %.320s", bb_t(sh, "pkgi.failed"), bb_status_sentence_s(sh, imp->p.result), imp->msg);
                bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, f);
            }
            if (imp->p.state == BB_PEND_IDLE) {
                char lbl[120];
                snprintf(lbl, sizeof lbl, "%.80s (%d)", bb_t(sh, "pkgi.import"), g_plan.nready);
                if (cui_button(ui, lbl, .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = !can_import))
                    op_start(sh, OP_IMPORT, bb_t(sh, "pkgi.job_title"), OP_TIMEOUT_NET * 10, 0);   /* local files: no network */
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pkgi.import"), "", can_import ? 0u : CUI_A11Y_DISABLED);
            } else if (cui_button(ui, bb_t(sh, imp->p.state == BB_PEND_DONE ? "pkgi.check_again" : "path.retry"), .variant = CUI_BUTTON_OUTLINE,
                                  .disabled = !can_check)) {
                /* retry = plan again from the current registry (imported ones become "already installed"), then import */
                snprintf(g_scan_path, sizeof g_scan_path, "%s", g_import_path[0] ? g_import_path : g_scan_path);
                memset(&imp->p, 0, sizeof imp->p);
                op_start(sh, OP_SCAN, bb_t(sh, "pkgi.checking"), OP_TIMEOUT_LIST, 0);
            }
        }
    }
    cui_text(ui, bb_t(sh, "pkgi.trust_note"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    bb_panel_end(sh);
}

static void pin_section(bb_shell *sh, const bb_pkg_service *svc) {
    cui_ctx *ui = sh->ui;
    bb_pin_row stale[16], pend[16];
    int ns = 0, np = 0, ok = 0, i;
    char *pins = NULL, *report = NULL;
    bbf_error e;
    bb_panel_begin(sh, bb_t(sh, "pins.title"), "link");
    if (!svc->store || !svc->pin_list_json || !svc->reconcile) {
        bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "pins.no_workspace"));
        bb_panel_end(sh);
        return;
    }
    if (svc->fixture || g_pins.dirty || !g_pins.valid || g_pins.gen != bb_services_generation()) {
        /* N-3: D lists verification_pending entries inside "stale"; bb_pin_report keeps them apart by reason */
        bbf_free(g_pins.report);
        g_pins.report = NULL;
        pins = svc->pin_list_json(svc->store, &e);
        g_pins.rc = pins ? svc->reconcile(svc->pm, pins, &g_pins.report, &e) : (e.code ? e.code : BBF_E_IO);
        bbf_free(pins);
        pins = NULL;
        g_pins.gen = bb_services_generation();
        g_pins.valid = g_pins.rc != BBF_E_BUSY;   /* busy: try again on a later frame, nothing shown as a result */
        g_pins.dirty = 0;
        if (!g_pins.valid && sh->ui) cui_request_wakeup(ui, 0.5f);
    }
    report = g_pins.report;
    if (g_pins.rc == BBF_E_BUSY) {
        bb_status_line(sh, "clock", BB_ROLE_TEXT_MUTED, bb_t(sh, "svc.busy"));
    } else if (g_pins.rc != BBF_OK || bb_pin_report(report, stale, 16, &ns, pend, 16, &np, &ok) != BBF_OK) {
        bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "pins.unreadable"));
    } else {
        char line[200], a[24], d[64];
        snprintf(a, sizeof a, "%d", ok);
        bb_digits(sh->st->locale, sh->st->digits, a, d, sizeof d);
        snprintf(line, sizeof line, "%.40s %.150s", d, bb_t(sh, "pins.ok"));
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, line);
        cui_text(ui, bb_t(sh, "pins.stale"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (!ns) cui_text(ui, bb_t(sh, "pins.none"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        for (i = 0; i < ns && i < 16; i++) {
            char nm[200];
            cui_push_id_int(ui, 1000 + i);
            cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
                snprintf(nm, sizeof nm, "%.95s %.47s", stale[i].package_id, stale[i].version);
                cui_text(ui, nm, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
                cui_badge(ui, stale[i].reason, .tone = CUI_TONE_NEUTRAL);
                if (cui_button(ui, bb_t(sh, "pins.release"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !svc->pin_release)) {
                    svc->pin_release(svc->store, stale[i].pin_id, &e);   /* only on the user's decision */
                    sh->pkg_release_calls++;
                    g_pins.dirty = 1;
                }
                snprintf(nm, sizeof nm, "%.40s: %.95s %.47s", bb_t(sh, "pins.release"), stale[i].package_id, stale[i].version);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", 0);
            }
            cui_pop_id(ui);
        }
        /* never offered for release until verification decides (CR3-02 / CR3-05) */
        cui_text(ui, bb_t(sh, "pins.pending"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (!np) cui_text(ui, bb_t(sh, "pins.none"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        else bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "pins.pending_body"));
        for (i = 0; i < np && i < 16; i++) {
            char nm[200];
            snprintf(nm, sizeof nm, "%.95s %.47s", pend[i].package_id, pend[i].version);
            cui_text(ui, nm, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR);
        }
        sh->pins_stale_shown = ns;
        sh->pins_pending_shown = np;
    }
    if (svc->fixture) {   /* fixtures change between frames in tests: never cached */
        bbf_free(g_pins.report);
        g_pins.report = NULL;
        g_pins.valid = 0;
    }
    bb_panel_end(sh);
}


int bb_rec_parse(const char *json, char cls[40], char token[160], int *kind);
/* ------------------------------------------------------------------ OD-9 / INT4 R-9: registry recovery (explicit)
 * Reached through bbf_ui_context.recovery_ops (1.4.0). Rules: every offer comes from a FRESH diagnosis the user asked
 * for; nothing changes without the user's explicit confirmation of exactly the diagnosis shown (its token); BUSY means
 * another process holds the registry: retry, which diagnoses again; CONFLICT means the state changed since it was
 * shown: the new diagnosis is shown instead; STATE: no recovery applies. An interrupted set-aside is offered only as
 * Complete or Roll back. Nothing is deleted (files are set aside beside RECOVERY.json). Main thread. */
typedef struct rec_view {
    char cls[40], token[160], msg_key[48];
    int kind;            /* 0 none, 1 set aside, 2 resume */
    int have, confirmed, last_rc;
} rec_view;
static rec_view g_rec;

static const bbf_ui_recovery_ops *rec_ops(void) {
    const bbf_ui_context *c = bb_services_context();
    if (c && BBF_STRUCT_HAS(c, bbf_ui_context, recovery_ops) && c->recovery_ops && c->recovery_ops->abi == 1 &&
        BBF_STRUCT_HAS(c->recovery_ops, bbf_ui_recovery_ops, resume))
        return c->recovery_ops;
    return NULL;
}

/* parses a blueberry.pkg_diagnosis.v1 document into the view (0 ok) */
int bb_rec_parse(const char *json, char cls[40], char token[160], int *kind) {
    cJSON *d = json ? cJSON_Parse(json) : NULL, *v, *r;
    cls[0] = token[0] = 0;
    *kind = 0;
    if (!cJSON_IsObject(d) || !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(d, "schema")) ||
        strcmp(cJSON_GetObjectItemCaseSensitive(d, "schema")->valuestring, "blueberry.pkg_diagnosis.v1")) { cJSON_Delete(d); return -1; }
    v = cJSON_GetObjectItemCaseSensitive(d, "classification");
    if (cJSON_IsString(v)) snprintf(cls, 40, "%s", v->valuestring);
    r = cJSON_GetObjectItemCaseSensitive(d, "recovery");
    if (!strcmp(cls, "interrupted_recovery")) {
        if (cJSON_IsObject(r) && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "resume_allowed")) &&
            cJSON_IsString(cJSON_GetObjectItemCaseSensitive(r, "confirmation"))) {
            snprintf(token, 160, "%s", cJSON_GetObjectItemCaseSensitive(r, "confirmation")->valuestring);
            *kind = 2;
        }
    } else if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(d, "set_aside_allowed")) &&
               cJSON_IsString(cJSON_GetObjectItemCaseSensitive(d, "confirmation"))) {
        snprintf(token, 160, "%s", cJSON_GetObjectItemCaseSensitive(d, "confirmation")->valuestring);
        *kind = 1;
    }
    cJSON_Delete(d);
    return 0;
}

static void rec_diagnose(const bbf_ui_recovery_ops *o) {
    bbf_error e;
    char *j = o->diagnose_json(o->user, &e);
    memset(&g_rec, 0, sizeof g_rec);
    if (!j || bb_rec_parse(j, g_rec.cls, g_rec.token, &g_rec.kind) != 0) snprintf(g_rec.msg_key, sizeof g_rec.msg_key, "rec.diag_failed");
    else g_rec.have = 1;
    bbf_free(j);
}

static void rec_act(const bbf_ui_recovery_ops *o, int action) {
    bbf_error e;
    char *report = NULL;
    int rc;
    if (!g_rec.have || !g_rec.confirmed || !g_rec.token[0]) return;   /* never without the shown token + confirmation */
    rc = action == 0 ? o->set_aside(o->user, g_rec.token, &report, &e) : o->resume(o->user, g_rec.token, action, &report, &e);
    bbf_free(report);
    if (rc == BBF_E_CONFLICT) {   /* changed since shown: show the new diagnosis, nothing changed */
        rec_diagnose(o);
        snprintf(g_rec.msg_key, sizeof g_rec.msg_key, "rec.changed");
    } else {
        g_rec.have = 0;           /* every outcome needs a fresh diagnosis before the next action */
        g_rec.confirmed = 0;
        snprintf(g_rec.msg_key, sizeof g_rec.msg_key, "%s",
                 rc == BBF_OK ? "rec.done" : rc == BBF_E_BUSY ? "rec.busy" : rc == BBF_E_STATE ? "rec.not_applicable" : "rec.failed");
    }
    g_rec.last_rc = rc;
}

static void recovery_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bbf_ui_recovery_ops *o = rec_ops();
    if (!o) return;
    bb_panel_begin(sh, bb_t(sh, "rec.title"), "shield");
    cui_text(ui, bb_t(sh, "rec.body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    if (g_rec.msg_key[0]) bb_status_line(sh, "info", g_rec.last_rc == BBF_OK ? BB_ROLE_INFO : BB_ROLE_WARNING, bb_t(sh, g_rec.msg_key));
    if (g_rec.have) {
        cui_text(ui, g_rec.cls, .font = sh->f_semibold, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        if (g_rec.kind == 0) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "rec.none"));
        else {
            cui_text(ui, bb_t(sh, g_rec.kind == 1 ? "rec.set_aside_body" : "rec.resume_body"), .size = 13,
                     .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            {
                bool c = g_rec.confirmed != 0;
                cui_switch(ui, bb_t(sh, "rec.confirm"), &c, .disabled = false);
                g_rec.confirmed = c;
            }
            cui_row(ui, .gap = 8) {
                if (g_rec.kind == 1) {
                    if (cui_button(ui, bb_t(sh, "rec.set_aside"), .variant = CUI_BUTTON_DEFAULT, .disabled = !g_rec.confirmed)) rec_act(o, 0);
                } else {
                    if (cui_button(ui, bb_t(sh, "rec.complete"), .variant = CUI_BUTTON_DEFAULT, .disabled = !g_rec.confirmed))
                        rec_act(o, BBF_PKG_RESUME_COMPLETE);
                    if (cui_button(ui, bb_t(sh, "rec.rollback"), .variant = CUI_BUTTON_OUTLINE, .disabled = !g_rec.confirmed))
                        rec_act(o, BBF_PKG_RESUME_ROLLBACK);
                }
            }
        }
    }
    if (cui_button(ui, bb_t(sh, g_rec.last_rc == BBF_E_BUSY ? "rec.retry" : "rec.diagnose"), .variant = CUI_BUTTON_OUTLINE,
                   .size = CUI_SIZE_SM))
        rec_diagnose(o);
    bb_panel_end(sh);
}

void bb_view_packages(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_pkg_service *svc = bb_services_pkg();
    fixture_badge(sh, svc->fixture);
    if (!svc->pm) {
        unavailable_card(sh, "pkg.title", svc->why_key, "pkg.unavailable_body");
        recovery_panel(sh);   /* explicit, user-confirmed registry recovery (OD-9) */
        return;
    }
    if (svc->quarantined)
        cui_alert(ui, bb_t(sh, "pkg.quarantined"), .description = bb_t(sh, "pkg.quarantined_body"), .tone = CUI_TONE_WARNING,
                  .icon = CUI_ICON_TRIANGLE_ALERT);
    /* PRV-004: the local import entry is part of the page in every state (empty registry included) */
    /* PRV-R02-D01 final composition (R02 owns this screen; each section's owner keeps its own file):
     *   1 Get packages      R03 card: the one catalogue of the accepted set + anonymous download (BB_HAVE_PROVISION)
     *   2 Add from device   R02: local folder/manifest import; accepted pinned identities run through R03's service
     *   3 Installed         R02: registry rows, lifecycle (Verify, Roll back, Remove with confirmation)
     *   4 Pins              existing workspace pins
     *   5 Models            R09: models prepared on this device (BB_HAVE_PREP)
     * No other section downloads or installs. */
#ifdef BB_HAVE_PROVISION
    bb_prov_card(sh);
#endif
    import_panel(sh, svc);
    bb_panel_begin_id(sh, "pkg-installed", bb_t(sh, "pkg.installed"), "package");
    pkg_rows(sh, svc);
    bb_panel_end(sh);
    pin_section(sh, svc);
#ifdef BB_HAVE_PREP
    bb_models_panel(sh);   /* after the pins, as R09 placed it (#140): the central rows and pins keep their positions */
#endif
}

/* ------------------------------------------------------------------ SET-05 */
static void diag_row(bb_shell *sh, const char *name_key, int ok, const char *value) {
    cui_row(sh->ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, ok ? "circle-check" : "circle-alert", 16, bb_c(sh, ok ? BB_ROLE_SUCCESS : BB_ROLE_TEXT_MUTED));
        cui_text(sh->ui, bb_t(sh, name_key), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(180));
        cui_text(sh->ui, value, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    }
}
/* SET-05 component health (BB-UX02 S-01): a human state on the row; the technical code only in the Details list */
static void diag_status_row(bb_shell *sh, const char *name_key, int code) {
    diag_row(sh, name_key, code == BBF_OK, bb_health_text(sh->st->locale, code));
}

void bb_view_updates(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_update_service *u = bb_services_update();
    const bb_pkg_service *p = bb_services_pkg();
    bb_op *o = &g_ops[OP_UPDATE_CHECK];
    fixture_badge(sh, u->fixture);
    bb_panel_begin(sh, bb_t(sh, "upd.title"), "refresh-cw");
    cui_row(ui, .gap = 12) {
        cui_text(ui, bb_t(sh, "upd.installed"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(180));
        cui_text(ui, bbf_build()->core_version, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
    }
    if (!u->u) {
        bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, u->why_key ? u->why_key : "svc.unavailable"));
        cui_text(ui, bb_t(sh, "upd.unavailable_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    } else {
        int pending = o->p.state == BB_PEND_PENDING;
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "upd.check"), .variant = CUI_BUTTON_DEFAULT, .icon = CUI_ICON_REFRESH_CW, .disabled = pending))
                op_start(sh, OP_UPDATE_CHECK, bb_t(sh, "upd.checking"), OP_TIMEOUT_NET, 1);
            if (pending) {
                bool hit = cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0);
                if (hit) op_cancel(o);
            }
        }
        if (o->p.state == BB_PEND_IDLE) cui_text(ui, bb_t(sh, "upd.never_auto"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        else if (bb_pending_surface(sh, &o->p, BB_SKEL_CARD, 2, bb_t(sh, "upd.checking")))
            bb_status_line(sh, o->found ? "download" : "circle-check", o->found ? BB_ROLE_INFO : BB_ROLE_SUCCESS,
                           bb_t(sh, o->found ? "upd.available" : "upd.up_to_date"));
    }
    bb_panel_end(sh);
    bb_panel_begin(sh, bb_t(sh, "diag.title"), "activity");
    diag_status_row(sh, "diag.jobs", sh->st->jobs_status);
    diag_status_row(sh, "diag.settings", sh->st->settings_status);
    diag_row(sh, "diag.packages", p->pm != NULL, p->pm ? (p->quarantined ? bb_t(sh, "pkg.quarantined") : bb_t(sh, "health.ok")) : bb_t(sh, p->why_key ? p->why_key : "svc.unavailable"));
    diag_row(sh, "diag.updates", u->u != NULL, u->u ? bb_t(sh, "health.ok") : bb_t(sh, u->why_key ? u->why_key : "svc.unavailable"));
    diag_row(sh, "diag.network", 1, bb_t(sh, bbf_net_authorized() ? "diag.net_authorized" : "diag.net_none"));
    {   /* BB-UX02 S-01: SET-05 is the home of technical detail, behind a disclosure in human-first form */
        static bool diag_details;
        if (bb_details_begin(sh, "diag-details", &diag_details)) {
            char raw[80];
            snprintf(raw, sizeof raw, "%s (%d)", bbf_status_name(sh->st->jobs_status), sh->st->jobs_status);
            bb_details_row(sh, bb_t(sh, "diag.jobs"), raw);
            snprintf(raw, sizeof raw, "%s (%d)", bbf_status_name(sh->st->settings_status), sh->st->settings_status);
            bb_details_row(sh, bb_t(sh, "diag.settings"), raw);
            bb_details_row(sh, bb_t(sh, "diag.publisher"), bb_identity_publisher(sh->st->locale));
            bb_details_row(sh, bb_t(sh, "diag.build"), bb_identity_about(sh->st->locale));
            bb_details_end(sh);
        }
    }
    cui_button(ui, bb_t(sh, "diag.export"), .variant = CUI_BUTTON_OUTLINE, .disabled = true, .tooltip = bb_t(sh, "diag.export_na"));
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "diag.export"), "", CUI_A11Y_DISABLED);
    bb_panel_end(sh);
    /* BB-UX02 (SET-05-2): approved "What's new" and "Update history" regions kept in place with truthful states */
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_GROW(1)) {
            bb_notice n = { .kind = BB_NOTICE_LIMITATION, .title = bb_t(sh, "upd.notes_none"), .body = bb_t(sh, "upd.notes_none_desc"),
                            .status = BBF_OK };
            bb_region_unavailable(sh, "upd-notes", bb_t(sh, "upd.notes_title"), "file-text", &n, 64.0f);
        }
        cui_column(ui, .width = CUI_GROW(1)) {
            bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "upd.history_na"), .body = bb_t(sh, "upd.history_na_desc"),
                            .status = BBF_OK };
            bb_region_unavailable(sh, "upd-history", bb_t(sh, "upd.history_title"), "history", &n, 64.0f);
        }
    }
}

/* ------------------------------------------------------------------ OV-05 */
void bb_ov05_open(bb_shell *sh, const char *package_id) {
    sh->ov05_open = true;
    snprintf(sh->ov05_id, sizeof sh->ov05_id, "%.95s", package_id ? package_id : "");
    memset(&g_ops[OP_PLAN].p, 0, sizeof g_ops[OP_PLAN].p);
    if (sh->ui) cui_request_redraw(sh->ui);
}

void bb_ov05(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_pkg_service *svc = bb_services_pkg();
    bb_op *plan = &g_ops[OP_PLAN];
    if (!sh->ov05_open) return;
    cui_dialog(ui, bb_t(sh, "ov05.title"), &sh->ov05_open, .width = 640, .description = bb_t(sh, "ov05.sub")) {
        int can_install = 0;
        fixture_badge(sh, svc->fixture);
        if (!svc->pm) {
            bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, svc->why_key ? svc->why_key : "svc.unavailable"));
            cui_text(ui, bb_t(sh, "ov05.unavailable_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        } else {
            bb_plan_item items[16];
            double dl = -1, disk = -1;
            int n, i, offline = !bbf_net_available();
            if (plan->p.state == BB_PEND_IDLE) {
                snprintf(plan->a, sizeof plan->a, "%.95s", sh->ov05_id);
                plan->b[0] = 0;
                op_start(sh, OP_PLAN, bb_t(sh, "ov05.planning"), OP_TIMEOUT_LIST, 0);
            }
            if (bb_pending_surface(sh, &plan->p, BB_SKEL_LIST, 3, bb_t(sh, "ov05.planning")) &&
                (n = bb_plan_items(plan->out, items, 16, &dl, &disk)) >= 0) {
                char a[32], b[32], line[160];
                for (i = 0; i < n && i < 16; i++) {
                    char nm[160];
                    mb(items[i].download_bytes, a, sizeof a);
                    snprintf(nm, sizeof nm, "%.95s %.47s", items[i].id, items[i].version);
                    cui_row(ui, .width = CUI_FILL, .gap = 10) {
                        bb_icon(sh, "package", 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                        cui_text(ui, nm, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
                        cui_badge(ui, bb_t(sh, !strcmp(items[i].action, "reuse") ? "ov05.reuse" : "ov05.install_item"), .tone = CUI_TONE_NEUTRAL);
                        cui_text(ui, a, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
                    }
                }
                mb(dl, a, sizeof a);
                mb(disk, b, sizeof b);
                snprintf(line, sizeof line, "%.40s %.31s \xC2\xB7 %.40s %.31s", bb_t(sh, "ov05.download"), a, bb_t(sh, "ov05.disk"), b);
                cui_text(ui, line, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                can_install = !offline && !svc->quarantined;
                if (offline) bb_status_line(sh, "cloud-off", BB_ROLE_WARNING, bb_t(sh, "ov05.offline"));
                if (svc->quarantined) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "pkg.quarantined"));
            }
        }
        cui_text(ui, bb_t(sh, "ov05.trust"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "ov05.not_now"), .variant = CUI_BUTTON_GHOST)) sh->ov05_open = false;
            if (cui_button(ui, bb_t(sh, "ov05.install"), .variant = CUI_BUTTON_PRIMARY, .disabled = !can_install)) {
                snprintf(g_ops[OP_INSTALL].a, sizeof g_ops[OP_INSTALL].a, "%.95s", sh->ov05_id);
                g_ops[OP_INSTALL].b[0] = 0;
                op_start(sh, OP_INSTALL, bb_t(sh, "ov05.installing"), OP_TIMEOUT_NET * 10, 1);   /* continues in Job Center */
                sh->ov05_open = false;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ov05.install"), "", can_install ? 0u : CUI_A11Y_DISABLED);
        }
    }
    if (!sh->ov05_open && plan->p.state == BB_PEND_PENDING) op_cancel(plan);   /* "Not now" / Esc ends the plan */
}
