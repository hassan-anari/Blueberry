/* Phase 03 (PH03-B01): local workspace and brand management, account / session / sync UI (owner: B-UI).
 *
 *  - Shell identity: the sidebar switcher names the open workspace and brand, local/online, and the sync state.
 *  - AUTH-03 workspace chooser: list, create, open/switch workspaces; list, create, switch brands of the open one.
 *  - AUTH-01 account (sign in / account card / sign out / switch account), AUTH-02 recovery and expired session.
 *  - Switching is guarded: in-flight UI work (package operations, active jobs) and unsaved drafts in these forms ask
 *    first; UI service operations are quiesced (bb_ops_quiesce) before the root replaces the context; workspace-scoped
 *    UI state is cleared and entity history dropped (bb_router_drop_scoped), so nothing of the previous workspace or
 *    brand stays reachable; the current module is kept (its root when the page showed an entity).
 *  - Every operation is the service's own call (bb_workspace.h). Missing ones are shown unavailable with the reason:
 *    no fake workspace, no hardcoded sign-in, no synthetic "synced", no automatic upload. Local work needs neither an
 *    account nor a network. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_workspace.h"
#include "bb_services.h"
#include "bb_content.h"
#include <stdio.h>
#include <string.h>

struct bb_ws_view {
    uint64_t gen_seen;
    char ws_seen[37], brand_seen[37];
    const void *svc_seen;
    int loaded;
    int list_rc, brands_rc;
    bb_ws_row rows[BB_WS_MAX];
    int nrows;
    bb_brand_row brands[BB_BRAND_MAX];
    int nbrands;
    char list_err[200];
    /* forms */
    char new_ws[96], new_brand[96], new_ws_brand[96];   /* PRV-011: a new workspace needs its initial Brand name */
    int new_brand_locale;            /* 0 FA, 1 EN */
    char form_err[200];
    /* switch */
    bool confirm_open;
    char pend_ws[37], pend_brand[37];
    char switch_err[200];
    unsigned switches;               /* successful switches (tests) */
    /* account */
    char email[128], password[128], recover_email[128];
    char acct_err[200];
    int recover_sent;
    bool signout_confirm;
    int acct_state_seen;
    /* PH03-INT02 R2 (F-INT-02) */
    int acct_mode;                   /* AUTH-01 signed out: 0 sign in, 1 create account */
    char reg_email[128], reg_password[128], reg_invite[96];
    int reg_sent;                    /* the service accepted the request (result follows through state/status) */
    char server[160], server_msg[200], verify_code[128];
    int server_loaded, server_role;
    char ws_msg[200];
};

static struct bb_ws_view g_view;

static struct bb_ws_view *V(bb_shell *sh) {
    if (!sh->ws) { memset(&g_view, 0, sizeof g_view); sh->ws = &g_view; }
    return sh->ws;
}

static void err_text(bb_shell *sh, const char *key, const bbf_error *e, char *out, size_t cap) {
    if (e && e->code) snprintf(out, cap, "%s. %s", bb_t(sh, key), bb_status_text(sh->st->locale, e->code));   /* S-01: no codes */
    else snprintf(out, cap, "%s", bb_t(sh, key));
}

/* ------------------------------------------------------------------ model */
static void reload(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    const bb_ws_service *s = bb_services_ws();
    bbf_error e;
    char *j;
    v->nrows = v->nbrands = 0;
    v->list_err[0] = 0;
    memset(&e, 0, sizeof e);
    if (!s->list_json) v->list_rc = BBF_E_UNAVAILABLE;
    else if (!(j = s->list_json(s->user, &e))) {
        v->list_rc = e.code ? e.code : BBF_E_IO;
        err_text(sh, "ws.list_failed", &e, v->list_err, sizeof v->list_err);
    } else {
        int n = bb_ws_rows(j, v->rows, BB_WS_MAX);
        bbf_free(j);
        if (n < 0) { v->list_rc = BBF_E_FORMAT; err_text(sh, "ws.list_failed", NULL, v->list_err, sizeof v->list_err); }
        else { v->nrows = n; v->list_rc = BBF_OK; }
    }
    memset(&e, 0, sizeof e);
    if (!*s->open_ws || !s->brands_json) v->brands_rc = BBF_E_UNAVAILABLE;
    else if (!(j = s->brands_json(s->user, &e))) v->brands_rc = e.code ? e.code : BBF_E_IO;
    else {
        int n = bb_brand_rows(j, v->brands, BB_BRAND_MAX);
        bbf_free(j);
        v->brands_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        v->nbrands = n < 0 ? 0 : n;
    }
    v->gen_seen = bb_services_generation();
    snprintf(v->ws_seen, sizeof v->ws_seen, "%s", s->open_ws);
    snprintf(v->brand_seen, sizeof v->brand_seen, "%s", s->open_brand);
    v->svc_seen = s;
    v->loaded = 1;
}

/* refresh when the root changed the context, another workspace/brand is open, or the adapter changed */
static void sync_model(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    const bb_ws_service *s = bb_services_ws();
    if (!v->loaded || v->gen_seen != bb_services_generation() || strcmp(v->ws_seen, s->open_ws) ||
        strcmp(v->brand_seen, s->open_brand) || (s->fixture && v->svc_seen != s))
        reload(sh);
}

static const bb_ws_row *row_of(bb_shell *sh, const char *id) {
    struct bb_ws_view *v = V(sh);
    int i;
    for (i = 0; id && *id && i < v->nrows; i++) if (!strcmp(v->rows[i].id, id)) return &v->rows[i];
    return NULL;
}
static const bb_brand_row *brand_of(bb_shell *sh, const char *id) {
    struct bb_ws_view *v = V(sh);
    int i;
    for (i = 0; id && *id && i < v->nbrands; i++) if (!strcmp(v->brands[i].id, id)) return &v->brands[i];
    return NULL;
}

/* display name of the open workspace: its listed name; a localized "Untitled workspace" otherwise (BB-UX02 S-02:
 * identifiers are never display names; the id stays available in the workspace chooser details) */
static void open_ws_label(bb_shell *sh, char *out, size_t cap) {
    const bb_ws_service *s = bb_services_ws();
    const bb_ws_row *r = row_of(sh, s->open_ws);
    if (!*s->open_ws) snprintf(out, cap, "%s", bb_t(sh, "ws.none_open"));
    else if (r && *r->name) snprintf(out, cap, "%s", r->name);
    else bb_display_name(sh->st->locale, BB_NAME_WORKSPACE, NULL, out, cap);   /* S-02: never the id */
}
static void open_brand_label(bb_shell *sh, char *out, size_t cap) {
    const bb_ws_service *s = bb_services_ws();
    const bb_brand_row *b = brand_of(sh, s->open_brand);
    if (!*s->open_brand) out[0] = 0;
    else if (b && *b->name) snprintf(out, cap, "%s", b->name);
    else bb_display_name(sh->st->locale, BB_NAME_BRAND, NULL, out, cap);   /* S-02: never the id */
}

static int account_state(void) {
    const bb_account_service *a = bb_services_account();
    return a->state ? a->state(a->user) : BB_ACCT_UNAVAILABLE;
}
static int account_info(bb_account_info *out) {
    const bb_account_service *a = bb_services_account();
    char *j;
    bbf_error e;
    int rc;
    memset(out, 0, sizeof *out);
    if (!a->current_json || account_state() != BB_ACCT_SIGNED_IN) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    if (!(j = a->current_json(a->user, &e))) return BBF_E_UNAVAILABLE;
    rc = bb_account_parse(j, out);
    bbf_free(j);
    return rc;
}

/* sync line of the open workspace: local-only, or the service's real state; never invented */
static void sync_line(bb_shell *sh, char *out, size_t cap, int *role, const char **icon) {
    const bb_ws_service *s = bb_services_ws();
    const bb_ws_row *r = row_of(sh, s->open_ws);
    const bb_account_service *a = bb_services_account();
    *role = BB_ROLE_TEXT_MUTED;
    *icon = "hard-drive";
    if (!*s->open_ws) { snprintf(out, cap, "%s", bb_t(sh, "ws.none_open_body")); return; }
    if (!r || strcmp(r->kind, "online")) {
        /* QA01 F08 (PH08-ANL-INT01): "Local only" only when the open store says so; a store linked without an online
         * registry row is never shown as local (no "Local only" beside a "linked to a server" reason) */
        char ls[24];
        int uns = 0, con = 0;
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (bb_content_sync_state(bb_content_svc(), ls, &uns, &con, &e) == BBF_OK && ls[0] && strcmp(ls, "local")) {
            snprintf(out, cap, "%s", bb_t(sh, "sync.linked_unknown"));
            *icon = "cloud-off";
            return;
        }
        snprintf(out, cap, "%s", bb_t(sh, "sync.local_only"));
        return;
    }
    *icon = "cloud-sync";
    if (!a->sync_json) { snprintf(out, cap, "%s", bb_t(sh, "sync.unavailable")); *icon = "cloud-off"; return; }
    {
        bbf_error e;
        char *j;
        bb_sync_info si;
        memset(&e, 0, sizeof e);
        j = a->sync_json(a->user, &e);
        if (!j || bb_sync_parse(j, &si) != BBF_OK) { bbf_free(j); snprintf(out, cap, "%s", bb_t(sh, "sync.error")); *role = BB_ROLE_ERROR; return; }
        bbf_free(j);
        if (!strcmp(si.state, "conflict") || si.conflicts > 0) {
            char n[16], ln[16];
            snprintf(n, sizeof n, "%d", si.conflicts);
            bb_digits(sh->st->locale, sh->st->digits, n, ln, sizeof ln);
            snprintf(out, cap, "%s: %s", bb_t(sh, "sync.conflict"), ln);
            *role = BB_ROLE_WARNING;
        } else if (!strcmp(si.state, "pending") || !strcmp(si.state, "syncing")) {
            char n[16], ln[16];
            snprintf(n, sizeof n, "%d", si.pending_ops);
            bb_digits(sh->st->locale, sh->st->digits, n, ln, sizeof ln);
            snprintf(out, cap, "%s: %s", bb_t(sh, !strcmp(si.state, "syncing") ? "sync.syncing" : "sync.pending"), ln);
            *role = BB_ROLE_INFO;
        } else if (!strcmp(si.state, "idle")) {
            snprintf(out, cap, "%s", bb_t(sh, "sync.idle"));
            *role = BB_ROLE_SUCCESS;
        } else if (!strcmp(si.state, "paused")) snprintf(out, cap, "%s", bb_t(sh, "sync.paused"));
        else if (!strcmp(si.state, "local_only")) snprintf(out, cap, "%s", bb_t(sh, "sync.local_only"));
        else { snprintf(out, cap, "%s", bb_t(sh, "sync.error")); *role = BB_ROLE_ERROR; }
    }
}

/* ------------------------------------------------------------------ switching */
int bb_ws_busy(bb_shell *sh) {
    int k, busy = 0;
    for (k = 0; k < 4; k++) if (bb_op_state(k) == BB_PEND_PENDING) busy = 1;
    if (sh->st->jobs_status == BBF_OK && sh->st->svc.jobs && bbf_jobs_active((bbf_jobs *)sh->st->svc.jobs, NULL) > 0) busy = 1;
    return busy;
}
int bb_ws_dirty(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    return v->new_ws[0] || v->new_brand[0] || v->new_ws_brand[0] || v->email[0] || v->password[0] || v->reg_email[0] || v->reg_password[0] || v->reg_invite[0];
}

/* workspace-scoped UI state: nothing of the previous workspace/brand may stay on screen */
static void clear_scoped(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    sh->pkg_note[0] = 0;
    sh->ov05_open = false;
    sh->ov05_id[0] = 0;
    sh->pins_stale_shown = sh->pins_pending_shown = 0;
    sh->search[0] = 0;
    sh->search_open = false;
    v->new_ws[0] = v->new_brand[0] = v->new_ws_brand[0] = 0;
    v->form_err[0] = 0;
    v->switch_err[0] = 0;
}

/* keep the module; an entity page (route with parameters) falls back to its module root */
static void preserve_context(bb_shell *sh) {
    bb_router *r = &sh->st->router;
    const bb_location *cur = bb_router_current(r);
    bb_location keep = *cur;
    int auth03 = bb_router_find_id("AUTH-03");
    if (cur->index == auth03) bb_router_match("home", &keep);
    else if (cur->nparams > 0 || cur->cnt[0]) {   /* BB-PRODUCT-I01: a carried content item is scoped too */
        const char *nav = bb_router_active_nav(r);
        int i, found = 0;
        for (i = 0; i < BB_SIDEBAR_COUNT; i++)
            if (!strcmp(bb_gen_sidebar[i].key, nav) && strchr(bb_gen_sidebar[i].target, ':') == NULL &&
                bb_router_match(bb_gen_sidebar[i].target, &keep) == BBF_OK) { found = 1; break; }
        if (!found) bb_router_match("home", &keep);
    }
    bb_router_drop_scoped(r, &keep);
}

static int do_switch(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    const bb_ws_service *s = bb_services_ws();
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    if (!s->open) { snprintf(v->switch_err, sizeof v->switch_err, "%s", bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract")); return BBF_E_UNAVAILABLE; }
    if (bb_ops_quiesce(3000) != BBF_OK) {   /* the root must not replace handles a UI operation still uses */
        snprintf(v->switch_err, sizeof v->switch_err, "%s", bb_t(sh, "ws.switch_busy"));
        return BBF_E_BUSY;
    }
    rc = s->open(s->user, v->pend_ws, *v->pend_brand ? v->pend_brand : NULL, &e);
    if (rc != BBF_OK) { err_text(sh, "ws.switch_failed", &e, v->switch_err, sizeof v->switch_err); reload(sh); return rc; }
    clear_scoped(sh);
    preserve_context(sh);
    reload(sh);
    v->switches++;
    if (sh->ui) cui_request_redraw(sh->ui);
    return BBF_OK;
}

/* F-INT-02: close the open workspace (OD-6 close). Same guards as a switch: in-flight work keeps it open; UI service
 * operations are quiesced first; nothing of the closed workspace stays on screen. */
int bb_ws_close(bb_shell *sh) {
    struct bb_ws_view *v = V(sh);
    const bb_ws_service *s = bb_services_ws();
    bbf_error e;
    int rc;
    v->ws_msg[0] = 0;
    if (!s->close || !*s->open_ws) { snprintf(v->ws_msg, sizeof v->ws_msg, "%s", bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract")); return BBF_E_UNAVAILABLE; }
    if (bb_ws_busy(sh)) { snprintf(v->ws_msg, sizeof v->ws_msg, "%s", bb_t(sh, "ws.confirm_busy")); return BBF_E_BUSY; }
    if (bb_ops_quiesce(3000) != BBF_OK) { snprintf(v->ws_msg, sizeof v->ws_msg, "%s", bb_t(sh, "ws.switch_busy")); return BBF_E_BUSY; }
    memset(&e, 0, sizeof e);
    rc = s->close(s->user, &e);
    if (rc != BBF_OK) { err_text(sh, "ws.close_failed", &e, v->ws_msg, sizeof v->ws_msg); reload(sh); return rc; }
    clear_scoped(sh);
    preserve_context(sh);
    reload(sh);
    if (sh->ui) cui_request_redraw(sh->ui);
    return BBF_OK;
}
/* the last persisted selection ("" none); only offered, never opened implicitly */
static int last_sel(char ws[37], char brand[37]) {
    const bb_ws_service *s = bb_services_ws();
    ws[0] = brand[0] = 0;
    if (!s->last_selection || s->last_selection(s->user, ws, brand) != BBF_OK) return 0;
    return strlen(ws) == 36;
}

/* ------------------------------------------------------------------ OD-10 (proposal): explicit online actions
 * Shown only when the root provides the OD-10 operations (size-gated); otherwise the reason is shown. Every action is
 * the user's click (the network authorisation); status is the root's status_json, never a synthetic success. */
static int online_status(bb_online_status *os) {
    const bb_account_service *a = bb_services_account();
    bbf_error e;
    char *j;
    int rc;
    memset(os, 0, sizeof *os);
    if (!a->status_json) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    if (!(j = a->status_json(a->user, &e))) return e.code ? e.code : BBF_E_IO;
    rc = bb_online_status_parse(j, os);
    bbf_free(j);
    return rc;
}

static void bb_account_error_detail(bb_shell *sh) {
    bb_online_status os;
    if (online_status(&os) == BBF_OK && os.last_error[0]) {
        char l[400];
        /* PH07-PUB-I02: storage refused the link because synced data would reference a local-only publication record */
        if (strstr(os.last_error, "publication_asset_unresolved")) {   /* PH07-PUB-INT02: a legacy export waits for the user */
            bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "sync.link_refused_publication_unresolved"));
            return;
        }
        if (strstr(os.last_error, "publication_local_dependency")) {
            bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "sync.link_refused_publication"));
            return;
        }
        snprintf(l, sizeof l, "%s %s", bb_t(sh, "acct.server_said"), os.last_error);
        /* PH03-W06-I03 AC-2: a link refused by the plan emission gate is said in the UI language */
        bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, strstr(os.last_error, "plan_schema_unsupported") ? bb_t(sh, "pb.compat.link_refused") : l);
    }
}

static void act_result(bb_shell *sh, int rc, const bbf_error *e) {
    struct bb_ws_view *v = V(sh);
    if (rc == BBF_OK) v->ws_msg[0] = 0;
    else err_text(sh, "acct.error", e, v->ws_msg, sizeof v->ws_msg);
}

static void bb_ws_online_controls(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_account_service *a = bb_services_account();
    const bb_ws_service *s = bb_services_ws();
    const bb_ws_row *r = row_of(sh, s->open_ws);
    bb_online_status os;
    bbf_error e;
    char l[300], iso[200];
    if (!a->status_json) {
        if (a->state) bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "sync.online_unavailable"));
        return;
    }
    if (online_status(&os) != BBF_OK) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "sync.error")); return; }
    if (os.linked && r && strcmp(r->kind, "online")) reload(sh);   /* the link completed: the list says online now */
    /* connection: which server (or none) and whether this run holds network access */
    if (!os.configured) bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "acct.server_none"));
    else {
        bb_bidi_isolate_ltr(os.origin, iso, sizeof iso);
        snprintf(l, sizeof l, "%s %s", bb_t(sh, "sync.connection"), iso);
        bb_status_line(sh, os.network ? "cloud" : "cloud-off", BB_ROLE_TEXT_SECONDARY, l);
    }
    memset(&e, 0, sizeof e);
    if (!os.linked) {
        int signed_in = !strcmp(os.acct_state, "signed_in");
        int dis = !signed_in || os.linking || !a->link_workspace;
        if (cui_button(ui, bb_t(sh, "sync.link"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = bb_icon_glyph("cloud-sync", 0),
                       .disabled = dis, .tooltip = bb_t(sh, signed_in ? "sync.link_hint" : "sync.link_needs_account")))
            act_result(sh, a->link_workspace(a->user, &e), &e);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "sync.link"), "", dis ? CUI_A11Y_DISABLED : 0u);
        if (!signed_in) cui_text(ui, bb_t(sh, "sync.link_needs_account"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        if (os.linking) bb_thinking(sh, bb_t(sh, "sync.syncing"));
    } else if (!os.other_account) {
        bool live = os.live_on ? true : false, was = live;
        int dis = !a->sync_now;
        cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
            if (cui_button(ui, bb_t(sh, "sync.now"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = bb_icon_glyph("refresh-cw", 0),
                           .disabled = dis))
                act_result(sh, a->sync_now(a->user, &e), &e);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "sync.now"), "", dis ? CUI_A11Y_DISABLED : 0u);
            cui_switch(ui, bb_t(sh, "sync.live"), &live, .disabled = !a->set_live);
            bb_a11y(sh, cui_last_id(ui), CUI_A11Y_SWITCH, bb_t(sh, "sync.live"), live ? "on" : "off",
                    (live ? CUI_A11Y_CHECKED : 0u) | (a->set_live ? 0u : CUI_A11Y_DISABLED));
            if (live != was && a->set_live) act_result(sh, a->set_live(a->user, live ? 1 : 0, &e), &e);
        }
        snprintf(l, sizeof l, "%s %s", bb_t(sh, "sync.live_state"), os.live_on ? os.live_mode : "off");
        bb_status_line(sh, "radio", !strcmp(os.live_mode, "degraded") ? BB_ROLE_WARNING : BB_ROLE_TEXT_SECONDARY, l);
    }
    {   /* conflicts: visible with where to look; local data is never touched by a conflict */
        bb_sync_info si;
        char *j = a->sync_json ? a->sync_json(a->user, NULL) : NULL;
        if (j && bb_sync_parse(j, &si) == BBF_OK && si.conflicts > 0)
            bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "sync.conflicts_open"));
        bbf_free(j);
    }
    if (os.last_error[0]) {
        snprintf(l, sizeof l, "%s %s", bb_t(sh, "acct.server_said"), os.last_error);
        bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, strstr(os.last_error, "plan_schema_unsupported") ? bb_t(sh, "pb.compat.link_refused") : l);   /* I03 AC-2 */
    }
}

/* account export (OD-10): explicit request; state and the verified file path come from the root */
static void export_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    const bb_account_service *a = bb_services_account();
    bb_online_status os;
    bbf_error e;
    char l[400];
    int busy;
    if (!a->export_start || online_status(&os) != BBF_OK) return;
    busy = !strcmp(os.export_state, "requested") || !strcmp(os.export_state, "running") || !strcmp(os.export_state, "downloading");
    if (cui_button(ui, bb_t(sh, "acct.export"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = bb_icon_glyph("download", 0),
                   .disabled = busy)) {
        memset(&e, 0, sizeof e);
        if (a->export_start(a->user, &e) != BBF_OK) err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "acct.export"), "", busy ? CUI_A11Y_DISABLED : 0u);
    if (strcmp(os.export_state, "idle")) {
        if (!strcmp(os.export_state, "verified")) snprintf(l, sizeof l, "%s %s", bb_t(sh, "acct.export_saved_to"), os.export_path);
        else snprintf(l, sizeof l, "%s %s%s%s", bb_t(sh, "acct.export_state"), os.export_state, os.export_error[0] ? " \xC2\xB7 " : "", os.export_error);
        int ok = !strcmp(os.export_state, "verified"), bad = !strcmp(os.export_state, "failed");
        bb_status_line(sh, ok ? "circle-check" : bad ? "circle-x" : "clock", ok ? BB_ROLE_SUCCESS : bad ? BB_ROLE_ERROR : BB_ROLE_INFO, l);
    }
}

/* e-mail verification (OD-10): the code from the verification e-mail */
static void verify_form(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    const bb_account_service *a = bb_services_account();
    bb_online_status os;
    int dis;
    if (!a->verify_email) return;
    cui_input(ui, "acct-verify-code", v->verify_code, sizeof v->verify_code, .label = bb_t(sh, "acct.verify_code"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.verify_code"), "", 0);
    dis = !v->verify_code[0];
    if (cui_button(ui, bb_t(sh, "acct.verify"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = dis)) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (a->verify_email(a->user, v->verify_code, &e) == BBF_OK) v->verify_code[0] = 0;
        else err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "acct.verify"), "", dis ? CUI_A11Y_DISABLED : 0u);
    if (online_status(&os) == BBF_OK && strcmp(os.verify, "none")) {
        int ok = !strcmp(os.verify, "accepted"), bad = !strcmp(os.verify, "refused");
        bb_status_line(sh, ok ? "circle-check" : bad ? "circle-x" : "clock", ok ? BB_ROLE_SUCCESS : bad ? BB_ROLE_ERROR : BB_ROLE_INFO,
                       bb_t(sh, ok ? "acct.verify_done" : bad ? "acct.verify_refused" : "acct.verify_sent"));
    }
}

/* request a switch: asks first when work is in flight or a draft would be lost. Returns BBF_OK when switched now. */
int bb_ws_request_switch(bb_shell *sh, const char *ws_id, const char *brand_id) {
    struct bb_ws_view *v = V(sh);
    snprintf(v->pend_ws, sizeof v->pend_ws, "%s", ws_id ? ws_id : "");
    snprintf(v->pend_brand, sizeof v->pend_brand, "%s", brand_id ? brand_id : "");
    v->switch_err[0] = 0;
    if (bb_ws_busy(sh) || bb_ws_dirty(sh)) { v->confirm_open = true; return BBF_E_BUSY; }
    return do_switch(sh);
}
unsigned bb_ws_switch_count(bb_shell *sh) { return V(sh)->switches; }
int bb_ws_confirm_open(bb_shell *sh) { return V(sh)->confirm_open; }

void bb_ws_overlay(bb_shell *sh) {   /* overlay pass: the switch confirmation dialog */
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    if (!v->confirm_open) return;
    cui_dialog(ui, bb_t(sh, "ws.confirm_title"), &v->confirm_open, .width = 480, .description = bb_t(sh, "ws.confirm_body")) {
        if (bb_ws_busy(sh)) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "ws.confirm_busy"));
        if (bb_ws_dirty(sh)) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "ws.confirm_dirty"));
        if (v->switch_err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->switch_err);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "ws.confirm_stay"), .variant = CUI_BUTTON_OUTLINE)) v->confirm_open = false;
            if (cui_button(ui, bb_t(sh, "ws.confirm_switch"), .variant = CUI_BUTTON_PRIMARY)) {
                /* QA-PH03-UI-01: drafts are discarded only once the switch has happened. A failed switch (quiesce
                   BUSY, service error) keeps the workspace/brand name and e-mail drafts so the user can retry or
                   stay; do_switch() clears the workspace-scoped drafts itself on success (clear_scoped). */
                memset(v->password, 0, sizeof v->password);   /* a typed password never survives a switch attempt */
                if (do_switch(sh) == BBF_OK) {
                    v->email[0] = 0;
                    v->confirm_open = false;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ sidebar identity (shell) */
void bb_ws_sidebar(bb_shell *sh, int collapsed) {
    cui_ctx *ui = sh->ui;
    const bb_ws_service *s;
    char ws[128], br[128], line[200], tip[300];
    int role;
    const char *icon;
    sync_model(sh);
    s = bb_services_ws();
    open_ws_label(sh, ws, sizeof ws);
    open_brand_label(sh, br, sizeof br);
    sync_line(sh, line, sizeof line, &role, &icon);
    snprintf(tip, sizeof tip, "%s: %s%s%s", bb_t(sh, "ws.switcher"), ws, *br ? " \xC2\xB7 " : "", br);
    if (collapsed) {
        bool go = bb_icon_btn(sh, "ws-switcher", bb_icon_glyph(*s->open_ws ? icon : "hard-drive", bb_rtl(sh)), tip, NULL, false, false);
        bb_a11y(sh, cui_last_id(ui), CUI_A11Y_BUTTON, tip, line, 0);
        if (go) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
        }
        return;
    }
    cui_column(ui, .gap = 4, .pad = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 10, .width = CUI_FILL,
               .id = "ws-switcher-card") {
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, *s->open_ws ? icon : "hard-drive", 18, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_column(ui, .gap = 0, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "shell.workspace"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_text(ui, ws, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                if (*br) cui_text(ui, br, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
            }
            /* one control (mouse, Enter/Space, UIA Invoke) opens the chooser; its name says what is open */
            bool go = bb_icon_btn(sh, "ws-switcher", bb_icon_glyph("chevrons-up-down", 0), tip, NULL, false, false);
            bb_a11y(sh, cui_last_id(ui), CUI_A11Y_BUTTON, tip, line, 0);   /* value: the sync / local-only state */
            if (go) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
            }
        }
        cui_text(ui, line, .size = 11.5f, .color = bb_c(sh, role), .width = CUI_FILL);
    }
}

/* ------------------------------------------------------------------ AUTH-03 workspace chooser */
static void fixture_badge(bb_shell *sh, const char *fx) {
    if (fx) cui_badge(sh->ui, fx, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
}

static const char *state_key(const char *st) {
    if (!strcmp(st, "missing_database")) return "ws.state_missing";
    if (!strcmp(st, "unreadable")) return "ws.state_unreadable";
    if (!strcmp(st, "newer_schema")) return "ws.state_newer";
    return NULL;
}

static void ws_row(bb_shell *sh, const bb_ws_row *r, int idx, const bb_account_info *acct, int signed_in) {
    cui_ctx *ui = sh->ui;
    const bb_ws_service *s = bb_services_ws();
    int current = !strcmp(r->id, s->open_ws), online = !strcmp(r->kind, "online");
    const char *bad = state_key(r->state);
    const char *why = NULL;
    char id[48], nm[200];
    if (bad) why = bb_t(sh, bad);
    else if (online && !signed_in) why = bb_t(sh, "ws.online_signed_out");
    else if (online && strcmp(r->account_id, acct->account_id)) why = bb_t(sh, "ws.online_other_account");
    snprintf(id, sizeof id, "ws-open-%d", idx);
    cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 8, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, online ? "cloud" : "hard-drive", 18, bb_c(sh, why ? BB_ROLE_TEXT_MUTED : BB_ROLE_TEXT_SECONDARY));
        cui_column(ui, .gap = 2, .width = CUI_FILL) {
            cui_text(ui, *r->name ? r->name : bb_t(sh, "ws.unnamed"), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_row(ui, .gap = 6) {
                cui_badge(ui, bb_t(sh, online ? "ws.kind_online" : "ws.kind_local"), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                if (online && *r->account_id) {
                    char iso[96];
                    bb_bidi_isolate_ltr(r->account_id, iso, sizeof iso);   /* account ids/e-mails stay LTR */
                    cui_text(ui, iso, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                }
            }
            if (why) cui_text(ui, why, .size = 12, .color = bb_c(sh, bad ? BB_ROLE_WARNING : BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        }
        if (current) cui_badge(ui, bb_t(sh, "ws.current"), .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_CHECK);
        else {
            snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "ws.open"), *r->name ? r->name : bb_t(sh, "ws.unnamed"));
            cui_push_id(ui, id);
            if (cui_button(ui, bb_t(sh, "ws.open"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = why != NULL || !s->open,
                           .tooltip = why ? why : (!s->open ? bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract") : NULL)))
                bb_startup_open_request(sh, r->id);   /* PRV-011: initial Brand / brand choice when needed; no automatic brand */
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", why || !s->open ? CUI_A11Y_DISABLED : 0u);
            cui_pop_id(ui);
        }
    }
}

void bb_view_workspaces(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v;
    const bb_ws_service *s;
    bb_account_info acct;
    int signed_in, i;
    char ws[128], br[128], line[200];
    int role;
    const char *icon;
    sync_model(sh);
    v = V(sh);
    s = bb_services_ws();
    signed_in = account_info(&acct) == BBF_OK;
    fixture_badge(sh, s->fixture);
    open_ws_label(sh, ws, sizeof ws);
    open_brand_label(sh, br, sizeof br);
    sync_line(sh, line, sizeof line, &role, &icon);
    /* the open workspace and brand (identity) */
    bb_panel_begin_id(sh, "ws-current", bb_t(sh, "ws.current_title"), "hard-drive");
    cui_text(ui, ws, .font = sh->f_semibold, .size = 18, .color = bb_c(sh, BB_ROLE_TEXT));
    if (*br) cui_text(ui, br, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    bb_status_line(sh, icon, role, line);
    if (*s->open_ws) {
        if (cui_button(ui, bb_t(sh, "ws.close"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !s->close,
                       .tooltip = !s->close ? bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract") : bb_t(sh, "ws.close_hint")))
            bb_ws_close(sh);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ws.close"), "", s->close ? 0u : CUI_A11Y_DISABLED);
        bb_ws_online_controls(sh);   /* OD-10 (when the root provides it): link / sync now / live updates */
    } else {
        char lw[37], lb[37];
        if (last_sel(lw, lb)) {
            const bb_ws_row *r = row_of(sh, lw);
            char l2[240];
            snprintf(l2, sizeof l2, "%s: %s", bb_t(sh, "ws.last_selection"), r && *r->name ? r->name : lw);
            bb_status_line(sh, "history", BB_ROLE_TEXT_SECONDARY, l2);
            if (cui_button(ui, bb_t(sh, "ws.reopen_last"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !s->open || !r))
                bb_ws_request_switch(sh, lw, lb[0] ? lb : NULL);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ws.reopen_last"), "", s->open && r ? 0u : CUI_A11Y_DISABLED);
        }
    }
    if (v->ws_msg[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->ws_msg);
    bb_panel_end(sh);
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        /* workspaces */
        bb_panel_begin_id(sh, "ws-list", bb_t(sh, "ws.list_title"), "folder");
        if (v->list_rc == BBF_E_UNAVAILABLE) {
            bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract"));
            cui_text(ui, bb_t(sh, "ws.unavailable_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        } else if (v->list_rc != BBF_OK) {
            bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->list_err);
            if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) reload(sh);
        } else if (v->nrows == 0) {
            cui_empty_state(ui, bb_t(sh, "ws.empty"), .icon = CUI_ICON_FOLDER_OPEN, .description = bb_t(sh, "ws.empty_body"));
        } else {
            for (i = 0; i < v->nrows; i++) {
                if (i) cui_separator(ui);
                ws_row(sh, &v->rows[i], i, &acct, signed_in);
            }
        }
        if (v->switch_err[0] && !v->confirm_open) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->switch_err);
        cui_separator(ui);
        /* create a LOCAL workspace (no account, no network) */
        cui_text(ui, bb_t(sh, "ws.create_title"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (bb_startup_host_present()) {   /* PRV-011: workspace name AND an explicit initial Brand name */
            int ok = v->new_ws[0] && v->new_ws_brand[0];
            cui_input(ui, "ws-new-name", v->new_ws, sizeof v->new_ws, .placeholder = bb_t(sh, "ws.create_placeholder"), .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ws.create_placeholder"), v->new_ws, 0);
            cui_input(ui, "ws-new-brand", v->new_ws_brand, sizeof v->new_ws_brand, .placeholder = bb_t(sh, "su.brand_name"), .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "su.brand_name"), v->new_ws_brand, 0);
            if (cui_button(ui, bb_t(sh, "ws.create"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !ok)) {
                bbf_error e;
                memset(&e, 0, sizeof e);
                v->form_err[0] = 0;
                if (bb_startup_create_request(sh, v->new_ws, v->new_ws_brand, sh->st->locale == BBF_LOCALE_FA ? "fa" : "en", &e) == BBF_OK) {
                    v->new_ws[0] = v->new_ws_brand[0] = 0;
                    reload(sh);
                } else if (e.code) err_text(sh, "ws.create_failed", &e, v->form_err, sizeof v->form_err);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ws.create"), "", ok ? 0u : CUI_A11Y_DISABLED);
        } else
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_END) {
            int f = cui_input(ui, "ws-new-name", v->new_ws, sizeof v->new_ws, .placeholder = bb_t(sh, "ws.create_placeholder"),
                              .disabled = !s->create, .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ws.create_placeholder"), v->new_ws, s->create ? 0u : CUI_A11Y_DISABLED);
            if ((cui_button(ui, bb_t(sh, "ws.create"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !s->create || !v->new_ws[0],
                            .tooltip = !s->create ? bb_t(sh, s->why_key ? s->why_key : "ws.ops_not_in_contract") : NULL) ||
                 (bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ws.create"), "", !s->create || !v->new_ws[0] ? CUI_A11Y_DISABLED : 0u), 0) ||
                 ((f & CUI_SUBMITTED) && s->create && v->new_ws[0]))) {
                char nid[37];
                bbf_error e;
                memset(&e, 0, sizeof e);
                v->form_err[0] = 0;
                if (s->create(s->user, v->new_ws, nid, &e) == BBF_OK) {
                    v->new_ws[0] = 0;
                    reload(sh);
                    bb_ws_request_switch(sh, nid, NULL);   /* AUTH-03 -> the new workspace (its default brand) */
                } else err_text(sh, "ws.create_failed", &e, v->form_err, sizeof v->form_err);
            }
        }
        if (v->form_err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->form_err);
        bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "ws.local_note"));
        bb_panel_end(sh);
        /* brands of the open workspace */
        cui_column(ui, .width = CUI_PX(380), .gap = 16) {
            bb_panel_begin_id(sh, "ws-brands", bb_t(sh, "ws.brands_title"), "tag");
            if (!*s->open_ws) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "ws.none_open_body"));
            else if (v->brands_rc == BBF_E_UNAVAILABLE)
                bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, "ws.brands_unavailable"));
            else if (v->brands_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "ws.brands_failed"));
            else {
                for (i = 0; i < v->nbrands; i++) {
                    int cur = !strcmp(v->brands[i].id, s->open_brand);
                    char id[32], nm[200];
                    snprintf(id, sizeof id, "brand-%d", i);
                    cui_row(ui, .width = CUI_FILL, .gap = 10, .pad_y = 4, .align = CUI_ALIGN_CENTER) {
                        bb_icon(sh, "tag", 16, bb_c(sh, cur ? BB_ROLE_ACCENT : BB_ROLE_TEXT_SECONDARY));
                        cui_text(ui, v->brands[i].name, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                        if (cur) cui_badge(ui, bb_t(sh, "ws.current"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
                        else {
                            snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "ws.switch_brand"), v->brands[i].name);
                            cui_push_id(ui, id);
                            if (cui_button(ui, bb_t(sh, "ws.switch_brand"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = !s->open))
                                bb_ws_request_switch(sh, s->open_ws, v->brands[i].id);
                            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", s->open ? 0u : CUI_A11Y_DISABLED);
                            cui_pop_id(ui);
                        }
                    }
                }
                cui_separator(ui);
                cui_text(ui, bb_t(sh, "ws.brand_create_title"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_input(ui, "brand-new-name", v->new_brand, sizeof v->new_brand, .placeholder = bb_t(sh, "ws.brand_placeholder"),
                          .disabled = !s->brand_create, .width = CUI_FILL);
                bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ws.brand_placeholder"), v->new_brand, s->brand_create ? 0u : CUI_A11Y_DISABLED);
                {
                    const char *locs[2];
                    locs[0] = bb_t(sh, "ws.locale_fa");
                    locs[1] = bb_t(sh, "ws.locale_en");
                    cui_segmented(ui, "brand-new-locale", locs, 2, &v->new_brand_locale, .size = CUI_SIZE_SM);
                }
                if (cui_button(ui, bb_t(sh, "ws.brand_create"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_PLUS,
                               .disabled = !s->brand_create || !v->new_brand[0])) {
                    char nid[37];
                    bbf_error e;
                    memset(&e, 0, sizeof e);
                    v->form_err[0] = 0;
                    if (s->brand_create(s->user, v->new_brand, v->new_brand_locale ? "en" : "fa", nid, &e) == BBF_OK) {
                        v->new_brand[0] = 0;
                        reload(sh);
                        bb_ws_request_switch(sh, s->open_ws, nid);
                    } else err_text(sh, "ws.brand_create_failed", &e, v->form_err, sizeof v->form_err);
                }
            }
            bb_panel_end(sh);
            /* account scope of this list */
            bb_panel_begin(sh, bb_t(sh, "acct.title"), "circle-user");
            if (account_state() == BB_ACCT_UNAVAILABLE) bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "acct.not_in_build"));
            else if (signed_in) {
                char l2[200], iso[160];
                bb_bidi_isolate_ltr(acct.email, iso, sizeof iso);
                snprintf(l2, sizeof l2, "%s %s", bb_t(sh, "acct.signed_in_as"), iso);
                bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, l2);
            } else bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "acct.signed_out_local"));
            if (cui_button(ui, bb_t(sh, "acct.manage"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "AUTH-01", NULL, 0, &e);
            }
            bb_panel_end(sh);
        }
    }
}

/* ------------------------------------------------------------------ AUTH-01 server origin (F-INT-02)
 * The user's own setting api.origin (the composition reads it only when the user signs in, registers or recovers;
 * saving it touches no network). Empty = the build default, which is empty in every stock build. Changed only while
 * signed out, so no session ever moves to another server. */
static void server_panel(bb_shell *sh, int st) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    bbf_settings *set = sh->st->svc.settings;
    int locked = st == BB_ACCT_SIGNED_IN || st == BB_ACCT_SIGNING_IN;
    char *cur = set ? bbf_settings_get(set, "api.origin", "") : NULL;
    bb_panel_begin_id(sh, "acct-server-panel", bb_t(sh, "acct.server_title"), "server");
    if (!v->server_loaded) { snprintf(v->server, sizeof v->server, "%s", cur ? cur : ""); v->server_loaded = 1; }
    if (!set) bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "acct.server_unavailable"));
    else {
        char line[240], iso[200];
        if (cur && *cur) { bb_bidi_isolate_ltr(cur, iso, sizeof iso); snprintf(line, sizeof line, "%s %s", bb_t(sh, "acct.server_current"), iso); }
        else snprintf(line, sizeof line, "%s", bb_t(sh, "acct.server_none"));
        bb_status_line(sh, cur && *cur ? "server" : "info", cur && *cur ? BB_ROLE_TEXT_SECONDARY : BB_ROLE_TEXT_MUTED, line);
        cui_input(ui, "acct-server", v->server, sizeof v->server, .label = bb_t(sh, "acct.server_label"), .placeholder = "https://",
                  .disabled = locked, .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.server_label"), v->server, locked ? CUI_A11Y_DISABLED : 0u);
        if (cui_button(ui, bb_t(sh, "acct.server_save"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = locked,
                       .tooltip = locked ? bb_t(sh, "acct.server_locked") : NULL)) {
            bbf_error e;
            memset(&e, 0, sizeof e);
            if (v->server[0] && !bb_origin_valid(v->server)) {
                snprintf(v->server_msg, sizeof v->server_msg, "%s", bb_t(sh, "acct.server_invalid"));
                v->server_role = BB_ROLE_ERROR;
            } else if (bbf_settings_set(set, "api.origin", v->server, &e) != BBF_OK) {
                err_text(sh, "acct.server_save_failed", &e, v->server_msg, sizeof v->server_msg);
                v->server_role = BB_ROLE_ERROR;
            } else {
                snprintf(v->server_msg, sizeof v->server_msg, "%s", bb_t(sh, v->server[0] ? "acct.server_saved" : "acct.server_cleared"));
                v->server_role = BB_ROLE_SUCCESS;
            }
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "acct.server_save"), "", locked ? CUI_A11Y_DISABLED : 0u);
        if (v->server_msg[0]) bb_status_line(sh, v->server_role == BB_ROLE_ERROR ? "circle-x" : "circle-check", v->server_role, v->server_msg);
        cui_text(ui, bb_t(sh, "acct.server_note"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    }
    bbf_free(cur);
    bb_panel_end(sh);
}

/* F-INT-02: invite-only registration (OD-8 register_account). The password is wiped after the call. */
static void register_form(bb_shell *sh, int busy) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    const bb_account_service *a = bb_services_account();
    int off = busy || !a->register_account;
    if (!a->register_account) bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, a->why_key ? a->why_key : "acct.not_in_build"));
    if (v->reg_sent) bb_status_line(sh, "mail", BB_ROLE_INFO, bb_t(sh, "acct.register_sent"));
    cui_input(ui, "acct-reg-email", v->reg_email, sizeof v->reg_email, .label = bb_t(sh, "acct.email"), .disabled = off, .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.reg_email"), "", off ? CUI_A11Y_DISABLED : 0u);
    cui_input(ui, "acct-reg-password", v->reg_password, sizeof v->reg_password, .label = bb_t(sh, "acct.password"), .password = true,
              .disabled = off, .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.reg_password"), "", CUI_A11Y_PASSWORD | (off ? CUI_A11Y_DISABLED : 0u));
    cui_input(ui, "acct-reg-invite", v->reg_invite, sizeof v->reg_invite, .label = bb_t(sh, "acct.invite"), .disabled = off, .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.invite"), "", off ? CUI_A11Y_DISABLED : 0u);
    {
        int dis = off || !v->reg_email[0] || !v->reg_password[0] || !v->reg_invite[0];
        bool go = cui_button(ui, bb_t(sh, "acct.register"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = dis);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "acct.register"), "", dis ? CUI_A11Y_DISABLED : 0u);
        if (go) {
            bbf_error e;
            memset(&e, 0, sizeof e);
            v->acct_err[0] = 0;
            if (a->register_account(a->user, v->reg_email, v->reg_password, v->reg_invite, &e) == BBF_OK) {
                v->reg_sent = 1;   /* the request was accepted for sending; the server's answer is shown through status */
                snprintf(v->email, sizeof v->email, "%s", v->reg_email);
                v->reg_invite[0] = 0;
            } else err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
            memset(v->reg_password, 0, sizeof v->reg_password);   /* never kept after the call */
        }
    }
    verify_form(sh);
}

/* ------------------------------------------------------------------ AUTH-01 account, AUTH-02 recovery / session */
static void continue_local(bb_shell *sh) {
    if (cui_button(sh->ui, bb_t(sh, "acct.continue_local"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_FOLDER_OPEN)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
}

/* BB-UX02 (AUTH-01-1 / AUTH-02-1): the approved split layout for the pre-workspace pages. The identity panel (product
 * identity from assets/ui/identity.json, what works without an account, language) sits beside the existing action
 * column, whose content and order are unchanged (re-ordering is owner proposal UX-P01, not adopted here). The pair is
 * capped at BB_FORM_MAX_WIDTH and centred, so wide windows no longer strand a narrow column. Below 1100 px of room the
 * identity panel stacks above the actions. */
static void auth_frame_begin(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    float room = (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f);
    int split = room >= 1100.0f;
    static const char *const benefits[3] = { "auth.benefit_local", "auth.benefit_sync", "auth.benefit_private" };
    static const char *const icons[3] = { "hard-drive", "cloud-sync", "shield" };
    int i;
    cui_row_begin(ui, &(cui_box){ .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER });
    cui_box_begin(ui, &(cui_box){ .width = CUI_FILL, .max_width = BB_FORM_MAX_WIDTH, .gap = 24, .align = CUI_ALIGN_START,
                                   .dir = split ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = split ? CUI_GROW(1) : CUI_FILL, .pad = 28, .gap = 16, .radius = 12, .border = 1,
               .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE), .min_height = split ? 520.0f : 0.0f) {
        cui_text(ui, bb_identity_name(sh->st->locale), .font = sh->f_semibold, .size = 26, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_text(ui, bb_identity_tagline(sh->st->locale), .size = 15, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        cui_separator(ui);
        for (i = 0; i < 3; i++) {
            char k[48];
            cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START) {
                bb_icon(sh, icons[i], 20, bb_c(sh, BB_ROLE_ACCENT));
                cui_column(ui, .width = CUI_FILL, .gap = 2) {
                    snprintf(k, sizeof k, "%s.title", benefits[i]);
                    cui_text(ui, bb_t(sh, k), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                    snprintf(k, sizeof k, "%s.body", benefits[i]);
                    cui_text(ui, bb_t(sh, k), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                }
            }
        }
        cui_spacer(ui);
        cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
            const char *langs[2] = { "English", "\xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C" };   /* autonyms */
            int li = sh->st->locale == BBF_LOCALE_FA, before = li;
            bb_icon(sh, "languages", 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_segmented(ui, "auth-lang", langs, 2, &li, .size = CUI_SIZE_SM);
            if (li != before) bb_ui_state_set_locale(sh->st, li ? BBF_LOCALE_FA : BBF_LOCALE_EN);   /* route + context kept */
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "auth.appearance"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_PALETTE)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "SET-01", NULL, 0, &e);
            }
        }
    }
    cui_column_begin(ui, &(cui_box){ .width = split ? CUI_GROW(1) : CUI_FILL, .gap = 16 });
}
static void auth_frame_end(bb_shell *sh) {
    cui_box_end(sh->ui);   /* action column */
    cui_box_end(sh->ui);   /* split */
    cui_box_end(sh->ui);   /* centring row */
}

void bb_view_account(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    const bb_account_service *a = bb_services_account();
    int st = account_state();
    bb_account_info info;
    fixture_badge(sh, a->fixture);
    auth_frame_begin(sh);
    cui_column(ui, .width = CUI_FILL, .gap = 16) {
        bb_panel_begin_id(sh, "acct-card", bb_t(sh, "acct.title"), "circle-user");
        if (st == BB_ACCT_UNAVAILABLE) {
            bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, a->why_key ? a->why_key : "acct.not_in_build"));
            cui_text(ui, bb_t(sh, "acct.local_works"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        } else if (st == BB_ACCT_SIGNED_IN && account_info(&info) == BBF_OK) {
            char iso[160], srv[160];
            cui_text(ui, *info.display_name ? info.display_name : info.email, .font = sh->f_semibold, .size = 16, .color = bb_c(sh, BB_ROLE_TEXT));
            bb_bidi_isolate_ltr(info.email, iso, sizeof iso);
            cui_text(ui, iso, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR);
            bb_bidi_isolate_ltr(info.server, srv, sizeof srv);
            cui_text(ui, srv, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "acct.no_auto_upload"));
            export_panel(sh);
            cui_row(ui, .gap = 8) {
                if (cui_button(ui, bb_t(sh, "acct.switch"), .variant = CUI_BUTTON_OUTLINE, .icon = bb_icon_glyph("user-switch", bb_rtl(sh)),
                               .disabled = !a->sign_out))
                    v->signout_confirm = true;
                if (cui_button(ui, bb_t(sh, "acct.sign_out"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_LOG_OUT, .disabled = !a->sign_out))
                    v->signout_confirm = true;
            }
        } else {
            int busy = st == BB_ACCT_SIGNING_IN, f1, f2;
            if (st == BB_ACCT_EXPIRED) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "acct.expired"));
            if (st == BB_ACCT_ERROR || v->acct_err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->acct_err[0] ? v->acct_err : bb_t(sh, "acct.error"));
            bb_account_error_detail(sh);   /* OD-10: the server's answer (problem code), when the root reports it */
            {
                const char *modes[2];
                modes[0] = bb_t(sh, "acct.mode_existing");   /* distinct from the submit buttons' names (UIA / testkit) */
                modes[1] = bb_t(sh, "acct.mode_new");
                cui_segmented(ui, "acct-mode", modes, 2, &v->acct_mode, .size = CUI_SIZE_SM);
            }
          if (v->acct_mode == 1) register_form(sh, busy);
          else {
            f1 = cui_input(ui, "acct-email", v->email, sizeof v->email, .label = bb_t(sh, "acct.email"), .disabled = busy || !a->sign_in, .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.email"), "", busy || !a->sign_in ? CUI_A11Y_DISABLED : 0u);
            f2 = cui_input(ui, "acct-password", v->password, sizeof v->password, .label = bb_t(sh, "acct.password"), .password = true,
                           .disabled = busy || !a->sign_in, .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.password"), "", CUI_A11Y_PASSWORD | (busy || !a->sign_in ? CUI_A11Y_DISABLED : 0u));
            if (busy) bb_thinking(sh, bb_t(sh, "acct.signing_in"));
            cui_row(ui, .gap = 8) {
                bool go = cui_button(ui, bb_t(sh, "acct.sign_in"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_LOG_IN,
                                     .disabled = busy || !a->sign_in || !v->email[0] || !v->password[0]);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "acct.sign_in"), "",
                        busy || !a->sign_in || !v->email[0] || !v->password[0] ? CUI_A11Y_DISABLED : 0u);
                if (((f1 | f2) & CUI_SUBMITTED) && a->sign_in && v->email[0] && v->password[0] && !busy) go = true;
                if (go) {
                    bbf_error e;
                    memset(&e, 0, sizeof e);
                    v->acct_err[0] = 0;
                    if (a->sign_in(a->user, v->email, v->password, &e) != BBF_OK) err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
                    memset(v->password, 0, sizeof v->password);   /* never kept after the call */
                }
                if (cui_button(ui, bb_t(sh, "acct.forgot"), .variant = CUI_BUTTON_GHOST)) {
                    bbf_error e;
                    bb_router_navigate_id(&sh->st->router, "AUTH-02", NULL, 0, &e);
                }
            }
          }
        }
        bb_panel_end(sh);
        server_panel(sh, st);
        bb_panel_begin(sh, bb_t(sh, "acct.local_title"), "hard-drive");
        cui_text(ui, bb_t(sh, "acct.local_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        continue_local(sh);
        bb_panel_end(sh);
    }
    auth_frame_end(sh);
    if (st != BB_ACCT_SIGNED_IN) v->signout_confirm = false;
    else {   /* signed in: the sign-in / registration entries are done, not drafts a switch would lose */
        v->email[0] = 0;
        v->reg_email[0] = v->reg_invite[0] = 0;
        v->reg_sent = 0;
    }
    if (v->signout_confirm) {
        cui_dialog(ui, bb_t(sh, "acct.sign_out_title"), &v->signout_confirm, .width = 480, .description = bb_t(sh, "acct.sign_out_body")) {
            if (bb_ws_busy(sh)) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "ws.confirm_busy"));
            cui_dialog_footer(ui) {
                if (cui_button(ui, bb_t(sh, "ws.confirm_stay"), .variant = CUI_BUTTON_OUTLINE)) v->signout_confirm = false;
                if (cui_button(ui, bb_t(sh, "acct.sign_out"), .variant = CUI_BUTTON_PRIMARY)) {
                    bbf_error e;
                    memset(&e, 0, sizeof e);
                    if (bb_ops_quiesce(3000) != BBF_OK) snprintf(v->acct_err, sizeof v->acct_err, "%s", bb_t(sh, "ws.switch_busy"));
                    else if (a->sign_out(a->user, 1 /* local data stays */, &e) != BBF_OK) err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
                    else { clear_scoped(sh); reload(sh); }
                    v->signout_confirm = false;
                }
            }
        }
    }
}

void bb_view_recovery(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    struct bb_ws_view *v = V(sh);
    const bb_account_service *a = bb_services_account();
    int st = account_state();
    fixture_badge(sh, a->fixture);
    auth_frame_begin(sh);
    cui_column(ui, .width = CUI_FILL, .gap = 16) {
        bb_panel_begin_id(sh, "acct-recovery", bb_t(sh, "acct.recovery_title"), "key-round");
        if (st == BB_ACCT_EXPIRED) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "acct.expired"));
        if (!a->recover) {
            bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, a->why_key ? a->why_key : "acct.not_in_build"));
            cui_text(ui, bb_t(sh, "acct.local_works"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        } else if (v->recover_sent) {
            bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "acct.recovery_sent"));
        } else {
            cui_input(ui, "acct-recover-email", v->recover_email, sizeof v->recover_email, .label = bb_t(sh, "acct.email"), .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "acct.email"), "", 0);
            if (v->acct_err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->acct_err);
            if (cui_button(ui, bb_t(sh, "acct.recovery_send"), .variant = CUI_BUTTON_PRIMARY, .disabled = !v->recover_email[0])) {
                bbf_error e;
                memset(&e, 0, sizeof e);
                v->acct_err[0] = 0;
                if (a->recover(a->user, v->recover_email, &e) == BBF_OK) v->recover_sent = 1;   /* the service's answer only */
                else err_text(sh, "acct.error", &e, v->acct_err, sizeof v->acct_err);
            }
        }
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "acct.sign_in_again"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_LOG_IN)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "AUTH-01", NULL, 0, &e);
            }
            if (cui_button(ui, bb_t(sh, "acct.return"), .variant = CUI_BUTTON_GHOST)) bb_router_back(&sh->st->router);   /* prior context */
        }
        bb_panel_end(sh);
        bb_panel_begin(sh, bb_t(sh, "acct.local_title"), "hard-drive");
        cui_text(ui, bb_t(sh, "acct.local_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        continue_local(sh);
        bb_panel_end(sh);
    }
    auth_frame_end(sh);
}
