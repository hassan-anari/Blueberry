/* PH03-INT02 R2/R5 — UI reachability against the REAL backend (owner: A-CORE). The REAL composition (bbf_app_init,
 * headless compose mode) with the REAL product shell bound exactly as bbf_ui_new binds it (bbf_ui_services: host,
 * settings, jobs, the live bbf_ui_context), driven only through the UI: real CUI pointer/keyboard input and controls
 * found by their accessible names (the same path UIA uses). No service double, no fixture adapter, no direct ops call
 * for the actions under test. The only side channel is tests/e2e/harness.py (operator invitation; the user reads the
 * code in the verification mail).
 *
 * Runs only when BB_E2E_ORIGIN and BB_E2E_HARNESS are set (phase03-e2e on Linux, phase03-win-e2e over TLS on Windows);
 * otherwise prints e2e_ui=skipped. Markers: e2e_ui=checked steps=<n> failures=<n>.
 * Steps: offline startup; AUTH-01 Server (invalid refused, valid saved, no network); create account (invitation);
 * verify the e-mail code; sign in; AUTH-03 create + open workspace; turn on sync (link); local edit -> Sync now ->
 * exact ACK; live updates on -> live; account export -> verified file; close workspace; reopen last; sign out. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_crypto.h"
#include "bbf_app_online.h"
#include "../contract/bbf_check.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

static const char *g_harness;
static int g_steps;
static bbf_app *g_app;
static bb_online *g_on;
static const bbf_ui_context *g_ctx;
static bb_shell *g_sh;
static bb_ui_state g_st;

#define STEP(s) do { g_steps++; printf("STEP %d: %s\n", g_steps, s); fflush(stdout); } while (0)

static const char *H(const char *fmt, ...) BBF_PRINTF(1, 2);
static const char *H(const char *fmt, ...) {
    static char out[4096];
    char args[1024], cmd[2600];
    va_list ap;
    FILE *p;
    size_t n = 0;
    va_start(ap, fmt);
    vsnprintf(args, sizeof args, fmt, ap);
    va_end(ap);
#if defined(_WIN32)
    /* cmd.exe /c strips the first and last quote of a line that starts with one: wrap the whole line (PH03-INT02 R5) */
    snprintf(cmd, sizeof cmd, "\"%s %s\"", g_harness, args);
#else
    snprintf(cmd, sizeof cmd, "%s %s", g_harness, args);
#endif
    out[0] = 0;
    if ((p = popen(cmd, "r")) != NULL) {
        n = fread(out, 1, sizeof out - 1, p);
        pclose(p);
    }
    out[n] = 0;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    return out;
}

static void frames(int n) { tk_frames(g_sh, n); }
static int nav(const char *id) {
    bbf_error e;
    int rc = bb_router_navigate_id(&g_st.router, id, NULL, 0, &e);
    frames(3);
    return rc == BBF_OK;
}
static void dump_a11y(const char *why) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
    int i;
    if (!getenv("BB_E2E_TRACE")) return;
    printf("  a11y (%s):", why);
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && *t->nodes[i].name) printf(" [%s|%.0fx%.0f@%.0f,%.0f]", t->nodes[i].name, t->nodes[i].rect.w, t->nodes[i].rect.h, t->nodes[i].rect.x, t->nodes[i].rect.y);
    printf("\n");
}
/* a switch asks first while work is in flight or a draft would be lost: confirm like the user would */
static void confirm_switch_if_asked(void) {
    frames(2);
    if (tk_find(g_sh, bb_t(g_sh, "ws.confirm_switch"), NULL) >= 0) {
        printf("  (switch confirmation shown: confirmed)\n");
        tk_click(g_sh, bb_t(g_sh, "ws.confirm_switch"));
        frames(3);
    }
}
static int click(const char *key) { int ok = tk_click(g_sh, bb_t(g_sh, key)); frames(2); return ok; }
static int visible(const char *text) {   /* any node whose name or value contains the text (status lines, labels) */
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].name && strstr(t->nodes[i].name, text)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, text)) return 1;
    }
    return 0;
}
/* focus the edit named `name` (accessible name) and type `text` like WM_CHAR does */
static int type_into(const char *name, const char *text) {
    cui_rect r;
    /* a labelled field has two nodes with its name (the label, then the edit): click the edit */
    if (tk_find_ex(g_sh, name, 1, 0, &r) < 0 && tk_find_ex(g_sh, name, 0, 0, &r) < 0) { fprintf(stderr, "field not found: %s\n", name); return 0; }
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(g_sh), text);
    frames(2);
    return 1;
}
static void clear_field(char *buf) { if (buf) buf[0] = 0; }   /* not used for UI paths; kept for symmetry */

static char *status(void) { return g_ctx->account_ops->status_json(g_ctx->account_ops->user, NULL); }   /* observation only */
static int has(const char *hay, const char *needle) { return hay && needle && strstr(hay, needle) != NULL; }
/* frames + engine pump until the status document contains `needle` (observation; the UI pumps the engine too) */
static int wait_status(const char *needle, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) {
        char *s;
        int ok;
        frames(1);
        bb_online_pump(g_on);
        s = status();
        ok = has(s, needle);
        if (!ok && getenv("BB_E2E_TRACE")) printf("  status: %s\n", s ? s : "(null)");
        bbf_free(s);
        if (ok) return 1;
        bbf_sleep_ms(50);
    }
    return 0;
}
static int wait_acct(int want, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) {
        frames(1);
        if (g_ctx->account_ops->state(g_ctx->account_ops->user) == want) return 1;
        bbf_sleep_ms(50);
    }
    return 0;
}
static long long outbox_count(const char *state) {
    char *j = g_ctx->workspace ? bbf_sync_state_json(g_ctx->workspace, NULL) : NULL, pat[48];
    const char *p;
    long long n = 0;
    snprintf(pat, sizeof pat, "\"%s\":", state);
    if (j && (p = strstr(j, "\"outbox\":{")) && (p = strstr(p, pat))) n = atoll(p + strlen(pat));
    bbf_free(j);
    return n;
}

static bbf_app *start_app(const char *root) {
    bbf_app_config cfg;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = root;
    cfg.headless = 1;   /* the shell below is the product shell, created headless and bound like bbf_ui_new */
    cfg.locale = -1;
    return bbf_app_init(&cfg, &e);
}
static int bind_shell(void) {
    bbf_ui_services svc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.settings = bbf_app__settings(g_app);
    svc.jobs = bbf_app__jobs(g_app);
    svc.context = g_ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    bb_services_bind(g_st.svc.context);   /* what bbf_ui_new does */
    g_st.reduce_motion = 1;
    g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1400, 1.0f, &e);
    if (!g_sh) return 0;
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(3);
    return 1;
}

int main(void) {
    const char *origin = getenv("BB_E2E_ORIGIN");
    char root[1024], email[96], inv[200], code[200], ws[37];
    uint64_t tag;
    bbf_error e;
    char *s;
    (void)clear_field;
    g_harness = getenv("BB_E2E_HARNESS");
    if (!origin || !*origin || !g_harness || !*g_harness) {
        printf("e2e_ui=skipped (BB_E2E_ORIGIN / BB_E2E_HARNESS not set)\n");
        return 0;
    }
    bbf_platform_init(&e);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(email, sizeof email, "e2e-ui-%llx@example.test", (unsigned long long)tag);
    snprintf(root, sizeof root, "%s/bb-e2e-ui-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : (getenv("TEMP") ? getenv("TEMP") : "/tmp"),
             (unsigned long long)tag);
    printf("e2e_ui origin=%s\n", origin);

    STEP("offline startup: no server configured, no network grant, product shell bound to the live context");
    g_app = start_app(root);
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_ui");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    CHECK(g_ctx && g_ctx->account_ops && BBF_STRUCT_HAS(g_ctx->account_ops, bbf_ui_account_ops, status_json));
    CHECK(strstr(bbf_app_startup_report(g_app), "network access: none") != NULL);
    CHECK(bbf_net_authorized() == 0);
    CHECK(bind_shell());
    if (!g_sh) return CHECK_DONE("test_e2e_ui");
    s = status();
    CHECK(has(s, "\"configured\":false") && has(s, "\"network\":false"));
    bbf_free(s);

    STEP("AUTH-01 Server: an invalid address is refused; the real origin is saved; saving connects nothing");
    CHECK(nav("AUTH-01"));
    CHECK(visible(bb_t(g_sh, "acct.server_title")));
    CHECK(type_into(bb_t(g_sh, "acct.server_label"), "ftp://example.org/x"));
    CHECK(click("acct.server_save"));
    CHECK(visible(bb_t(g_sh, "acct.server_invalid")));
    {   /* replace the draft: select-all + delete through the keyboard path, then type the origin */
        int k;
        cui_rect r;
        if (tk_find_ex(g_sh, bb_t(g_sh, "acct.server_label"), 1, 0, &r) >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_key(g_sh, CUI_KEY_END, 0);
        for (k = 0; k < 40; k++) tk_key(g_sh, CUI_KEY_BACKSPACE, 0);
        cui_input_text(tk_ui(g_sh), origin);
        frames(2);
    }
    CHECK(click("acct.server_save"));
    dump_a11y("server saved");
    s = status();
    CHECK(has(s, "\"configured\":true") && has(s, "\"source\":\"setting\"") && has(s, "\"network\":false"));
    bbf_free(s);
    CHECK(bbf_net_authorized() == 0);

    if (getenv("BB_E2E_UNTRUSTED_ORIGIN") && *getenv("BB_E2E_UNTRUSTED_ORIGIN")) {
        /* R5 negative control (Windows TLS arrangement): the same backend behind a certificate NO trust anchor vouches
         * for. Certificate validation is kept: the sign-in fails as offline/TLS, nothing is signed in, grant released. */
        STEP("TLS negative control: an untrusted server certificate is refused by the real transport");
        CHECK(bbf_settings_set(bbf_app__settings(g_app), "api.origin", getenv("BB_E2E_UNTRUSTED_ORIGIN"), &e) == BBF_OK);
        CHECK(type_into(bb_t(g_sh, "acct.email"), "nobody@example.test"));
        CHECK(type_into(bb_t(g_sh, "acct.password"), "x-password-x"));
        CHECK(click("acct.sign_in"));
        CHECK(wait_acct(BBF_ACCT_ERROR, 30000));
        s = status();
        printf("  untrusted: %s\n", s ? s : "(null)");
        CHECK(has(s, "\"state\":\"error\"") && !has(s, "\"state\":\"signed_in\""));
        bbf_free(s);
        CHECK(bbf_settings_set(bbf_app__settings(g_app), "api.origin", origin, &e) == BBF_OK);
        frames(3);
    }

    STEP("create account through the UI (operator invitation), then the verification code from the mail");
    snprintf(inv, sizeof inv, "%s", H("invite %s", email));
    CHECK(inv[0] != 0);
    {
        int idx = 1;
        (void)idx;
        CHECK(tk_click(g_sh, bb_t(g_sh, "acct.mode_new")));   /* the mode segment "New account" */
        frames(2);
    }
    CHECK(type_into(bb_t(g_sh, "acct.reg_email"), email));
    CHECK(type_into(bb_t(g_sh, "acct.reg_password"), "correct horse battery staple"));
    CHECK(type_into(bb_t(g_sh, "acct.invite"), inv));
    CHECK(click("acct.register"));
    CHECK(wait_status("\"request\":\"accepted\"", 30000));
    snprintf(code, sizeof code, "%s", H("mail-code %s", email));
    CHECK(code[0] != 0);
    CHECK(type_into(bb_t(g_sh, "acct.verify_code"), code));
    CHECK(click("acct.verify"));
    CHECK(wait_status("\"verify\":\"accepted\"", 30000));
    frames(3);
    CHECK(visible(bb_t(g_sh, "acct.verify_done")));

    STEP("sign in through the UI");
    CHECK(tk_click(g_sh, bb_t(g_sh, "acct.mode_existing")));   /* mode segment back to the sign-in form */
    frames(2);
    /* the e-mail field is prefilled with the address just registered (the user only types the password) */
    CHECK(type_into(bb_t(g_sh, "acct.password"), "correct horse battery staple"));
    CHECK(click("acct.sign_in"));
    CHECK(wait_acct(BBF_ACCT_SIGNED_IN, 30000));

    STEP("AUTH-03: create and open a workspace, turn on sync (link) through the UI");
    CHECK(nav("AUTH-03"));
    CHECK(type_into(bb_t(g_sh, "ws.create_placeholder"), "UI E2E workspace"));
    CHECK(click("ws.create"));
    confirm_switch_if_asked();
    CHECK(nav("AUTH-03"));   /* the switch keeps the module: AUTH-03 falls back to home, the user comes back */
    CHECK(g_ctx->workspace != NULL);
    if (!g_ctx->workspace) return CHECK_DONE("test_e2e_ui");
    snprintf(ws, sizeof ws, "%s", bbf_store_id(g_ctx->workspace));
    CHECK(visible(bb_t(g_sh, "sync.link")));
    CHECK(click("sync.link"));
    CHECK(wait_status("\"linked\":true", 30000));

    STEP("a local edit, then Sync now through the UI: exact ACK, nothing pending");
    {
        bbf_rev_ref rr;
        char cid[37], op[37];
        bbf_scope sc = g_ctx->scope;
        BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
        CHECK(bbf_entity_create(g_ctx->workspace, &sc, "content_item", NULL, "{\"title\":\"from the UI e2e\",\"stage\":\"draft\"}", cid, &rr, op,
                                &e) == BBF_OK);
        CHECK(op[0] != 0);
    }
    frames(3);
    CHECK(click("sync.now"));
    {
        int64_t end = bbf_unix_ms() + 60000;
        while (bbf_unix_ms() < end && (outbox_count("pending") + outbox_count("in_flight") + outbox_count("unknown")) > 0) {
            frames(1);
            bb_online_pump(g_on);
            bbf_sleep_ms(50);
        }
    }
    CHECK(outbox_count("pending") + outbox_count("in_flight") + outbox_count("unknown") == 0);
    CHECK(outbox_count("succeeded") >= 1);

    STEP("live updates on through the UI switch: the stream reaches live");
    CHECK(click("sync.live"));
    CHECK(wait_status("\"mode\":\"live\"", 30000));
    CHECK(click("sync.live"));   /* and off again: explicit control both ways */
    CHECK(wait_status("\"on\":false", 10000));

    STEP("account export through the UI: verified download");
    CHECK(nav("AUTH-01"));
    CHECK(click("acct.export"));
    CHECK(wait_status("\"state\":\"verified\"", 120000));
    frames(3);
    CHECK(visible(bb_t(g_sh, "acct.export_saved_to")));

    STEP("close the workspace through the UI; an explicit close forgets the selection; open it again from the list");
    CHECK(nav("AUTH-03"));
    CHECK(click("ws.close"));
    CHECK(g_ctx->workspace == NULL);
    CHECK(nav("AUTH-03"));   /* closing from AUTH-03 returns home; the user opens the chooser again */
    CHECK(!visible(bb_t(g_sh, "ws.reopen_last")));
    {
        char nm[200];
        snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ws.open"), "UI E2E workspace");
        CHECK(tk_click(g_sh, nm));
        confirm_switch_if_asked();
    }
    CHECK(g_ctx->workspace != NULL && !strcmp(bbf_store_id(g_ctx->workspace), ws));

    STEP("sign out through the UI: grant released, local data kept");
    CHECK(nav("AUTH-01"));
    CHECK(click("acct.sign_out"));
    {
        cui_rect r;   /* the dialog's confirming button (second control with that name) */
        if (tk_find_ex(g_sh, bb_t(g_sh, "acct.sign_out"), 1, 0, &r) >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        frames(3);
    }
    CHECK(wait_acct(BBF_ACCT_SIGNED_OUT, 15000));

    STEP("last-selection restoration: a local workspace open at shutdown is OFFERED after restart (never opened implicitly)");
    CHECK(nav("AUTH-03"));
    CHECK(type_into(bb_t(g_sh, "ws.create_placeholder"), "UI E2E local"));
    CHECK(click("ws.create"));
    confirm_switch_if_asked();
    CHECK(g_ctx->workspace != NULL);
    snprintf(ws, sizeof ws, "%s", g_ctx->workspace ? bbf_store_id(g_ctx->workspace) : "");
    bb_shell_destroy(g_sh);
    bbf_app_shutdown(g_app);
    g_app = start_app(root);
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_ui");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    CHECK(g_ctx->workspace == NULL);                          /* nothing opened implicitly */
    CHECK(strstr(bbf_app_startup_report(g_app), "network access: none") != NULL);
    CHECK(bind_shell());
    CHECK(nav("AUTH-03"));
    CHECK(visible(bb_t(g_sh, "ws.reopen_last")));
    CHECK(click("ws.reopen_last"));
    confirm_switch_if_asked();
    CHECK(g_ctx->workspace != NULL && !strcmp(bbf_store_id(g_ctx->workspace), ws));
    CHECK(bbf_net_authorized() == 0);

    bb_shell_destroy(g_sh);
    bbf_app_shutdown(g_app);
    printf("e2e_ui=checked steps=%d failures=%d\n", g_steps, bbf_t_fail);
    return CHECK_DONE("test_e2e_ui");
}
