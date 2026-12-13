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
#ifdef BB_ENG_SUBTITLE_STUDIO
#include "bb_subtitle.h"
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
#include "bb_director.h"
#endif
#include "bbf/bbf_net.h"
#ifdef BB_HAVE_PROVISION
#include "bb_shell_provision.h"   /* PRV-R03 acquisition card (owner R03); this screen stays R02's */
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
} bb_op;
enum { OP_LIST = 0, OP_UPDATE_CHECK, OP_PLAN, OP_INSTALL, OP_IMPORT, OP_COUNT };
static bb_op g_ops[OP_COUNT];       /* UI thread owns them; a job only writes its own op until DONE */
static double g_timeout_scale = 1.0;   /* tests shorten the deadlines; the product never changes it */
void bb_ops_set_timeout_scale(double s) { g_timeout_scale = s > 0 ? s : 1.0; }

static void report(void *user, double fraction, const char *stage) { bbf_job_progress((bbf_job *)user, fraction, stage); }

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
    case OP_IMPORT: o->rc = o->pkg->import_dir(o->pkg->pm, o->a, NULL, NULL, &pr, &e); break;
    default: o->rc = BBF_E_ARG;
    }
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
static uint64_t g_seen_gen;
void bb_ops_poll(bb_shell *sh) {
    int k;
    if (bb_services_generation() != g_seen_gen) {   /* REQ-9: the root replaced a handle or the workspace */
        g_seen_gen = bb_services_generation();
        for (k = 0; k < OP_COUNT; k++)
            if (!g_ops[k].job && (k == OP_LIST || k == OP_PLAN)) memset(&g_ops[k].p, 0, sizeof g_ops[k].p);   /* re-read */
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
        if (sh->ui) cui_request_redraw(sh->ui);
    }
}

void bb_ops_cancel_all(void) {
    int k;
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
#ifdef BB_ENG_SUBTITLE_STUDIO
    {   /* PH06-SS-I01: no Studio engine job runs while handles are replaced */
        int left = (int)((until - bbf_now()) * 1000.0);
        if (bb_ss_quiesce(left > 0 ? left : 0) != BBF_OK) busy = 1;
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

/* PRV-R03: re-read the installed rows after an acquisition job changed the registry (agreed hook for R02) */
void bb_ops_refresh_list(void) { if (!g_ops[OP_LIST].job) memset(&g_ops[OP_LIST].p, 0, sizeof g_ops[OP_LIST].p); }

int bb_op_state(int kind) { return kind >= 0 && kind < OP_COUNT ? g_ops[kind].p.state : -1; }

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

/* ------------------------------------------------------------------ SET-02 */
static void pkg_rows(bb_shell *sh, const bb_pkg_service *svc) {
    cui_ctx *ui = sh->ui;
    bb_op *o = &g_ops[OP_LIST];
    bb_pkg_row rows[32];
    int n, i, vp = 0;
    if (o->p.state == BB_PEND_IDLE) op_start(sh, OP_LIST, bb_t(sh, "pkg.reading"), OP_TIMEOUT_LIST, 0);
    if (!bb_pending_surface(sh, &o->p, BB_SKEL_LIST, 4, bb_t(sh, "pkg.reading"))) {
        if (o->p.state == BB_PEND_PENDING) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) op_cancel(o);
        } else if (o->p.state != BB_PEND_IDLE &&
                   cui_button(ui, bb_t(sh, "path.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
            memset(&o->p, 0, sizeof o->p);
        return;
    }
    n = bb_pkg_rows(o->out, rows, 32, &vp);
    if (n < 0) { bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "pkg.list_unreadable")); return; }
    if (vp > 0) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "pkg.verification_pending_note"));
    if (n == 0) { cui_empty_state(ui, bb_t(sh, "pkg.none"), .icon = CUI_ICON_PACKAGE, .description = bb_t(sh, "pkg.none_body")); return; }
    for (i = 0; i < n && i < 32; i++) {
        const bb_pkg_row *r = &rows[i];
        /* current installation = the registry's state now; nothing else (CR3-03) */
        int installed = !strcmp(r->state, "installed");
        int can_pin = installed && !svc->quarantined && svc->project_id && svc->pin;
        char ver[80], size[32], nm[256];
        if (i) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
        snprintf(ver, sizeof ver, "%.47s%s", r->version, r->active ? " \xC2\xB7 active" : "");
        mb(r->disk_bytes, size, sizeof size);
        cui_push_id_int(ui, i);
        cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 8, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, "package", 18, bb_c(sh, installed ? BB_ROLE_ACCENT : BB_ROLE_TEXT_MUTED));
            cui_column(ui, .width = CUI_FILL, .gap = 2) {
                cui_text(ui, r->id, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                cui_text(ui, ver, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            }
            cui_text(ui, size, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
            cui_badge(ui, bb_t(sh, state_key(r->state)), .tone = installed ? CUI_TONE_SUCCESS
                                                               : !strcmp(r->state, "verification_pending") ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL);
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
        }
        cui_pop_id(ui);
    }
    if (sh->pkg_note[0]) bb_status_line(sh, "info", BB_ROLE_INFO, sh->pkg_note);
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
#ifdef BB_HAVE_PROVISION
    bb_prov_card(sh);   /* PRV-R03: essential media + optional acquisition (one shared provisioning service) */
#endif
    bb_panel_begin(sh, bb_t(sh, "pkg.installed"), "package");
    pkg_rows(sh, svc);
    bb_panel_end(sh);
    pin_section(sh, svc);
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
