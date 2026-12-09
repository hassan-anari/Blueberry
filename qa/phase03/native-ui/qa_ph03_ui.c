/* E-QA PH03-E05: independent acceptance checks for PR #33 (B-UI PH03-B01). Owner: E-QA.
 * Headless software-rendered native shell with real CUI input and the CUI accessibility tree (the tree the Win32 UIA
 * provider serves). A pass here is NOT a hardware Narrator, physical IME, multi-monitor DPI or manual pointer result.
 * Workspace/account cases use an E-QA LABELLED adapter (bb_services_set_ws), never a product capability.
 *   A11Y-*  every interactive control named, inside the window, hit target >= 24 px (WCAG 2.5.8), RTL flag in FA,
 *           for HOME-01 / AUTH-01 / AUTH-02 / AUTH-03 / SET-01 / LIB-01 x EN/FA x 1600x1000 / 1280x720
 *   KB-*    Ctrl+K palette open/Escape close, Back disabled at history start, Alt+Left back, Tab reaches header actions
 *   GRD-*   guarded switching (dirty account email, Escape = stay, failed switch keeps the user's draft)
 *   ACC-*   expired / error / signing-in truthfulness, password never in the accessibility value
 *   MIX-*   Persian names in the EN UI and Latin names in the FA UI intact; scoped state cleared after a switch
 * Output: [PASS]/[FAIL] lines and "QA-SUMMARY suite=ph03_ui ...". */
#include "bb_ui_testkit.h"
#include "bb_workspace.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail, g_finding_repro;
static void ex(const char *id, int ok, const char *fmt, ...) {
    va_list ap;
    printf("[%s] ph03_ui/%s: ", ok ? "PASS" : "FAIL", id);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}

#define FX "E-QA fixture - not real data"
#define WS_A "aaaaaaaa-0000-4000-8000-00000000000a"
#define WS_B "bbbbbbbb-0000-4000-8000-00000000000b"
#define BR_A "aaaaaaaa-1111-4000-8000-00000000000a"
#define BR_B "bbbbbbbb-1111-4000-8000-00000000000b"
#define FA_WS "\xd8\xa7\xd8\xb3\xd8\xaa\xd9\x88\xd8\xaf\xdb\x8c\xd9\x88 \xd8\xa2\xd9\x84\xd9\x81\xd8\xa7"   /* استودیو آلفا */

static bb_ws_service g_ws;
static bb_account_service g_acct;
static int g_open_rc = BBF_OK, g_opens, g_state = BB_ACCT_SIGNED_OUT;
static char *dupz(const char *s) { size_t n = strlen(s) + 1; char *p = (char *)bbf_alloc(n); memcpy(p, s, n); return p; }
static char *fx_list(void *u, bbf_error *e) {
    (void)u; (void)e;
    return dupz("[{\"id\":\"" WS_A "\",\"name\":\"" FA_WS "\",\"state\":\"ok\",\"kind\":\"local\"},"
                "{\"id\":\"" WS_B "\",\"name\":\"Studio Beta\",\"state\":\"ok\",\"kind\":\"local\"}]");
}
static int fx_open(void *u, const char *ws, const char *brand, bbf_error *e) {
    (void)u; (void)brand;
    g_opens++;
    if (g_open_rc != BBF_OK) { if (e) { e->code = g_open_rc; snprintf(e->message, sizeof e->message, "qa: open refused"); } return g_open_rc; }
    snprintf(g_ws.open_ws, sizeof g_ws.open_ws, "%s", ws);
    snprintf(g_ws.open_brand, sizeof g_ws.open_brand, "%s", !strcmp(ws, WS_A) ? BR_A : BR_B);
    return BBF_OK;
}
static char *fx_brands(void *u, bbf_error *e) {
    (void)u; (void)e;
    if (!strcmp(g_ws.open_ws, WS_A)) return dupz("[{\"id\":\"" BR_A "\",\"name\":\"Alpha Coffee\",\"locale\":\"fa\"}]");
    return dupz("[{\"id\":\"" BR_B "\",\"name\":\"Beta Bikes\",\"locale\":\"en\"}]");
}
static int fx_create(void *u, const char *n, char out[37], bbf_error *e) { (void)u; (void)n; (void)e; snprintf(out, 37, "%s", WS_B); return BBF_OK; }
static int fx_bcreate(void *u, const char *n, const char *l, char out[37], bbf_error *e) { (void)u; (void)n; (void)l; (void)out; (void)e; return BBF_E_UNAVAILABLE; }
static int fx_state(void *u) { (void)u; return g_state; }
static char *fx_current(void *u, bbf_error *e) {
    (void)u; (void)e;
    if (g_state == BB_ACCT_SIGNED_OUT || g_state == BB_ACCT_SIGNING_IN) return NULL;
    return dupz("{\"account_id\":\"acct-qa\",\"email\":\"qa@example.test\",\"display_name\":\"QA\",\"server\":\"https://example.test\"}");
}
static int fx_signin(void *u, const char *em, const char *pw, bbf_error *e) { (void)u; (void)em; (void)pw; (void)e; g_state = BB_ACCT_SIGNING_IN; return BBF_OK; }
static int fx_signout(void *u, int keep, bbf_error *e) { (void)u; (void)keep; (void)e; g_state = BB_ACCT_SIGNED_OUT; return BBF_OK; }
static void install(void) {
    memset(&g_ws, 0, sizeof g_ws);
    g_ws.fixture = FX;
    g_ws.list_json = fx_list; g_ws.open = fx_open; g_ws.brands_json = fx_brands; g_ws.create = fx_create; g_ws.brand_create = fx_bcreate;
    snprintf(g_ws.open_ws, sizeof g_ws.open_ws, "%s", WS_A);
    snprintf(g_ws.open_brand, sizeof g_ws.open_brand, "%s", BR_A);
    memset(&g_acct, 0, sizeof g_acct);
    g_acct.fixture = FX;
    g_acct.state = fx_state; g_acct.current_json = fx_current; g_acct.sign_in = fx_signin; g_acct.sign_out = fx_signout;
    bb_services_set_ws(&g_ws, &g_acct);
}

static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void nav(bb_shell *sh, bb_ui_state *st, const char *id) {
    bbf_error e;
    bb_router_navigate_id(&st->router, id, NULL, 0, &e);
    tk_frames(sh, 25);
}
static const char *cur_id(bb_ui_state *st) { return bb_router_id(bb_router_current(&st->router)->index); }
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static int interactive(cui_a11y_role r) {
    return r == CUI_A11Y_BUTTON || r == CUI_A11Y_LINK || r == CUI_A11Y_EDIT || r == CUI_A11Y_TEXTAREA || r == CUI_A11Y_CHECKBOX ||
           r == CUI_A11Y_SWITCH || r == CUI_A11Y_RADIO || r == CUI_A11Y_TAB || r == CUI_A11Y_COMBOBOX || r == CUI_A11Y_LIST_ITEM ||
           r == CUI_A11Y_MENU_ITEM || r == CUI_A11Y_SLIDER;
}
static int has_arabic(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    for (; p && *p; p++) if (*p == 0xD8 || *p == 0xD9 || *p == 0xDA || *p == 0xDB) return 1;
    return 0;
}

/* ------------------------------------------------------------------ A11Y sweep */
static void a11y_sweep(bb_shell *sh, bb_ui_state *st) {
    static const char *routes[] = { "HOME-01", "AUTH-01", "AUTH-02", "AUTH-03", "SET-01", "LIB-01" };
    int r, fa, sz;
    for (sz = 0; sz < 2; sz++) {
        int W = sz ? 1280 : 1600, H = sz ? 720 : 1000;
        bb_shell_resize(sh, W, H, 1.0f);
        for (fa = 0; fa < 2; fa++) {
            set_look(st, fa, sz);   /* dark at 1600, light at 1280 */
            for (r = 0; r < 6; r++) {
                const cui_a11y_tree *t;
                int i, n = 0, unnamed = 0, outside = 0, small = 0, rtl = 0, latin_only = 0;
                char id[64], first_small[96] = "", first_out[96] = "", first_unnamed[64] = "", first_latin[96] = "";
                nav(sh, st, routes[r]);
                if (strcmp(cur_id(st), routes[r])) { snprintf(id, sizeof id, "A11Y-%s-%s-%dx%d", routes[r], fa ? "fa" : "en", W, H); ex(id, 0, "route did not open"); continue; }
                t = cui_a11y_tree_get(tk_ui(sh));
                for (i = 0; t && i < t->count; i++) {
                    const cui_a11y_node *nd = &t->nodes[i];
                    if (!interactive(nd->role) || nd->rect.w <= 0 || nd->rect.h <= 0 || (nd->state & CUI_A11Y_HIDDEN)) continue;
                    if (nd->rect.y >= H || nd->rect.y + nd->rect.h <= 0) continue;   /* scrolled out of view */
                    n++;
                    if (!nd->name || !nd->name[0]) { unnamed++; if (!first_unnamed[0]) snprintf(first_unnamed, sizeof first_unnamed, "role %d", (int)nd->role); }
                    if (nd->rect.x < -0.5f || nd->rect.x + nd->rect.w > W + 0.5f) { outside++; if (!first_out[0]) snprintf(first_out, sizeof first_out, "%.40s", nd->name ? nd->name : "?"); }
                    if (!(nd->state & CUI_A11Y_DISABLED) && nd->role != CUI_A11Y_TEXTAREA && (nd->rect.w < 23.5f || nd->rect.h < 23.5f)) {
                        small++;
                        if (!first_small[0]) snprintf(first_small, sizeof first_small, "%.40s %.0fx%.0f", nd->name ? nd->name : "?", nd->rect.w, nd->rect.h);
                    }
                    if (nd->state & CUI_A11Y_RTL) rtl++;
                    if (fa && nd->name && nd->name[0] && !has_arabic(nd->name) && nd->role == CUI_A11Y_BUTTON && strcmp(nd->name, "English")) {   /* a language's own name is correct */
                        int alpha = 0;
                        const char *c;
                        for (c = nd->name; *c; c++) if ((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z')) alpha++;
                        if (alpha >= 3) { latin_only++; if (!first_latin[0]) snprintf(first_latin, sizeof first_latin, "%.40s", nd->name); }
                    }
                }
                snprintf(id, sizeof id, "A11Y-%s-%s-%dx%d", routes[r], fa ? "fa" : "en", W, H);
                /* SET-01 / LIB-01 controls are Phase 02 (baseline 001b541, unchanged by PR #33): their sizes are reported, not gated */
                ex(id, n > 0 && unnamed == 0 && outside == 0 && (small == 0 || r >= 4) && (!fa || rtl * 2 >= n) && latin_only == 0,
                   "%d visible controls: unnamed %d%s%s, outside window %d%s%s, enabled under 24px %d%s%s%s, RTL-flagged %d, FA latin-only button names %d%s%s",
                   n, unnamed, unnamed ? " first " : "", first_unnamed, outside, outside ? " first " : "", first_out, small, small ? " first " : "",
                   first_small, small && r >= 4 ? " (pre-existing Phase 02 control, informational)" : "", rtl, latin_only, latin_only ? " first " : "", first_latin);
            }
        }
    }
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    set_look(st, 0, 0);
}

/* ------------------------------------------------------------------ keyboard */
static void keyboard(bb_shell *sh, bb_ui_state *st) {
    bbf_error e;
    unsigned bs;
    int i, back_i;
    (void)e;
    nav(sh, st, "HOME-01");
    tk_key(sh, CUI_KEY_K, CUI_MOD_PRIMARY);
    tk_frames(sh, 10);
    ex("KB-01", sh->search_open, "Ctrl+K opens the search palette");
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 20);
    ex("KB-02", !sh->search_open && !strcmp(cur_id(st), "HOME-01"), "Escape closes the palette and stays on HOME-01");
    nav(sh, st, "SET-01");
    tk_key(sh, CUI_KEY_LEFT, CUI_MOD_ALT);
    tk_frames(sh, 25);
    ex("KB-03", !strcmp(cur_id(st), "HOME-01"), "Alt+Left returns from SET-01 to HOME-01 (%s)", cur_id(st));
    nav(sh, st, "SET-01");
    back_i = tk_find(sh, bb_t(sh, "shell.back"), NULL);
    bs = back_i >= 0 ? cui_a11y_tree_get(tk_ui(sh))->nodes[back_i].state : 0;
    ex("KB-04", back_i >= 0 && !(bs & CUI_A11Y_DISABLED) && (bs & CUI_A11Y_FOCUSABLE), "Back is enabled and a Tab stop once there is history");
    /* Tab walk from the top: header actions are reachable by keyboard */
    {
        static const char *keys[] = { "shell.search_short", "shell.jobs", "shell.notifications", "shell.account" };
        int seen[4] = {0, 0, 0, 0}, k, help = 0;
        nav(sh, st, "HOME-01");
        for (i = 0; i < 80; i++) {
            const cui_a11y_tree *t;
            int j;
            tk_key(sh, CUI_KEY_TAB, 0);
            t = cui_a11y_tree_get(tk_ui(sh));
            for (j = 0; t && j < t->count; j++)
                if ((t->nodes[j].state & CUI_A11Y_FOCUSED) && t->nodes[j].name) {
                    for (k = 0; k < 4; k++) if (!strcmp(t->nodes[j].name, bb_t(sh, keys[k]))) seen[k] = 1;
                    if (!strcmp(t->nodes[j].name, bb_t(sh, "shell.help"))) help = 1;
                }
        }
        ex("KB-05", seen[0] && seen[1] && seen[2] && seen[3], "Tab reaches Search %d, Job center %d, Notifications %d, Account %d (Help reached: %d)",
           seen[0], seen[1], seen[2], seen[3], help);
        {
            int hi = tk_find(sh, bb_t(sh, "shell.help"), NULL);
            unsigned hs = hi >= 0 ? cui_a11y_tree_get(tk_ui(sh))->nodes[hi].state : 0;
            ex("KB-06", hi >= 0 && (help || (hs & CUI_A11Y_DISABLED)), "Help is either a Tab stop or reported disabled to assistive technology (state 0x%x)", hs);
        }
    }
}

/* ------------------------------------------------------------------ guard, account, mixed script */
static void find_edit(bb_shell *sh, const char *name, cui_rect *r, int *idx) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    *idx = -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) { *r = t->nodes[i].rect; *idx = i; return; }
}
static void type_into(bb_shell *sh, const char *name, const char *text) {
    cui_rect r = {0, 0, 0, 0};
    int i;
    find_edit(sh, name, &r, &i);
    if (i < 0) { printf("  field %s not found\n", name); return; }
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(sh), text);
    tk_frames(sh, 3);
}
static void workspace_cases(bb_shell *sh, bb_ui_state *st) {
    char nm[256];
    install();
    set_look(st, 0, 0);
    nav(sh, st, "HOME-01");
    snprintf(nm, sizeof nm, "%s: %s", bb_t(sh, "ws.switcher"), FA_WS);
    ex("MIX-01", tk_find_ex(sh, nm, 0, 1, NULL) >= 0 && tree_has(sh, "Alpha Coffee"), "EN UI: Persian workspace name intact in the switcher's accessible name");
    set_look(st, 1, 0);
    nav(sh, st, "AUTH-03");
    ex("MIX-02", tree_has(sh, "Studio Beta") && tree_has(sh, FA_WS), "FA UI: Latin and Persian workspace names both intact in the chooser");
    set_look(st, 0, 0);

    /* GRD: a typed account e-mail is an unsaved draft; the switch is started the way a user does it (a click) */
    nav(sh, st, "AUTH-01");
    type_into(sh, bb_t(sh, "acct.email"), "draft@example.test");
    nav(sh, st, "AUTH-03");
    {
        int o = g_opens;
        tk_click(sh, "Open Studio Beta");
        tk_frames(sh, 6);
        ex("GRD-01", bb_ws_confirm_open(sh) && g_opens == o && !strcmp(g_ws.open_ws, WS_A),
           "a typed account e-mail guards the switch (confirm shown, nothing switched)");
        tk_key(sh, CUI_KEY_ESCAPE, 0);
        tk_frames(sh, 20);
        ex("GRD-02", !bb_ws_confirm_open(sh) && g_opens == o && !strcmp(g_ws.open_ws, WS_A) && bb_ws_dirty(sh),
           "Escape on the confirmation = Stay: no switch, draft kept (confirm_open %d, opens +%d, dirty %d)",
           bb_ws_confirm_open(sh), g_opens - o, bb_ws_dirty(sh));
        if (bb_ws_confirm_open(sh)) { tk_click(sh, bb_t(sh, "ws.confirm_stay")); tk_frames(sh, 20); }
    }
    /* GRD-03: a switch that fails after the user confirmed must not lose the user's typed draft */
    type_into(sh, bb_t(sh, "ws.create_placeholder"), "Unsaved Name");
    g_open_rc = BBF_E_IO;
    {
        int o = g_opens;
        tk_click(sh, "Open Studio Beta");
        tk_frames(sh, 6);
        if (bb_ws_confirm_open(sh)) { tk_click(sh, bb_t(sh, "ws.confirm_switch")); tk_frames(sh, 10); }
        ex("GRD-03a", g_opens == o + 1 && !strcmp(g_ws.open_ws, WS_A) && bb_ws_confirm_open(sh) && tree_has(sh, bb_t(sh, "ws.switch_failed")),
           "failed switch: still on workspace A, dialog stays open naming the failure");
        /* QA-PH03-UI-01 (Low): reproduced here on purpose. Reported as a FINDING line (not hidden, not a PASS); it does not
         * stop the run so the rest of the Windows evidence (native self-test, UIA) is still produced. */
        if (!tree_has(sh, "Unsaved Name")) {
            g_finding_repro++;
            printf("[FINDING] ph03_ui/GRD-03b QA-PH03-UI-01 Low: after a confirmed switch FAILS, the typed workspace-name draft is "
                   "discarded (bb_ws_overlay clears new_ws/new_brand before do_switch and restores only the e-mail)\n");
        } else ex("GRD-03b", 1,
           "failed switch keeps the typed workspace-name draft (%s; account e-mail draft %s)",
           "kept", bb_ws_dirty(sh) ? "kept" : "lost");
        g_open_rc = BBF_OK;
        if (bb_ws_confirm_open(sh)) { tk_click(sh, bb_t(sh, "ws.confirm_switch")); tk_frames(sh, 20); }
        ex("SCP-02", !strcmp(g_ws.open_ws, WS_B) && !bb_ws_confirm_open(sh) && !bb_ws_dirty(sh) && !tree_has(sh, "Alpha Coffee"),
           "a confirmed switch succeeds, discards the drafts it warned about, and shows no workspace-A brand");
    }
    /* scoped state: a search query typed in workspace B is gone after switching to A */
    {
        int rc;
        snprintf(sh->search, sizeof sh->search, "%s", "beta secret");
        sh->search_open = true;
        tk_frames(sh, 4);
        rc = bb_ws_request_switch(sh, WS_A, NULL);
        tk_frames(sh, 20);
        ex("SCP-01", rc == BBF_OK && !strcmp(g_ws.open_ws, WS_A) && !sh->search_open && !sh->search[0] && !tree_has(sh, "beta secret") && !tree_has(sh, "Beta Bikes"),
           "after the switch: palette closed, query cleared, no workspace-B brand on screen (rc %d)", rc);
    }

    /* ACC: truthfulness of account states */
    nav(sh, st, "AUTH-01");
    type_into(sh, bb_t(sh, "acct.password"), "hunter2-qa");
    {
        const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
        int i, leak = 0, flagged = 0;
        for (i = 0; t && i < t->count; i++) {
            if (t->nodes[i].value && strstr(t->nodes[i].value, "hunter2-qa")) leak = 1;
            if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(sh, "acct.password")) && (t->nodes[i].state & CUI_A11Y_PASSWORD)) flagged = 1;
        }
        ex("ACC-01", !leak && flagged && !tree_has(sh, "hunter2-qa"), "typed password never appears in any accessible name/value; field flagged PASSWORD");
    }
    g_state = BB_ACCT_SIGNING_IN;
    tk_frames(sh, 6);
    ex("ACC-02", !tree_has(sh, "qa@example.test") && !tree_has(sh, bb_t(sh, "acct.signed_in_as")), "signing in: no signed-in claim before the service completes");
    g_state = BB_ACCT_EXPIRED;
    tk_frames(sh, 6);
    ex("ACC-03", tree_has(sh, bb_t(sh, "acct.expired")), "expired session: the expiry warning is shown");
    ex("ACC-04", !tree_has(sh, bb_t(sh, "acct.signed_in_as")), "expired session is not presented as signed in");
    g_state = BB_ACCT_ERROR;
    tk_frames(sh, 6);
    ex("ACC-05", tree_has(sh, bb_t(sh, "acct.error")) && !tree_has(sh, bb_t(sh, "acct.signed_in_as")), "account error is shown as an error");
    g_state = BB_ACCT_SIGNED_OUT;
    bb_services_set_ws(NULL, NULL);
    tk_frames(sh, 6);
    nav(sh, st, "AUTH-02");
    {
        int si = tk_find(sh, bb_t(sh, "acct.sign_in"), NULL);
        ex("ACC-06", tree_has(sh, bb_t(sh, "acct.not_in_build")), "product binding: AUTH-02 says online accounts are not in this build (sign-in control index %d)", si);
    }
}


/* ------------------------------------------------------------------ PH03-E05-DELTA: QA-PH03-UI-01 closure */
static int edit_value_has(bb_shell *sh, const char *field, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, field))
            return t->nodes[i].value && strstr(t->nodes[i].value, needle) != NULL;
    return -1;
}
static void delta_cases(bb_shell *sh, bb_ui_state *st) {
    int o;
    install();
    g_state = BB_ACCT_SIGNED_OUT;
    set_look(st, 0, 0);
    nav(sh, st, "AUTH-01");
    type_into(sh, bb_t(sh, "acct.email"), "keep@example.test");
    type_into(sh, bb_t(sh, "acct.password"), "pw-must-go");
    nav(sh, st, "AUTH-03");
    type_into(sh, bb_t(sh, "ws.create_placeholder"), "Delta Space");
    type_into(sh, bb_t(sh, "ws.brand_placeholder"), "Delta Brand");
    g_open_rc = BBF_E_IO;
    o = g_opens;
    tk_click(sh, "Open Studio Beta");
    tk_frames(sh, 6);
    if (bb_ws_confirm_open(sh)) { tk_click(sh, bb_t(sh, "ws.confirm_switch")); tk_frames(sh, 10); }
    ex("DLT-01", g_opens == o + 1 && !strcmp(g_ws.open_ws, WS_A) && !strcmp(g_ws.open_brand, BR_A) && bb_ws_confirm_open(sh) &&
                 tree_has(sh, "Delta Space") && tree_has(sh, "Delta Brand"),
       "service error: one attempt, still workspace A / brand A, dialog open, workspace AND brand drafts kept");
    tk_click(sh, bb_t(sh, "ws.confirm_stay"));
    tk_frames(sh, 20);
    nav(sh, st, "AUTH-01");
    {
        /* the e-mail edit exposes no value to the a11y tree (bb_a11y passes ""), so the drafts are observed through the
         * Sign in button, which is enabled only with BOTH a non-empty e-mail and a non-empty password */
        int si = tk_find(sh, bb_t(sh, "acct.sign_in"), NULL);
        unsigned s0 = si >= 0 ? cui_a11y_tree_get(tk_ui(sh))->nodes[si].state : 0xFFFFFFFFu, s1;
        type_into(sh, bb_t(sh, "acct.password"), "x");
        si = tk_find(sh, bb_t(sh, "acct.sign_in"), NULL);
        s1 = si >= 0 ? cui_a11y_tree_get(tk_ui(sh))->nodes[si].state : 0xFFFFFFFFu;
        ex("DLT-02", (s0 & CUI_A11Y_DISABLED) && !(s1 & CUI_A11Y_DISABLED) && !tree_has(sh, "pw-must-go"),
           "after the failed attempt + Stay: password wiped (Sign in disabled), e-mail kept (one password char enables Sign in)");
    }
    nav(sh, st, "AUTH-03");
    ex("DLT-03", tree_has(sh, "Delta Space") && tree_has(sh, "Delta Brand") && bb_ws_dirty(sh), "Stay after failure: drafts still in AUTH-03, guard still armed");
    /* retry, now succeeding */
    g_open_rc = BBF_OK;
    o = g_opens;
    tk_click(sh, "Open Studio Beta");
    tk_frames(sh, 6);
    ex("DLT-04", bb_ws_confirm_open(sh) && g_opens == o, "retry asks again first (drafts still at stake)");
    if (bb_ws_confirm_open(sh)) { tk_click(sh, bb_t(sh, "ws.confirm_switch")); tk_frames(sh, 20); }
    ex("DLT-05", g_opens == o + 1 && !strcmp(g_ws.open_ws, WS_B) && !bb_ws_confirm_open(sh) && !bb_ws_dirty(sh), "retry succeeds exactly once and clears the drafts");
    nav(sh, st, "AUTH-03");
    ex("DLT-06", !tree_has(sh, "Delta Space") && !tree_has(sh, "Delta Brand") && !tree_has(sh, "Alpha Coffee"), "no workspace-A draft or brand leaks into workspace B (AUTH-03)");
    nav(sh, st, "AUTH-01");
    ex("DLT-07", edit_value_has(sh, bb_t(sh, "acct.email"), "keep@example.test") != 1 && !tree_has(sh, "pw-must-go"), "workspace B: no e-mail or password draft from A");
    g_open_rc = BBF_OK;
    bb_services_set_ws(NULL, NULL);
    tk_frames(sh, 4);
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    setvbuf(stdout, NULL, _IONBF, 0);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!sh) { ex("SETUP", 0, "headless shell: %s", e.message); goto done; }
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    a11y_sweep(sh, &st);
    keyboard(sh, &st);
    workspace_cases(sh, &st);
    delta_cases(sh, &st);
    bb_shell_destroy(sh);
done:
    printf("qa_ph03_ui=headless backend=software (not a Windows GUI, Narrator, IME or DPI result)\n");
    printf("QA-SUMMARY suite=ph03_ui pass=%d fail=%d blocked=0 open=%d unavailable_by_config=0 verdict=%s\n", g_pass, g_fail, g_finding_repro,
           g_fail ? "FAIL" : g_finding_repro ? "PASS-WITH-FINDINGS(QA-PH03-UI-01)" : "PASS");
    return g_fail ? 1 : 0;
}
