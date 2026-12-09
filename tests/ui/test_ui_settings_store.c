/* B-UI: UI settings persistence through C's REAL bbf_settings store (owner: B-UI). Portable.
 * The production path (bb_ui_state.c -> bbf_settings_*) with no test seam: the store this binary is linked with
 * decides what is checked.
 *  - Stub store (G0 seed, integration tree until C's PR #15 lands): bbf_settings_open refuses with
 *    BBF_E_NOT_IMPLEMENTED; the UI must say "unavailable" (settings_status != OK, no recovery notice, no ui.* write
 *    reported as saved). Prints "settings_store=stub".
 *  - Real store (C implementation present): first run (fell_back 1, no notice), appearance + every reviewed ui.* key
 *    written through the UI, store closed and reopened, a new UI state reads back exactly what was saved
 *    (locale, mode, digits, calendar, reduce motion, sidebar, route). Prints "settings_store=real". */
#include "bb_ui_state.h"
#include "bbf/bbf_activation.h"   /* bbf_process_id */
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    char root[1024];
    bbf_error e;
    bbf_settings *s;
    bbf_ui_services svc;
    bb_ui_state st;
    snprintf(root, sizeof root, "%s/ui-settings-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
    bbf_rmtree(root);
    CHECK_EQ_INT(bbf_mkdirs(root), BBF_OK);
    memset(&e, 0, sizeof e);
    s = bbf_settings_open(root, &e);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    if (!s) {
        fprintf(stdout, "settings_store=stub (bbf_settings_open: %s)\n", bbf_status_name(e.code));
        CHECK_EQ_INT(e.code, BBF_E_NOT_IMPLEMENTED);
        bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);      /* the composition root passes NULL then */
        CHECK(st.settings_status != BBF_OK);
        CHECK(!bb_ui_state_recovery_notice(&st));
        CHECK(bb_ui_state_save_ui(&st, "ui.digits") != BBF_OK);   /* never reported as saved */
        bbf_rmtree(root);
        return CHECK_DONE("test_ui_settings_store");
    }
    fprintf(stdout, "settings_store=real\n");
    svc.settings = s;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.settings_status, BBF_OK);
    CHECK_EQ_INT(st.settings_fell_back, 1);                 /* first run: defaults, no notice */
    CHECK(!bb_ui_state_recovery_notice(&st));
    CHECK_EQ_INT(bb_ui_state_set_locale(&st, BBF_LOCALE_FA), BBF_OK);
    bb_theme_set_mode(&st.theme, BBF_THEME_LIGHT);
    CHECK_EQ_INT(bb_ui_state_apply_theme(&st, NULL), BBF_OK);
    CHECK_EQ_INT(st.settings_status, BBF_OK);
    st.digits = BB_DIGITS_LATIN;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.digits"), BBF_OK);
    st.calendar_jalali = 0;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.calendar"), BBF_OK);
    st.reduce_motion = 1;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.reduce_motion"), BBF_OK);
    st.sidebar_collapsed = 1;
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.sidebar_collapsed"), BBF_OK);
    CHECK_EQ_INT(bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e), BBF_OK);
    CHECK_EQ_INT(bb_ui_state_save_ui(&st, "ui.route"), BBF_OK);
    bbf_settings_close(s);

    s = bbf_settings_open(root, &e);                        /* a new session reads what the last one saved */
    CHECK(s != NULL);
    if (s) {
        svc.settings = s;
        bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
        CHECK_EQ_INT(st.settings_status, BBF_OK);
        CHECK_EQ_INT(st.settings_fell_back, 0);
        CHECK_EQ_INT(st.locale, BBF_LOCALE_FA);
        CHECK_EQ_INT(st.theme.mode, BBF_THEME_LIGHT);
        CHECK_EQ_INT(st.digits, BB_DIGITS_LATIN);
        CHECK_EQ_INT(st.calendar_jalali, 0);
        CHECK_EQ_INT(st.reduce_motion, 1);
        CHECK_EQ_INT(st.reduce_motion_follow_os, 0);
        CHECK_EQ_INT(st.sidebar_collapsed, 1);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "SET-01"));
        CHECK_EQ_INT(st.ui_keys_repaired, 0);
        bbf_settings_close(s);
    }
    bbf_rmtree(root);
    return CHECK_DONE("test_ui_settings_store");
}
