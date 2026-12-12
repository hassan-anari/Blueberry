/* PH06-SEM-ACT01 — optional Semantic FP32 module in Subtitle Studio (engineering Studio build). See bb_semantic_opt.h.
 *
 * Truthful states only (sem.state.*), from the activation controller. Installation is user-initiated from a local folder
 * (no download from the app) and runs as ONE Job Center job through the existing package manager; the identity pins
 * below are the D4 engineering services-route identity and the frozen FP32 content pins (bbsem_pins.h; the CI
 * consistency check compares them). An explicit FP32 request is never routed to Rules. In this build the FP32 provider
 * has no admitted hosting module (semantic@1 / E3, activation E4 are owner decisions), so a request ends in a truthful
 * Error with that reason. */
#include "bb_semantic_opt.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bbsem_act.h"
#include "bbsem_install.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const bbsem_install_pins PINS = {
    "runtime.semantic-ort", "1.32.0-bb.2", "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d",
    "bb.semantic.shenavasanj-fp32", "1.0.0-bb.1", "shenavasanj_fp32.onnx",
    "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2", "8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c" };

typedef struct inst_job { void *pm; char dir[1024], root[1024]; bbsem_install_plan plan; int rc; char msg[600]; double frac; } inst_job;

static struct {
    bbsem_act *act; bbf_jobs *jobs; bbf_settings *settings; void *pm;
    char folder[1024]; int plan_rc; bbsem_install_plan plan; char plan_msg[600];
    bbf_job *ij; inst_job *ia; int inst_rc; char inst_msg[600];
    int remove_rc; char remove_msg[600];
    bool opt, open;
} S;

/* ---- controller wiring */
static char *s_get(void *u, const char *k) { char *v = S.settings ? bbf_settings_get(S.settings, k, "") : NULL; (void)u; if (v && !v[0]) { bbf_free(v); v = NULL; } return v; }
static int s_set(void *u, const char *k, const char *v) { bbf_error e; (void)u; memset(&e, 0, sizeof e); return S.settings ? bbf_settings_set(S.settings, k, v, &e) : BBF_E_UNAVAILABLE; }
static void s_free(char *p) { bbf_free(p); }
static int be_installed(void *u, char *d, size_t cap) { (void)u; return S.pm ? bbsem_install_status((bbf_pkgmgr *)S.pm, &PINS, d, cap) : 0; }
static int be_load(void *u, volatile int *c, int *memref, char *msg, size_t cap) {
    (void)u; (void)c; (void)memref;
    snprintf(msg, cap, "sem.err.hosting_not_admitted");   /* no admitted hosting module in this build (semantic@1/E3, E4) */
    return BBF_E_UNAVAILABLE;
}
static int be_run(void *u, void *r, volatile int *c, char *msg, size_t cap) { (void)u; (void)r; (void)c; snprintf(msg, cap, "sem.err.hosting_not_admitted"); return BBF_E_UNAVAILABLE; }
static int be_unload(void *u) { (void)u; return BBF_OK; }
static int be_cunload(void *u, int t) { (void)u; (void)t; return BBF_OK; }

static void ensure(bb_shell *sh) {
    const bb_pkg_service *ps = bb_services_pkg();
    S.pm = ps ? ps->pm : NULL;
    if (S.act || !sh->st->svc.jobs) return;
    {   bbsem_act_config c; char err[200];
        memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c;
        S.jobs = (bbf_jobs *)sh->st->svc.jobs; S.settings = (bbf_settings *)sh->st->svc.settings;
        c.jobs = S.jobs;
        c.backend.installed = be_installed; c.backend.load = be_load; c.backend.run = be_run; c.backend.unload_if_idle = be_unload; c.backend.cancel_and_unload = be_cunload;
        c.settings.get = s_get; c.settings.set = s_set; c.settings.free_str = s_free;
        c.retain_ms = 0;   /* release after work: no universal idle timeout is decided (PR #31) */
        S.act = bbsem_act_new(&c, err, sizeof err);
        S.opt = S.act && bbsem_act_opted_in(S.act);
    }
}

int bb_semopt_created(void) { return S.act != NULL; }
int bb_semopt_fp32_selectable(void) { return S.act && bbsem_act_installed(S.act) && bbsem_act_opted_in(S.act); }

static const char *const TOK[] = { "NOT_INSTALLED", "INSTALLED_INACTIVE", "LOADING", "READY", "PROCESSING", "INSUFFICIENT_RESOURCES", "ERROR" };
const char *bb_semopt_state_token(void) { return S.act ? TOK[bbsem_act_get_state(S.act, NULL, 0)] : "NOT_CREATED"; }

int bb_semopt_request_fp32(bb_shell *sh) {
    char err[400];
    ensure(sh);
    if (!S.act) return BBF_E_UNAVAILABLE;
    return bbsem_act_request(S.act, NULL, err, sizeof err);
}

/* ---- install job (Job Center row "sem.job.install", cancellable there) */
static void inst_report(void *u, double f, const char *s) { (void)s; ((inst_job *)u)->frac = f; }
static int inst_fn(bbf_job *j, void *arg) {
    inst_job *a = (inst_job *)arg; bbf_progress pr;
    pr.user = a; pr.report = inst_report; pr.cancel = bbf_job_cancel_flag(j);
    bbf_job_progress(j, 0, "sem.stage.install");
    a->rc = bbsem_install_run((bbf_pkgmgr *)a->pm, a->root, a->dir, &PINS, &a->plan, &pr, a->msg, sizeof a->msg);
    bbf_job_progress(j, 1, a->rc == BBF_OK ? "sem.install.done" : "sem.stage.failed");
    return a->rc;
}
static void reap(void) {
    if (S.ij && bbf_job_done(S.ij)) {
        S.inst_rc = S.ia->rc ? S.ia->rc : bbf_job_result(S.ij); snprintf(S.inst_msg, sizeof S.inst_msg, "%s", S.ia->msg);
        bbf_job_release(S.ij); S.ij = NULL; free(S.ia); S.ia = NULL;
        if (S.act) bbsem_act_refresh(S.act);
    }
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
        cui_input(sh->ui, "sem-folder", S.folder, sizeof S.folder, .label = bb_t(sh, "sem.folder"), .placeholder = "D:\\blueberry-semantic", .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "sem.folder"), S.folder, CUI_A11Y_FOCUSABLE);
        cui_row(sh->ui, .gap = 8, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "sem.check_folder"), .icon = CUI_ICON_FILE_TEXT, .disabled = !S.folder[0] || busy)) {
                S.plan_rc = bbsem_install_plan_from(S.folder, &PINS, &S.plan, S.plan_msg, sizeof S.plan_msg);
                if (S.plan_rc == BBF_OK) S.plan_msg[0] = 0;
                S.inst_rc = 0;
            }
            if (cui_button(sh->ui, bb_t(sh, "sem.install"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD,
                           .disabled = busy || S.plan_rc != BBF_OK || !S.plan.required_bytes || !S.pm)) {
                bbf_error e; memset(&e, 0, sizeof e);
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
            S.remove_rc = bbsem_install_remove((bbf_pkgmgr *)S.pm, S.act, &PINS, S.remove_msg, sizeof S.remove_msg);
        }
        if (S.remove_rc && S.remove_rc != BBF_OK) cui_alert(sh->ui, bb_t(sh, "sem.remove_failed"), .description = S.remove_msg, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
    }
    small(sh, bb_t(sh, "sem.rules_default"));
    bb_details_end(sh);
}

int bb_semopt_quiesce(int timeout_ms) {
    if (S.ij) { bbf_job_cancel(S.ij); bbf_job_wait(S.ij, timeout_ms); reap(); }
    if (S.ij) return BBF_E_BUSY;
    if (S.act) { bbsem_act_free(S.act); S.act = NULL; }
    return BBF_OK;
}
