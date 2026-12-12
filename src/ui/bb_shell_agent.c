/* AGENT-01 AI Agent workspace and the OV-01 contextual dock, with the Agent's OV-04 (proposal approval), OV-06
 * (attachment consent), OV-07 (capability states) and OV-09 (delete) surfaces (owner: L-AGENT-UI, Phase 04 PH04-L01).
 *
 * Layout follows the frozen AGENT-01 / OV-01 references and CHAT_VISUAL_SPEC.md: conversation rail (search, recent /
 * archived, rename / archive / delete) -> central transcript (readable max width, typed blocks) with a header holding
 * the title and the brand scope chip -> anchored composer; a context panel (context in use, sources, usage) on wide
 * windows, a toggle below 1500 px; the rail collapses to an icon rail below 1360 px. The dock shares the same model
 * (conversation, branch, drafts, run) and expands to AGENT-01.
 *
 * Everything shown comes from the bb_agent model (src/ui/agent): no fabricated progress, no model picker, no route modes
 * (CP-K1), no export (CP-K2), no undo / revert / history (CP-K3/K4/K6), no reconcile (CP-K7). Markdown is rendered by
 * CUI's native renderer as untrusted text: no HTML, no scripts, images shown as links and never fetched, task boxes
 * read-only, links opened only after confirmation and only for https://. */
#include "bb_shell_priv.h"
#include "bb_agent.h"
#include "bb_agent_host.h"
#include "bb_agent_recovery.h"
#include "bbf/bbf_crypto.h"
#include "bb_bridge_ctl.h"
#include "bb_services.h"
#include "bbf/bbf_ui.h"
#include "bb_workspace.h"
#include "bb_shell_agent_strings.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>
#if defined(BB_UI_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#endif

typedef struct bb_agent_view {
    bb_agent *m;
    int bound_fixture;             /* a labelled fixture transport is bound (tests / owner preview only) */
    char search[201], last_search[201];
    int archived_tab;
    int rail_open, ctx_open;       /* toggles used below the wide breakpoints */
    /* dialogs */
    bool rename_open, delete_open, consent_open, proposal_open, link_open, save_open;
    char rename_conv[BB_AG_ID], rename_text[300];
    char delete_conv[BB_AG_ID];
    char link_url[2050];
    char pending_text[BB_AG_TEXT_MAX + 1];   /* the message waiting for consent */
    /* edit-in-place */
    char edit_msg[BB_AG_ID];
    char edit_text[BB_AG_TEXT_MAX + 1];
    /* downloads */
    char dl_dir[900];
    bb_ag_block save_block;        /* file_ref the save dialog is about (copied) */
    int save_exists;
    char save_dest[1200];
    /* scroll follow */
    int follow;                    /* 1: the transcript follows new output (user near the bottom) */
    float last_scroll_h;
    unsigned copied_frames;
    char unsent_resolve[BB_AG_ID];   /* R02 C-04: the retained unsent message the user copied or dismissed */
    int mode_index;
    unsigned long last_sig[2];
    int pin_frames[2];             /* frames left to keep the end of the transcript in view after new output */
    /* PH04-AB-M1 R4: product binding through the composition's Agent host (IR-L-01/02) */
    uint64_t host_gen;             /* host generation last seen */
    int host_bound;                /* the product transport is bound (signed in) */
    int wake_registered;
    char account_id[37], device_id[37];   /* identity of the bound session: originating device */
    /* PH04-AB-M1 R5: the bridge controller (local actions) and the embedded help index (guidance). Owned by the shell
     * for its whole life (not by AGENT-01 or the dock): it runs every frame whatever route is shown. */
    bb_brc *brc;
    bb_guide *guide;
    char la_err[48];               /* last decision refusal shown on its card */
    /* PH04-L02 QA-L-03: transcript follow per view (0 = AGENT-01, 1 = OV-01 dock), from the previous frame's layout */
    int fol[2];                    /* 1: this view follows new output (the reader is near the bottom) */
    int fol_init[2];
    unsigned long seen_frame[2];   /* shell frame the view was last built in (0 never) */
    cui_id view_id[2], top_id[2], end_id[2];
    float last_off[2], last_vw[2], last_vh[2], last_ch[2];
    int quiet[2];                  /* frames after a content / size change in which a smaller offset is not the reader */
    int reveal[2];                 /* frames until the reading anchor is put back at the top of the view */
    char anchor[2][BB_AG_ID];      /* message at the top of the view while the reader is not following */
    int nmsg_ids[2];
    cui_id msg_ids[2][BB_AG_MAX_MSGS];
    char msg_key[2][BB_AG_MAX_MSGS][BB_AG_ID];
    /* PH04-L02 QA-L-06: keyboard focus back to the control that opened OV-04 / OV-09 (fallback: the composer) */
    cui_id opener;                 /* the control that opened the dialog now open (0 none) */
    cui_id restore_to;             /* focus target after a dialog closed (0: the fallback) */
    int restore_step;              /* 1: request focus; 2: check it landed, else the fallback */
    int was_delete_open, was_proposal_open, delete_confirmed;
    cui_id fb_field, fb_search;    /* fallback targets built this frame (0 when not built / not focusable) */
    char pending_branch[BB_AG_ID]; /* QA-L-01: version chosen this frame, switched at the next tick */
    unsigned long opener_seen;     /* QA-L-06: frame + 1 in which the opener (or the restore target) was last built */
    /* PH04-AG-DRAFT-PERSIST: device-local recovery of the signed-in account's drafts and retained records */
    bb_agrec *rec;                 /* NULL: memory only (no directory published, or no protector on this platform) */
    int rec_loading;               /* an import is running: its own changes are not written back */
    char rec_saved_acc[37];        /* account whose state rec_saved_sha describes */
    char rec_saved_sha[65];        /* SHA-256 of the export last written (dirty check) */
    double rec_check_at;           /* next periodic dirty check (UI clock) */
    int rec_last_status;           /* last bb_agrec_status loaded for the current account (diagnostics, tests) */
    int rec_last_rc;               /* last save result */
    int rec_wake;                  /* a deferred dirty check is requested */
} bb_agent_view;

/* ------------------------------------------------------------------ strings */
static const char *T(bb_shell *sh, const char *key) {
    size_t i;
    for (i = 0; i < sizeof k_ag_strings / sizeof k_ag_strings[0]; i++)
        if (!strcmp(k_ag_strings[i].key, key)) return bb_rtl(sh) ? k_ag_strings[i].fa : k_ag_strings[i].en;
    return key;
}

/* ------------------------------------------------------------------ bridge controller environment (R5) */
static int ctl_identity(void *u, char acc[37], char dev[37]) {
    bb_shell *sh = (bb_shell *)u;
    bb_agent_view *v = sh->ag;
    if (!v || !v->host_bound || !v->device_id[0]) { acc[0] = dev[0] = 0; return 0; }
    snprintf(acc, 37, "%s", v->account_id);
    snprintf(dev, 37, "%s", v->device_id);
    return 1;
}
static struct bbf_store *ctl_store(void *u, char ws[37], char brand[37]) {
    const bbf_ui_context *ctx = bb_services_context();
    const bb_ws_service *w = bb_services_ws();
    (void)u;
    ws[0] = brand[0] = 0;
    if (!ctx || !ctx->workspace || !w || !w->open_ws[0] || !w->open_brand[0]) return NULL;
    snprintf(ws, 37, "%s", w->open_ws);
    snprintf(brand, 37, "%s", w->open_brand);
    return ctx->workspace;
}
static int ctl_route_available(void *u, const char *route) {
    bb_shell *sh = (bb_shell *)u;
    int i = bb_router_find_id(route);
    if (!(i >= 0 && i < BB_SCREEN_COUNT && sh->st->router.state[i] == BBF_ROUTE_AVAILABLE)) return 0;
    return bb_router_route_needs_param(i) ? 2 : 1;   /* PH04-AB-INT02 IP-4: PLAN-04 needs an identity */
}
static int ctl_navigate(void *u, const char *route, bbf_error *err) {
    bb_shell *sh = (bb_shell *)u;
    int rc = bb_router_navigate_id(&sh->st->router, route, NULL, 0, err);
    if (rc != BBF_OK) return rc;
    if (strcmp(bb_router_id(bb_router_current(&sh->st->router)->index), route) != 0)
        return bbf_err(err, BBF_E_STATE, "agent", "the router did not reach %s", route);
    if (sh->ui) cui_request_redraw(sh->ui);
    return BBF_OK;
}
static const char *ctl_surface(void *u) {
    bb_shell *sh = (bb_shell *)u;
    return bb_router_id(bb_router_current(&sh->st->router)->index);
}

static void focus_restore_tick(bb_shell *sh, bb_agent_view *v);

/* ------------------------------------------------------------------ PH04-AG-DRAFT-PERSIST: device-local recovery */
static void rec_load(bb_agent_view *v, const char *acc);
/* writes the account's state when it changed since the last write. A file another writer moved on is merged first
 * (load + import into the current account, export again): a stale writer never clobbers newer state. */
static int rec_save(bb_agent_view *v, const char *acc) {
    char *j;
    size_t n = 0;
    char sha[65];
    int rc, tries;
    if (!v->rec || v->rec_loading || !v->m || !acc) return BBF_OK;
    for (tries = 0; tries < 2; tries++) {
        j = bb_agent_recovery_export(v->m, acc, &n);
        if (!j) return v->rec_last_rc = BBF_E_INTERNAL;
        bbf_sha256_hex(j, n, sha);
        if (!strcmp(acc, v->rec_saved_acc) && !strcmp(sha, v->rec_saved_sha)) { memset(j, 0, n); free(j); return BBF_OK; }
        rc = bb_agrec_save(v->rec, acc, j, n);
        memset(j, 0, n);
        free(j);
        if (rc == BBF_OK) {
            snprintf(v->rec_saved_acc, sizeof v->rec_saved_acc, "%s", acc);
            snprintf(v->rec_saved_sha, sizeof v->rec_saved_sha, "%s", sha);
        }
        if (rc != BBF_E_CONFLICT || strcmp(acc, bb_agent_account(v->m))) return v->rec_last_rc = rc;
        rec_load(v, acc);   /* merge what the other writer kept, then write again */
    }
    return v->rec_last_rc = rc;
}
static void rec_load(bb_agent_view *v, const char *acc) {
    char *j = NULL;
    size_t n = 0;
    bb_agrec_status st = BB_AGREC_NONE;
    int rc;
    if (!v->rec || !v->m || !acc || strcmp(acc, bb_agent_account(v->m))) return;
    rc = bb_agrec_load(v->rec, acc, &j, &n, &st);
    v->rec_last_status = (int)st;
    if (rc == BBF_OK && j) {
        int ir;
        v->rec_loading = 1;
        ir = bb_agent_recovery_import(v->m, acc, j, n, NULL);   /* only into this account; nothing is sent */
        v->rec_loading = 0;
        if (ir == BBF_E_FORMAT || ir == BBF_E_FORBIDDEN) {   /* verified bytes, but not this account's v1 state */
            bb_agrec_set_aside(v->rec, acc);
            v->rec_last_status = BB_AGREC_CORRUPT;
        }
    }
    if (j) { memset(j, 0, n); free(j); }
    v->rec_saved_sha[0] = 0;   /* written back once on the next check (merged state, new revision) */
}
static void rec_durable(void *u, int urgent) {
    bb_agent_view *v = (bb_agent_view *)u;
    (void)urgent;   /* every hook call is written at once: they happen at user actions, never per frame */
    if (v && v->rec && !v->rec_loading) rec_save(v, bb_agent_account(v->m));
}
/* the model's account changed from old: old's final state is written, then the new account's is restored */
static void rec_account_changed(bb_agent_view *v, const char *old) {
    char o[37];
    if (!v->rec) return;
    snprintf(o, sizeof o, "%s", old ? old : "");
    rec_save(v, o);
    rec_load(v, bb_agent_account(v->m));
}
static void rec_attach(bb_agent_view *v, const char *dir, const bb_agrec_protector *p) {
    bbf_error e;
    if (v->rec || !dir || !dir[0] || !v->m) return;
    v->rec = bb_agrec_open(dir, p, &e);   /* NULL: memory only (truthfully: nothing is claimed to survive a restart) */
    if (!v->rec) return;
    bb_agent_set_durable_fn(v->m, rec_durable, v);
    rec_load(v, bb_agent_account(v->m));
}

static bb_agent_view *V(bb_shell *sh) {
    if (!sh->ag) {
        bb_brc_env env;
        bbf_error e;
        sh->ag = (struct bb_agent_view *)calloc(1, sizeof(bb_agent_view));
        if (!sh->ag) return NULL;
        sh->ag->m = bb_agent_new();
        sh->ag->follow = 1;
        sh->ag->fol[0] = sh->ag->fol[1] = 1;
        sh->ag->rail_open = 0;   /* below 1360 px the rail is a toggle (closed by default) */
        memset(&env, 0, sizeof env);
        env.user = sh;
        env.identity = ctl_identity;
        env.store = ctl_store;
        env.route_available = ctl_route_available;
        env.navigate = ctl_navigate;
        env.surface = ctl_surface;
        sh->ag->brc = bb_brc_new(&env);
        if (sh->ag->m && sh->ag->brc) bb_brc_attach(sh->ag->brc, sh->ag->m);
        sh->ag->guide = bb_guide_load_embedded(&e);   /* NULL: guidance falls back to the catalog strings */
    }
    return sh->ag;
}

bb_brc *bb_shell_agent_bridge(bb_shell *sh) { bb_agent_view *v = V(sh); return v ? v->brc : NULL; }

bb_agent *bb_shell_agent_model(bb_shell *sh) { bb_agent_view *v = V(sh); return v ? v->m : NULL; }

void bb_shell_agent_set_transport(bb_shell *sh, const bb_agent_transport *t) {
    bb_agent_view *v = V(sh);
    if (!v) return;
    v->bound_fixture = t && t->fixture;
    bb_agent_set_transport(v->m, t);
}
void bb_shell_agent_set_download_dir(bb_shell *sh, const char *dir) {
    bb_agent_view *v = V(sh);
    if (v) snprintf(v->dl_dir, sizeof v->dl_dir, "%s", dir ? dir : "");
}

void bb_shell_agent_test_dialog(bb_shell *sh, int which) {
    bb_agent_view *v = V(sh);
    const bb_ag_conv *c;
    if (!v) return;
    v->proposal_open = which == 1;
    v->consent_open = which == 2;
    v->delete_open = which == 3;
    if (which == 2) snprintf(v->pending_text, sizeof v->pending_text, "%s", "Use this moodboard");
    c = bb_agent_selected(v->m) >= 0 ? bb_agent_conv(v->m, bb_agent_selected(v->m)) : NULL;
    if (which == 3 && c) snprintf(v->delete_conv, sizeof v->delete_conv, "%s", c->id);
}

void bb_shell_agent_free(bb_shell *sh) {
    if (!sh->ag) return;
    {   /* the window this view's wake posts to is going away: unregister it first (IR-L-02) */
        const bb_agent_host *h = bb_agent_host_get();
        if (h && h->set_wakeup && sh->ag->wake_registered) h->set_wakeup(h->user, NULL, NULL);
        sh->ag->wake_registered = 0;
    }
    if (sh->ag->rec) {   /* PH04-AG-DRAFT-PERSIST: normal shutdown writes the final state (work in flight as not confirmed) */
        rec_save(sh->ag, bb_agent_account(sh->ag->m));
        bb_agent_set_durable_fn(sh->ag->m, NULL, NULL);
        bb_agrec_close(sh->ag->rec);
        sh->ag->rec = NULL;
    }
    bb_agent_free(sh->ag->m);     /* ends the controller's requests first (outcome unknown to it; rows stay unreported) */
    bb_brc_free(sh->ag->brc);
    bb_guide_free(sh->ag->guide);
    bb_ag_block_free(&sh->ag->save_block);   /* the save dialog's deep copy (bb_ag_block_copy) is owned by the view */
    free(sh->ag);
    sh->ag = NULL;
}

/* IR-L-02: the composition's clients call this from any thread when an event is queued; it only posts a wake to the UI
 * loop (Win32: a no-op message to the shell window; headless: the next frame's tick drains it). */
static volatile int g_ag_wake_pending;
static void ag_ui_wake(void *u) {
    g_ag_wake_pending = 1;
#if defined(BB_UI_WIN32)
    {
        void *w = u ? cui_app_native_window((cui_app *)u) : NULL;
        if (w) PostMessageW((HWND)w, WM_NULL, 0, 0);
    }
#else
    (void)u;
#endif
}

/* R03: text the view holds for the signed-in account outside the model (a message waiting for consent, an unsaved
 * edit) goes back to that account's draft of the current view before the account changes or signs out; the dialogs
 * close. Nothing of it stays on screen or in a buffer the next account could see, send or undo into. */
static void account_leave(bb_agent_view *v) {
    if (v->pending_text[0]) bb_agent_draft_restore(v->m, v->pending_text);
    if (v->edit_msg[0] && v->edit_text[0]) bb_agent_draft_restore(v->m, v->edit_text);
    memset(v->pending_text, 0, sizeof v->pending_text);
    memset(v->edit_text, 0, sizeof v->edit_text);
    v->edit_msg[0] = 0;
    v->consent_open = 0;
    v->proposal_open = 0;
    v->delete_open = 0;
}

void bb_shell_agent_test_account(bb_shell *sh, const char *account_id) {
    bb_agent_view *v = V(sh);
    if (!v || !account_id || !strcmp(account_id, v->account_id)) return;
    {
        char old[37];
        snprintf(old, sizeof old, "%s", bb_agent_account(v->m));
        account_leave(v);
        bb_agent_set_account(v->m, account_id);
        rec_account_changed(v, old);
    }
    snprintf(v->account_id, sizeof v->account_id, "%s", account_id);
}

/* PH04-AG-DRAFT-PERSIST test hook (fixture binding only): attach the recovery store at dir with the LABELLED test
 * protector (test_protector = 1) or the platform protector (0) */
int bb_shell_agent_test_recovery(bb_shell *sh, const char *dir, int test_protector) {
    bb_agent_view *v = V(sh);
    if (!v) return BBF_E_STATE;
    rec_attach(v, dir, test_protector ? bb_agrec_test_protector() : NULL);
    return v->rec ? BBF_OK : BBF_E_UNSUPPORTED;
}

/* binds or unbinds the product transport from the published host: bound only while the user's session is signed in
 * (the user's sign-in is the network grant), never over a labelled fixture; offline start-up binds nothing */
static void host_bind(bb_shell *sh, bb_agent_view *v) {
    const bb_agent_host *h = bb_agent_host_get();
    char acc[37] = "", dev[37] = "";
    int signed_in;
    if (v->bound_fixture) return;
    if (!h || !h->transport) {
        if (v->host_bound) { bb_agent_set_transport(v->m, NULL); v->host_bound = 0; }
        v->wake_registered = 0;
        return;
    }
    if (bb_agent_host_generation() != v->host_gen) { v->host_gen = bb_agent_host_generation(); v->wake_registered = 0; }
    if (!v->wake_registered && h->set_wakeup) { h->set_wakeup(h->user, ag_ui_wake, sh->app); v->wake_registered = 1; }
    if (!v->rec && h->recovery_dir && h->recovery_dir[0]) rec_attach(v, h->recovery_dir, NULL);   /* PH04-AG-DRAFT-PERSIST */
    if (h->pump) h->pump(h->user);   /* main thread: routes Agent events by request id, advances the composition */
    g_ag_wake_pending = 0;
    signed_in = h->identity && h->identity(h->user, acc, dev);
    if (signed_in && (!v->host_bound || strcmp(acc, v->account_id) != 0)) {
        /* R02 C-05: the old account's work in flight settles under that account first; then the new account binds */
        char old[37];
        snprintf(old, sizeof old, "%s", bb_agent_account(v->m));
        if (v->host_bound) { account_leave(v); bb_agent_set_transport(v->m, NULL); }
        bb_agent_set_account(v->m, acc);
        rec_account_changed(v, old);                  /* old account written, this account's recovery restored */
        bb_agent_set_transport(v->m, h->transport);   /* a new account drops the old one's in-flight requests */
        snprintf(v->account_id, sizeof v->account_id, "%s", acc);
        snprintf(v->device_id, sizeof v->device_id, "%s", dev);
        v->host_bound = 1;
    } else if (!signed_in && v->host_bound) {
        char old[37];
        snprintf(old, sizeof old, "%s", bb_agent_account(v->m));
        account_leave(v);
        bb_agent_set_transport(v->m, NULL);   /* signed out: AGENT-01 explains it (OV-07), nothing is retried */
        bb_agent_set_account(v->m, "");       /* retained text stays with the account that wrote it (C-05) */
        rec_account_changed(v, old);
        v->account_id[0] = v->device_id[0] = 0;
        v->host_bound = 0;
    }
}

const char *bb_shell_agent_device_id(bb_shell *sh) { bb_agent_view *v = V(sh); return v ? v->device_id : ""; }

/* per frame: the live scope (open workspace + brand) and the transport's events */
void bb_shell_agent_tick(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    const bb_ws_service *ws = bb_services_ws();
    if (!v) return;
    focus_restore_tick(sh, v);
    if (v->pending_branch[0]) {   /* QA-L-01: the contract's PATCH active_branch_id through the existing model operation */
        if (!bb_agent_busy(v->m) && bb_agent_switch_branch(v->m, v->pending_branch) == BBF_OK) { v->fol[0] = v->fol[1] = 1; v->pin_frames[0] = v->pin_frames[1] = 3; }
        v->pending_branch[0] = 0;
        cui_request_redraw(sh->ui);
    }
    v->fb_field = v->fb_search = 0;   /* rebuilt by this frame's composer / rail */
    host_bind(sh, v);
    if (v->unsent_resolve[0]) { bb_agent_unsent_resolve(v->m, v->unsent_resolve); v->unsent_resolve[0] = 0; cui_request_redraw(sh->ui); }
    bb_agent_set_scope(v->m, ws ? ws->open_ws : "", ws ? ws->open_brand : "");
    if (bb_agent_tick(v->m, cui_time(sh->ui))) cui_request_redraw(sh->ui);
    if (v->rec) {   /* PH04-AG-DRAFT-PERSIST: typed drafts are written within about a second (export compared, not per key) */
        double now = cui_time(sh->ui);
        if (now >= v->rec_check_at) { v->rec_check_at = now + 1.0; v->rec_wake = 0; rec_save(v, bb_agent_account(v->m)); }
        else if (!v->rec_wake) { v->rec_wake = 1; cui_request_wakeup(sh->ui, (float)(v->rec_check_at - now) + 0.01f); }
    }   /* frames come from input: one deferred check after activity, nothing while idle */
    /* R5 / F-M1-03: the controller runs here, every frame and whatever route is shown (navigation away from AGENT-01,
     * a closed dock or an acted-on navigation do not stop acknowledgement, reporting or recovery); frames come from
     * user input and from the composition's wake (IR-L-02), so no other loop exists */
    if (v->brc) {
        double w;
        if (bb_brc_tick(v->brc, v->m)) cui_request_redraw(sh->ui);
        if (bb_brc_pending(v->brc) > 0) cui_request_wakeup(sh->ui, 0.5f);
        w = bb_brc_next_wake(v->brc);
        if (w >= 0) cui_request_wakeup(sh->ui, (float)(w < 0.05 ? 0.05 : w));
    }
    /* a fixture has no wake source: poll it while work is out; the product transport wakes the loop itself (IR-L-02),
     * with a slow safety tick only while requests are in flight */
    if (bb_agent_inflight(v->m) > 0) cui_request_wakeup(sh->ui, v->host_bound ? 0.5f : 0.05f);
    {
        double w = bb_agent_next_wake(v->m, cui_time(sh->ui));
        if (w >= 0) cui_request_wakeup(sh->ui, (float)(w < 1.0 ? w + 0.01 : 1.0));   /* Retry-After countdown, backoff */
    }
    if (v->copied_frames) { v->copied_frames--; if (v->copied_frames) cui_request_wakeup(sh->ui, 0.1f); }
}

/* ------------------------------------------------------------------ small widgets */
static cui_color C(bb_shell *sh, int role) { return bb_c(sh, role); }

static void muted(bb_shell *sh, const char *t, float size) {
    cui_text(sh->ui, t, .size = size, .color = C(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
}

static bool ibtn(bb_shell *sh, const char *id, const char *icon, const char *name, bool disabled) {
    bool r;
    cui_push_id(sh->ui, id);
    r = cui_icon_button(sh->ui, icon, .size = CUI_SIZE_SM, .tooltip = name, .disabled = disabled);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, name, "", disabled ? CUI_A11Y_DISABLED : 0u);
    cui_pop_id(sh->ui);
    return r && !disabled;
}

/* CUI's dialog close button is an unnamed icon button: name it (id: the dialog scope push_id_int(make_id(title) ^
 * 0xD1A106), then the icon-button id of its "Close" tooltip). Pinned CUI internals; covered by test_ui_agent. */
static void name_dialog_close(bb_shell *sh, const char *title) {
    extern uint32_t cui__hash_str(const char *s, uint32_t seed);
    cui_id x;
    cui_push_id_int(sh->ui, (int)(cui_make_id(sh->ui, title) ^ 0xD1A106u));
    x = cui__hash_str(CUI_ICON_X, cui_make_id(sh->ui, "Close"));
    cui_pop_id(sh->ui);
    bb_a11y(sh, x, CUI_A11Y_BUTTON, bb_t(sh, "common.close"), title, CUI_A11Y_FOCUSABLE);
}

static void short_sha(const char *sha, char out[24]) {
    if (!sha || strlen(sha) < 16) { snprintf(out, 24, "%s", sha ? sha : ""); return; }
    snprintf(out, 24, "%.8s\xE2\x80\xA6%.6s", sha, sha + strlen(sha) - 6);
}

static void human_size(int64_t b, char *out, size_t cap) {
    if (b < 1024) snprintf(out, cap, "%lld B", (long long)b);
    else if (b < 1024 * 1024) snprintf(out, cap, "%.1f KB", (double)b / 1024.0);
    else snprintf(out, cap, "%.1f MB", (double)b / (1024.0 * 1024.0));
}

static void ltr_text(bb_shell *sh, const char *t, float size, int role) {   /* code, paths, URLs, ids stay LTR */
    cui_text(sh->ui, t, .font = CUI_FONT_MONO, .size = size, .color = C(sh, role), .direction = CUI_DIRECTION_LTR, .nowrap = true);
}

static void fixture_badge(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    const bb_agent_transport *t = bb_agent_transport_get(v->m);
    if (t && t->fixture) cui_badge(sh->ui, T(sh, "fixture"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
}

static const char *guide_for(bb_shell *sh, const char *reason);

/* ------------------------------------------------------------------ availability (OV-07) */
static const char *avail_text(bb_shell *sh, bb_ag_avail a) {
    switch (a) {
        case BB_AGA_NOT_CONNECTED: return T(sh, "n.not_connected");
        case BB_AGA_NO_SCOPE: return T(sh, "n.no_scope");
        case BB_AGA_LOADING: return T(sh, "n.loading");
        case BB_AGA_DISABLED: return T(sh, "n.disabled");
        case BB_AGA_NOT_IMPLEMENTED: return T(sh, "n.not_implemented");
        case BB_AGA_BLOCKED: return T(sh, "n.blocked");
        case BB_AGA_OFFLINE: return T(sh, "n.offline");
        case BB_AGA_ERROR: return T(sh, "n.error");
        default: return "";
    }
}

static void avail_panel(bb_shell *sh, int compact) {
    bb_agent_view *v = V(sh);
    bb_ag_avail a = bb_agent_avail(v->m);
    cui_column(sh->ui, .width = CUI_FILL, .max_width = compact ? 0 : 640, .pad = compact ? 12 : 18, .gap = 10, .radius = 12, .border = 1,
               .border_color = C(sh, BB_ROLE_BORDER), .bg = C(sh, BB_ROLE_SURFACE), .id = "ag-avail") {
        cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            if (a == BB_AGA_LOADING) cui_spinner(sh->ui, 16, .style = CUI_SPINNER_ARC);
            else cui_icon(sh->ui, a == BB_AGA_OFFLINE ? CUI_ICON_WIFI : a == BB_AGA_BLOCKED ? CUI_ICON_SHIELD : CUI_ICON_INFO, 18,
                          C(sh, a == BB_AGA_BLOCKED || a == BB_AGA_ERROR ? BB_ROLE_WARNING : BB_ROLE_TEXT_SECONDARY));
            cui_text(sh->ui, T(sh, a == BB_AGA_OFFLINE ? "n.offline" : "send_disabled"), .font = sh->f_medium, .size = 14, .color = C(sh, BB_ROLE_TEXT));
        }
        {   /* R5.3: a published product host that is not bound means signed out: say so, with the help index's guidance */
            const bb_agent_host *h = bb_agent_host_get();
            int signed_out = a == BB_AGA_NOT_CONNECTED && h && h->transport && !v->bound_fixture && !v->host_bound;
            const char *g = guide_for(sh, signed_out ? "not_signed_in" : a == BB_AGA_OFFLINE ? "offline" : "");
            cui_text(sh->ui, signed_out ? T(sh, "n.sign_in") : avail_text(sh, a), .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            if (g[0]) muted(sh, g, 12.5f);
        }
        if (a == BB_AGA_OFFLINE || a == BB_AGA_ERROR) {
            if (cui_button(sh->ui, T(sh, "reconnect"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_REFRESH_CW, .size = CUI_SIZE_SM))
                bb_agent_reconnect(v->m);
        }
    }
}

/* notice under the transcript for the latest request / run outcome */
static void notice_row(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    const bb_ag_problem *p = NULL;
    bb_ag_notice n = bb_agent_notice(v->m, &p);
    const char *key = NULL;
    char line[600], extra[120] = "";
    double ra = bb_agent_retry_at(v->m);
    cui_tone tone = CUI_TONE_WARNING;
    switch (n) {
        case BB_AGN_NONE: return;
        case BB_AGN_CAPABILITY_UNAVAILABLE: key = "n.capability_unavailable"; break;
        case BB_AGN_BLOCKED: key = "n.blocked"; break;
        case BB_AGN_QUOTA_EXCEEDED: key = "n.quota_exceeded"; break;
        case BB_AGN_RATE_LIMITED: key = "n.rate_limited"; break;
        case BB_AGN_UNKNOWN_OUTCOME: key = "n.unknown_outcome"; break;
        case BB_AGN_OFFLINE: key = "n.offline"; tone = CUI_TONE_INFO; break;
        case BB_AGN_ACTIVE_RUN: key = "n.active_run"; tone = CUI_TONE_INFO; break;
        case BB_AGN_CONFLICT: key = "n.conflict"; break;
        case BB_AGN_PROVIDER_ERROR: key = "n.provider_error"; tone = CUI_TONE_DANGER; break;
        case BB_AGN_NOT_FOUND: key = "n.not_found"; break;
        case BB_AGN_CONSENT_REQUIRED: key = "n.consent_required"; break;
        case BB_AGN_INVALID: key = "n.invalid"; break;
        default: key = "n.failed"; tone = CUI_TONE_DANGER; break;
    }
    if (n == BB_AGN_UNKNOWN_OUTCOME && bb_agent_run(v->m)->state == BB_AGRUN_UNKNOWN) return;   /* the run row says it */
    if (ra > 0) {
        int secs = (int)(ra - cui_time(sh->ui) + 0.999);
        if (secs < 0) secs = 0;
        if (n == BB_AGN_RATE_LIMITED) snprintf(extra, sizeof extra, " %d %s.", secs, T(sh, "n.seconds"));
        else snprintf(extra, sizeof extra, " %s %d %s.", T(sh, "n.retry_in"), secs, T(sh, "n.seconds"));
    }
    snprintf(line, sizeof line, "%s%s", T(sh, key), extra);
    cui_push_id(sh->ui, "ag-notice");
    cui_alert(sh->ui, line, .tone = tone, .description = p && p->code[0] && n != BB_AGN_OFFLINE ? p->code : NULL);
    cui_pop_id(sh->ui);
    {
        cui_id id = cui_last_id(sh->ui);
        cui_a11y_live(sh->ui, id, line, false);
    }
}

/* ------------------------------------------------------------------ rail */
static void conv_menu(bb_shell *sh, const bb_ag_conv *c, int icon_only) {
    bb_agent_view *v = V(sh);
    extern uint32_t cui__hash_str(const char *s, uint32_t seed);
    cui_id trigger;
    cui_push_id(sh->ui, c->id);
    trigger = cui__hash_str(CUI_ICON_ELLIPSIS, cui_make_id(sh->ui, T(sh, "more")));   /* the icon-only menu button (cui_icon_button_ex) */
    if (trigger == v->opener || trigger == v->restore_to) v->opener_seen = (unsigned long)sh->frame_count + 1;
    cui_menu(sh->ui, T(sh, "more"), .icon_only = true, .icon = CUI_ICON_ELLIPSIS, .variant = CUI_BUTTON_GHOST) {
        if (cui_menu_item(sh->ui, T(sh, "rename"), .icon = CUI_ICON_PENCIL)) {
            v->rename_open = true;
            snprintf(v->rename_conv, sizeof v->rename_conv, "%s", c->id);
            snprintf(v->rename_text, sizeof v->rename_text, "%s", c->title);
        }
        if (cui_menu_item(sh->ui, T(sh, c->archived ? "unarchive" : "archive"), .icon = CUI_ICON_ARCHIVE)) bb_agent_archive(v->m, c->id, !c->archived);
        cui_menu_separator(sh->ui);
        if (cui_menu_item(sh->ui, T(sh, "delete"), .icon = CUI_ICON_X, .danger = true)) {
            v->delete_open = true;
            snprintf(v->delete_conv, sizeof v->delete_conv, "%s", c->id);
            v->opener = trigger;   /* QA-L-06: focus returns to this menu button when OV-09 is dismissed */
        }
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "more"), c->title, 0);
    (void)icon_only;
    cui_pop_id(sh->ui);
}

static void rail(bb_shell *sh, float width) {
    bb_agent_view *v = V(sh);
    bb_agent *m = v->m;
    int i, n = bb_agent_conv_count(m), sel = bb_agent_selected(m);
    const char *tabs[2];
    cui_column(sh->ui, .width = CUI_PX(width), .height = CUI_FILL, .pad = 12, .gap = 10, .radius = 12, .border = 1,
               .border_color = C(sh, BB_ROLE_BORDER), .bg = C(sh, BB_ROLE_SURFACE), .id = "ag-rail") {
        v->fb_search = cui_make_id(sh->ui, "ag-search");   /* cui_search's field id (QA-L-06 fallback) */
        if (cui_search(sh->ui, "ag-search", v->search, sizeof v->search, .placeholder = T(sh, "search_chats")) & CUI_CHANGED) {}
        bb_a11y(sh, 0, CUI_A11Y_EDIT, T(sh, "search_chats"), v->search, 0);
        if (strcmp(v->search, v->last_search)) {
            snprintf(v->last_search, sizeof v->last_search, "%s", v->search);
            bb_agent_set_search(m, v->search);   /* server search (listConversations q): owner + brand scoped */
        }
        tabs[0] = T(sh, "recent");
        tabs[1] = T(sh, "archived");
        {
            int before = v->archived_tab;
            cui_segmented(sh->ui, "ag-tabs", tabs, 2, &v->archived_tab, .size = CUI_SIZE_SM, .full_width = true);
            if (before != v->archived_tab) bb_agent_set_show_archived(m, v->archived_tab);
        }
        cui_scroll(sh->ui, .id = "ag-rail-list", .width = CUI_FILL, .height = CUI_FILL, .gap = 2) {
            if (bb_agent_conv_loading(m) && n == 0) bb_skeleton_list(sh, 4, 1);
            else if (n == 0 && bb_agent_avail(m) == BB_AGA_READY) muted(sh, T(sh, v->search[0] ? "no_match" : "no_chats"), 13);
            for (i = 0; i < n; i++) {
                const bb_ag_conv *c = bb_agent_conv(m, i);
                bool selected = i == sel;
                cui_push_id(sh->ui, c->id);
                cui_row(sh->ui, .width = CUI_FILL, .gap = 4, .align = CUI_ALIGN_CENTER, .radius = 8, .pad_x = 4,
                        .bg = selected ? C(sh, BB_ROLE_ELEVATED) : (cui_color){ 0 }) {
                    if (cui_button(sh->ui, c->title[0] ? c->title : T(sh, "new_chat"), .variant = CUI_BUTTON_GHOST, .full_width = true,
                                   .icon = CUI_ICON_MESSAGE_SQUARE, .selected = selected, .width = CUI_FILL))
                        bb_agent_select(m, c->id);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, c->title, selected ? "selected" : "", selected ? CUI_A11Y_SELECTED : 0u);
                    conv_menu(sh, c, 1);
                }
                cui_pop_id(sh->ui);
            }
        }
        muted(sh, T(sh, "rail_note"), 12);
    }
}

/* ------------------------------------------------------------------ typed blocks */
static void open_link(bb_shell *sh, const char *url) {
    bb_agent_view *v = V(sh);
    snprintf(v->link_url, sizeof v->link_url, "%s", url);
    v->link_open = true;
}

static void block_markdown(bb_shell *sh, const bb_ag_message *msg, const bb_ag_block *b, int bi) {
    cui_markdown_result r;
    char id[64];
    snprintf(id, sizeof id, "md-%.8s-%d", msg->id, bi);
    {   /* CUI's Markdown links are focusable but unnamed: name every possible link id of this block (ids follow
         * cui_markdown's md_link_id; an id with no link this frame is ignored by the accessibility layer). Pinned CUI
         * internals; test_ui_agent and the Win32 UIA walks fail if they move. */
        extern uint32_t cui__hash(const void *data, size_t len, uint32_t seed);
        cui_id mdid = cui_make_id(sh->ui, id);
        int k, nl = 0;
        const char *p = b->text ? b->text : "";
        for (; *p; p++) if ((p[0] == ']' && p[1] == '(') || (p[0] == '<' && !strncmp(p + 1, "http", 4)) || !strncmp(p, "www.", 4) || !strncmp(p, "://", 3)) nl++;
        if (nl > 256) nl = 256;
        for (k = 0; k < nl + 2; k++) {
            int seq = k;
            bb_a11y(sh, cui__hash(&seq, sizeof seq, mdid ^ 0x3D11Au), CUI_A11Y_LINK, T(sh, "md_link"), "", CUI_A11Y_FOCUSABLE);
        }
        /* code-block Copy buttons ("code<N>" -> "copy" -> "#copy-button") and read-only task boxes ("##task<off>") */
        cui_push_id(sh->ui, id);
        {
            int ncode = 0;
            const char *q = b->text ? b->text : "";
            for (; *q; q++) if (!strncmp(q, "```", 3) || !strncmp(q, "~~~", 3)) { ncode++; q += 2; }
            for (k = 0; k < ncode / 2 + 1; k++) {
                char cid[24];
                cui_id copy;
                snprintf(cid, sizeof cid, "code%d", k);
                cui_push_id(sh->ui, cid);
                cui_push_id(sh->ui, "copy");
                copy = cui_make_id(sh->ui, "#copy-button");
                cui_pop_id(sh->ui);
                cui_pop_id(sh->ui);
                bb_a11y(sh, copy, CUI_A11Y_BUTTON, T(sh, "copy_code"), "", CUI_A11Y_FOCUSABLE);
            }
            for (q = b->text ? b->text : ""; *q; q++)
                if (q[0] == '[' && (q[1] == ' ' || q[1] == 'x' || q[1] == 'X') && q[2] == ']') {
                    char tid[32];
                    snprintf(tid, sizeof tid, "##task%d", (int)(q - b->text) + 1);
                    bb_a11y(sh, cui_make_id(sh->ui, tid) ^ 0xC0EC0001u, CUI_A11Y_CHECKBOX, T(sh, "md_task"), q[1] == ' ' ? "" : "checked",
                            CUI_A11Y_FOCUSABLE | (q[1] == ' ' ? 0u : CUI_A11Y_CHECKED));
                }
        }
        cui_pop_id(sh->ui);
    }
    r = cui_markdown(sh->ui, id, b->text ? b->text : "", .length = (int)b->text_len, .size = 14.5f,
                     .streaming = b->state == BB_AGB_STREAMING || b->state == BB_AGB_PENDING);
    if (r.link) open_link(sh, r.link);   /* never opened by the renderer; confirmation first */
    /* task boxes are read-only: a toggle is reported but never applied to the model's text */
}

static const char *prov_key(const char *p) {
    static char k[48];
    snprintf(k, sizeof k, "b.prov.%s", p);
    return k;
}

static void block_card_begin(bb_shell *sh, const char *id, int accent) {
    cui_column_begin(sh->ui, &(cui_box){ .id = id, .width = CUI_FILL, .pad = 12, .gap = 6, .radius = 10, .border = 1,
                                         .border_color = C(sh, accent ? BB_ROLE_ACCENT_SOFT : BB_ROLE_BORDER), .bg = C(sh, BB_ROLE_SURFACE) });
}

static void save_dialog_open(bb_shell *sh, const bb_ag_block *b);

/* guidance text of a reason code from the help index (EN/FA), "" none */
static const char *guide_for(bb_shell *sh, const char *reason) {
    bb_agent_view *v = V(sh);
    const char *id;
    if (!v->guide || !reason || !reason[0]) return "";
    id = bb_guide_reason(v->guide, reason);
    return id[0] ? bb_guide_text(v->guide, id, "summary", bb_rtl(sh) ? "fa" : "en") : "";
}

/* R5.3: the local-action card. Every state shown is the ledger row's (or the local refusal that kept it out of the
 * ledger) and the server's acceptance of what was reported; nothing is shown as done before the router did it. */
static void local_action_card(bb_shell *sh, const char *id, const bb_ag_block *b) {
    bb_agent_view *v = V(sh);
    bb_brc_card cd;
    const char *nm = bb_rtl(sh) && b->la_name_fa[0] ? b->la_name_fa : b->la_name_en[0] ? b->la_name_en : b->la_op;
    const char *key, *icon = CUI_ICON_INFO, *g;
    char line[700], sha[24];
    int role = BB_ROLE_TEXT_SECONDARY;
    cui_tone tone = CUI_TONE_NEUTRAL;
    if (!v->brc || bb_brc_card_get(v->brc, b->la_action_id, &cd) != BBF_OK) { memset(&cd, 0, sizeof cd); cd.ui = BB_BRC_WAITING; }
    switch (cd.ui) {
        case BB_BRC_AWAITING: key = "la.awaiting"; tone = CUI_TONE_WARNING; icon = CUI_ICON_CIRCLE_HELP; role = BB_ROLE_WARNING; break;
        case BB_BRC_REFUSED: key = "la.refused"; tone = CUI_TONE_DANGER; icon = CUI_ICON_CIRCLE_X; role = BB_ROLE_ERROR; break;
        case BB_BRC_UNAVAILABLE: key = "la.unavailable"; tone = CUI_TONE_WARNING; icon = CUI_ICON_CIRCLE_ALERT; role = BB_ROLE_WARNING; break;
        case BB_BRC_EXPIRED: key = "la.expired"; tone = CUI_TONE_WARNING; icon = CUI_ICON_CIRCLE_ALERT; role = BB_ROLE_WARNING; break;
        case BB_BRC_EXECUTING: key = "la.executing"; break;
        case BB_BRC_SUCCEEDED: key = "la.succeeded"; tone = CUI_TONE_SUCCESS; icon = CUI_ICON_CIRCLE_CHECK; role = BB_ROLE_SUCCESS; break;
        case BB_BRC_FAILED: key = "la.failed"; tone = CUI_TONE_DANGER; icon = CUI_ICON_CIRCLE_X; role = BB_ROLE_ERROR; break;
        case BB_BRC_CANCELLED: key = "la.cancelled"; break;
        case BB_BRC_EFFECT_UNKNOWN: key = "la.effect_unknown"; tone = CUI_TONE_WARNING; icon = CUI_ICON_TRIANGLE_ALERT; role = BB_ROLE_WARNING; break;
        default: key = "la.waiting"; break;
    }
    (void)tone;
    block_card_begin(sh, id, cd.ui == BB_BRC_AWAITING);
    cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        if (cd.ui == BB_BRC_EXECUTING) cui_spinner(sh->ui, 14, .style = CUI_SPINNER_ARC);
        else cui_icon(sh->ui, icon, 16, C(sh, role));
        cui_text(sh->ui, T(sh, "b.local_action"), .font = sh->f_semibold, .size = 14, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        cui_badge(sh->ui, T(sh, key), .tone = tone, .size = CUI_SIZE_SM);
    }
    snprintf(line, sizeof line, "%s \xC2\xB7 %s %s", nm, T(sh, "la.open_screen"), cd.route_id[0] ? cd.route_id : "\xE2\x80\x94");
    cui_text(sh->ui, line, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    if (cd.ui == BB_BRC_EFFECT_UNKNOWN || cd.ui == BB_BRC_WAITING) muted(sh, T(sh, key), 12.5f);
    if (cd.reason[0] && cd.ui != BB_BRC_SUCCEEDED && cd.ui != BB_BRC_AWAITING) {
        g = guide_for(sh, cd.reason);
        snprintf(line, sizeof line, "%s: %s", T(sh, "la.reason"), cd.reason);
        cui_text(sh->ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
        if (g[0]) muted(sh, g, 12.5f);
    }
    if (cd.digest[0]) {
        short_sha(cd.digest, sha);
        cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_CENTER) { muted(sh, T(sh, "p.digest"), 12); ltr_text(sh, sha, 12, BB_ROLE_TEXT_SECONDARY); }
    }
    if (cd.recorded && cd.ui != BB_BRC_AWAITING && cd.ui != BB_BRC_EXECUTING)
        muted(sh, T(sh, cd.conflict ? "la.conflict" : cd.reported ? "la.reported" : cd.reporting ? "la.reporting" : "la.not_reported"), 12);
    if (cd.ui == BB_BRC_AWAITING) {
        cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            bbf_error e;
            cui_push_id(sh->ui, "la-confirm");
            if (cui_button(sh->ui, T(sh, "la.confirm"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_CHECK))
                bb_brc_confirm(v->brc, v->m, b->la_action_id, &e);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "la.confirm"), cd.route_id, 0);
            cui_pop_id(sh->ui);
            cui_push_id(sh->ui, "la-decline");
            if (cui_button(sh->ui, T(sh, "la.decline"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
                bb_brc_cancel(v->brc, v->m, b->la_action_id, &e);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "la.decline"), cd.route_id, 0);
            cui_pop_id(sh->ui);
        }
    }
    cui_box_end(sh->ui);
    {
        cui_id cid = cui_make_id(sh->ui, id);
        cui_a11y_live(sh->ui, cid, T(sh, key), cd.ui == BB_BRC_FAILED || cd.ui == BB_BRC_EFFECT_UNKNOWN);
    }
}

static void block_render(bb_shell *sh, const bb_ag_message *msg, const bb_ag_block *b, int bi) {
    bb_agent_view *v = V(sh);
    char id[64], line[700], sz[32], sha[24];
    int disp = bb_ag_block_disposition(b);
    snprintf(id, sizeof id, "blk-%.8s-%d", msg->id, bi);
    if (disp == 1) {   /* unknown optional kind: its fallback text, labelled */
        block_card_begin(sh, id, 0);
        cui_text(sh->ui, b->fallback && b->fallback[0] ? b->fallback : "\xE2\x80\x94", .size = 14, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        cui_row(sh->ui, .gap = 6) { cui_icon(sh->ui, CUI_ICON_INFO, 13, C(sh, BB_ROLE_TEXT_MUTED)); muted(sh, T(sh, "b.fallback_note"), 12); }
        cui_box_end(sh->ui);
        return;
    }
    if (disp == 2) {   /* unknown / invalid REQUIRED block: shown as unavailable, never dropped */
        cui_push_id(sh->ui, id);
        cui_alert(sh->ui, T(sh, "b.required_unavailable"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT,
                  .description = b->fallback && b->fallback[0] ? b->fallback : b->kind_name);
        cui_pop_id(sh->ui);
        return;
    }
    switch (b->kind) {
        case BB_AGK_MARKDOWN: block_markdown(sh, msg, b, bi); break;
        case BB_AGK_TOOL_STATUS: {
            const char *st = b->tool_status;
            const char *name = bb_rtl(sh) && b->tool_name_fa[0] ? b->tool_name_fa : b->tool_name_en[0] ? b->tool_name_en : b->tool;
            /* L-O7 (PH04-L02): a step the provider left `started` runs only while its message is still streaming and its run
             * is not terminal; once the run ended (unknown, failed, cancelled, completed) the step's own outcome was never
             * reported, so it reads "outcome unknown" without the running spinner. Nothing is turned into failed, cancelled
             * or done: the run row keeps the run's own truthful outcome. */
            const bb_ag_run *rr = bb_agent_run(v->m);
            int started = !strcmp(st, "started");
            int live = started && (msg->status == BB_AGM_STREAMING || msg->status == BB_AGM_PENDING) &&
                       !(rr->output_id[0] && !strcmp(rr->output_id, msg->id) && bb_ag_rstate_terminal(rr->state));
            if (started && !live) st = "unknown";
            snprintf(line, sizeof line, "b.tool_%s", st);
            cui_row(sh->ui, .id = id, .width = CUI_FILL, .gap = 8, .pad = 8, .radius = 8, .border = 1, .border_color = C(sh, BB_ROLE_BORDER),
                    .align = CUI_ALIGN_CENTER) {
                if (live) cui_spinner(sh->ui, 14, .style = CUI_SPINNER_ARC);
                else cui_icon(sh->ui, !strcmp(st, "succeeded") ? CUI_ICON_CIRCLE_CHECK : !strcmp(st, "failed") ? CUI_ICON_CIRCLE_X : CUI_ICON_CIRCLE_HELP, 15,
                              C(sh, !strcmp(st, "succeeded") ? BB_ROLE_SUCCESS : !strcmp(st, "failed") ? BB_ROLE_ERROR : BB_ROLE_WARNING));
                cui_text(sh->ui, name, .size = 13, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                cui_text(sh->ui, T(sh, line), .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED));
            }
            break;
        }
        case BB_AGK_CITATION:
            block_card_begin(sh, id, 0);
            cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                cui_icon(sh->ui, CUI_ICON_BOOKMARK, 14, C(sh, BB_ROLE_TEXT_SECONDARY));
                cui_text(sh->ui, b->title, .font = sh->f_medium, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                cui_badge(sh->ui, T(sh, prov_key(b->provenance)), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            }
            if (b->excerpt[0]) cui_text(sh->ui, b->excerpt, .size = 13, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            snprintf(line, sizeof line, "%s %s", T(sh, "b.retrieved"), b->retrieved_at);
            muted(sh, line, 11.5f);
            if (b->url[0]) {   /* https only (model.c); confirmation before opening */
                cui_push_id(sh->ui, "cite-link");
                if (cui_link(sh->ui, b->url)) open_link(sh, b->url);
                cui_pop_id(sh->ui);
            }
            cui_box_end(sh->ui);
            break;
        case BB_AGK_ARTIFACT_REF: {
            char kk[48];
            snprintf(kk, sizeof kk, "b.art.%s", b->artifact_kind);
            block_card_begin(sh, id, 0);
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_icon(sh->ui, CUI_ICON_LAYOUT_DASHBOARD, 16, C(sh, BB_ROLE_ACCENT));
                cui_text(sh->ui, T(sh, kk), .font = sh->f_semibold, .size = 14, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                snprintf(line, sizeof line, "%s %lld", T(sh, "b.revision"), (long long)b->ref.rev);
                cui_badge(sh->ui, line, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            }
            cui_text(sh->ui, b->summary, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_push_id(sh->ui, "art-open");
                cui_button(sh->ui, T(sh, "b.open_target"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_EXTERNAL_LINK,
                           .disabled = true, .tooltip = T(sh, "b.open_target_na"));
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "b.open_target"), T(sh, "b.open_target_na"), CUI_A11Y_DISABLED);
                cui_pop_id(sh->ui);
                cui_push_id(sh->ui, "art-copy");
                if (cui_button(sh->ui, T(sh, "copy"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_COPY)) {
                    cui_set_clipboard_text(sh->ui, b->summary);
                    v->copied_frames = 90;
                }
                cui_pop_id(sh->ui);
            }
            cui_box_end(sh->ui);
            break;
        }
        case BB_AGK_PROPOSAL_REF: {
            char sk[40];
            snprintf(sk, sizeof sk, "b.ps.%s", b->pstate == BB_AGP_PENDING ? "pending" : b->pstate == BB_AGP_APPROVED ? "approved"
                     : b->pstate == BB_AGP_REJECTED ? "rejected" : b->pstate == BB_AGP_EXPIRED ? "expired" : b->pstate == BB_AGP_APPLIED ? "applied"
                     : b->pstate == BB_AGP_STALE ? "stale" : b->pstate == BB_AGP_FAILED ? "failed" : "unrecognised");
            block_card_begin(sh, id, b->pstate == BB_AGP_PENDING);
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_icon(sh->ui, CUI_ICON_GIT_BRANCH, 16, C(sh, BB_ROLE_ACCENT));
                cui_text(sh->ui, T(sh, "b.proposal"), .font = sh->f_semibold, .size = 14, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                cui_badge(sh->ui, T(sh, sk), .tone = b->pstate == BB_AGP_PENDING ? CUI_TONE_WARNING : b->pstate == BB_AGP_APPLIED ? CUI_TONE_SUCCESS
                                                  : b->pstate == BB_AGP_STALE || b->pstate == BB_AGP_EXPIRED || b->pstate == BB_AGP_FAILED ? CUI_TONE_DANGER : CUI_TONE_NEUTRAL,
                          .size = CUI_SIZE_SM);
            }
            if (b->fallback && b->fallback[0]) cui_text(sh->ui, b->fallback, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            short_sha(b->digest, sha);
            cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                muted(sh, T(sh, "p.digest"), 12);
                ltr_text(sh, sha, 12, BB_ROLE_TEXT_SECONDARY);
            }
            cui_push_id(sh->ui, "prop-review");
            if (cui_button(sh->ui, T(sh, "b.review"), .variant = b->pstate == BB_AGP_PENDING ? CUI_BUTTON_PRIMARY : CUI_BUTTON_OUTLINE,
                           .size = CUI_SIZE_SM, .icon = CUI_ICON_EYE)) {
                bb_agent_proposal_open(v->m, b->proposal_id, b->digest);
                v->proposal_open = true;
                v->opener = cui_last_id(sh->ui);   /* QA-L-06: focus returns here when OV-04 closes */
            }
            if (cui_last_id(sh->ui) && (cui_last_id(sh->ui) == v->opener || cui_last_id(sh->ui) == v->restore_to))
                v->opener_seen = (unsigned long)sh->frame_count + 1;
            cui_pop_id(sh->ui);
            cui_box_end(sh->ui);
            break;
        }
        case BB_AGK_FILE_REF: {
            int ready = !strcmp(b->fstatus, "ready");
            human_size(b->size, sz, sizeof sz);
            short_sha(b->file_sha256, sha);
            block_card_begin(sh, id, 0);
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_icon(sh->ui, CUI_ICON_FILE_TEXT, 16, C(sh, BB_ROLE_TEXT_SECONDARY));
                cui_text(sh->ui, b->display_name, .font = sh->f_medium, .size = 14, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
                if (!ready) {
                    char fk[32];
                    snprintf(fk, sizeof fk, "b.fs.%s", b->fstatus);
                    cui_badge(sh->ui, T(sh, fk), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                }
            }
            snprintf(line, sizeof line, "%s \xC2\xB7 %s \xC2\xB7 SHA-256 %s", b->mime, sz, sha);
            cui_text(sh->ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            cui_push_id(sh->ui, "file-save");
            if (cui_button(sh->ui, T(sh, "b.download"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_DOWNLOAD, .disabled = !ready))
                save_dialog_open(sh, b);
            cui_pop_id(sh->ui);
            cui_box_end(sh->ui);
            break;
        }
        case BB_AGK_IMAGE_REF:
            block_card_begin(sh, id, 0);
            cui_row(sh->ui, .gap = 10, .align = CUI_ALIGN_START) {
                cui_box(sh->ui, .width = CUI_PX(72), .height = CUI_PX(72), .radius = 8, .bg = C(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER,
                        .justify = CUI_JUSTIFY_CENTER) {
                    cui_icon(sh->ui, CUI_ICON_IMAGE, 22, C(sh, BB_ROLE_TEXT_MUTED));
                }
                cui_column(sh->ui, .gap = 4, .width = CUI_FILL) {
                    cui_text(sh->ui, b->alt, .font = sh->f_medium, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                    if (b->width > 0 && b->height > 0) snprintf(line, sizeof line, "%s \xC2\xB7 %d \xC3\x97 %d", b->mime, b->width, b->height);
                    else snprintf(line, sizeof line, "%s", b->mime);
                    cui_text(sh->ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                    muted(sh, T(sh, "b.image_nofetch"), 12);
                }
            }
            cui_box_end(sh->ui);
            break;
        case BB_AGK_ERROR:
            snprintf(line, sizeof line, "%s%s%s", b->problem.code, b->problem.retryable ? " \xC2\xB7 " : "", b->problem.retryable ? T(sh, "b.retryable") : "");
            cui_push_id(sh->ui, id);
            cui_alert(sh->ui, T(sh, "b.error"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT, .description = line);
            cui_pop_id(sh->ui);
            if (b->fallback && b->fallback[0]) muted(sh, b->fallback, 12.5f);
            break;
        case BB_AGK_LOCAL_ACTION: local_action_card(sh, id, b); break;
        default: break;
    }
}

/* ------------------------------------------------------------------ messages */
static void msg_text_all(const bb_ag_message *m, char *out, size_t cap) {   /* whole answer as Markdown source (copy) */
    size_t n = 0;
    int j;
    out[0] = 0;
    for (j = 0; j < m->nblocks && n + 2 < cap; j++) {
        const bb_ag_block *b = &m->blocks[j];
        const char *t = b->kind == BB_AGK_MARKDOWN && b->text ? b->text : b->fallback ? b->fallback : "";
        size_t l = strlen(t);
        if (!l) continue;
        if (n && n + 2 < cap) { out[n++] = '\n'; out[n++] = '\n'; }
        if (l > cap - n - 1) l = cap - n - 1;
        memcpy(out + n, t, l);
        n += l;
        out[n] = 0;
    }
}

/* QA-L-01 / QA-L-02 (PH04-L02): the version selector of a conversation with more than one known branch. Previous /
 * next switch the open branch with the contract's existing operation (bb_agent_switch_branch: PATCH active_branch_id);
 * the branches are the ones this device learned (IR-L-04), and that limitation is visible text, not a hover tooltip.
 * Unavailable while a send or run is active (switching would leave its stream) and when the Agent is not ready. */
static void versions_row(bb_shell *sh, int idx) {
    bb_agent_view *v = V(sh);
    int shown = 0, n = bb_agent_versions(v->m, idx, &shown);
    int locked = bb_agent_busy(v->m) || bb_agent_avail(v->m) != BB_AGA_READY;
    char line[64];
    if (n < 2) return;
    snprintf(line, sizeof line, "%s %d / %d", T(sh, "version"), shown + 1, n);
    cui_column(sh->ui, .gap = 0, .align = CUI_ALIGN_END) {
        cui_row(sh->ui, .gap = 2, .align = CUI_ALIGN_CENTER) {
            const char *target = NULL;
            cui_push_id(sh->ui, "ver-prev");
            if (cui_icon_button(sh->ui, CUI_ICON_CHEVRON_LEFT, .size = CUI_SIZE_SM,
                                .tooltip = T(sh, "prev_version"), .disabled = locked || shown <= 0) && !locked && shown > 0)
                target = bb_agent_version_branch(v->m, shown - 1);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "prev_version"), line, locked || shown <= 0 ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
            cui_pop_id(sh->ui);
            cui_text(sh->ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
            cui_push_id(sh->ui, "ver-next");
            if (cui_icon_button(sh->ui, CUI_ICON_CHEVRON_RIGHT, .size = CUI_SIZE_SM,
                                .tooltip = T(sh, "next_version"), .disabled = locked || shown >= n - 1) && !locked && shown < n - 1)
                target = bb_agent_version_branch(v->m, shown + 1);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "next_version"), line, locked || shown >= n - 1 ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
            cui_pop_id(sh->ui);
            /* applied at the next tick: the switch replaces the messages this frame is still drawing */
            if (target) snprintf(v->pending_branch, sizeof v->pending_branch, "%s", target);
        }
        cui_text(sh->ui, T(sh, "versions_note"), .size = 11.5f, .color = C(sh, BB_ROLE_TEXT_MUTED));   /* IR-L-04, always visible */
    }
}

static void user_message(bb_shell *sh, const bb_ag_message *m, int idx, float maxw) {
    bb_agent_view *v = V(sh);
    const char *text = m->nblocks && m->blocks[0].text ? m->blocks[0].text : "";
    int editing = v->edit_msg[0] && !strcmp(v->edit_msg, m->id);
    cui_push_id(sh->ui, m->id);
    cui_row(sh->ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_START) {
        cui_spacer(sh->ui);
        cui_column(sh->ui, .max_width = maxw * 0.82f, .gap = 4) {
            cui_column(sh->ui, .pad = 12, .gap = 6, .radius = 10, .border = 1, .border_color = C(sh, BB_ROLE_BORDER), .bg = C(sh, BB_ROLE_ELEVATED),
                       .width = editing ? CUI_FILL : (cui_size){ 0 }) {
                if (editing) {
                    cui_push_id(sh->ui, v->account_id);   /* R03: per-account edit state (undo history) */
                    cui_textarea(sh->ui, "ag-edit", v->edit_text, sizeof v->edit_text, .height = 90);
                    cui_pop_id(sh->ui);
                    bb_a11y(sh, 0, CUI_A11Y_EDIT, T(sh, "edit"), "", 0);
                    cui_row(sh->ui, .gap = 6) {
                        if (cui_button(sh->ui, T(sh, "edit_save"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !v->edit_text[0]) &&
                            bb_agent_edit(v->m, m->id, v->edit_text) == BBF_OK)
                            v->edit_msg[0] = 0;
                        if (cui_button(sh->ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) v->edit_msg[0] = 0;
                    }
                } else {
                    /* C-02: the bubble takes its paragraph direction from its first strong character (dir=auto) */
                    cui_text(sh->ui, text, .size = 14.5f, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO);
                }
            }
            cui_row(sh->ui, .gap = 2, .align = CUI_ALIGN_CENTER) {
                cui_spacer(sh->ui);
                if (m->local_pending == 1) muted(sh, T(sh, "sending"), 12);
                if (m->local_pending >= 2) {   /* C-01/C-04: not sent (2) or not confirmed (3, C-05): retained in its origin */
                    muted(sh, T(sh, m->local_pending == 2 ? "not_sent" : "not_confirmed"), 12);
                    /* copying or dismissing ends its retention; applied in the next tick, never while this row paints */
                    if (ibtn(sh, "copy", CUI_ICON_COPY, T(sh, "copy"), false)) {
                        cui_set_clipboard_text(sh->ui, text);
                        v->copied_frames = 90;
                        snprintf(v->unsent_resolve, sizeof v->unsent_resolve, "%s", m->client_id);
                    }
                    if (ibtn(sh, "dismiss", CUI_ICON_X, T(sh, "dismiss"), false)) snprintf(v->unsent_resolve, sizeof v->unsent_resolve, "%s", m->client_id);
                }
                versions_row(sh, idx);
                if (!m->local_pending && !editing) {
                    if (ibtn(sh, "copy", CUI_ICON_COPY, T(sh, "copy"), false)) { cui_set_clipboard_text(sh->ui, text); v->copied_frames = 90; }
                    if (ibtn(sh, "edit", CUI_ICON_PENCIL, T(sh, "edit"), bb_agent_busy(v->m) || bb_agent_avail(v->m) != BB_AGA_READY)) {
                        snprintf(v->edit_msg, sizeof v->edit_msg, "%s", m->id);
                        snprintf(v->edit_text, sizeof v->edit_text, "%s", text);
                    }
                }
            }
        }
        cui_box(sh->ui, .width = CUI_PX(28), .height = CUI_PX(28), .radius = 14, .bg = C(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER,
                .justify = CUI_JUSTIFY_CENTER) {
            cui_icon(sh->ui, CUI_ICON_USER, 14, C(sh, BB_ROLE_TEXT_SECONDARY));
        }
    }
    cui_pop_id(sh->ui);
}

static int is_last_assistant(const bb_agent *m, int idx) {
    int i;
    for (i = bb_agent_msg_count(m) - 1; i > idx; i--) if (bb_agent_msg(m, i)->role == BB_AGR_ASSISTANT) return 0;
    return 1;
}

static void run_status_row(bb_shell *sh, int compact);

static void assistant_message(bb_shell *sh, const bb_ag_message *m, int idx, int compact) {
    bb_agent_view *v = V(sh);
    int j, last = is_last_assistant(v->m, idx);
    cui_push_id(sh->ui, m->id);
    cui_row(sh->ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_START) {
        if (!compact)
            cui_box(sh->ui, .width = CUI_PX(28), .height = CUI_PX(28), .radius = 8, .border = 1, .border_color = C(sh, BB_ROLE_BORDER),
                    .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                cui_icon(sh->ui, CUI_ICON_SPARKLES, 15, C(sh, BB_ROLE_ACCENT));
            }
        cui_column(sh->ui, .width = CUI_FILL, .gap = 8) {
            for (j = 0; j < m->nblocks; j++) block_render(sh, m, &m->blocks[j], j);
            if (m->nblocks == 0 && (m->status == BB_AGM_PENDING || m->status == BB_AGM_STREAMING)) bb_thinking(sh, T(sh, "st.running"));
            if (m->status == BB_AGM_PARTIAL) cui_badge(sh->ui, T(sh, "partial"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
            if (last) run_status_row(sh, compact);
            if (m->status != BB_AGM_STREAMING && m->status != BB_AGM_PENDING) {
                cui_row(sh->ui, .gap = 2, .align = CUI_ALIGN_CENTER) {
                    if (ibtn(sh, "copy", CUI_ICON_COPY, T(sh, "copy"), false)) {
                        char *all = (char *)malloc(BB_AG_MD_MAX + 1);
                        if (all) { msg_text_all(m, all, BB_AG_MD_MAX + 1); cui_set_clipboard_text(sh->ui, all); free(all); }
                        v->copied_frames = 90;
                    }
                    if (ibtn(sh, "regen", CUI_ICON_ROTATE_CCW, T(sh, "regenerate"), bb_agent_busy(v->m) || bb_agent_avail(v->m) != BB_AGA_READY ||
                                                                                     bb_agent_retry_at(v->m) > 0))
                        bb_agent_regenerate(v->m, m->id);
                    versions_row(sh, idx);
                }
            }
        }
    }
    cui_pop_id(sh->ui);
}

/* the run of the open branch: genuine state only (queued / running / stopping / outcome), Stop and Retry */
static void run_status_row(bb_shell *sh, int compact) {
    bb_agent_view *v = V(sh);
    const bb_ag_run *r = bb_agent_run(v->m);
    bb_ag_stream_phase ph = bb_agent_stream_phase(v->m);
    const char *key = NULL;
    int show_stop = 0, show_retry = 0, spinner = 0;
    cui_tone tone = CUI_TONE_NEUTRAL;
    (void)compact;
    if (r->state == BB_AGRUN_NONE) return;
    switch (r->state) {
        case BB_AGRUN_QUEUED: key = "st.queued"; show_stop = 1; spinner = 1; break;
        case BB_AGRUN_RUNNING: key = "st.running"; show_stop = 1; spinner = 1; break;
        case BB_AGRUN_WAITING_APPROVAL: key = "st.waiting_approval"; show_stop = 1; break;
        case BB_AGRUN_CANCEL_REQUESTED: key = "st.cancel_requested"; spinner = 1; break;
        case BB_AGRUN_CANCELLED: key = r->partial ? "st.cancelled" : "st.cancelled_empty"; show_retry = bb_agent_retry_allowed(v->m); tone = CUI_TONE_WARNING; break;
        case BB_AGRUN_FAILED: key = "st.failed"; show_retry = bb_agent_retry_allowed(v->m); tone = CUI_TONE_DANGER; break;
        case BB_AGRUN_UNKNOWN: key = "st.unknown"; tone = CUI_TONE_WARNING; break;   /* never retried: no Retry here */
        case BB_AGRUN_COMPLETED: return;
        default: key = "st.unknown"; tone = CUI_TONE_WARNING; break;
    }
    cui_row(sh->ui, .id = "ag-run", .width = CUI_FILL, .gap = 8, .pad = 8, .radius = 8, .border = 1, .align = CUI_ALIGN_CENTER,
            .border_color = C(sh, tone == CUI_TONE_DANGER ? BB_ROLE_ERROR : tone == CUI_TONE_WARNING ? BB_ROLE_WARNING : BB_ROLE_BORDER)) {
        if (spinner) cui_spinner(sh->ui, 14, .style = CUI_SPINNER_BOUNCE);
        else cui_icon(sh->ui, tone == CUI_TONE_DANGER ? CUI_ICON_CIRCLE_X : CUI_ICON_TRIANGLE_ALERT, 15,
                      C(sh, tone == CUI_TONE_DANGER ? BB_ROLE_ERROR : BB_ROLE_WARNING));
        cui_text(sh->ui, T(sh, key), .size = 13, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        {
            cui_id rid = cui_make_id(sh->ui, "ag-run");
            cui_a11y_live(sh->ui, rid, T(sh, key), r->state == BB_AGRUN_FAILED || r->state == BB_AGRUN_UNKNOWN);   /* status, not tokens */
        }
        if (show_stop && cui_button(sh->ui, T(sh, "stop"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_SQUARE))
            bb_agent_cancel(v->m);
        if (show_retry && cui_button(sh->ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW,
                                     .disabled = bb_agent_retry_at(v->m) > 0))
            bb_agent_retry(v->m);
    }
    if (ph == BB_AGS_WAIT || (ph == BB_AGS_SNAPSHOT_RUN && bb_agent_stream_stats(v->m)->snapshots > 1 && !bb_ag_rstate_terminal(r->state))) {
        cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
            cui_spinner(sh->ui, 12, .style = CUI_SPINNER_RIPPLE);
            muted(sh, T(sh, "reconnecting"), 12);
        }
    } else if (ph == BB_AGS_DEGRADED) {
        cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            muted(sh, T(sh, "degraded"), 12);
            if (cui_button(sh->ui, T(sh, "reconnect"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW)) bb_agent_reconnect(v->m);
        }
    }
}

static unsigned long content_sig(const bb_agent *m) {
    unsigned long sig = (unsigned long)bb_agent_msg_count(m) * 1000003ul + (unsigned long)bb_agent_run(m)->state;
    sig = sig * 31ul + (unsigned long)bb_agent_notice(m, NULL);   /* an OV-07 notice under the transcript is new output too */
    int i, j;
    for (i = 0; i < bb_agent_msg_count(m); i++) {
        const bb_ag_message *x = bb_agent_msg(m, i);
        sig = sig * 31ul + (unsigned long)x->nblocks;
        for (j = 0; j < x->nblocks; j++) sig = sig * 31ul + (unsigned long)x->blocks[j].text_len;
    }
    return sig;
}

/* QA-L-03 (PH04-L02): follow the stream only while the reader is near the bottom.
 * Measured from the previous frame's layout of this view: the viewport (view_id), a marker at the top of the content
 * (top_id) and one at its end (end_id). The content offset (viewport top - content top) only gets smaller when the
 * reader scrolls up (new output is appended below, so it never moves the top marker); a smaller offset outside the few
 * frames that follow a content or size change therefore means "the reader went up": stop following. Reaching the
 * bottom again (end marker within AG_NEAR px of the viewport bottom) or "Jump to latest" resumes following. While not
 * following, the message at the top of the view is the reading anchor: a resize keeps it at the top, and the other
 * view (OV-01 dock <-> AGENT-01) opens on it, so a full-page / dock transition keeps the reader's place. */
#define AG_NEAR 48.0f

static void id_copy(char dst[BB_AG_ID], const char *src) {   /* ids of this view: never overlapping, always bounded */
    size_t n = strlen(src);
    if (n >= BB_AG_ID) n = BB_AG_ID - 1;
    memmove(dst, src, n);
    dst[n] = 0;
}

static int msg_index(bb_agent *m, const char *id) {
    int i;
    for (i = 0; id[0] && i < bb_agent_msg_count(m); i++) if (!strcmp(bb_agent_msg(m, i)->id, id)) return i;
    return -1;
}

static void follow_pre(bb_shell *sh, int c, unsigned long sig) {
    bb_agent_view *v = V(sh);
    const char *sid = c ? "ag-dock-transcript" : "ag-transcript";
    cui_rect vr = v->view_id[c] ? cui_get_rect(sh->ui, v->view_id[c]) : (cui_rect){ 0 };
    cui_rect tr = v->top_id[c] ? cui_get_rect(sh->ui, v->top_id[c]) : (cui_rect){ 0 };
    cui_rect er = v->end_id[c] ? cui_get_rect(sh->ui, v->end_id[c]) : (cui_rect){ 0 };
    int appeared = v->seen_frame[c] != (unsigned long)sh->frame_count;   /* seen_frame = frame + 1 of its last build */
    int known = vr.h > 0 && vr.w > 0 && tr.w > 0 && er.w > 0;
    float off = known ? vr.y - tr.y : 0.0f, dist = known ? er.y - (vr.y + vr.h) : 0.0f;
    float ch = known ? er.y - tr.y : 0.0f;   /* laid-out content height: a reflow (locale, theme, wrap) changes it */
    int newout = sig != v->last_sig[c];
    int content = newout || (known && (ch < v->last_ch[c] - 0.5f || ch > v->last_ch[c] + 0.5f));
    int resized = known && (vr.w < v->last_vw[c] - 0.5f || vr.w > v->last_vw[c] + 0.5f || vr.h < v->last_vh[c] - 0.5f || vr.h > v->last_vh[c] + 0.5f);
    int i;
    unsigned long prev_seen = v->seen_frame[c];
    v->seen_frame[c] = (unsigned long)sh->frame_count + 1;
    v->last_sig[c] = sig;
    if (appeared) {
        const int o = !c;
        if (v->seen_frame[o] > prev_seen) {   /* the other view was read since this one: same intent, same place */
            v->fol[c] = v->fol[o];
            id_copy(v->anchor[c], v->anchor[o]);
        }
        if (v->fol[c] || !v->anchor[c][0]) { v->fol[c] = 1; v->pin_frames[c] = 3; }
        else v->reveal[c] = 2;   /* this view's rectangles are known one frame from now */
        v->quiet[c] = 4;
        v->last_vw[c] = v->last_vh[c] = v->last_ch[c] = 0;
        return;
    }
    if (!known) { if (v->fol[c] && newout) v->pin_frames[c] = 3; return; }
    if (content || resized) {
        v->quiet[c] = 4;
        if (v->fol[c] && (newout || dist > AG_NEAR)) v->pin_frames[c] = 3;   /* new output, or a reflow that hid it: latest in view */
        else if (!newout && v->anchor[c][0]) v->reveal[c] = 1;  /* resize / reflow: keep the reader's message at the top */
    } else if (v->quiet[c] > 0) {
        v->quiet[c]--;
    } else if (v->pin_frames[c] == 0 && v->reveal[c] == 0) {
        if (v->fol[c] && off < v->last_off[c] - 1.0f && dist > AG_NEAR) v->fol[c] = 0;   /* the reader scrolled up */
        else if (!v->fol[c] && dist <= AG_NEAR) v->fol[c] = 1;                            /* back at the bottom */
    }
    if (v->reveal[c] > 0 && --v->reveal[c] == 0) {
        int k = msg_index(v->m, v->anchor[c]);
        for (i = 0; k >= 0 && i < v->nmsg_ids[c]; i++)
            if (!strcmp(v->msg_key[c][i], v->anchor[c])) {
                cui_rect ar = cui_get_rect(sh->ui, v->msg_ids[c][i]);
                if (ar.w > 0) cui_scroll_to(sh->ui, sid, ar.y - tr.y);
                break;
            }
        v->quiet[c] = 4;
    } else if (!v->fol[c] && !resized && !content) {   /* reading position: the first message that starts in view, else */
        int first_partial = -1, first_top = -1;          /* the one the view is inside of */
        for (i = 0; i < v->nmsg_ids[c]; i++) {
            cui_rect ar = cui_get_rect(sh->ui, v->msg_ids[c][i]);
            if (ar.w <= 0) continue;
            if (first_partial < 0 && ar.y + ar.h > vr.y + 4.0f) first_partial = i;
            if (ar.y >= vr.y - 1.0f && ar.y < vr.y + vr.h) { first_top = i; break; }
        }
        i = first_top >= 0 ? first_top : first_partial;
        if (i >= 0) id_copy(v->anchor[c], v->msg_key[c][i]);
    }
    if (v->fol[c]) v->anchor[c][0] = 0;
    v->last_off[c] = off;
    v->last_ch[c] = ch;
    v->last_vw[c] = vr.w;
    v->last_vh[c] = vr.h;
}

static int jump_needed(bb_shell *sh, int c) {
    bb_agent_view *v = V(sh);
    cui_rect vr = v->view_id[c] ? cui_get_rect(sh->ui, v->view_id[c]) : (cui_rect){ 0 };
    cui_rect er = v->end_id[c] ? cui_get_rect(sh->ui, v->end_id[c]) : (cui_rect){ 0 };
    return !v->fol[c] && vr.h > 0 && er.w > 0 && er.y - (vr.y + vr.h) > AG_NEAR;
}

static void transcript(bb_shell *sh, int compact) {
    bb_agent_view *v = V(sh);
    bb_agent *m = v->m;
    int i, n = bb_agent_msg_count(m), c = compact ? 1 : 0;
    float maxw = compact ? 9999.0f : 760.0f;
    const char *sid = compact ? "ag-dock-transcript" : "ag-transcript";
    follow_pre(sh, c, content_sig(m));
    if (v->pin_frames[c] > 0) {   /* content is laid out a frame later: keep pinning until its height is known */
        v->pin_frames[c]--;
        cui_scroll_to(sh->ui, sid, 1e7f);
    }
    v->view_id[c] = cui_box_begin(sh->ui, &(cui_box){ .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER,
                                                      .justify = CUI_JUSTIFY_END, .id = compact ? "ag-dock-view" : "ag-view" });
    cui_scroll(sh->ui, .id = sid, .width = CUI_FILL, .height = CUI_FILL, .fade_edges = true) {
        cui_column(sh->ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_y = 8) {
            v->top_id[c] = cui_box_begin(sh->ui, &(cui_box){ .width = CUI_FILL, .height = CUI_PX(1), .id = compact ? "ag-dock-top" : "ag-top" });
            cui_box_end(sh->ui);
            cui_column(sh->ui, .width = CUI_FILL, .max_width = compact ? 0 : maxw + 120, .gap = 14, .pad_x = compact ? 0 : 8) {
                if (bb_agent_msgs_loading(m) && n == 0) bb_skeleton_card(sh, 4, 1);
                else if (n == 0) {
                    cui_column(sh->ui, .width = CUI_FILL, .gap = 6, .pad_y = compact ? 8 : 48, .align = CUI_ALIGN_CENTER) {
                        cui_icon(sh->ui, CUI_ICON_SPARKLES, compact ? 22 : 30, C(sh, BB_ROLE_ACCENT));
                        cui_text(sh->ui, T(sh, "empty_title"), .font = sh->f_semibold, .size = compact ? 15 : 18, .color = C(sh, BB_ROLE_TEXT), .align = CUI_TEXT_CENTER);
                        cui_text(sh->ui, T(sh, "empty_body"), .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .align = CUI_TEXT_CENTER,
                                 .width = CUI_FILL);
                    }
                }
                v->nmsg_ids[c] = 0;
                for (i = 0; i < n; i++) {
                    const bb_ag_message *msg = bb_agent_msg(m, i);
                    char mid[64];
                    snprintf(mid, sizeof mid, "agm-%s", msg->id);
                    {
                        cui_id bid = cui_column_begin(sh->ui, &(cui_box){ .width = CUI_FILL, .gap = 0, .id = mid });
                        if (v->nmsg_ids[c] < BB_AG_MAX_MSGS) {
                            v->msg_ids[c][v->nmsg_ids[c]] = bid;
                            snprintf(v->msg_key[c][v->nmsg_ids[c]], BB_AG_ID, "%s", msg->id);
                            v->nmsg_ids[c]++;
                        }
                    }
                    if (msg->role == BB_AGR_USER) user_message(sh, msg, i, compact ? 300.0f : maxw);
                    else assistant_message(sh, msg, i, compact);
                    cui_box_end(sh->ui);
                }
                if (n > 0 && bb_agent_msg(m, n - 1)->role == BB_AGR_USER) run_status_row(sh, compact);
                notice_row(sh);
            }
            v->end_id[c] = cui_box_begin(sh->ui, &(cui_box){ .width = CUI_FILL, .height = CUI_PX(1), .id = compact ? "ag-dock-end" : "ag-end" });
            cui_box_end(sh->ui);
        }
    }
    if (jump_needed(sh, c)) {   /* the specified "Jump to latest": over the bottom of the transcript, centred */
        cui_row(sh->ui, .pad_bottom = 10) {
            cui_push_id(sh->ui, compact ? "ag-dock-jump" : "ag-jump");
            if (cui_button(sh->ui, T(sh, "jump_latest"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_DOWN)) {
                v->fol[c] = 1;
                v->pin_frames[c] = 3;
                v->anchor[c][0] = 0;
                cui_request_redraw(sh->ui);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, T(sh, "jump_latest"), "", CUI_A11Y_FOCUSABLE);
            cui_pop_id(sh->ui);
        }
    }
    cui_box_end(sh->ui);
}

/* ------------------------------------------------------------------ composer */
static int attach_names(bb_agent_view *v, const char *names[BB_AG_MAX_ATTACH], char store[BB_AG_MAX_ATTACH][300], bb_shell *sh) {
    int i, n = bb_agent_attach_count(v->m);
    for (i = 0; i < n && i < BB_AG_MAX_ATTACH; i++) {
        const bb_ag_attachment *t = bb_agent_attach(v->m, i);
        const char *tag = t->cls == BB_AGA_SENDABLE ? "" : t->cls == BB_AGA_REFERENCE_ONLY ? " (ref)" : " (x)";
        snprintf(store[i], 300, "%s%s", t->name, tag);
        names[i] = store[i];
    }
    (void)sh;
    return n;
}

static int needs_consent(bb_agent_view *v) {
    int i;
    for (i = 0; i < bb_agent_attach_count(v->m); i++) if (bb_agent_attach(v->m, i)->cls != BB_AGA_SENDABLE || !bb_agent_attach(v->m, i)->consented) return 1;
    return !bb_agent_attach_ready(v->m);
}

static void do_send(bb_shell *sh, const char *text) {
    bb_agent_view *v = V(sh);
    if (bb_agent_attach_count(v->m) > 0 && needs_consent(v)) {   /* OV-06 first: the user sees which assets leave the device */
        snprintf(v->pending_text, sizeof v->pending_text, "%s", text);
        v->consent_open = true;
        return;
    }
    {
        bb_ag_send_opts o;
        memset(&o, 0, sizeof o);
        o.mode = v->mode_index > 0 && v->mode_index < bb_agent_caps(v->m)->nmodes ? bb_agent_caps(v->m)->modes[v->mode_index] : NULL;
        if (bb_agent_send(v->m, text, &o) == BBF_OK) { v->follow = 1; v->fol[0] = v->fol[1] = 1; v->pin_frames[0] = v->pin_frames[1] = 3; }
    }
}

static void composer(bb_shell *sh, int compact) {
    bb_agent_view *v = V(sh);
    bb_agent *m = v->m;
    char *draft = bb_agent_draft(m);
    const char *names[BB_AG_MAX_ATTACH];
    static char store[BB_AG_MAX_ATTACH][300];
    int removed = -1, n, flags;
    int ready = bb_agent_avail(m) == BB_AGA_READY;
    bool busy = bb_agent_busy(m) != 0;
    /* QA-L-04 / L-O6 (PH04-L02): during an OV-07 Retry-After the draft stays editable but Send is unavailable: drawn
     * disabled (BB-CUI-007), refused for the button and Enter, and exposed disabled to UIA; the notice shows the
     * countdown and the shell's wake at expiry (bb_agent_next_wake) redraws it available again */
    int waiting = bb_agent_retry_at(m) > 0;
    n = attach_names(v, names, store, sh);
    /* files dropped on the window are offered as attachments (never uploaded without OV-06 consent) */
    if (ready && !compact) {
        int k, nd = cui_dropped_file_count(sh->ui);
        for (k = 0; k < nd; k++) { bbf_error e; bb_agent_attach_add(m, cui_dropped_file(sh->ui, k), &e); }
    }
    /* R03: the composer's CUI edit state (caret, undo/redo history) is per account: another account's composer is a
     * different field, so Undo can never bring back the previous account's text */
    cui_push_id(sh->ui, v->account_id);
    cui_column(sh->ui, .width = CUI_FILL, .gap = 6, .id = compact ? "ag-dock-composer" : "ag-composer") {
        cui_id field = cui_make_id(sh->ui, compact ? "ag-dock-input" : "ag-input") ^ 0xF1E1Du;   /* CUI composer's text field id */
        cui_push_disabled(sh->ui, !ready);
        flags = cui_chat_composer(sh->ui, compact ? "ag-dock-input" : "ag-input", draft, BB_AG_TEXT_MAX + 1,
                                  .placeholder = T(sh, compact ? "placeholder_dock" : "placeholder"), .busy = busy,
                                  .attachments = n ? names : NULL, .attachment_count = n, .removed = &removed, .max_lines = compact ? 5 : 8,
                                  .send_disabled = waiting && !busy);
        cui_pop_disabled(sh->ui);
        if (ready && !compact) v->fb_field = field;   /* QA-L-06 fallback focus target */
        /* CUI's composer leaves its icon buttons unnamed: name them by their ids (send = id ^ 0x5E7D; attach = the
         * icon-button id of its tooltip, cui_icon_button_ex). Pinned CUI internals; test_ui_agent fails if they move. */
        {
            extern uint32_t cui__hash_str(const char *s, uint32_t seed);
            cui_id base = cui_make_id(sh->ui, compact ? "ag-dock-input" : "ag-input");
            cui_id attach;
            cui_push_id(sh->ui, compact ? "ag-dock-input" : "ag-input");   /* the composer builds its toolbar in this scope */
            attach = cui__hash_str(CUI_ICON_PLUS, cui_make_id(sh->ui, "Attach files"));
            cui_pop_id(sh->ui);
            bb_a11y(sh, base ^ 0x5E7Du, CUI_A11Y_BUTTON, busy ? T(sh, "stop") : T(sh, "send"), waiting && !busy ? T(sh, "send_wait") : "",
                    ready && (busy || (draft[0] && !waiting)) ? CUI_A11Y_FOCUSABLE : CUI_A11Y_DISABLED);
            bb_a11y(sh, attach, CUI_A11Y_BUTTON, T(sh, "c.attach"), "", ready ? CUI_A11Y_FOCUSABLE : CUI_A11Y_DISABLED);
            {   /* each attachment chip's remove button: push_id_int(k) -> icon-button id of its "Remove" tooltip */
                int k;
                cui_push_id(sh->ui, compact ? "ag-dock-input" : "ag-input");
                for (k = 0; k < n; k++) {
                    cui_id rm;
                    char nm[340];
                    cui_push_id_int(sh->ui, k);
                    rm = cui__hash_str(CUI_ICON_X, cui_make_id(sh->ui, "Remove"));
                    cui_pop_id(sh->ui);
                    snprintf(nm, sizeof nm, "%s: %s", T(sh, "remove"), names[k]);
                    bb_a11y(sh, rm, CUI_A11Y_BUTTON, nm, "", CUI_A11Y_FOCUSABLE);
                }
                cui_pop_id(sh->ui);
            }
        }
        /* the field carries the composer's name for assistive technology (the placeholder alone is not a name) */
        bb_a11y(sh, field, CUI_A11Y_TEXTAREA, T(sh, compact ? "placeholder_dock" : "placeholder"), draft,
                ready ? CUI_A11Y_FOCUSABLE : CUI_A11Y_DISABLED);
        if (ready) {
            if ((flags & CUI_COMPOSER_SEND) && draft[0] && !busy && !waiting) {
                char text[BB_AG_TEXT_MAX + 1];
                snprintf(text, sizeof text, "%s", draft);
                do_send(sh, text);
            }
            if (flags & CUI_COMPOSER_STOP) bb_agent_cancel(m);
            if ((flags & CUI_COMPOSER_REMOVE) && removed >= 0) bb_agent_attach_remove(m, removed);
#if defined(BB_UI_WIN32)
            if (flags & CUI_COMPOSER_ATTACH) {   /* native Open dialog: the chosen file only becomes a composer chip */
                char path[1024];
                cui_file_dialog_opts fo;
                memset(&fo, 0, sizeof fo);
                fo.kind = CUI_FILE_OPEN;
                if (cui_app_file_dialog(sh->app, &fo, path, sizeof path)) { bbf_error e; bb_agent_attach_add(m, path, &e); }
            }
#endif
        }
        cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            if (!ready) {
                cui_icon(sh->ui, CUI_ICON_INFO, 13, C(sh, BB_ROLE_TEXT_MUTED));
                muted(sh, avail_text(sh, bb_agent_avail(m)), 12);
            } else {
                const bb_ag_caps *caps = bb_agent_caps(m);
                if (caps->nmodes > 1 && !compact) {   /* only the contract's modes the capabilities list (never CP-K1 route modes) */
                    const char *items[3];
                    char mk[3][32];
                    int k;
                    for (k = 0; k < caps->nmodes; k++) { snprintf(mk[k], sizeof mk[k], "mode.%s", caps->modes[k]); items[k] = T(sh, mk[k]); }
                    cui_segmented(sh->ui, "ag-mode", items, caps->nmodes, &v->mode_index, .size = CUI_SIZE_SM);
                }
                if (v->copied_frames) muted(sh, T(sh, "copied"), 12);
                cui_spacer(sh->ui);
                muted(sh, T(sh, "approval_note"), 12);
            }
        }
    }
    cui_pop_id(sh->ui);
}

/* ------------------------------------------------------------------ context panel */
static void context_panel(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    bb_agent *m = v->m;
    const bb_ws_service *ws = bb_services_ws();
    const bb_ag_caps *caps = bb_agent_caps(m);
    int i, j, k, nsrc = 0;
    char line[300];
    cui_column(sh->ui, .width = CUI_PX(300), .height = CUI_FILL, .gap = 0, .radius = 12, .border = 1, .border_color = C(sh, BB_ROLE_BORDER),
               .bg = C(sh, BB_ROLE_SURFACE), .id = "ag-context") {
        cui_scroll(sh->ui, .id = "ag-context-scroll", .width = CUI_FILL, .height = CUI_FILL, .pad = 14, .gap = 14) {
            cui_text(sh->ui, T(sh, "context"), .font = sh->f_semibold, .size = 15, .color = C(sh, BB_ROLE_TEXT));
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_icon(sh->ui, CUI_ICON_TAG, 14, C(sh, BB_ROLE_TEXT_SECONDARY));
                snprintf(line, sizeof line, "%s", ws && ws->open_brand[0] ? ws->open_brand : "\xE2\x80\x94");
                ltr_text(sh, line, 12, BB_ROLE_TEXT_SECONDARY);
            }
            muted(sh, T(sh, "context_note"), 12);
            cui_separator(sh->ui);
            cui_text(sh->ui, T(sh, "sources"), .font = sh->f_semibold, .size = 15, .color = C(sh, BB_ROLE_TEXT));
            for (i = 0; i < bb_agent_msg_count(m); i++) {
                const bb_ag_message *msg = bb_agent_msg(m, i);
                for (j = 0; j < msg->nblocks; j++) {
                    const bb_ag_block *b = &msg->blocks[j];
                    if (b->kind != BB_AGK_CITATION || bb_ag_block_disposition(b)) continue;
                    nsrc++;
                    cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_START) {
                        snprintf(line, sizeof line, "%d", nsrc);
                        cui_badge(sh->ui, line, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                        cui_column(sh->ui, .gap = 2, .width = CUI_FILL) {
                            cui_text(sh->ui, b->title, .size = 13, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                            muted(sh, T(sh, prov_key(b->provenance)), 11.5f);
                        }
                    }
                }
            }
            if (!nsrc) muted(sh, T(sh, "no_sources"), 12);
            cui_separator(sh->ui);
            cui_text(sh->ui, T(sh, "usage"), .font = sh->f_semibold, .size = 15, .color = C(sh, BB_ROLE_TEXT));
            if (!caps->known || caps->nquota == 0) muted(sh, T(sh, "usage_unknown"), 12);
            for (k = 0; k < caps->nquota; k++) {
                char qk[48];
                snprintf(qk, sizeof qk, "q.%s", caps->quota[k].name);
                cui_row(sh->ui, .gap = 6, .width = CUI_FILL) {
                    cui_text(sh->ui, T(sh, qk), .size = 13, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                    snprintf(line, sizeof line, "%lld / %lld", (long long)caps->quota[k].used, (long long)caps->quota[k].limit);
                    cui_text(sh->ui, line, .size = 13, .color = C(sh, BB_ROLE_TEXT), .tabular = true, .direction = CUI_DIRECTION_LTR);
                }
                cui_progress(sh->ui, caps->quota[k].limit > 0 ? (float)caps->quota[k].used / (float)caps->quota[k].limit : 0.0f, .height = 4);
            }
        }
    }
}

/* ------------------------------------------------------------------ AGENT-01 */
static const bb_ag_conv *selected_conv(bb_agent *m) { int i = bb_agent_selected(m); return i >= 0 ? bb_agent_conv(m, i) : NULL; }

static void header(bb_shell *sh, int ctx_toggle, int rail_toggle) {
    bb_agent_view *v = V(sh);
    const bb_ag_conv *c = selected_conv(v->m);
    const bb_ws_service *ws = bb_services_ws();
    char chip[160];
    cui_row(sh->ui, .width = CUI_FILL, .gap = 8, .pad_x = 16, .pad_y = 12, .align = CUI_ALIGN_CENTER, .id = "ag-header") {
        if (rail_toggle && ibtn(sh, "ag-rail-toggle", CUI_ICON_PANEL_LEFT, T(sh, "history_toggle"), false)) v->rail_open = !v->rail_open;
        cui_text(sh->ui, c ? c->title : T(sh, "new_chat"), .font = sh->f_semibold, .size = 17, .color = C(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL);
        fixture_badge(sh);
        snprintf(chip, sizeof chip, "%s: %.8s", T(sh, "scope"), ws && ws->open_brand[0] ? ws->open_brand : "\xE2\x80\x94");
        cui_badge(sh->ui, chip, .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_TAG);
        if (c) conv_menu(sh, c, 1);
        if (ctx_toggle && ibtn(sh, "ag-ctx-toggle", CUI_ICON_INFO, T(sh, "context_toggle"), false)) v->ctx_open = !v->ctx_open;
    }
}

void bb_view_agent(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    bb_ag_avail a;
    int wide_rail, wide_ctx;
    if (!v) return;
    a = bb_agent_avail(v->m);
    wide_rail = sh->width >= 1360;
    wide_ctx = sh->width >= 1500;
    cui_row(sh->ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 14, .pad_x = 26, .pad_bottom = 18, .id = "ag-page") {
        if (wide_rail || v->rail_open) rail(sh, wide_rail ? 260.0f : 240.0f);
        cui_column(sh->ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 0, .radius = 12, .border = 1, .border_color = C(sh, BB_ROLE_BORDER),
                   .bg = C(sh, BB_ROLE_SURFACE), .id = "ag-center") {
            header(sh, !wide_ctx, !wide_rail);
            cui_separator(sh->ui);
            cui_column(sh->ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 16, .gap = 12) {
                if (a != BB_AGA_READY && bb_agent_msg_count(v->m) == 0) {
                    cui_column(sh->ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                        avail_panel(sh, 0);
                    }
                } else {
                    transcript(sh, 0);
                }
                cui_column(sh->ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_column(sh->ui, .width = CUI_FILL, .max_width = 900) { composer(sh, 0); }
                }
            }
        }
        if (wide_ctx || v->ctx_open) context_panel(sh);
    }
}

/* the AGENT-01 header action (frozen reference: "New chat" in the page header); the Overview header is untouched */
void bb_agent_topbar_actions(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    if (!v) return;
    if (cui_button(sh->ui, T(sh, "new_chat"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_PLUS, .disabled = bb_agent_avail(v->m) != BB_AGA_READY))
        bb_agent_new_chat(v->m);
    cui_gap(sh->ui, 6);
}

/* ------------------------------------------------------------------ OV-01 dock body */
void bb_agent_dock_body(bb_shell *sh) {
    bb_agent_view *v = V(sh);
    const bb_ag_conv *c;
    if (!v) return;
    c = selected_conv(v->m);
    fixture_badge(sh);
    if (c) cui_text(sh->ui, c->title, .font = sh->f_medium, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
    if (bb_agent_avail(v->m) != BB_AGA_READY && bb_agent_msg_count(v->m) == 0) avail_panel(sh, 1);
    else transcript(sh, 1);
    composer(sh, 1);
    cui_push_id(sh->ui, "ag-expand");
    if (cui_button(sh->ui, T(sh, "expand"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_UP_RIGHT)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AGENT-01", NULL, 0, &e);   /* same model: conversation, branch, draft */
        sh->dock_open = false;
    }
    cui_pop_id(sh->ui);
}

/* ------------------------------------------------------------------ dialogs */
static void save_dialog_open(bb_shell *sh, const bb_ag_block *b) {
    bb_agent_view *v = V(sh);
    const char *dir = v->dl_dir;
    char safe[260];
    size_t i, n;
    FILE *f;
    if (!dir[0]) {
        const char *home = getenv("USERPROFILE");
        if (!home) home = getenv("HOME");
        snprintf(v->dl_dir, sizeof v->dl_dir, "%s%sDownloads", home ? home : ".", home ? "/" : "");
        dir = v->dl_dir;
    }
    /* sanitized name: no separators, no reserved characters, no leading dots */
    snprintf(safe, sizeof safe, "%s", b->display_name);
    n = strlen(safe);
    for (i = 0; i < n; i++) if (strchr("/\\:*?\"<>|", safe[i]) || (unsigned char)safe[i] < 0x20) safe[i] = '_';
    while (safe[0] == '.') memmove(safe, safe + 1, strlen(safe));
    if (!safe[0]) snprintf(safe, sizeof safe, "download");
    snprintf(v->save_dest, sizeof v->save_dest, "%s/%s", dir, safe);
#if defined(BB_UI_WIN32)
    if (!v->bound_fixture) {   /* the user chooses where to save (the preview / tests use their own folder) */
        cui_file_dialog_opts fo;
        char chosen[1200];
        memset(&fo, 0, sizeof fo);
        fo.kind = CUI_FILE_SAVE;
        fo.default_name = safe;
        if (!cui_app_file_dialog(sh->app, &fo, chosen, sizeof chosen)) return;
        snprintf(v->save_dest, sizeof v->save_dest, "%s", chosen);
        { char *q; for (q = v->save_dest; *q; q++) if (*q == '\\') *q = '/'; }
    }
#endif
    f = fopen(v->save_dest, "rb");
    v->save_exists = f != NULL;
    if (f) fclose(f);
    bb_ag_block_free(&v->save_block);
    bb_ag_block_copy(&v->save_block, b);
    bb_agent_download_cancel(v->m);   /* a new save starts from a clean state (never shows an older result) */
    v->save_open = true;
}

static void overlays_body(bb_shell *sh);

/* QA-L-06 (PH04-L02): OV-04 / OV-09 give keyboard focus back to the control that opened them (Review change, the
 * conversation's actions menu). When that control is gone (the conversation was deleted, the message re-rendered
 * away) the fallback is predictable: the composer's message field when it is available, else the rail's search. */
static void focus_restore_tick(bb_shell *sh, bb_agent_view *v) {
    cui_id fb = v->fb_field ? v->fb_field : v->fb_search;
    if (v->restore_step == 1) {
        /* built in the frame that closed the dialog (frame_count was incremented since) */
        if (v->restore_to && v->opener_seen == (unsigned long)sh->frame_count) cui_focus_id(sh->ui, v->restore_to);
        else { v->restore_to = 0; if (fb) cui_focus_id(sh->ui, fb); }   /* the opener is not on screen any more */
        v->restore_step = v->restore_to ? 2 : 0;
        cui_request_redraw(sh->ui);
    } else if (v->restore_step == 2) {
        if ((cui_focused_id(sh->ui) != v->restore_to || v->opener_seen != (unsigned long)sh->frame_count) && fb)
            cui_focus_id(sh->ui, fb);   /* the opener was not built again: fallback */
        v->restore_step = 0;
        cui_request_redraw(sh->ui);
    }
}

void bb_agent_overlays(bb_shell *sh) {
    bb_agent_view *v = sh->ag;
    if (!v) return;
    overlays_body(sh);
    if ((v->was_delete_open && !v->delete_open) || (v->was_proposal_open && !v->proposal_open)) {
        v->restore_to = v->was_delete_open && !v->delete_open && v->delete_confirmed ? 0 : v->opener;
        v->restore_step = 1;
        v->opener = 0;
        v->delete_confirmed = 0;
        cui_request_redraw(sh->ui);
    }
    v->was_delete_open = v->delete_open;
    v->was_proposal_open = v->proposal_open;
}

static void overlays_body(bb_shell *sh) {
    bb_agent_view *v = sh->ag;
    cui_ctx *ui = sh->ui;
    if (v->delete_open) name_dialog_close(sh, T(sh, "d.title"));
    if (v->rename_open) name_dialog_close(sh, T(sh, "r.title"));
    if (v->link_open) name_dialog_close(sh, T(sh, "l.title"));
    if (v->consent_open) name_dialog_close(sh, T(sh, "c.title"));
    if (v->proposal_open) name_dialog_close(sh, T(sh, "p.title"));
    if (v->save_open) name_dialog_close(sh, T(sh, "s.title"));
    /* OV-09 delete */
    cui_dialog(ui, T(sh, "d.title"), &v->delete_open, .description = T(sh, "d.body")) {
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) v->delete_open = false;
            if (cui_button(ui, T(sh, "d.confirm"), .variant = CUI_BUTTON_DANGER, .icon = CUI_ICON_X)) {
                bb_agent_delete(v->m, v->delete_conv);
                v->delete_open = false;
                v->delete_confirmed = 1;   /* the opener belongs to the conversation going away: the fallback takes focus */
            }
        }
    }
    /* rename */
    cui_dialog(ui, T(sh, "r.title"), &v->rename_open, .width = 440) {
        int f = cui_input(ui, "ag-rename", v->rename_text, sizeof v->rename_text, .autofocus = true);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, T(sh, "r.title"), v->rename_text, 0);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) v->rename_open = false;
            if ((cui_button(ui, T(sh, "r.save"), .variant = CUI_BUTTON_PRIMARY, .disabled = !v->rename_text[0]) || (f & CUI_SUBMITTED)) && v->rename_text[0]) {
                bb_agent_rename(v->m, v->rename_conv, v->rename_text);
                v->rename_open = false;
            }
        }
    }
    /* external link confirmation: https only; copy is always possible */
    cui_dialog(ui, T(sh, "l.title"), &v->link_open, .description = T(sh, "l.body")) {
        int https = !strncmp(v->link_url, "https://", 8);
        cui_text(ui, v->link_url, .font = CUI_FONT_MONO, .size = 12.5f, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
        if (!https) muted(sh, T(sh, "l.blocked"), 12.5f);
        cui_dialog_footer(ui) {
            if (cui_button(ui, T(sh, "l.copy"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_COPY)) { cui_set_clipboard_text(ui, v->link_url); v->link_open = false; }
            if (https && cui_button(ui, T(sh, "l.open"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_EXTERNAL_LINK)) {
#if defined(BB_UI_WIN32)
                cui_app_open_url(v->link_url);
#endif
                v->link_open = false;
            }
        }
    }
    /* OV-06 consent: every file listed with what happens to it */
    cui_dialog(ui, T(sh, "c.title"), &v->consent_open, .description = T(sh, "c.body"), .width = 640) {
        int i, any = 0;
        char line[400], sz[32], sha[24];
        const bb_ws_service *ws = bb_services_ws();
        for (i = 0; i < bb_agent_attach_count(v->m); i++) {
            const bb_ag_attachment *t = bb_agent_attach(v->m, i);
            const char *what = t->cls == BB_AGA_SENDABLE ? "c.leaves" : t->cls == BB_AGA_REFERENCE_ONLY ? "c.stays" : t->cls == BB_AGA_UNSUPPORTED ? "c.unsupported" : "c.unreadable";
            any |= t->cls == BB_AGA_SENDABLE;
            human_size((int64_t)t->size, sz, sizeof sz);
            short_sha(t->sha256, sha);
            cui_push_id(ui, t->path);
            cui_row(ui, .width = CUI_FILL, .gap = 10, .pad = 8, .radius = 8, .border = 1, .border_color = C(sh, BB_ROLE_BORDER), .align = CUI_ALIGN_CENTER) {
                cui_icon(ui, t->cls == BB_AGA_SENDABLE ? CUI_ICON_UPLOAD : CUI_ICON_LOCK, 16, C(sh, t->cls == BB_AGA_SENDABLE ? BB_ROLE_WARNING : BB_ROLE_TEXT_MUTED));
                cui_column(ui, .gap = 2, .width = CUI_FILL) {
                    cui_text(ui, t->name, .font = sh->f_medium, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                    snprintf(line, sizeof line, "%s \xC2\xB7 %s \xC2\xB7 SHA-256 %s", t->mime, sz, sha);
                    cui_text(ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                    cui_text(ui, t->path, .size = 11.5f, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR, .nowrap = true);
                }
                cui_badge(ui, T(sh, what), .tone = t->cls == BB_AGA_SENDABLE ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            }
            cui_pop_id(ui);
        }
        snprintf(line, sizeof line, "%s: %s", T(sh, "c.destination"), ws && ws->open_brand[0] ? ws->open_brand : "\xE2\x80\x94");
        cui_text(ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) v->consent_open = false;
            if (cui_button(ui, T(sh, "c.agree"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = !any && !v->pending_text[0])) {
                bb_ag_send_opts o;
                int k;
                for (k = bb_agent_attach_count(v->m) - 1; k >= 0; k--)   /* reference-only / unsupported files stay here */
                    if (bb_agent_attach(v->m, k)->cls != BB_AGA_SENDABLE) bb_agent_attach_remove(v->m, k);
                bb_agent_attach_consent(v->m);
                memset(&o, 0, sizeof o);
                if (bb_agent_send(v->m, v->pending_text, &o) == BBF_OK) { v->follow = 1; v->fol[0] = v->fol[1] = 1; v->pin_frames[0] = v->pin_frames[1] = 3; }
                v->consent_open = false;
            }
        }
    }
    /* OV-04 proposal: the exact change, its locally verified digest, and the decision */
    if (v->proposal_open) {
        const bb_ag_proposal *p = bb_agent_proposal(v->m);
        const bb_ag_problem *pp = bb_agent_proposal_problem(v->m);
        bool was = v->proposal_open;
        cui_dialog(ui, T(sh, "p.title"), &v->proposal_open, .width = 760) {
            if (!p && bb_agent_proposal_loading(v->m)) bb_thinking(sh, T(sh, "p.loading"));
            else if (!p) cui_alert(ui, T(sh, "n.not_found"), .tone = CUI_TONE_WARNING);
            if (p) {
                int i;
                char line[600], sha[24];
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    cui_text(ui, p->summary, .font = sh->f_semibold, .size = 15, .color = C(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                    ltr_text(sh, p->tool, 12, BB_ROLE_TEXT_MUTED);
                }
                cui_text(ui, T(sh, "p.ops"), .font = sh->f_medium, .size = 13.5f, .color = C(sh, BB_ROLE_TEXT));
                cui_scroll(ui, .id = "ag-prop-ops", .width = CUI_FILL, .height = CUI_PX(220), .gap = 8) {
                    for (i = 0; i < p->nops; i++) {
                        const bb_ag_op *op = &p->ops[i];
                        cui_push_id_int(ui, i);
                        cui_column(ui, .width = CUI_FILL, .pad = 10, .gap = 4, .radius = 8, .border = 1, .border_color = C(sh, BB_ROLE_BORDER)) {
                            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                                cui_icon(ui, !strcmp(op->op, "create") ? CUI_ICON_PLUS : !strcmp(op->op, "delete") ? CUI_ICON_MINUS : CUI_ICON_ARROW_RIGHT, 14,
                                         C(sh, !strcmp(op->op, "delete") ? BB_ROLE_ERROR : !strcmp(op->op, "create") ? BB_ROLE_SUCCESS : BB_ROLE_ACCENT));
                                snprintf(line, sizeof line, "%s %s \xC2\xB7 %s %.8s \xC2\xB7 %s %lld", op->op, op->target_kind, T(sh, "p.target"), op->target_id,
                                         T(sh, "p.base"), (long long)op->base_rev);
                                cui_text(ui, line, .size = 13, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                            }
                            if (op->data_json)   /* shown as data; never applied or executed by the client */
                                cui_text(ui, op->data_json, .font = CUI_FONT_MONO, .size = 11.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY),
                                         .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
                        }
                        cui_pop_id(ui);
                    }
                }
                short_sha(p->digest, sha);
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    cui_icon(ui, p->digest_ok ? CUI_ICON_BADGE_CHECK : CUI_ICON_TRIANGLE_ALERT, 15, C(sh, p->digest_ok ? BB_ROLE_SUCCESS : BB_ROLE_ERROR));
                    cui_text(ui, T(sh, "p.digest"), .size = 12.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY));
                    cui_text(ui, p->digest, .font = CUI_FONT_MONO, .size = 11.5f, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
                }
                muted(sh, T(sh, p->digest_ok ? "p.digest_ok" : "p.digest_bad"), 12);
                snprintf(line, sizeof line, "%s: %s", T(sh, "p.expires"), p->expires_at);
                muted(sh, line, 12);
                if (p->state == BB_AGP_STALE) cui_alert(ui, T(sh, "p.stale"), .tone = CUI_TONE_WARNING);
                else if (p->state == BB_AGP_EXPIRED) cui_alert(ui, T(sh, "p.expired"), .tone = CUI_TONE_WARNING);
                else if (p->state != BB_AGP_PENDING) {
                    char sk[40];
                    snprintf(sk, sizeof sk, "b.ps.%s", p->state == BB_AGP_APPLIED ? "applied" : p->state == BB_AGP_APPROVED ? "approved"
                             : p->state == BB_AGP_REJECTED ? "rejected" : p->state == BB_AGP_FAILED ? "failed" : "unrecognised");
                    cui_alert(ui, T(sh, "p.resolved"), .tone = CUI_TONE_INFO, .description = T(sh, sk));
                }
                if (pp && p->state == BB_AGP_PENDING) cui_alert(ui, T(sh, "n.failed"), .tone = CUI_TONE_DANGER, .description = pp->code);
                muted(sh, T(sh, "p.note"), 12);
                muted(sh, T(sh, "p.no_undo"), 12);
                cui_dialog_footer(ui) {
                    int pending = p->state == BB_AGP_PENDING && !bb_agent_proposal_loading(v->m);
                    if (cui_button(ui, T(sh, "p.reject"), .variant = CUI_BUTTON_OUTLINE, .disabled = !pending)) bb_agent_proposal_decide(v->m, 0);
                    if (cui_button(ui, T(sh, "p.approve"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_CHECK, .disabled = !pending || !p->digest_ok))
                        bb_agent_proposal_decide(v->m, 1);
                }
            }
        }
        if (was && !v->proposal_open) bb_agent_proposal_close(v->m);
    }
    /* save a verified copy (download intent -> staged transfer -> size + SHA-256 -> atomic publish) */
    if (v->save_open || bb_agent_download_state(v->m)->state != BB_AGD_NONE) {
        const bb_ag_download *d = bb_agent_download_state(v->m);
        bool open = v->save_open;
        cui_dialog(ui, T(sh, "s.title"), &v->save_open, .description = T(sh, "s.body"), .width = 600) {
            char sz[32], sha[24], line[600];
            human_size(v->save_block.size, sz, sizeof sz);
            short_sha(v->save_block.file_sha256, sha);
            cui_text(ui, v->save_block.display_name, .font = sh->f_medium, .size = 14, .color = C(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
            snprintf(line, sizeof line, "%s \xC2\xB7 SHA-256 %s", sz, sha);
            cui_text(ui, line, .size = 12, .color = C(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            cui_text(ui, v->save_dest, .font = CUI_FONT_MONO, .size = 11.5f, .color = C(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR, .width = CUI_FILL);
            if (v->save_exists && d->state == BB_AGD_NONE) cui_alert(ui, T(sh, "s.replace"), .tone = CUI_TONE_WARNING);
            switch (d->state) {
                case BB_AGD_INTENT: case BB_AGD_TRANSFER: case BB_AGD_VERIFYING: bb_thinking(sh, T(sh, "s.progress")); break;
                case BB_AGD_DONE: cui_alert(ui, T(sh, "s.done"), .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_BADGE_CHECK); break;
                case BB_AGD_MISMATCH: cui_alert(ui, T(sh, "s.mismatch"), .tone = CUI_TONE_DANGER); break;
                case BB_AGD_EXPIRED: cui_alert(ui, T(sh, "s.expired"), .tone = CUI_TONE_WARNING); break;
                case BB_AGD_FAILED: cui_alert(ui, T(sh, "s.failed"), .tone = CUI_TONE_DANGER); break;
                case BB_AGD_CANCELLED: cui_alert(ui, T(sh, "s.cancelled"), .tone = CUI_TONE_INFO); break;
                default: break;
            }
            cui_dialog_footer(ui) {
                int running = d->state == BB_AGD_INTENT || d->state == BB_AGD_TRANSFER || d->state == BB_AGD_VERIFYING;
                if (cui_button(ui, running ? bb_t(sh, "common.cancel") : bb_t(sh, "common.close"), .variant = CUI_BUTTON_GHOST)) {
                    if (running) bb_agent_download_cancel(v->m);
                    else v->save_open = false;
                }
                if (!running && d->state != BB_AGD_DONE &&
                    cui_button(ui, T(sh, "s.save"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_DOWNLOAD)) {
                    char dir[1200], *slash;
                    snprintf(dir, sizeof dir, "%s", v->save_dest);
                    slash = strrchr(dir, '/');
                    if (slash) *slash = 0;
                    bbf_mkdirs(dir);
                    bb_agent_download(v->m, v->save_block.ref.id, v->save_block.ref.rev, v->save_block.display_name, (uint64_t)v->save_block.size,
                                      v->save_block.file_sha256, dir, v->save_dest);
                }
            }
        }
        if (open && !v->save_open) {
            /* closing forgets a finished download state (a running one keeps going until cancelled) */
            if (d->state != BB_AGD_INTENT && d->state != BB_AGD_TRANSFER && d->state != BB_AGD_VERIFYING) {
                bb_agent_download_cancel(v->m);
            }
        }
    }
}

