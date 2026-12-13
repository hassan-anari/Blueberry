/* PRV-R03 (PRV-002/PRV-005) — "Essential media" and optional package acquisition card of SET-02 Packages & resources.
 * Owner: PRV-R03 (acquisition). The Packages screen, its rows and lifecycle controls stay R02's (bb_shell_packages.c);
 * this card is the acquisition entry it hosts, over ONE service (src/provision/bb_provision.h) shared with blueberry
 * --provision and setup. Interface agreed for R02/R04/R09: bb_prov_card(sh) draws it; bb_prov_ui_essentials_state()
 * gives feature entrypoints a truthful metadata-only state; bb_prov_ui_request(selection) starts the same
 * plan -> download -> verify -> import job from any entrypoint (e.g. Media's "Install" when Media is missing).
 *
 * Rules: nothing is downloaded or installed without the user's explicit action on this card; the network grant is held
 * by that one job and ends with it (bbf_net_grant_acquire/release, N-11); every job is a Job Center row with progress and
 * cancel; failure or cancel leaves nothing half-installed (bb_prov_run rolls back) and the partial download is kept so
 * Retry resumes; states are read from the registry (never assumed); no module is loaded here (installed != loaded). */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bb_shell_provision.h"
#include "bb_provision.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(BB_UI_WIN32) && defined(_WIN32)
#include <windows.h>
#include <shlobj.h>
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif

enum { PJ_LOCAL = 1, PJ_DOWNLOAD = 2, PJ_VERIFY = 3 };
typedef struct prov_job {
    int kind, rc;
    void *pm;
    char selection[200], source[1024], staging[1100], packages_root[1024];
    char msg[700];
    char *status;               /* owned: deep status JSON (verify) */
    volatile double frac;
    volatile int stage;         /* 0 plan, 1 download, 2 import */
} prov_job;

static struct {
    bbf_job *j; prov_job *a;
    int last_rc, last_kind; char last_msg[700], last_sel[200];
    char folder[1024];
    bool show_folder, open_opt;
    double next_poll; int ready; int damaged;
} P;

static void small(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
static void fill(char *out, size_t cap, const char *tmpl, const char *const *args, int n) {
    size_t o = 0; int k = 0;
    if (!cap) return;
    while (*tmpl && o + 1 < cap) {
        if (tmpl[0] == '%' && tmpl[1] == 's' && k < n) { const char *a = args[k++]; while (*a && o + 1 < cap) out[o++] = *a++; tmpl += 2; }
        else out[o++] = *tmpl++;
    }
    out[o] = 0;
}
static const char *mbs(char *b, size_t n, int64_t bytes) { snprintf(b, n, "%.1f MB", (double)bytes / 1e6); return b; }

/* ------------------------------------------------------------------ job (worker thread) */
static void jreport(void *u, double f, const char *stage) {
    prov_job *a = (prov_job *)u;
    a->frac = f;
    if (stage && strstr(stage, "download")) a->stage = 1; else if (stage && strstr(stage, "import")) a->stage = 2;
}
static int job_fn(bbf_job *j, void *arg) {
    prov_job *a = (prov_job *)arg;
    bbf_progress pr;
    char *plan = NULL, *rep = NULL;
    uint64_t grant = 0;
    const char *src = a->source;
    pr.user = a; pr.report = jreport; pr.cancel = bbf_job_cancel_flag(j);
    bbf_job_progress(j, 0, "prov.stage.plan");
    if (a->kind == PJ_VERIFY) {
        bb_prov_trust_keys((bbf_pkgmgr *)a->pm, NULL, 0);
        a->status = bb_prov_status_json((bbf_pkgmgr *)a->pm, 1, a->msg, sizeof a->msg);
        a->rc = a->status ? BBF_OK : BBF_E_INTERNAL;
        bbf_job_progress(j, 1, "prov.stage.done");
        return a->rc;
    }
    if (a->kind == PJ_DOWNLOAD) {
        a->rc = bbf_net_grant_acquire("user: download Blueberry packages", &grant);
        if (a->rc != BBF_OK) { snprintf(a->msg, sizeof a->msg, "network not available for this action"); return a->rc; }
        a->stage = 1;
        a->rc = bb_prov_fetch((bbf_pkgmgr *)a->pm, NULL, a->selection, a->staging, &pr, &rep, a->msg, sizeof a->msg);
        bbf_net_grant_release(grant);
        bbf_free(rep); rep = NULL;
        if (a->rc != BBF_OK) return a->rc;
        src = a->staging;
    }
    a->rc = bb_prov_plan((bbf_pkgmgr *)a->pm, src, a->selection, a->packages_root, &plan, a->msg, sizeof a->msg);
    if (a->rc == BBF_OK) {
        a->stage = 2;
        a->rc = bb_prov_run((bbf_pkgmgr *)a->pm, plan, &pr, &rep, a->msg, sizeof a->msg);
    }
    bbf_free(plan); bbf_free(rep);
    bbf_job_progress(j, 1, a->rc == BBF_OK ? "prov.stage.done" : "prov.stage.failed");
    return a->rc;
}

static void reap(bb_shell *sh) {
    if (!P.j || !bbf_job_done(P.j)) return;
    P.last_rc = P.a->rc ? P.a->rc : bbf_job_result(P.j);
    P.last_kind = P.a->kind;
    snprintf(P.last_msg, sizeof P.last_msg, "%s", P.a->msg);
    snprintf(P.last_sel, sizeof P.last_sel, "%s", P.a->selection);
    if (P.a->kind == PJ_VERIFY && P.a->status) P.damaged = strstr(P.a->status, "\"damaged\"") != NULL;
    bbf_free(P.a->status);
    bbf_job_release(P.j); P.j = NULL; free(P.a); P.a = NULL;
    P.next_poll = 0;
    bb_ops_refresh_list();   /* R02's rows re-read the registry after a lifecycle change */
    if (sh->ui) cui_request_redraw(sh->ui);
}

static int start(bb_shell *sh, int kind, const char *selection, const char *source) {
    const bb_pkg_service *ps = bb_services_pkg();
    char tmp[1024];
    bbf_error e;
    if (P.j || !ps || !ps->pm || !sh->st->svc.jobs || sh->st->jobs_status != BBF_OK) return BBF_E_BUSY;
    if (!(P.a = (prov_job *)calloc(1, sizeof *P.a))) return BBF_E_INTERNAL;
    P.a->kind = kind;
    P.a->pm = ps->pm;
    snprintf(P.a->selection, sizeof P.a->selection, "%s", selection);
    snprintf(P.a->source, sizeof P.a->source, "%s", source ? source : "");
    /* the product's data root (the same resolution the composition root uses: portable flag or %LOCALAPPDATA%) */
    if (bb_prov_roots(P.a->packages_root, sizeof P.a->packages_root, tmp, sizeof tmp) == BBF_OK)
        bbf_path_join(P.a->staging, sizeof P.a->staging, tmp, "provision-download");
    if (kind == PJ_DOWNLOAD && !P.a->staging[0]) { free(P.a); P.a = NULL; P.last_rc = BBF_E_UNAVAILABLE; snprintf(P.last_msg, sizeof P.last_msg, "no download folder in this run"); return BBF_E_UNAVAILABLE; }
    memset(&e, 0, sizeof e);
    P.j = bbf_job_submit((bbf_jobs *)sh->st->svc.jobs, "packages", bb_t(sh, kind == PJ_VERIFY ? "prov.job.verify" : kind == PJ_DOWNLOAD ? "prov.job.download" : "prov.job.install"),
                         job_fn, P.a, &e);
    if (!P.j) { free(P.a); P.a = NULL; P.last_rc = e.code ? e.code : BBF_E_BUSY; snprintf(P.last_msg, sizeof P.last_msg, "%s", e.message); return P.last_rc; }
    P.last_rc = 0; P.last_msg[0] = 0;
    if (sh->ui) cui_request_redraw(sh->ui);
    return BBF_OK;
}

int bb_prov_ui_request(bb_shell *sh, const char *selection) { return start(sh, PJ_DOWNLOAD, selection && *selection ? selection : "essential", NULL); }
int bb_prov_ui_busy(void) { return P.j != NULL; }

/* metadata-only state for feature entrypoints: 1 ready, 0 not installed, BBF_E_BUSY unknown now */
int bb_prov_ui_essentials_state(void) {
    const bb_pkg_service *ps = bb_services_pkg();
    return ps && ps->pm ? bb_prov_essentials_ready((bbf_pkgmgr *)ps->pm) : 0;
}

#if defined(BB_UI_WIN32) && defined(_WIN32)
static int pick_folder(char *out, size_t cap) {
    BROWSEINFOW bi; wchar_t path[MAX_PATH]; PIDLIST_ABSOLUTE id; int ok = 0;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    memset(&bi, 0, sizeof bi);
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    bi.lpszTitle = L"Blueberry packages folder";
    id = SHBrowseForFolderW(&bi);
    if (id) {
        if (SHGetPathFromIDListW(id, path) && WideCharToMultiByte(CP_UTF8, 0, path, -1, out, (int)cap, NULL, NULL) > 0) ok = 1;
        CoTaskMemFree(id);
    }
    if (SUCCEEDED(hr)) CoUninitialize();
    return ok;
}
#endif

static void group_row(bb_shell *sh, const char *gid, const char *title_key, const char *body_key, int all_ready, int busy) {
    char sel[64], line[300], b1[32], b2[32];
    int64_t ab = 0, ub = 0; int n = 0;
    const char *args[2];
    snprintf(sel, sizeof sel, "group:%s", gid);
    bb_prov_selection_bytes(sel, &ab, &ub, &n);
    cui_push_id(sh->ui, gid);
    cui_row(sh->ui, .width = CUI_FILL, .gap = 10, .pad_y = 6, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, "package", 16, bb_c(sh, all_ready ? BB_ROLE_ACCENT : BB_ROLE_TEXT_MUTED));
        cui_column(sh->ui, .width = CUI_FILL, .gap = 2) {
            cui_text(sh->ui, bb_t(sh, title_key), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            args[0] = mbs(b1, sizeof b1, ab); args[1] = mbs(b2, sizeof b2, ub);
            fill(line, sizeof line, bb_t(sh, body_key), args, 2);
            small(sh, line);
        }
        if (all_ready) cui_badge(sh->ui, bb_t(sh, "prov.state.ready"), .tone = CUI_TONE_SUCCESS);
        else if (cui_button(sh->ui, bb_t(sh, "prov.download"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = busy))
            start(sh, PJ_DOWNLOAD, sel, NULL);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, title_key), all_ready ? "ready" : "not installed", busy ? CUI_A11Y_DISABLED : 0u);
    }
    cui_pop_id(sh->ui);
}

static int group_ready(const char *status, const char *gid) {
    /* every item of the group "ready" in a status document */
    const bb_prov_set *s = bb_prov_current();
    int i;
    for (i = 0; i < s->n; i++) {
        char pat[200];
        if (strcmp(s->items[i].group, gid)) continue;
        snprintf(pat, sizeof pat, "\"id\":\"%s\",\"version\":\"%s\",\"group\":\"%s\",\"essential\":%s,\"state\":\"ready\"", s->items[i].id,
                 s->items[i].version, gid, s->items[i].essential ? "true" : "false");
        if (!status || !strstr(status, pat)) return 0;
    }
    return 1;
}

void bb_prov_card(bb_shell *sh) {
    const bb_pkg_service *ps = bb_services_pkg();
    char line[400], b1[32], b2[32], *st = NULL;
    int64_t ab = 0, ub = 0;
    int busy, ready;
    const char *args[2];
    reap(sh);
    busy = P.j != NULL;
    if (!ps || !ps->pm) return;   /* the screen shows its own unavailable / recovery state */
    ready = bb_prov_essentials_ready((bbf_pkgmgr *)ps->pm);
    if (ready != BBF_E_BUSY) P.ready = ready == 1;
    if (!busy) st = bb_prov_status_json((bbf_pkgmgr *)ps->pm, 0, NULL, 0);   /* metadata only; main thread never waits */
    bb_panel_begin(sh, bb_t(sh, "prov.title"), "package");
    cui_row(sh->ui, .id = "prov-ess-row", .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, "film", 18, bb_c(sh, P.ready ? BB_ROLE_ACCENT : BB_ROLE_TEXT_MUTED));
        cui_column(sh->ui, .width = CUI_FILL, .gap = 2) {
            cui_text(sh->ui, bb_t(sh, "prov.essential"), .font = sh->f_semibold, .size = 14.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            bb_prov_selection_bytes("essential", &ab, &ub, NULL);
            args[0] = mbs(b1, sizeof b1, ab); args[1] = mbs(b2, sizeof b2, ub);
            fill(line, sizeof line, bb_t(sh, "prov.essential_body"), args, 2);
            small(sh, line);
        }
        cui_badge(sh->ui, bb_t(sh, busy ? "prov.state.working" : ready == BBF_E_BUSY ? "prov.state.busy" : P.damaged ? "prov.state.damaged"
                                   : P.ready ? "prov.state.ready" : "prov.state.missing"),
                  .tone = busy ? CUI_TONE_INFO : P.damaged ? CUI_TONE_DANGER : P.ready ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
    }
    bb_a11y(sh, cui_make_id(sh->ui, "prov-ess-row"), CUI_A11Y_TEXT, bb_t(sh, "prov.essential"), P.ready ? "ready" : "not installed", 0);
    cui_row(sh->ui, .gap = 8, .wrap = true) {
        if (!P.ready || P.damaged) {
            if (cui_button(sh->ui, bb_t(sh, "prov.download_essential"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_DOWNLOAD, .disabled = busy))
                start(sh, PJ_DOWNLOAD, "essential", NULL);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "prov.download_essential"), "", busy ? CUI_A11Y_DISABLED : 0u);
        }
        if (cui_button(sh->ui, bb_t(sh, "prov.from_folder"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_FOLDER, .disabled = busy))
            P.show_folder = !P.show_folder;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "prov.from_folder"), "", busy ? CUI_A11Y_DISABLED : 0u);
        if (P.ready && cui_button(sh->ui, bb_t(sh, "prov.verify"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_REFRESH_CW, .disabled = busy))
            start(sh, PJ_VERIFY, "essential", NULL);
        if (busy) {
            if (cui_button(sh->ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) bbf_job_cancel(P.j);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0);
        }
    }
    if (P.show_folder && !busy) {
        cui_input(sh->ui, "prov-folder", P.folder, sizeof P.folder, .label = bb_t(sh, "prov.folder"), .placeholder = "D:\\blueberry-packages", .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "prov.folder"), P.folder, 0);
        cui_row(sh->ui, .gap = 8, .wrap = true) {
#if defined(BB_UI_WIN32) && defined(_WIN32)
            if (cui_button(sh->ui, bb_t(sh, "prov.browse"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) pick_folder(P.folder, sizeof P.folder);
#endif
            if (cui_button(sh->ui, bb_t(sh, "prov.install_essential"), .size = CUI_SIZE_SM, .disabled = !P.folder[0]))
                start(sh, PJ_LOCAL, "essential", P.folder);
            if (cui_button(sh->ui, bb_t(sh, "prov.install_all"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !P.folder[0]))
                start(sh, PJ_LOCAL, "all", P.folder);
        }
        small(sh, bb_t(sh, "prov.folder_note"));
    }
    if (busy) {
        char pct[48];
        snprintf(pct, sizeof pct, "%s %.0f%%", bb_t(sh, P.a->stage == 1 ? "prov.stage.download" : P.a->stage == 2 ? "prov.stage.import" : "prov.stage.plan"),
                 P.a->frac * 100.0);
        bb_thinking(sh, pct);
        cui_request_wakeup(sh->ui, 0.25f);
    } else if (P.last_rc == BBF_CANCELLED) small(sh, bb_t(sh, "prov.cancelled"));
    else if (P.last_rc && P.last_rc != BBF_OK) {
        const char *k = P.last_rc == BBF_E_NOT_FOUND ? "prov.err.unpublished" : P.last_rc == BBF_E_BUSY ? "prov.err.rate" :
                        P.last_rc == BBF_E_DISK_FULL ? "prov.err.disk" : P.last_rc == BBF_E_VERIFY ? "prov.err.verify" :
                        P.last_rc == BBF_E_NETWORK || P.last_rc == BBF_E_OFFLINE || P.last_rc == BBF_E_INTERRUPTED ? "prov.err.network" :
                        P.last_rc == BBF_E_FORBIDDEN ? "prov.err.trust" : "prov.err.failed";
        cui_alert(sh->ui, bb_t(sh, k), .description = P.last_msg[0] ? P.last_msg : bbf_status_name(P.last_rc), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        if (P.last_kind != PJ_VERIFY && cui_button(sh->ui, bb_t(sh, "path.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW))
            start(sh, P.last_kind, P.last_sel, P.last_kind == PJ_LOCAL ? P.folder : NULL);
    } else if (P.last_kind && P.last_rc == BBF_OK) {
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, P.last_kind == PJ_VERIFY ? (P.damaged ? "prov.verify_damaged" : "prov.verify_ok") : "prov.installed_ok"));
    }
    if (bb_details_begin(sh, "prov-optional", &P.open_opt)) {
        small(sh, bb_t(sh, "prov.optional_note"));
        group_row(sh, "subtitle", "prov.g.subtitle", "prov.g.subtitle_body", group_ready(st, "subtitle"), busy);
        group_row(sh, "asr", "prov.g.asr", "prov.g.asr_body", group_ready(st, "asr"), busy);
        group_row(sh, "director", "prov.g.director", "prov.g.director_body", group_ready(st, "director"), busy);
        bb_details_end(sh);
    }
    bbf_free(st);
    bb_panel_end(sh);
}

/* PRV-R03-D01 first use: the Overview offers essential media once, until it is installed or the user chooses Later.
 * The same job and the same messages as the Packages card; "Install from a folder" opens that card with the folder
 * field shown (packages the owner already acquired). Never starts anything by itself. */
static bool g_later;
void bb_prov_first_use(bb_shell *sh) {
    const bb_pkg_service *ps = bb_services_pkg();
    int st, busy;
    reap(sh);
    busy = P.j != NULL;
    if (!ps || !ps->pm || g_later) return;
    st = bb_prov_essentials_ready((bbf_pkgmgr *)ps->pm);
    if (st == 1 && !busy && P.last_rc == 0) return;          /* ready: nothing to offer */
    if (st == BBF_E_BUSY && !busy) return;                     /* unknown right now: never a wrong prompt */
    if (st == 1 && P.last_kind && P.last_rc == BBF_OK) {       /* just finished here: say so once */
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "prov.installed_ok"));
        return;
    }
    cui_column(sh->ui, .id = "prov-first-use", .width = CUI_FILL, .pad = 16, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .gap = 8) {
        char line[400], b1[32], b2[32]; int64_t ab = 0, ub = 0; const char *args[2];
        cui_row(sh->ui, .gap = 10, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
            bb_icon(sh, "film", 18, bb_c(sh, BB_ROLE_ACCENT));
            cui_text(sh->ui, bb_t(sh, "prov.first.title"), .font = sh->f_semibold, .size = 15.0f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        }
        bb_prov_selection_bytes("essential", &ab, &ub, NULL);
        args[0] = mbs(b1, sizeof b1, ab); args[1] = mbs(b2, sizeof b2, ub);
        fill(line, sizeof line, bb_t(sh, "prov.essential_body"), args, 2);
        small(sh, line);
        if (busy) {
            char pct[64];
            snprintf(pct, sizeof pct, "%s %.0f%%", bb_t(sh, P.a->stage == 1 ? "prov.stage.download" : P.a->stage == 2 ? "prov.stage.import" : "prov.stage.plan"), P.a->frac * 100.0);
            bb_thinking(sh, pct);
            cui_request_wakeup(sh->ui, 0.25f);
        } else if (P.last_rc && P.last_rc != BBF_OK && P.last_rc != BBF_CANCELLED) {
            small(sh, bb_t(sh, P.last_rc == BBF_E_NOT_FOUND ? "prov.first.unpublished" : "prov.err.failed"));
        }
        cui_row(sh->ui, .gap = 8, .wrap = true) {
            if (!busy && cui_button(sh->ui, bb_t(sh, "prov.first.install"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_DOWNLOAD))
                start(sh, PJ_DOWNLOAD, "essential", NULL);
            if (!busy && cui_button(sh->ui, bb_t(sh, "prov.from_folder"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_FOLDER)) {
                bbf_error e;
                P.show_folder = true;
                memset(&e, 0, sizeof e);
                bb_router_navigate_id(&sh->st->router, "SET-02", NULL, 0, &e);
            }
            if (busy && cui_button(sh->ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) bbf_job_cancel(P.j);
            if (!busy && cui_button(sh->ui, bb_t(sh, "prov.first.later"), .variant = CUI_BUTTON_GHOST)) g_later = true;
        }
    }
    bb_a11y(sh, cui_make_id(sh->ui, "prov-first-use"), CUI_A11Y_GROUP, bb_t(sh, "prov.first.title"), busy ? "installing" : "not installed", 0);
}

int bb_prov_ui_quiesce(int timeout_ms) {
    if (P.j) { bbf_job_cancel(P.j); bbf_job_wait(P.j, timeout_ms); }
    if (P.j && !bbf_job_done(P.j)) return BBF_E_BUSY;
    if (P.j) { bbf_job_release(P.j); P.j = NULL; free(P.a); P.a = NULL; }
    return BBF_OK;
}
