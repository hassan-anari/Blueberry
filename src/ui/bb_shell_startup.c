/* PRV-R01 (PRV-001, PRV-011): startup gate and mandatory workspace entry in the shell (owner: B-UI with A-CORE's
 * composition-internal bb_startup_host, src/ui/bb_startup.h). Active only when the composition published a host (the
 * product GUI run); headless fixtures and the stub shell are unchanged.
 *
 *  - Before normal entry the composition's critical-service health is read. Blocked -> the dedicated recovery screen
 *    (no sidebar, no modules, no workspace): the reason in plain language, for the registry a FRESH read-only diagnosis
 *    with the existing set-aside / complete / roll back offers, each enabled only by the user's explicit confirmation
 *    of the diagnosis shown; Retry (recheck + health again) and Exit always. Nothing is deleted.
 *  - Healthy -> workspace entry: none valid -> setup (workspace + explicit initial Brand); one -> opened; several ->
 *    the last successfully used valid workspace and Brand; an invalid last context -> chooser. A workspace without a
 *    brand (legacy / interrupted creation) -> initial Brand setup; several brands and none known -> brand choice.
 *  - Closing the workspace later returns to the chooser: there is no normal shell without a workspace context.
 *  - Engineering self-tests (BB_UI_SELFTEST / BB_UI_IDLE_PROBE / BB_MA_SELFTEST) capture the shell itself: workspace
 *    entry is not imposed there (the recovery gate still is). Main thread only. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_workspace.h"
#include "bb_services.h"
#include "bb_startup.h"
#include "bbf/bbf_pkg.h"
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SU_CHECK = 0, SU_BLOCKED, SU_ENTRY, SU_SETUP, SU_BRAND_SETUP, SU_BRAND_CHOICE, SU_CHOOSER, SU_DONE };

int bb_rec_parse(const char *json, char cls[40], char token[160], int *kind);   /* bb_shell_packages.c */

static struct su_view {
    int phase;
    uint64_t gen_seen;
    bb_startup_health health;
    /* registry recovery (same rules as the Packages panel: fresh diagnosis, token, explicit confirmation) */
    char cls[40], token[160], msg_key[48];
    int kind, have_diag, last_rc;
    bool confirmed;
    /* entry */
    char ws_name[96], brand_name[96];
    int brand_locale;                 /* 0 FA, 1 EN */
    char target_ws[37], target_name[96];
    bb_brand_row brands[BB_BRAND_MAX];
    int nbrands;
    bb_ws_row rows[BB_WS_MAX];
    int nrows, valid[BB_WS_MAX], nvalid;
    char err[240];
    int from_shell;                   /* initial Brand / brand choice asked from AUTH-03 while a workspace is open */
    int exit_requested, entries;     /* tests */
} g_su;

static int selftest_env(void) {
    const char *a = getenv("BB_UI_SELFTEST"), *b = getenv("BB_UI_IDLE_PROBE"), *c = getenv("BB_MA_SELFTEST"), *f = getenv("BB_SU_ENFORCE");
    if (f && !strcmp(f, "1")) return 0;   /* PRV-R01 Windows evidence: the self-test window runs the real entry rules */
    return (a && !strcmp(a, "1")) || (b && !strcmp(b, "1")) || (c && *c);
}

static void set_err(bb_shell *sh, const char *key, const bbf_error *e) {
    if (e && e->code) snprintf(g_su.err, sizeof g_su.err, "%s %s", bb_t(sh, key), bb_status_text(sh->st->locale, e->code));
    else snprintf(g_su.err, sizeof g_su.err, "%s", bb_t(sh, key));
}

/* ------------------------------------------------------------------ gate (PRV-001) */
static void su_diagnose(const bb_startup_host *h) {
    bbf_error e;
    char *j;
    memset(&e, 0, sizeof e);
    g_su.have_diag = 0;
    g_su.confirmed = false;
    g_su.kind = 0;
    g_su.cls[0] = g_su.token[0] = 0;
    if (!h->diagnose_json) return;
    j = h->diagnose_json(h->user, &e);
    if (j && bb_rec_parse(j, g_su.cls, g_su.token, &g_su.kind) == 0) g_su.have_diag = 1;
    else snprintf(g_su.msg_key, sizeof g_su.msg_key, "rec.diag_failed");
    bbf_free(j);
}

static int su_check(const bb_startup_host *h) {
    memset(&g_su.health, 0, sizeof g_su.health);
    if (h->health && !h->health(h->user, &g_su.health)) {
        g_su.phase = SU_BLOCKED;
        if (g_su.health.reason >= BB_SU_REGISTRY) su_diagnose(h);
        bbf_log(BBF_LOG_WARN, "ui", "startup gate: blocked (%s %s, reason %d)", g_su.health.service, bbf_status_name(g_su.health.status),
                g_su.health.reason);
        return 0;
    }
    g_su.phase = SU_ENTRY;
    return 1;
}

static void su_retry(const bb_startup_host *h) {
    bbf_error e;
    int rc = BBF_OK;
    memset(&e, 0, sizeof e);
    if (h->recheck) rc = h->recheck(h->user, &e);
    if (su_check(h)) { g_su.msg_key[0] = 0; return; }
    snprintf(g_su.msg_key, sizeof g_su.msg_key, "%s", rc == BBF_E_BUSY ? "rec.busy" : "su.still_blocked");
    g_su.last_rc = rc;
}

static void su_act(const bb_startup_host *h, int action) {
    bbf_error e;
    char *report = NULL;
    int rc;
    if (!g_su.have_diag || !g_su.confirmed || !g_su.token[0]) return;   /* never without the shown token + confirmation */
    memset(&e, 0, sizeof e);
    rc = action == 0 ? h->set_aside(h->user, g_su.token, &report, &e) : h->resume(h->user, g_su.token, action, &report, &e);
    bbf_free(report);
    g_su.last_rc = rc;
    if (rc == BBF_E_CONFLICT) {   /* changed since shown: nothing changed, the new diagnosis is shown */
        su_diagnose(h);
        snprintf(g_su.msg_key, sizeof g_su.msg_key, "rec.changed");
        return;
    }
    snprintf(g_su.msg_key, sizeof g_su.msg_key, "%s",
             rc == BBF_OK ? "rec.done" : rc == BBF_E_BUSY ? "rec.busy" : rc == BBF_E_STATE ? "rec.not_applicable" : "rec.failed");
    if (su_check(h)) return;      /* healthy again: workspace entry follows (health rechecked before normal entry) */
    if (rc != BBF_OK) su_diagnose(h);
}

static void su_exit(bb_shell *sh) {
    g_su.exit_requested = 1;
    bbf_log(BBF_LOG_INFO, "ui", "startup gate: the user chose Exit");
#if defined(BB_UI_WIN32)
    if (sh->app) cui_app_quit((cui_app *)sh->app);   /* bbf_ui_run returns; the composition shuts down normally */
#endif
}

static const char *reason_key(int r) {
    switch (r) {
    case BB_SU_DATA_ROOT: return "su.reason.data_root";
    case BB_SU_SERVICE: return "su.reason.service";
    case BB_SU_REGISTRY_BUSY: return "su.reason.busy";
    case BB_SU_REGISTRY_INCOMPATIBLE: return "su.reason.incompatible";
    case BB_SU_REGISTRY_UPDATE: return "su.reason.update";
    default: return "su.reason.registry";
    }
}

static const char *class_key(const char *cls) {
    static char k[64];
    snprintf(k, sizeof k, "su.cls.%s", cls && *cls ? cls : "unknown");
    return k;
}

static void recovery_screen(bb_shell *sh, const bb_startup_host *h) {
    cui_ctx *ui = sh->ui;
    char line[300];
    bb_page_title(sh, bb_t(sh, "su.title"), bb_t(sh, "su.subtitle"));
    bb_panel_begin_id(sh, "su-recovery", bb_t(sh, reason_key(g_su.health.reason)), "shield");
    cui_text(ui, bb_t(sh, "su.body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    snprintf(line, sizeof line, "%s: %s \xC2\xB7 %s", bb_t(sh, "su.failed_service"), g_su.health.service,
             bb_status_text(sh->st->locale, g_su.health.status));
    bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, line);
    if (g_su.health.reason >= BB_SU_REGISTRY && g_su.have_diag) {
        snprintf(line, sizeof line, "%s: %s", bb_t(sh, "su.classification"), bb_t(sh, class_key(g_su.cls)));
        cui_text(ui, line, .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        if (g_su.kind == 0) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, g_su.health.reason == BB_SU_REGISTRY_INCOMPATIBLE ? "su.newer_body" : "rec.none"));
        else {
            cui_text(ui, bb_t(sh, g_su.kind == 1 ? "su.set_aside_body" : "rec.resume_body"), .size = 13,
                     .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            cui_switch(ui, bb_t(sh, "rec.confirm"), &g_su.confirmed, .disabled = false);
            bb_a11y(sh, cui_last_id(ui), CUI_A11Y_SWITCH, bb_t(sh, "rec.confirm"), g_su.confirmed ? "on" : "off", g_su.confirmed ? CUI_A11Y_CHECKED : 0u);
            cui_row(ui, .gap = 8) {
                if (g_su.kind == 1) {
                    if (cui_button(ui, bb_t(sh, "su.set_aside"), .variant = CUI_BUTTON_PRIMARY, .disabled = !g_su.confirmed)) su_act(h, 0);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.set_aside"), "", g_su.confirmed ? 0u : CUI_A11Y_DISABLED);
                } else {
                    if (cui_button(ui, bb_t(sh, "rec.complete"), .variant = CUI_BUTTON_PRIMARY, .disabled = !g_su.confirmed))
                        su_act(h, BBF_PKG_RESUME_COMPLETE);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "rec.complete"), "", g_su.confirmed ? 0u : CUI_A11Y_DISABLED);
                    if (cui_button(ui, bb_t(sh, "rec.rollback"), .variant = CUI_BUTTON_OUTLINE, .disabled = !g_su.confirmed))
                        su_act(h, BBF_PKG_RESUME_ROLLBACK);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "rec.rollback"), "", g_su.confirmed ? 0u : CUI_A11Y_DISABLED);
                }
            }
        }
    }
    bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "su.preserved"));
    if (g_su.msg_key[0]) bb_status_line(sh, g_su.last_rc == BBF_OK ? "circle-check" : "circle-alert",
                                        g_su.last_rc == BBF_OK ? BB_ROLE_INFO : BB_ROLE_WARNING, bb_t(sh, g_su.msg_key));
    cui_separator(ui);
    cui_row(ui, .gap = 8) {
        if (cui_button(ui, bb_t(sh, "su.retry"), .variant = CUI_BUTTON_OUTLINE, .icon = bb_icon_glyph("refresh-cw", 0))) su_retry(h);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.retry"), "", 0);
        if (cui_button(ui, bb_t(sh, "su.exit"), .variant = CUI_BUTTON_GHOST)) su_exit(sh);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.exit"), "", 0);
    }
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ workspace entry (PRV-011) */
/* the list, and which rows are openable now (the AUTH-03 rule: a readable local workspace; an online one only for the
 * signed-in account it belongs to). Returns the number of valid rows, < 0 when the list is unavailable. */
static int load_rows(void) {
    const bb_ws_service *s = bb_services_ws();
    const bb_account_service *a = bb_services_account();
    bb_account_info ai;
    bbf_error e;
    char *j;
    int i, n, signed_in = 0;
    g_su.nrows = g_su.nvalid = 0;
    if (!s->list_json) return BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    if (!(j = s->list_json(s->user, &e))) return e.code ? e.code : BBF_E_IO;
    n = bb_ws_rows(j, g_su.rows, BB_WS_MAX);
    bbf_free(j);
    if (n < 0) return BBF_E_FORMAT;
    g_su.nrows = n;
    memset(&ai, 0, sizeof ai);
    if (a->state && a->state(a->user) == BB_ACCT_SIGNED_IN && a->current_json) {
        char *c = a->current_json(a->user, &e);
        signed_in = c && bb_account_parse(c, &ai) == BBF_OK;
        bbf_free(c);
    }
    for (i = 0; i < n; i++) {
        const bb_ws_row *r = &g_su.rows[i];
        int ok = !strcmp(r->state, "ok") || !r->state[0];
        if (ok && !strcmp(r->kind, "online")) ok = signed_in && !strcmp(r->account_id, ai.account_id);
        g_su.valid[i] = ok;
        if (ok) g_su.nvalid++;
    }
    return g_su.nvalid;
}

static const char *row_name(bb_shell *sh, const char *ws) {
    int i;
    for (i = 0; i < g_su.nrows; i++) if (!strcmp(g_su.rows[i].id, ws) && g_su.rows[i].name[0]) return g_su.rows[i].name;
    return bb_t(sh, "ws.unnamed");
}

static int load_brands(const bb_startup_host *h, const char *ws) {
    bbf_error e;
    char *j;
    int n;
    g_su.nbrands = 0;
    memset(&e, 0, sizeof e);
    if (!h->brands_json_of || !(j = h->brands_json_of(h->user, ws, &e))) return e.code ? e.code : BBF_E_UNAVAILABLE;
    n = bb_brand_rows(j, g_su.brands, BB_BRAND_MAX);
    bbf_free(j);
    g_su.nbrands = n < 0 ? 0 : n;
    return n < 0 ? BBF_E_FORMAT : BBF_OK;
}

static int open_ctx(bb_shell *sh, const char *ws, const char *brand) {
    int rc = bb_ws_request_switch(sh, ws, brand);
    if (rc == BBF_OK) {
        g_su.phase = SU_DONE;
        g_su.from_shell = 0;
        g_su.err[0] = 0;
        g_su.entries++;
        bbf_log(BBF_LOG_INFO, "ui", "workspace entry: opened %s brand %s", ws, brand ? brand : "-");
    }
    return rc;
}

/* resolve the brand and open; else the next step (initial Brand / brand choice / chooser with the reason) */
static void try_open(bb_shell *sh, const bb_startup_host *h, const char *ws, const char *preferred, int exact) {
    char brand[37];
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    snprintf(g_su.target_ws, sizeof g_su.target_ws, "%s", ws);
    snprintf(g_su.target_name, sizeof g_su.target_name, "%s", row_name(sh, ws));
    rc = h->resolve_brand ? h->resolve_brand(h->user, ws, preferred, brand, &e) : BBF_E_UNAVAILABLE;
    if (rc == BBF_OK && exact && (!preferred || strcmp(brand, preferred))) rc = BBF_E_NOT_FOUND;   /* last Brand no longer valid */
    if (rc == BBF_OK) {
        int o = open_ctx(sh, ws, brand);
        if (o == BBF_OK || o == BBF_E_BUSY) return;   /* BUSY: the switch confirmation asks first */
        g_su.phase = SU_CHOOSER;
        set_err(sh, "ws.switch_failed", NULL);
        return;
    }
    if (rc == BBF_E_STATE) { g_su.phase = SU_BRAND_SETUP; g_su.err[0] = 0; return; }
    if (rc == BBF_E_CONFLICT) { load_brands(h, ws); g_su.phase = SU_BRAND_CHOICE; g_su.err[0] = 0; return; }
    g_su.phase = SU_CHOOSER;
    if (rc != BBF_E_NOT_FOUND) set_err(sh, "ws.switch_failed", &e);
    else snprintf(g_su.err, sizeof g_su.err, "%s", bb_t(sh, "su.last_invalid"));
}

/* from AUTH-03 with a workspace open: Back returns to it */
static void back_to_shell(void) {
    if (g_su.from_shell && *bb_services_ws()->open_ws) g_su.phase = SU_DONE;
    g_su.from_shell = 0;
}

static void su_entry(bb_shell *sh, const bb_startup_host *h) {
    const bb_ws_service *s = bb_services_ws();
    char lw[37] = "", lb[37] = "", ids[BB_WS_MAX][37];
    int n, i, k = 0, target, d;
    if (*s->open_ws || selftest_env()) { g_su.phase = SU_DONE; return; }
    n = load_rows();
    if (n < 0) { g_su.phase = SU_CHOOSER; set_err(sh, "ws.list_failed", NULL); return; }
    for (i = 0; i < g_su.nrows; i++) if (g_su.valid[i]) snprintf(ids[k++], 37, "%s", g_su.rows[i].id);
    if (s->last_selection) s->last_selection(s->user, lw, lb);
    d = bb_su_entry_decide((const char (*)[37])ids, k, lw, &target);
    bbf_log(BBF_LOG_INFO, "ui", "workspace entry: %d listed, %d valid, last %s -> %s", g_su.nrows, k, strlen(lw) == 36 ? "set" : "none",
            d == BB_SU_ENTRY_SETUP ? "setup" : d == BB_SU_ENTRY_OPEN_ONLY ? "open the only workspace" : d == BB_SU_ENTRY_RESTORE_LAST ? "restore last" : "chooser");
    switch (d) {
    case BB_SU_ENTRY_SETUP: g_su.phase = SU_SETUP; break;
    case BB_SU_ENTRY_OPEN_ONLY: try_open(sh, h, ids[target], !strcmp(ids[target], lw) && lb[0] ? lb : NULL, 0); break;
    case BB_SU_ENTRY_RESTORE_LAST: try_open(sh, h, ids[target], lb[0] ? lb : NULL, 1); break;
    default:
        g_su.phase = SU_CHOOSER;
        if (strlen(lw) == 36) snprintf(g_su.err, sizeof g_su.err, "%s", bb_t(sh, "su.last_invalid"));
        break;
    }
}

static void locale_seg(bb_shell *sh, const char *id) {
    const char *locs[2];
    locs[0] = bb_t(sh, "ws.locale_fa");
    locs[1] = bb_t(sh, "ws.locale_en");
    cui_text(sh->ui, bb_t(sh, "su.brand_locale"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    cui_segmented(sh->ui, id, locs, 2, &g_su.brand_locale, .size = CUI_SIZE_SM);
}

static int filled(const char *t) {
    while (t && (*t == ' ' || *t == '\t')) t++;
    return t && *t;
}

static void setup_screen(bb_shell *sh, const bb_startup_host *h) {
    cui_ctx *ui = sh->ui;
    int ok = filled(g_su.ws_name) && filled(g_su.brand_name) && h->create_initial;
    bb_page_title(sh, bb_t(sh, "su.setup_title"), bb_t(sh, "su.setup_subtitle"));
    bb_panel_begin_id(sh, "su-setup", bb_t(sh, "su.setup_panel"), "folder");
    cui_input(ui, "su-ws-name", g_su.ws_name, sizeof g_su.ws_name, .label = bb_t(sh, "su.ws_name"), .placeholder = bb_t(sh, "ws.create_placeholder"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "su.ws_name"), g_su.ws_name, 0);
    cui_input(ui, "su-brand-name", g_su.brand_name, sizeof g_su.brand_name, .label = bb_t(sh, "su.brand_name"), .placeholder = bb_t(sh, "ws.brand_placeholder"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "su.brand_name"), g_su.brand_name, 0);
    locale_seg(sh, "su-brand-locale");
    cui_text(ui, bb_t(sh, "su.brand_required"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    if (g_su.err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, g_su.err);
    cui_row(ui, .gap = 8) {
        if (cui_button(ui, bb_t(sh, "su.create"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !ok)) {
            char ws[37], br[37];
            bbf_error e;
            int rc;
            memset(&e, 0, sizeof e);
            rc = h->create_initial(h->user, g_su.ws_name, g_su.brand_name, g_su.brand_locale ? "en" : "fa", ws, br, &e);
            if (rc == BBF_OK) {
                g_su.ws_name[0] = g_su.brand_name[0] = 0;
                if (open_ctx(sh, ws, br) != BBF_OK && g_su.phase != SU_DONE && !g_su.err[0]) set_err(sh, "ws.switch_failed", NULL);
            } else if (ws[0]) {      /* created without its Brand: recoverable, the initial Brand is asked next */
                snprintf(g_su.target_ws, sizeof g_su.target_ws, "%s", ws);
                snprintf(g_su.target_name, sizeof g_su.target_name, "%s", g_su.ws_name);
                g_su.ws_name[0] = 0;
                g_su.phase = SU_BRAND_SETUP;
                set_err(sh, "su.brand_failed", &e);
            } else set_err(sh, "ws.create_failed", &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.create"), "", ok ? 0u : CUI_A11Y_DISABLED);
        if (g_su.nrows > 0 && cui_button(ui, bb_t(sh, "su.back_chooser"), .variant = CUI_BUTTON_GHOST)) { g_su.phase = SU_CHOOSER; g_su.err[0] = 0; }
    }
    bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "ws.local_note"));
    bb_panel_end(sh);
}

static void brand_setup_screen(bb_shell *sh, const bb_startup_host *h) {
    cui_ctx *ui = sh->ui;
    char sub[300];
    int ok = filled(g_su.brand_name) && h->add_initial_brand;
    snprintf(sub, sizeof sub, "%s %s", bb_t(sh, "su.brand_setup_subtitle"), g_su.target_name);
    bb_page_title(sh, bb_t(sh, "su.brand_setup_title"), sub);
    bb_panel_begin_id(sh, "su-brand-setup", bb_t(sh, "ws.brand_create_title"), "tag");
    cui_input(ui, "su-brand-name2", g_su.brand_name, sizeof g_su.brand_name, .label = bb_t(sh, "su.brand_name"), .placeholder = bb_t(sh, "ws.brand_placeholder"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "su.brand_name"), g_su.brand_name, 0);
    locale_seg(sh, "su-brand-locale2");
    if (g_su.err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, g_su.err);
    cui_row(ui, .gap = 8) {
        if (cui_button(ui, bb_t(sh, "su.brand_create"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !ok)) {
            char br[37];
            bbf_error e;
            memset(&e, 0, sizeof e);
            if (h->add_initial_brand(h->user, g_su.target_ws, g_su.brand_name, g_su.brand_locale ? "en" : "fa", br, &e) == BBF_OK) {
                g_su.brand_name[0] = 0;
                if (open_ctx(sh, g_su.target_ws, br) != BBF_OK && g_su.phase != SU_DONE) set_err(sh, "ws.switch_failed", NULL);
            } else set_err(sh, "su.brand_failed", &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.brand_create"), "", ok ? 0u : CUI_A11Y_DISABLED);
        if (cui_button(ui, bb_t(sh, "su.back_chooser"), .variant = CUI_BUTTON_GHOST)) { load_rows(); g_su.phase = g_su.nrows ? SU_CHOOSER : SU_SETUP; g_su.err[0] = 0; back_to_shell(); }
    }
    bb_panel_end(sh);
}

static void brand_choice_screen(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    char sub[300];
    int i;
    snprintf(sub, sizeof sub, "%s %s", bb_t(sh, "su.brand_choice_subtitle"), g_su.target_name);
    bb_page_title(sh, bb_t(sh, "su.brand_choice_title"), sub);
    bb_panel_begin_id(sh, "su-brand-choice", bb_t(sh, "ws.brands_title"), "tag");
    for (i = 0; i < g_su.nbrands; i++) {
        char id[32];
        snprintf(id, sizeof id, "su-brand-%d", i);
        cui_row(ui, .width = CUI_FILL, .gap = 10, .pad_y = 4, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, "tag", 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_text(ui, g_su.brands[i].name, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            cui_push_id(ui, id);
            if (cui_button(ui, bb_t(sh, "ws.open"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM) &&
                open_ctx(sh, g_su.target_ws, g_su.brands[i].id) != BBF_OK && g_su.phase != SU_DONE)
                set_err(sh, "ws.switch_failed", NULL);
            {
                char nm[200];
                snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "ws.open"), g_su.brands[i].name);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", 0);
            }
            cui_pop_id(ui);
        }
    }
    if (g_su.err[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, g_su.err);
    if (cui_button(ui, bb_t(sh, "su.back_chooser"), .variant = CUI_BUTTON_GHOST)) { load_rows(); g_su.phase = SU_CHOOSER; g_su.err[0] = 0; back_to_shell(); }
    bb_panel_end(sh);
}

static void chooser_screen(bb_shell *sh, const bb_startup_host *h) {
    cui_ctx *ui = sh->ui;
    const bb_ws_service *s = bb_services_ws();
    char lw[37] = "", lb[37] = "";
    int i;
    if (s->last_selection) s->last_selection(s->user, lw, lb);
    bb_page_title(sh, bb_t(sh, "su.chooser_title"), bb_t(sh, "su.chooser_subtitle"));
    bb_panel_begin_id(sh, "su-chooser", bb_t(sh, "ws.list_title"), "folder");
    if (g_su.err[0]) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, g_su.err);
    for (i = 0; i < g_su.nrows; i++) {
        const bb_ws_row *r = &g_su.rows[i];
        char id[32];
        if (i) cui_separator(ui);
        snprintf(id, sizeof id, "su-ws-%d", i);
        cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 6, .align = CUI_ALIGN_CENTER) {
            int online = !strcmp(r->kind, "online");
            bb_icon(sh, online ? "cloud" : "hard-drive", 18, bb_c(sh, g_su.valid[i] ? BB_ROLE_TEXT_SECONDARY : BB_ROLE_TEXT_MUTED));
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, r->name[0] ? r->name : bb_t(sh, "ws.unnamed"), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                if (!g_su.valid[i]) cui_text(ui, bb_t(sh, strcmp(r->state, "ok") && r->state[0] ? "su.ws_unreadable" : "ws.online_signed_out"),
                                             .size = 12, .color = bb_c(sh, BB_ROLE_WARNING), .width = CUI_FILL);
            }
            char nm[200];
            snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "ws.open"), r->name[0] ? r->name : bb_t(sh, "ws.unnamed"));
            cui_push_id(ui, id);
            if (cui_button(ui, bb_t(sh, "ws.open"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !g_su.valid[i]))
                try_open(sh, h, r->id, !strcmp(r->id, lw) && lb[0] ? lb : NULL, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", g_su.valid[i] ? 0u : CUI_A11Y_DISABLED);
            cui_pop_id(ui);
        }
    }
    cui_separator(ui);
    if (cui_button(ui, bb_t(sh, "su.new_workspace"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS)) { g_su.phase = SU_SETUP; g_su.err[0] = 0; }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "su.new_workspace"), "", 0);
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ frame hook */
/* 1 when the gate owns this frame (the caller draws nothing of the normal shell) */
int bb_startup_gate(bb_shell *sh) {
    const bb_startup_host *h = bb_startup_host_get();
    if (!h) return 0;
    if (bb_startup_host_generation() != g_su.gen_seen) {   /* a new composition: the gate starts again */
        memset(&g_su, 0, sizeof g_su);
        g_su.gen_seen = bb_startup_host_generation();
        g_su.brand_locale = sh->st->locale == BBF_LOCALE_FA ? 0 : 1;
    }
    if (g_su.phase == SU_CHECK) su_check(h);
    if (g_su.phase == SU_ENTRY) su_entry(sh, h);
    if (g_su.phase > SU_ENTRY && g_su.phase < SU_DONE && !g_su.from_shell && *bb_services_ws()->open_ws) g_su.phase = SU_DONE;   /* opened (confirmed switch) */
    if (g_su.phase == SU_DONE) {
        const bb_ws_service *s = bb_services_ws();
        if (*s->open_ws || selftest_env()) return 0;
        load_rows();               /* the workspace was closed: a workspace context is mandatory -> chooser / setup */
        g_su.phase = g_su.nrows ? SU_CHOOSER : SU_SETUP;
    }
    return 1;
}

void bb_startup_view(bb_shell *sh) {
    const bb_startup_host *h = bb_startup_host_get();
    if (!h) return;
    switch (g_su.phase) {
    case SU_BLOCKED: recovery_screen(sh, h); break;
    case SU_SETUP: setup_screen(sh, h); break;
    case SU_BRAND_SETUP: brand_setup_screen(sh, h); break;
    case SU_BRAND_CHOICE: brand_choice_screen(sh); break;
    case SU_CHOOSER: chooser_screen(sh, h); break;
    default: break;
    }
}

/* AUTH-03: open a listed workspace through the same entry rules (initial Brand / brand choice when needed). Without a
 * published host (fixtures) this is the previous direct switch. */
int bb_startup_open_request(bb_shell *sh, const char *ws_id) {
    const bb_startup_host *h = bb_startup_host_get();
    const bb_ws_service *s = bb_services_ws();
    char lw[37] = "", lb[37] = "";
    if (!h || !h->resolve_brand) return bb_ws_request_switch(sh, ws_id, NULL);
    if (s->last_selection) s->last_selection(s->user, lw, lb);
    load_rows();
    g_su.from_shell = 1;
    try_open(sh, h, ws_id, !strcmp(ws_id, lw) && lb[0] ? lb : NULL, 0);
    if (g_su.phase == SU_CHOOSER && *s->open_ws) { g_su.phase = SU_DONE; g_su.from_shell = 0; return BBF_E_STATE; }
    return g_su.phase == SU_DONE ? BBF_OK : BBF_E_BUSY;
}

/* AUTH-03 create (with a published host): workspace + explicit initial Brand, then opened */
int bb_startup_create_request(bb_shell *sh, const char *ws_name, const char *brand_name, const char *locale, bbf_error *err) {
    const bb_startup_host *h = bb_startup_host_get();
    char ws[37], br[37];
    int rc;
    if (!h || !h->create_initial) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "workspace setup unavailable");
    rc = h->create_initial(h->user, ws_name, brand_name, locale, ws, br, err);
    if (rc == BBF_OK) return bb_ws_request_switch(sh, ws, br);
    if (ws[0]) {   /* created without its Brand: the initial Brand is asked next (recoverable) */
        snprintf(g_su.target_ws, sizeof g_su.target_ws, "%s", ws);
        snprintf(g_su.target_name, sizeof g_su.target_name, "%s", ws_name);
        g_su.from_shell = 1;
        g_su.phase = SU_BRAND_SETUP;
    }
    return rc;
}
int bb_startup_host_present(void) { return bb_startup_host_get() != NULL; }

/* tests (tests/ui/test_ui_startup.c) */
int bb_startup_test_phase(void);
int bb_startup_test_exit_requested(void);
const char *bb_startup_test_class(void);
int bb_startup_test_phase(void) { return g_su.phase; }
int bb_startup_test_exit_requested(void) { return g_su.exit_requested; }
const char *bb_startup_test_class(void) { return g_su.cls; }
