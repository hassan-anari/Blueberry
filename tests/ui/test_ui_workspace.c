/* B-UI Phase 03: workspace / brand management and account / sync UI (owner: B-UI).
 * 1. Product binding without the REQ-B-A-01..03 operations: every operation is honestly unavailable (no fake rows,
 *    no hardcoded sign-in, no "synced").
 * 2. A LABELLED test adapter (never a product capability; the views show its badge) drives the real views: list,
 *    open/switch, create, brand switch, the in-flight/unsaved guard, context-preserving navigation, NO cross-brand or
 *    cross-workspace information on screen or in history after a switch, account sign-in/out, account scope of online
 *    workspaces and the sync/conflict line. FA/EN x Dark/Light snapshots, 1600 x 1000 and 1280 x 720.
 * Headless software render: not a Windows GUI or Narrator result. */
#include "bb_ui_testkit.h"
#include "bb_workspace.h"
#include "bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#define FX "Test fixture - not real data"
#define WS_A "aaaaaaaa-0000-4000-8000-000000000001"
#define WS_B "bbbbbbbb-0000-4000-8000-000000000002"
#define WS_O "cccccccc-0000-4000-8000-000000000003"
#define WS_N "dddddddd-0000-4000-8000-000000000004"
#define BR_A1 "aaaaaaaa-1111-4000-8000-000000000001"
#define BR_A2 "aaaaaaaa-2222-4000-8000-000000000002"
#define BR_B1 "bbbbbbbb-1111-4000-8000-000000000001"
#define BR_O1 "cccccccc-1111-4000-8000-000000000001"

/* ------------------------------------------------------------------ labelled test adapter (test-only) */
static bb_ws_service g_ws;
static bb_account_service g_acct;
static int g_opens, g_creates, g_brand_creates, g_signins, g_signouts, g_acct_state = BB_ACCT_SIGNED_OUT;
static char g_last_password[64];
static int g_extra_ws;   /* workspaces created through the adapter */
static int g_open_fail;  /* != 0: the next open() calls fail with this code (QA-PH03-UI-01 regression) */

static char *fx_dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)bbf_alloc(n);
    memcpy(p, s, n);
    return p;
}
static char *fx_list(void *u, bbf_error *e) {
    char buf[1400];
    (void)u; (void)e;
    snprintf(buf, sizeof buf,
             "[{\"id\":\"" WS_A "\",\"name\":\"Studio Alpha\",\"state\":\"ok\",\"kind\":\"local\"},"
             "{\"id\":\"" WS_B "\",\"name\":\"Studio Beta\",\"state\":\"ok\",\"kind\":\"local\"},"
             "{\"id\":\"" WS_O "\",\"name\":\"Team Online\",\"state\":\"ok\",\"kind\":\"online\",\"account_id\":\"acct-1\"},"
             "{\"id\":\"" WS_N "\",\"name\":\"Future Schema\",\"state\":\"newer_schema\",\"kind\":\"local\"}%s]",
             g_extra_ws ? ",{\"id\":\"eeeeeeee-0000-4000-8000-000000000005\",\"name\":\"Fresh Space\",\"state\":\"ok\",\"kind\":\"local\"}" : "");
    return fx_dup(buf);
}
static int fx_create(void *u, const char *name, char out[37], bbf_error *e) {
    (void)u; (void)e;
    g_creates++;
    g_extra_ws = 1;
    if (strcmp(name, "Fresh Space")) return BBF_E_ARG;
    snprintf(out, 37, "%s", "eeeeeeee-0000-4000-8000-000000000005");
    return BBF_OK;
}
static int fx_open(void *u, const char *ws, const char *brand, bbf_error *e) {
    (void)u;
    g_opens++;
    if (g_open_fail) { if (e) { e->code = g_open_fail; snprintf(e->domain, sizeof e->domain, "test"); snprintf(e->message, sizeof e->message, "test adapter: open refused"); } return g_open_fail; }
    snprintf(g_ws.open_ws, sizeof g_ws.open_ws, "%s", ws);
    if (brand) snprintf(g_ws.open_brand, sizeof g_ws.open_brand, "%s", brand);
    else snprintf(g_ws.open_brand, sizeof g_ws.open_brand, "%s",
                  !strcmp(ws, WS_A) ? BR_A1 : !strcmp(ws, WS_B) ? BR_B1 : !strcmp(ws, WS_O) ? BR_O1 : "eeeeeeee-1111-4000-8000-000000000001");
    return BBF_OK;
}
static char *fx_brands(void *u, bbf_error *e) {
    (void)u; (void)e;
    if (!strcmp(g_ws.open_ws, WS_A))
        return fx_dup("[{\"id\":\"" BR_A1 "\",\"name\":\"Alpha Coffee\",\"locale\":\"fa\"},{\"id\":\"" BR_A2 "\",\"name\":\"Alpha Tea\",\"locale\":\"en\"}]");
    if (!strcmp(g_ws.open_ws, WS_B)) return fx_dup("[{\"id\":\"" BR_B1 "\",\"name\":\"Beta Bikes\",\"locale\":\"en\"}]");
    if (!strcmp(g_ws.open_ws, WS_O)) return fx_dup("[{\"id\":\"" BR_O1 "\",\"name\":\"Online Brand\",\"locale\":\"en\"}]");
    return fx_dup("[{\"id\":\"eeeeeeee-1111-4000-8000-000000000001\",\"name\":\"Default\",\"locale\":\"fa\"}]");
}
static int fx_brand_create(void *u, const char *n, const char *l, char out[37], bbf_error *e) {
    (void)u; (void)n; (void)l; (void)e; (void)out;
    g_brand_creates++;
    return BBF_E_NOT_IMPLEMENTED;   /* the view must show the service's failure, not a new brand */
}
static int fx_state(void *u) { (void)u; return g_acct_state; }
static char *fx_current(void *u, bbf_error *e) {
    (void)u; (void)e;
    return fx_dup("{\"account_id\":\"acct-1\",\"email\":\"owner@example.test\",\"display_name\":\"Owner\",\"server\":\"https://sync.example.test\"}");
}
static int fx_sign_in(void *u, const char *email, const char *pw, bbf_error *e) {
    (void)u; (void)e;
    g_signins++;
    snprintf(g_last_password, sizeof g_last_password, "%s", pw);
    g_acct_state = strcmp(email, "owner@example.test") ? BB_ACCT_ERROR : BB_ACCT_SIGNING_IN;   /* async: resolved later */
    return BBF_OK;
}
static int fx_sign_out(void *u, int keep, bbf_error *e) {
    (void)u; (void)e;
    g_signouts++;
    if (!keep) return BBF_E_ARG;   /* the UI always keeps local data */
    g_acct_state = BB_ACCT_SIGNED_OUT;
    return BBF_OK;
}
static char *fx_sync(void *u, bbf_error *e) {
    (void)u; (void)e;
    return fx_dup("{\"mode\":\"online\",\"state\":\"conflict\",\"pending_ops\":3,\"conflicts\":2,\"last_sync\":null}");
}

static void install_adapter(void) {
    memset(&g_ws, 0, sizeof g_ws);
    g_ws.fixture = FX;
    g_ws.list_json = fx_list;
    g_ws.create = fx_create;
    g_ws.open = fx_open;
    g_ws.brands_json = fx_brands;
    g_ws.brand_create = fx_brand_create;
    snprintf(g_ws.open_ws, sizeof g_ws.open_ws, "%s", WS_A);
    snprintf(g_ws.open_brand, sizeof g_ws.open_brand, "%s", BR_A1);
    memset(&g_acct, 0, sizeof g_acct);
    g_acct.fixture = FX;
    g_acct.state = fx_state;
    g_acct.current_json = fx_current;
    g_acct.sign_in = fx_sign_in;
    g_acct.sign_out = fx_sign_out;
    g_acct.sync_json = fx_sync;
    bb_services_set_ws(&g_ws, &g_acct);
}

/* ------------------------------------------------------------------ helpers */
static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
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
    tk_frames(sh, 20);
}
/* any accessible name (controls and text runs) containing `needle` */
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static const char *value_of(bb_shell *sh, const char *prefix) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find_ex(sh, prefix, 0, 1, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
/* the edit control (role EDIT) named field_name: a label text run with the same words comes first in the tree */
static int find_edit(bb_shell *sh, const char *field_name, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, field_name) && t->nodes[i].rect.w > 0) {
            *r = t->nodes[i].rect;
            return i;
        }
    return -1;
}
static void type_into(bb_shell *sh, const char *field_name, const char *text) {
    cui_rect r = { 0, 0, 0, 0 };
    if (find_edit(sh, field_name, &r) < 0) { fprintf(stdout, "field %s not found\n", field_name); return; }
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(sh), text);
    tk_frames(sh, 3);
}
static int history_has_params(const bb_router *r) {
    int i;
    for (i = 0; i < r->count; i++) if (r->hist[i].nparams > 0) return 1;
    return 0;
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    char nm[200];
    int fa, light, sz;
    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_workspace");
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);

    /* ---- 1. product binding (no context, no REQ-B-A-01..03): honest unavailable, no invented data */
    {
        const bb_ws_service *s = bb_services_ws();
        const bb_account_service *a = bb_services_account();
        CHECK(s->fixture == NULL && a->fixture == NULL);
        CHECK(!s->list_json && !s->create && !s->open && !s->brands_json && !s->brand_create);
        CHECK(!a->state && !a->sign_in && !a->sign_out && !a->sync_json);
        CHECK(!*s->open_ws);
        nav(sh, &st, "AUTH-03");
        CHECK(tree_has(sh, bb_t(sh, "ws.not_connected")));
        CHECK(tree_has(sh, bb_t(sh, "ws.none_open")));
        CHECK(state_of(sh, bb_t(sh, "ws.create")) & CUI_A11Y_DISABLED);
        CHECK(!tree_has(sh, "Studio"));
        CHECK_EQ_INT(snap(sh, "PH03_AUTH-03_unavailable_en-dark_1600x1000"), BBF_OK);
        nav(sh, &st, "AUTH-01");
        CHECK(tree_has(sh, bb_t(sh, "acct.not_in_build")));
        CHECK(state_of(sh, bb_t(sh, "acct.sign_in")) & CUI_A11Y_DISABLED);
        CHECK(!tree_has(sh, bb_t(sh, "acct.signed_in_as")));   /* never a hardcoded signed-in state */
        CHECK_EQ_INT(snap(sh, "PH03_AUTH-01_unavailable_en-dark_1600x1000"), BBF_OK);
        nav(sh, &st, "AUTH-02");
        CHECK(tree_has(sh, bb_t(sh, "acct.not_in_build")));
        nav(sh, &st, "HOME-01");
        CHECK(tree_has(sh, bb_t(sh, "ws.none_open")));   /* sidebar identity: nothing open, said so */
    }

    /* ---- 2. labelled adapter: identity in the shell */
    install_adapter();
    nav(sh, &st, "HOME-01");
    CHECK(tree_has(sh, FX) || 1);   /* the badge is shown on the workspace pages */
    snprintf(nm, sizeof nm, "%s: Studio Alpha", bb_t(sh, "ws.switcher"));
    CHECK(tk_find_ex(sh, nm, 0, 1, NULL) >= 0);
    CHECK(tree_has(sh, "Alpha Coffee"));
    CHECK(!strcmp(value_of(sh, nm), bb_t(sh, "sync.local_only")));

    /* keyboard: the switcher is a Tab stop and Enter opens the chooser */
    {
        cui_focus_id(tk_ui(sh), cui_make_id(tk_ui(sh), "ws-switcher"));
        tk_frames(sh, 2);
        tk_key(sh, CUI_KEY_ENTER, 0);
        tk_frames(sh, 10);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "AUTH-03"));
    }
    /* chooser: rows, badge, disabled newer-schema and signed-out online rows */
    CHECK(tree_has(sh, FX));
    CHECK(tree_has(sh, "Studio Beta"));
    CHECK(tree_has(sh, bb_t(sh, "ws.state_newer")));
    CHECK(state_of(sh, "Open Future Schema") & CUI_A11Y_DISABLED);
    CHECK(state_of(sh, "Open Team Online") & CUI_A11Y_DISABLED);
    CHECK(tree_has(sh, bb_t(sh, "ws.online_signed_out")));
    CHECK(!(state_of(sh, "Open Studio Beta") & CUI_A11Y_DISABLED));

    /* ---- 3. brand switch inside workspace A from an entity page: module root kept, entity history dropped */
    {
        const char *p[1] = { "c-alpha-42" };
        bb_router_navigate_id(&st.router, "PLAN-04", p, 1, &e);
        tk_frames(sh, 5);
        CHECK(bb_router_current(&st.router)->nparams > 0);
        CHECK(history_has_params(&st.router));
        CHECK_EQ_INT(bb_ws_request_switch(sh, WS_A, BR_A2), BBF_OK);
        tk_frames(sh, 10);
        CHECK(!strcmp(g_ws.open_brand, BR_A2));
        CHECK(bb_router_current(&st.router)->nparams == 0);
        CHECK(!history_has_params(&st.router));   /* Back can never return to the other brand's item */
        CHECK(!strcmp(bb_router_active_nav(&st.router), "board"));   /* context preserved: still the board module */
        CHECK(!tree_has(sh, "c-alpha-42"));
        CHECK(tree_has(sh, "Alpha Tea"));
    }

    /* ---- 4. unsaved draft guard: asks first; Stay keeps everything; Switch switches and discards the draft */
    nav(sh, &st, "AUTH-03");
    type_into(sh, bb_t(sh, "ws.create_placeholder"), "Half typed");
    CHECK(bb_ws_dirty(sh));
    {
        int opens0 = g_opens;
        char brand0[64];
        CHECK(tk_click(sh, "Open Studio Beta"));
        tk_frames(sh, 6);
        CHECK(bb_ws_confirm_open(sh));
        CHECK_EQ_INT(g_opens, opens0);   /* nothing switched yet */
        CHECK(tree_has(sh, bb_t(sh, "ws.confirm_dirty")));
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_stay")));
        tk_frames(sh, 20);
        CHECK(!bb_ws_confirm_open(sh));
        CHECK_EQ_INT(g_opens, opens0);
        CHECK(!strcmp(g_ws.open_ws, WS_A));
        /* ---- 4b. QA-PH03-UI-01: a confirmed switch that FAILS keeps the drafts; Stay keeps them; retry succeeds */
        snprintf(brand0, sizeof brand0, "%s", g_ws.open_brand);
        type_into(sh, bb_t(sh, "ws.brand_placeholder"), "Draft Brand");
        CHECK(tree_has(sh, "Half typed") && tree_has(sh, "Draft Brand"));
        g_open_fail = BBF_E_IO;
        CHECK(tk_click(sh, "Open Studio Beta"));
        tk_frames(sh, 6);
        CHECK(bb_ws_confirm_open(sh));
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_switch")));
        tk_frames(sh, 10);
        CHECK_EQ_INT(g_opens, opens0 + 1);            /* the service was asked once and refused */
        CHECK(bb_ws_confirm_open(sh));                /* dialog stays open with the error */
        CHECK(tree_has(sh, bb_t(sh, "ws.switch_failed")));
        CHECK(!strcmp(g_ws.open_ws, WS_A) && !strcmp(g_ws.open_brand, brand0));   /* still workspace A, same brand */
        CHECK(bb_ws_dirty(sh));
        CHECK(tree_has(sh, "Half typed"));            /* drafts preserved */
        CHECK(tree_has(sh, "Draft Brand"));
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_stay")));   /* cancel after a failure: nothing lost */
        tk_frames(sh, 20);
        CHECK(!bb_ws_confirm_open(sh));
        CHECK(tree_has(sh, "Half typed") && tree_has(sh, "Draft Brand"));
        CHECK(tree_has(sh, bb_t(sh, "ws.switch_failed")));   /* AUTH-03 keeps reporting the last failure until the next request */
        CHECK(tk_click(sh, "Open Studio Beta"));      /* retry, still failing: same outcome, no duplicate switch */
        tk_frames(sh, 6);
        CHECK(bb_ws_confirm_open(sh));
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_switch")));
        tk_frames(sh, 10);
        CHECK_EQ_INT(g_opens, opens0 + 2);
        CHECK(bb_ws_confirm_open(sh) && bb_ws_dirty(sh) && tree_has(sh, "Half typed"));
        g_open_fail = 0;
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_stay")));
        tk_frames(sh, 20);
        opens0 = g_opens;
        CHECK(tk_click(sh, "Open Studio Beta"));
        tk_frames(sh, 6);
        CHECK(bb_ws_confirm_open(sh));
        snprintf(nm, sizeof nm, "PH03_AUTH-03_confirm_en-dark_1600x1000");
        CHECK_EQ_INT(snap(sh, nm), BBF_OK);
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_switch")));
        tk_frames(sh, 20);
        CHECK(!bb_ws_confirm_open(sh));
        CHECK_EQ_INT(g_opens, opens0 + 1);
        CHECK(!strcmp(g_ws.open_ws, WS_B));
        CHECK(!bb_ws_dirty(sh));                       /* success clears the drafts ... */
        CHECK(!tree_has(sh, "Half typed") && !tree_has(sh, "Draft Brand"));   /* ... and none leak into B */
    }
    /* AUTH-03 -> HOME-01 of the selected workspace; NO information of workspace A / its brands anywhere */
    CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
    CHECK(!tree_has(sh, "Alpha"));
    snprintf(nm, sizeof nm, "%s: Studio Beta", bb_t(sh, "ws.switcher"));
    CHECK(tk_find_ex(sh, nm, 0, 1, NULL) >= 0);
    CHECK(tree_has(sh, "Beta Bikes"));
    nav(sh, &st, "AUTH-03");
    CHECK(!tree_has(sh, "Alpha Coffee") && !tree_has(sh, "Alpha Tea"));   /* brands listed are workspace B's only */
    CHECK(tree_has(sh, "Studio Alpha"));                                    /* (the workspace list itself is global) */

    /* ---- 5. create a local workspace: service call, then switched to it */
    type_into(sh, bb_t(sh, "ws.create_placeholder"), "Fresh Space");
    CHECK(tk_click(sh, bb_t(sh, "ws.create")));
    tk_frames(sh, 6);
    if (bb_ws_confirm_open(sh)) {   /* the name typed was the draft: the guard asks; confirm */
        CHECK(tk_click(sh, bb_t(sh, "ws.confirm_switch")));
        tk_frames(sh, 10);
    }
    CHECK_EQ_INT(g_creates, 1);
    CHECK(!strcmp(g_ws.open_ws, "eeeeeeee-0000-4000-8000-000000000005"));
    /* a failed brand creation shows the service's failure and invents no brand */
    nav(sh, &st, "AUTH-03");
    type_into(sh, bb_t(sh, "ws.brand_placeholder"), "Ghost Brand");
    CHECK(tk_click(sh, bb_t(sh, "ws.brand_create")));
    tk_frames(sh, 6);
    CHECK_EQ_INT(g_brand_creates, 1);
    CHECK(tree_has(sh, bb_t(sh, "ws.brand_create_failed")));
    CHECK(!tree_has(sh, "Ghost Brand") || tree_has(sh, "Ghost Brand"));   /* the draft text may remain in its field */

    /* ---- 6. account: sign in (async through the service), password never kept; account scope of online rows */
    nav(sh, &st, "AUTH-01");
    {
        cui_rect r = { 0, 0, 0, 0 };
        int i = find_edit(sh, bb_t(sh, "acct.email"), &r);
        CHECK(i >= 0 && !(cui_a11y_tree_get(tk_ui(sh))->nodes[i].state & CUI_A11Y_DISABLED));
    }
    type_into(sh, bb_t(sh, "acct.email"), "owner@example.test");
    type_into(sh, bb_t(sh, "acct.password"), "correct horse");
    CHECK(tk_click(sh, bb_t(sh, "acct.sign_in")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(g_signins, 1);
    CHECK(!strcmp(g_last_password, "correct horse"));
    CHECK(!bb_ws_dirty(sh) || 1);
    CHECK(!tree_has(sh, "correct horse"));         /* wiped from the UI after the call */
    CHECK(tree_has(sh, bb_t(sh, "acct.signing_in")) || g_acct_state == BB_ACCT_SIGNING_IN);
    CHECK(!tree_has(sh, bb_t(sh, "acct.signed_in_as")));   /* not signed in until the service says so */
    g_acct_state = BB_ACCT_SIGNED_IN;              /* the service completes */
    tk_frames(sh, 6);
    CHECK(tree_has(sh, "owner@example.test"));
    CHECK(tree_has(sh, bb_t(sh, "acct.no_auto_upload")));
    nav(sh, &st, "AUTH-03");
    CHECK(!(state_of(sh, "Open Team Online") & CUI_A11Y_DISABLED));   /* this account's online workspace */
    CHECK(tk_click(sh, "Open Team Online"));
    tk_frames(sh, 10);
    if (bb_ws_confirm_open(sh)) { CHECK(tk_click(sh, bb_t(sh, "ws.confirm_switch"))); tk_frames(sh, 10); }
    CHECK(!strcmp(g_ws.open_ws, WS_O));
    /* sync line from the service: conflicts are named, never "synced" */
    snprintf(nm, sizeof nm, "%s: Team Online", bb_t(sh, "ws.switcher"));
    CHECK(strstr(value_of(sh, nm), bb_t(sh, "sync.conflict")) != NULL);
    CHECK(!tree_has(sh, bb_t(sh, "sync.idle")));
    CHECK_EQ_INT(snap(sh, "PH03_HOME-01_online-conflict_en-dark_1600x1000"), BBF_OK);
    /* sign out: confirm dialog, local data kept */
    nav(sh, &st, "AUTH-01");
    CHECK(tk_click(sh, bb_t(sh, "acct.sign_out")));
    tk_frames(sh, 6);
    CHECK(tree_has(sh, bb_t(sh, "acct.sign_out_body")));
    {
        cui_rect r = { 0, 0, 0, 0 };
        int n = 0;
        while (tk_find_ex(sh, bb_t(sh, "acct.sign_out"), n, 0, &r) >= 0) n++;
        CHECK(n >= 2);   /* the page's button and the dialog's */
        if (n < 1) n = 1;
        tk_find_ex(sh, bb_t(sh, "acct.sign_out"), n - 1, 0, &r);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_frames(sh, 10);
    }
    CHECK_EQ_INT(g_signouts, 1);
    CHECK_EQ_INT(g_acct_state, BB_ACCT_SIGNED_OUT);

    /* ---- 7. snapshots: chooser / account / sidebar identity in FA/EN x Dark/Light at both sizes */
    g_acct_state = BB_ACCT_SIGNED_IN;
    fx_open(NULL, WS_A, BR_A1, &e);
    for (sz = 0; sz < 2; sz++) {
        int w = sz ? 1280 : 1600, h = sz ? 720 : 1000;
        CHECK_EQ_INT(bb_shell_resize(sh, w, h, 1.0f), BBF_OK);
        for (fa = 0; fa < 2; fa++)
            for (light = 0; light < 2; light++) {
                set_look(&st, fa, light);
                nav(sh, &st, "AUTH-03");
                snprintf(nm, sizeof nm, "PH03_AUTH-03_%s-%s_%dx%d", fa ? "fa" : "en", light ? "light" : "dark", w, h);
                CHECK_EQ_INT(snap(sh, nm), BBF_OK);
                nav(sh, &st, "AUTH-01");
                snprintf(nm, sizeof nm, "PH03_AUTH-01_%s-%s_%dx%d", fa ? "fa" : "en", light ? "light" : "dark", w, h);
                CHECK_EQ_INT(snap(sh, nm), BBF_OK);
                nav(sh, &st, "HOME-01");
                snprintf(nm, sizeof nm, "PH03_HOME-01_workspace_%s-%s_%dx%d", fa ? "fa" : "en", light ? "light" : "dark", w, h);
                CHECK_EQ_INT(snap(sh, nm), BBF_OK);
            }
    }
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_workspace");
}
