/* B-UI: UI settings persistence (REQ-5 schema as reviewed by A) and the recovery notice rule (fell_back == 2 only).
 * Owner: B-UI. C's store is not integrated yet, so this test installs an in-memory store through the documented test
 * seam (bb_ui_state_set_store); the production build always uses bbf_settings_*. This checks B's side of the
 * contract (what B reads, validates, writes and shows); it is not evidence that C persists anything. */
#include "bb_ui_state.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>

#define MAXK 16
static struct mem {
    int app_status, fell_back, have_app, writes_app, writes_keys;
    bbf_appearance app;
    char k[MAXK][40], v[MAXK][220];
    int n;
} M;
static int dummy_handle;

static int m_get_app(void *s, bbf_appearance *a, int *fb, bbf_error *e) {
    (void)s; (void)e;
    if (M.app_status != BBF_OK) return M.app_status;
    if (M.have_app) *a = M.app;
    if (fb) *fb = M.fell_back;
    return BBF_OK;
}
static int m_set_app(void *s, const bbf_appearance *a, bbf_error *e) {
    (void)s; (void)e;
    if (M.app_status != BBF_OK) return M.app_status;
    M.app = *a; M.have_app = 1; M.writes_app++;
    return BBF_OK;
}
static char *m_get(void *s, const char *key, const char *def) {
    int i;
    const char *v = def;
    char *out;
    (void)s;
    for (i = 0; i < M.n; i++) if (!strcmp(M.k[i], key)) v = M.v[i];
    out = (char *)malloc(strlen(v) + 1);
    if (out) strcpy(out, v);
    return out;
}
static int m_set(void *s, const char *key, const char *value, bbf_error *e) {
    int i;
    (void)s; (void)e;
    M.writes_keys++;
    for (i = 0; i < M.n; i++) if (!strcmp(M.k[i], key)) { strcpy(M.v[i], value); return BBF_OK; }
    strcpy(M.k[M.n], key); strcpy(M.v[M.n], value); M.n++;
    return BBF_OK;
}
static void m_free(char *p) { free(p); }
static const bb_settings_store mem_store = { m_get_app, m_set_app, m_get, m_set, m_free };

static const char *val(const char *key) {
    int i;
    for (i = 0; i < M.n; i++) if (!strcmp(M.k[i], key)) return M.v[i];
    return NULL;
}
static void put(const char *key, const char *value) { m_set(NULL, key, value, NULL); M.writes_keys--; }

static void start(bb_ui_state *st, int fell_back, int locale) {
    bbf_ui_services svc;
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.settings = (bbf_settings *)(void *)&dummy_handle;   /* opaque token; only the test store sees it */
    M.fell_back = fell_back;
    bb_ui_state_init(st, &svc, locale);
}

int main(void) {
    bb_ui_state st;
    bbf_ui_services none;
    bb_ui_state_set_store(&mem_store);

    /* 1. first run (fell_back 1): defaults, no notice, nothing written by reading */
    memset(&M, 0, sizeof M);
    start(&st, 1, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.settings_status, BBF_OK);
    CHECK_EQ_INT(st.settings_fell_back, 1);
    CHECK(!bb_ui_state_recovery_notice(&st));
    CHECK_EQ_INT(st.digits, BB_DIGITS_FOLLOW);
    CHECK_EQ_INT(st.calendar_jalali, 0);
    CHECK_EQ_INT(st.sidebar_collapsed, 0);
    CHECK_EQ_INT(st.reduce_motion_follow_os, 1);
    CHECK(!strcmp(bb_router_current(&st.router)->path, "home"));
    CHECK_EQ_INT(M.writes_app + M.writes_keys, 0);

    /* 2. corrupt-file recovery (fell_back 2): notice until dismissed or an explicit save */
    memset(&M, 0, sizeof M);
    start(&st, 2, BBF_LOCALE_EN);
    CHECK(bb_ui_state_recovery_notice(&st));
    st.recovery_dismissed = 1;
    CHECK(!bb_ui_state_recovery_notice(&st));
    start(&st, 2, BBF_LOCALE_EN);
    CHECK(bb_ui_state_recovery_notice(&st));
    CHECK_EQ_INT(M.writes_app, 0);                      /* reading never rewrites the user's file */
    CHECK_EQ_INT(bb_ui_state_apply_theme(&st, NULL), BBF_OK);
    CHECK_EQ_INT(M.writes_app, 1);
    CHECK(!bb_ui_state_recovery_notice(&st));

    /* 3. saved state (fell_back 0): appearance locale + every ui.* key restored */
    memset(&M, 0, sizeof M);
    BBF_STRUCT_INIT_HEADER(M.app, bbf_appearance, 1);
    M.app.mode = BBF_THEME_LIGHT;
    M.app.locale = BBF_LOCALE_FA;
    M.have_app = 1;
    put("ui.digits", "latin");
    put("ui.calendar", "gregorian");
    put("ui.reduce_motion", "1");
    put("ui.sidebar_collapsed", "1");
    put("ui.route", "bb-route/1|en|settings/general");
    start(&st, 0, BBF_LOCALE_EN);
    CHECK(!bb_ui_state_recovery_notice(&st));
    CHECK_EQ_INT(st.locale, BBF_LOCALE_FA);
    CHECK_EQ_INT(st.router.locale, BBF_LOCALE_FA);     /* appearance locale wins over the route's */
    CHECK_EQ_INT(st.digits, BB_DIGITS_LATIN);
    CHECK_EQ_INT(st.calendar_jalali, 0);                /* explicit Gregorian kept in Persian */
    CHECK_EQ_INT(st.reduce_motion, 1);
    CHECK_EQ_INT(st.reduce_motion_follow_os, 0);
    CHECK_EQ_INT(st.sidebar_collapsed, 1);
    CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "SET-01"));
    CHECK_EQ_INT(st.ui_keys_repaired, 0);

    /* 4. unknown values -> defaults in memory, counted, not rewritten */
    memset(&M, 0, sizeof M);
    put("ui.digits", "roman");
    put("ui.calendar", "lunar");
    put("ui.reduce_motion", "yes");
    put("ui.sidebar_collapsed", "2");
    put("ui.route", "bb-route/1|en|director/d1/script");   /* exists, NOT_IMPLEMENTED: never restored */
    start(&st, 0, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.digits, BB_DIGITS_FOLLOW);
    CHECK_EQ_INT(st.calendar_jalali, 0);
    CHECK_EQ_INT(st.reduce_motion_follow_os, 1);
    CHECK_EQ_INT(st.sidebar_collapsed, 0);
    CHECK(!strcmp(bb_router_current(&st.router)->path, "home"));
    CHECK_EQ_INT(st.ui_keys_repaired, 5);
    CHECK_EQ_INT(M.writes_keys, 0);
    CHECK(!strcmp(val("ui.digits"), "roman"));

    /* 5. writes: exact values, route only when it changed */
    st.digits = BB_DIGITS_PERSIAN;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.digits"), BBF_OK);
    CHECK(!strcmp(val("ui.digits"), "persian"));
    st.calendar_jalali = 1;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.calendar"), BBF_OK);
    CHECK(!strcmp(val("ui.calendar"), "jalali"));
    st.reduce_motion = 0;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.reduce_motion"), BBF_OK);
    CHECK(!strcmp(val("ui.reduce_motion"), "0"));
    CHECK_EQ_INT(st.reduce_motion_follow_os, 0);
    st.sidebar_collapsed = 1;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.sidebar_collapsed"), BBF_OK);
    CHECK(!strcmp(val("ui.sidebar_collapsed"), "1"));
    {
        bbf_error e;
        int w;
        bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e);
        CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.route"), BBF_OK);
        CHECK(!strcmp(val("ui.route"), "bb-route/1|en|/settings/general"));
        w = M.writes_keys;
        CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.route"), BBF_OK);   /* unchanged: no write */
        CHECK_EQ_INT(M.writes_keys, w);
        CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.secret"), BBF_E_ARG);
    }

    /* 6. C's stub (NOT_IMPLEMENTED): no notice, no writes, the UI keeps saying changes are not persisted */
    memset(&M, 0, sizeof M);
    M.app_status = BBF_E_NOT_IMPLEMENTED;
    start(&st, 2, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.settings_status, BBF_E_NOT_IMPLEMENTED);
    CHECK(!bb_ui_state_recovery_notice(&st));
    CHECK(bb_ui_state_save_ui(&st, "ui.digits") != BBF_OK);
    CHECK_EQ_INT(M.writes_keys, 0);

    /* 7. no store wired at all */
    memset(&none, 0, sizeof none);
    bb_ui_state_init(&st, &none, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.settings_status, BBF_E_UNAVAILABLE);
    CHECK(bb_ui_state_save_ui(&st, "ui.digits") != BBF_OK);
    CHECK(!bb_ui_state_recovery_notice(&st));

    bb_ui_state_set_store(NULL);
    return CHECK_DONE("test_ui_settings");
}
