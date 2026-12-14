/* PRV-R09 (Issue #136 PRV-002) — "Models prepared on this device" panel in SET-02 Packages & resources.
 * Owner: PRV-R09 (panel content); placement in SET-02 coordinated with R02 (one call from bb_view_packages).
 *
 * The existing accepted model packages whose weights may not be redistributed (G11) — the three ASR packs and the
 * Semantic FP32 model — are acquired from their pinned upstream sources and built on this device by the preparation
 * service (src/prep/api/bb_prep.h), then installed through the package manager. This panel only shows the service's
 * truthful state and starts/cancels ONE explicit, consented preparation at a time as a Job Center job:
 *   - nothing runs at startup or on navigation: the list is read when the panel is shown (no network);
 *   - "Download and prepare" opens a consent dialog with the download size, the free space needed, the upstream source
 *     and the licence note; only the confirmation starts the job, and only that job holds a network grant;
 *   - cancel keeps verified/partial downloads (resume); "Discard partial download" removes them;
 *   - installed != enabled != loaded: the consumers (Media/ASR, Subtitle Optional card) keep their explicit selection,
 *     lazy loading and admission; nothing here selects or loads a model, and nothing is substituted. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bb_prep.h"
#ifdef BB_HAVE_PROVISION
#include "bb_shell_provision.h"
#include "bb_provision.h"
#endif
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef BB_ENG_MEDIA_WORKFLOW
struct bbf_pkgmgr;
void bb_ma_engineering_trust(struct bbf_pkgmgr *pm);
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
void bb_semopt_engineering_model_trust(void *pm);
#endif

typedef struct prep_job {
    bbf_prep *prep;
    char id[160], version[64];
    uint64_t grant;
    int rc;
    char msg[sizeof(((bbf_error *)0)->message) + 1];
} prep_job;

static struct {
    void *pm;                 /* package manager the handle was opened for */
    bbf_prep *prep;
    int open_rc;
    char *list;               /* last list JSON (owned) */
    double list_at;
    bbf_job *job;
    prep_job *ja;
    char note[sizeof(((bbf_error *)0)->message) + 96];
    int note_role;
    bool confirm_open;
    char confirm_id[160], confirm_version[64], confirm_body[700];
} M;

static void report(void *user, double f, const char *stage) {
    char k[48];
    snprintf(k, sizeof k, "prep.stage.%s", stage ? stage : "");
    bbf_job_progress((bbf_job *)user, f, k);
}

static int prep_fn(bbf_job *j, void *arg) {
    prep_job *a = (prep_job *)arg;
    bbf_error e;
    bbf_progress pr;
    memset(&e, 0, sizeof e);
    memset(&pr, 0, sizeof pr);
    pr.user = j; pr.report = report; pr.cancel = bbf_job_cancel_flag(j);
    a->rc = bbf_prep_run(a->prep, a->id, a->version, &pr, &e);
    snprintf(a->msg, sizeof a->msg, "%s", e.message);
    if (a->grant) { bbf_net_grant_release(a->grant); a->grant = 0; }   /* the user's action ends: its network grant too */
    if (a->rc == BBF_CANCELLED || (bbf_job_cancelled(j) && a->rc != BBF_OK)) return BBF_CANCELLED;
    return a->rc;
}

static void ensure_open(bb_shell *sh, void *pm) {
    bbf_error e;
    char wr[1100];
    bbf_prep_config c;
    if (M.prep && M.pm == pm) return;
    if (M.job) return;   /* never swap the handle under a running job */
    if (M.prep) { bbf_prep_close(M.prep); M.prep = NULL; }
    M.pm = pm;
    memset(&e, 0, sizeof e);
    /* PRV-R09-D02 A: the data root the composition bound for this run (default, portable or --data-root), published by
     * the composition root beside the registry pm was opened on; never resolved here, never redirected */
    if (bb_prep_bound_work_root(wr, sizeof wr, &e) != BBF_OK) { M.open_rc = e.code ? e.code : BBF_E_UNAVAILABLE; return; }
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.pm = (bbf_pkgmgr *)pm; c.work_root = wr; c.keep_toolchain = 0;
    M.prep = bbf_prep_open(&c, &e);
    M.open_rc = M.prep ? BBF_OK : (e.code ? e.code : BBF_E_UNAVAILABLE);
    (void)sh;
}

static void refresh_list(int force) {
    bbf_error e;
    if (!M.prep) return;
    if (!force && M.list && bbf_now() - M.list_at < 2.0) return;
    bbf_free(M.list);
    M.list = bbf_prep_list_json(M.prep, &e);
    M.list_at = bbf_now();
}

static void mbs(double bytes, char *out, size_t cap) { snprintf(out, cap, "%.0f", bytes / 1000000.0); }   /* MB = 10^6 B */

static const char *state_key(const char *st) {
    if (!strcmp(st, "installed")) return "prep.state.installed";
    if (!strcmp(st, "partial")) return "prep.state.partial";
    if (!strcmp(st, "other_version")) return "prep.state.other_version";
    if (!strcmp(st, "blocked")) return "prep.state.blocked";
    return "prep.state.available";
}

static void list_ids(const cJSON *arr, char *out, size_t cap) {
    const cJSON *q;
    out[0] = 0;
    cJSON_ArrayForEach(q, arr) {
        const cJSON *i = cJSON_GetObjectItemCaseSensitive(q, "id"), *v = cJSON_GetObjectItemCaseSensitive(q, "version");
        size_t l = strlen(out);
        if (cJSON_IsString(i)) snprintf(out + l, cap - l, "%s%s %s", l ? ", " : "", i->valuestring, cJSON_IsString(v) ? v->valuestring : "");
    }
}

/* "%s" placeholders filled in order (the i18n strings use %s only) */
static void fill(char *out, size_t cap, const char *fmt, const char *const *args, int n) {
    size_t o = 0;
    int k = 0;
    while (*fmt && o + 1 < cap) {
        if (fmt[0] == '%' && fmt[1] == 's') { o += (size_t)snprintf(out + o, cap - o, "%s", k < n ? args[k] : ""); k++; fmt += 2; continue; }
        out[o++] = *fmt++;
    }
    out[o < cap ? o : cap - 1] = 0;
}

static void start_job(bb_shell *sh) {
    bbf_error e;
    prep_job *a;
    if (M.job || !M.prep) return;
#ifdef BB_ENG_MEDIA_WORKFLOW
    if (!strncmp(M.confirm_id, "bb.asr.", 7)) bb_ma_engineering_trust((struct bbf_pkgmgr *)M.pm);   /* issued TEST keys */
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    if (!strncmp(M.confirm_id, "bb.semantic.", 12)) bb_semopt_engineering_model_trust(M.pm);
#endif
    a = (prep_job *)calloc(1, sizeof *a);
    if (!a) return;
    a->prep = M.prep;
    snprintf(a->id, sizeof a->id, "%s", M.confirm_id);
    snprintf(a->version, sizeof a->version, "%s", M.confirm_version);
    memset(&e, 0, sizeof e);
    if (bbf_net_grant_acquire("user: prepare model", &a->grant) != BBF_OK) {   /* the user's explicit, confirmed action */
        free(a);
        snprintf(M.note, sizeof M.note, "%s", bb_t(sh, "prep.no_network"));
        M.note_role = BB_ROLE_ERROR;
        return;
    }
    M.job = sh->st->svc.jobs ? bbf_job_submit((bbf_jobs *)sh->st->svc.jobs, "prep", bb_t(sh, "prep.job"), prep_fn, a, &e) : NULL;
    if (!M.job) {
        bbf_net_grant_release(a->grant);
        free(a);
        snprintf(M.note, sizeof M.note, "%s", bb_t(sh, "prep.no_jobs"));
        M.note_role = BB_ROLE_ERROR;
        return;
    }
    M.ja = a;
    M.note[0] = 0;
}

static void poll_job(bb_shell *sh) {
    if (!M.job || !bbf_job_done(M.job)) return;
    if (M.ja->rc == BBF_OK) { snprintf(M.note, sizeof M.note, "%s", bb_t(sh, "prep.done")); M.note_role = BB_ROLE_SUCCESS; }
    else if (M.ja->rc == BBF_CANCELLED) { snprintf(M.note, sizeof M.note, "%s", bb_t(sh, "prep.cancelled")); M.note_role = BB_ROLE_INFO; }
    else {
        const char *args[1];
        args[0] = M.ja->msg[0] ? M.ja->msg : bbf_status_name(M.ja->rc);
        fill(M.note, sizeof M.note, bb_t(sh, "prep.failed"), args, 1);
        M.note_role = BB_ROLE_ERROR;
    }
    bbf_job_release(M.job);
    M.job = NULL;
    free(M.ja);
    M.ja = NULL;
    /* PRV-INT01 (R02 PRV-008 + R09 D02 sec. 2): the preparation attempt has ended (installed, refused, failed, cancelled or
     * partially completed) and may have mutated the registry through bbf_pkg_import: one notification per ended attempt */
    bb_pkg_notify_changed("model-preparation");
    refresh_list(1);
}

/* PRV-INT01: package-manager quiescence for model preparation. The preparation handle is opened on the live context's
 * package manager, so before the composition root replaces handles (workspace switch, recovery, update) or the shell is
 * destroyed, a running preparation is cancelled and joined (bounded), its ended attempt is notified like any other
 * (bb_pkg_notify_changed), and the handle is closed; it is reopened lazily on the next draw of the Models section.
 * BBF_E_BUSY when the job did not end within timeout_ms (the caller refuses to replace handles, nothing is changed). */
int bb_models_quiesce(int timeout_ms) {
    if (M.job) {
        bbf_job_cancel(M.job);
        if (!bbf_job_done(M.job)) bbf_job_wait(M.job, timeout_ms > 0 ? timeout_ms : 0);
        if (!bbf_job_done(M.job)) return BBF_E_BUSY;
        bbf_job_release(M.job);
        M.job = NULL;
        if (M.ja && M.ja->grant) bbf_net_grant_release(M.ja->grant);
        free(M.ja);
        M.ja = NULL;
        bb_pkg_notify_changed("model-preparation");   /* the cancelled attempt may have imported part of its closure */
    }
    if (M.prep) { bbf_prep_close(M.prep); M.prep = NULL; }
    M.pm = NULL;
    bbf_free(M.list);
    M.list = NULL;
    M.confirm_open = false;
    return BBF_OK;
}

/* PRV-INT01 (Issue #136 D): the ASR model picker and Subtitle's Optional card open Packages & resources at this section.
 * The request is consumed by bb_models_content_after once the section has been laid out (or dropped after a few frames). */
static int g_focus_frames;
static cui_id g_panel_id;
void bb_models_request_focus(void) { g_focus_frames = 12; }
void bb_models_content_after(bb_shell *sh) {
    cui_rect r;
    const bb_location *loc;
    if (!g_focus_frames || !sh || !sh->ui) return;
    loc = bb_router_current(&sh->st->router);
    g_focus_frames--;
    if (!loc || loc->index != bb_router_find_id("SET-02")) { if (g_focus_frames) cui_request_redraw(sh->ui); return; }
    r = g_panel_id ? cui_get_rect(sh->ui, g_panel_id) : (cui_rect){ 0, 0, 0, 0 };
    if (r.w <= 0 || r.h <= 0) { if (g_focus_frames) cui_request_redraw(sh->ui); return; }
    cui_scroll_reveal(sh->ui, "content", g_panel_id);   /* the least movement that shows the section; its top first when taller */
    cui_request_redraw(sh->ui);
    g_focus_frames = 0;
}

#ifdef BB_HAVE_PROVISION
/* PRV-INT01 (R09 INTEGRATION_HANDOFF sec. 4): a requirement preparation cannot install itself (an engine/runtime of the
 * accepted set, e.g. module.asr) is offered through the ONE shared R03 catalogue and acquisition service: its download
 * (truthfully refused while unpublished) or R02's native import of the owner's verified files. No second downloader. */
static void dep_actions(bb_shell *sh, const cJSON *req) {
    const bb_prov_set *set = bb_prov_current();
    const cJSON *q;
    int busy = bb_prov_ui_busy() || M.job != NULL, n = 0;
    cJSON_ArrayForEach(q, req) {
        const cJSON *qi = cJSON_GetObjectItemCaseSensitive(q, "id");
        int k;
        if (!cJSON_IsString(qi) || !set) continue;
        for (k = 0; k < set->n; k++) {
            char label[200];
            const char *a[1];
            if (strcmp(set->items[k].id, qi->valuestring)) continue;
            a[0] = set->items[k].id;
            fill(label, sizeof label, bb_t(sh, "prep.dep_get"), a, 1);
            cui_push_id_int(sh->ui, 1000 + n++);
            cui_row(sh->ui, .gap = 8, .wrap = true) {
                if (cui_button(sh->ui, label, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_DOWNLOAD, .disabled = busy,
                               .tooltip = bb_t(sh, "prep.dep_get_why")))
                    bb_prov_ui_request(sh, set->items[k].id);   /* exact id of the accepted set; closure planned by R03 */
                if (cui_button(sh->ui, bb_t(sh, "prep.dep_folder"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_FOLDER,
                               .tooltip = bb_t(sh, "prep.dep_folder_why")))
                    bb_pkg_request_import_focus();
            }
            cui_pop_id(sh->ui);
            break;
        }
    }
}
#endif

static void item_row(bb_shell *sh, const cJSON *it, int idx, int platform_ok) {
    cui_ctx *ui = sh->ui;
    const char *id = cJSON_GetObjectItemCaseSensitive(it, "id")->valuestring;
    const char *ver = cJSON_GetObjectItemCaseSensitive(it, "version")->valuestring;
    const char *st = cJSON_GetObjectItemCaseSensitive(it, "state")->valuestring;
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(it, "title"), *lic = cJSON_GetObjectItemCaseSensitive(it, "license_declared");
    const cJSON *det = cJSON_GetObjectItemCaseSensitive(it, "detail");
    double dl = cJSON_GetObjectItemCaseSensitive(it, "download_remaining_bytes")->valuedouble;
    double peak = cJSON_GetObjectItemCaseSensitive(it, "disk_peak_bytes")->valuedouble;
    char a1[32], a2[32], line[400], nfu[300], idv[240];
    const char *args[2];
    int running_this = M.job && M.ja && !strcmp(M.ja->id, id);
    int can_start = !M.job && platform_ok && (!strcmp(st, "available") || !strcmp(st, "partial"));
    snprintf(idv, sizeof idv, "%s %s", id, ver);
    if (idx) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
    cui_push_id_int(ui, idx);
    cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 8, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, "package", 18, bb_c(sh, !strcmp(st, "installed") ? BB_ROLE_ACCENT : BB_ROLE_TEXT_MUTED));
        cui_column(ui, .width = CUI_FILL, .gap = 2) {
            cui_text(ui, cJSON_IsString(title) ? title->valuestring : id, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            cui_text(ui, idv, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            mbs(dl, a1, sizeof a1); mbs(peak, a2, sizeof a2);
            args[0] = a1; args[1] = a2;
            if (strcmp(st, "installed")) { fill(line, sizeof line, bb_t(sh, "prep.sizes"), args, 2); cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL); }
            if (cJSON_IsString(lic)) { args[0] = lic->valuestring; fill(line, sizeof line, bb_t(sh, "prep.license"), args, 1); cui_text(ui, line, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
            list_ids(cJSON_GetObjectItemCaseSensitive(it, "needs_for_use_missing"), nfu, sizeof nfu);
            if (nfu[0]) { args[0] = nfu; fill(line, sizeof line, bb_t(sh, "prep.needs_for_use"), args, 1); cui_text(ui, line, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
            if (!strcmp(st, "blocked") || !strcmp(st, "other_version"))
                if (cJSON_IsString(det) && det->valuestring[0]) cui_text(ui, det->valuestring, .size = 12, .color = bb_c(sh, BB_ROLE_WARNING), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
#ifdef BB_HAVE_PROVISION
            if (!strcmp(st, "blocked")) dep_actions(sh, cJSON_GetObjectItemCaseSensitive(it, "requires_missing"));
#endif
        }
        cui_badge(ui, bb_t(sh, state_key(st)), .tone = !strcmp(st, "installed") ? CUI_TONE_SUCCESS : !strcmp(st, "partial") ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL);
        if (running_this) {
            if (cui_button(ui, bb_t(sh, "prep.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bbf_job_cancel(M.job);
        } else if (strcmp(st, "installed")) {
            if (cui_button(ui, bb_t(sh, !strcmp(st, "partial") ? "prep.resume" : "prep.prepare"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                           .disabled = !can_start)) {
                const cJSON *dls = cJSON_GetObjectItemCaseSensitive(it, "redistribution");
                char src[200];
                const char *cargs[3];
                snprintf(M.confirm_id, sizeof M.confirm_id, "%s", id);
                snprintf(M.confirm_version, sizeof M.confirm_version, "%s", ver);
                snprintf(src, sizeof src, "%s", bb_t(sh, !strncmp(id, "bb.semantic.", 12) ? "prep.source_semantic" : "prep.source_asr"));
                cargs[0] = a1; cargs[1] = src; cargs[2] = a2;
                fill(M.confirm_body, sizeof M.confirm_body, bb_t(sh, "prep.confirm_body"), cargs, 3);
                (void)dls;
                M.confirm_open = true;
            }
            if (!strcmp(st, "partial") && cui_button(ui, bb_t(sh, "prep.discard"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = M.job != NULL)) {
                bbf_error e;
                bbf_prep_cleanup(M.prep, id, ver, BBF_PREP_CLEAN_PARTIAL, &e);
                refresh_list(1);
            }
        }
    }
    cui_pop_id(ui);
}

void bb_models_panel(bb_shell *sh);
void bb_models_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_pkg_service *svc = bb_services_pkg();
    cJSON *d, *it;
    int i = 0, platform_ok;
    if (!svc || !svc->pm || svc->quarantined) return;   /* the Packages view already says why */
    ensure_open(sh, svc->pm);
    poll_job(sh);
    g_panel_id = bb_panel_begin_id(sh, "pkg-models", bb_t(sh, "prep.title"), "download");   /* PRV-INT01: focus target */
    cui_text(ui, bb_t(sh, "prep.intro"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    if (!M.prep) {
        bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "prep.unavailable"));
        bb_panel_end(sh);
        return;
    }
    refresh_list(0);
    d = M.list ? cJSON_Parse(M.list) : NULL;
    platform_ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(d, "platform_supported"));
    if (!platform_ok) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "prep.unsupported"));
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(d, "items")) item_row(sh, it, i++, platform_ok);
    cJSON_Delete(d);
    if (M.job) bb_thinking(sh, bb_t(sh, "prep.running"));
    if (M.note[0]) bb_status_line(sh, M.note_role == BB_ROLE_ERROR ? "circle-alert" : "info", M.note_role, M.note);
    if (!M.job && cui_button(ui, bb_t(sh, "prep.remove_tools"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) {
        bbf_error e;
        bbf_prep_cleanup(M.prep, NULL, NULL, BBF_PREP_CLEAN_PARTIAL | BBF_PREP_CLEAN_TOOLCHAIN, &e);
        refresh_list(1);
    }
    bb_panel_end(sh);
    cui_dialog(ui, bb_t(sh, "prep.confirm_title"), &M.confirm_open, .description = M.confirm_body, .width = 480) {
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) M.confirm_open = false;
            if (cui_button(ui, bb_t(sh, "prep.confirm_ok"), .icon = CUI_ICON_DOWNLOAD)) { M.confirm_open = false; start_job(sh); }
        }
    }
}
