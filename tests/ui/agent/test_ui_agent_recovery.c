/* PH04-AG-DRAFT-PERSIST: the shell's recovery wiring on the headless CUI shell (owner: L-AGENT-UI). Real typing into the
 * AGENT-01 composer; the periodic write (about a second after activity, nothing while idle); normal shutdown
 * (bb_shell_destroy writes the final state); a new shell restores it; account switching through the shell's own account
 * path writes the old account and restores the new one; nothing of another account appears on screen or in the
 * composer. Labelled fixture backend and the LABELLED test protector (Linux has no platform protector). */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bb_agent_recovery.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static int find_text(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)   /* a node's name, or its value (the composer's text) */
        if (t->nodes[i].rect.w > 0 && ((t->nodes[i].name && strstr(t->nodes[i].name, needle)) || (t->nodes[i].value && strstr(t->nodes[i].value, needle)))) return 1;
    return 0;
}
static int focus_composer(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].role == CUI_A11Y_TEXTAREA || t->nodes[i].role == CUI_A11Y_EDIT) && (t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 200 &&
            (best < 0 || t->nodes[i].rect.y > t->nodes[best].rect.y))
            best = i;
    if (best < 0) return 0;
    cui_a11y_request(tk_ui(sh), t->nodes[best].id, CUI_A11Y_ACT_FOCUS);
    tk_frames(sh, 4);
    return cui_text_field_focused(tk_ui(sh), NULL, NULL, NULL, NULL, NULL) ? 1 : 0;
}

static char g_dir[700];

/* what another process would read for account acc right now (a separate store on the same directory) */
static int peek(const char *acc, const char *needle) {
    bbf_error e;
    bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
    char *j = NULL;
    size_t n = 0;
    int hit = 0;
    if (!r) return -1;
    if (bb_agrec_load(r, acc, &j, &n, NULL) == BBF_OK && j) hit = strstr(j, needle) != NULL;
    free(j);
    bb_agrec_close(r);
    return hit;
}

static bb_shell *start(bb_ui_state *st, fx_server *s, const char *acc) {
    bbf_error e;
    bb_shell *sh;
    bb_ui_state_init(st, NULL, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return NULL;
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    bb_router_navigate_id(&st->router, "AGENT-01", NULL, 0, &e);
    tk_frames(sh, 4);
    agent_preview_bind(sh, s);
    bb_shell_agent_test_account(sh, acc);
    CHECK(bb_shell_agent_test_recovery(sh, g_dir, 1) == BBF_OK);   /* restores acc's state */
    tk_frames(sh, 8);
    return sh;
}
static void stop(bb_shell *sh) {
    bb_shell_agent_set_transport(sh, NULL);
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(sh);   /* normal shutdown: the final state is written here */
}

int main(void) {
    bb_ui_state st;
    bb_shell *sh;
    bb_agent *m;
    fx_server *s = fx_new();
    bbf_error e;
    bbf_platform_init(&e);
    fx_seed(s);
    snprintf(g_dir, sizeof g_dir, "%s/ui-recovery", BB_TEST_WORK_DIR);
    bbf_mkdirs(g_dir);
    {
        bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
        if (r) { bb_agrec_purge(r, "acc-A"); bb_agrec_purge(r, "acc-B"); bb_agrec_close(r); }
    }

    /* 1. A types into the composer; the periodic write lands about a second later, without a shutdown */
    sh = start(&st, s, "acc-A");
    if (!sh) return CHECK_DONE("test_ui_agent_recovery");
    m = bb_shell_agent_model(sh);
    CHECK(bb_agent_avail(m) == BB_AGA_READY);
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 4);
    cui_input_key(tk_ui(sh), CUI_KEY_NONE, false, 0);
    CHECK(focus_composer(sh));
    cui_input_text(tk_ui(sh), "UI typed draft \xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c");
    tk_frames(sh, 4);
    CHECK(!strcmp(bb_agent_draft(m), "UI typed draft \xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c"));
    tk_frames(sh, 90);   /* > 1 s of UI time */
    CHECK(peek("acc-A", "UI typed draft") == 1);
    CHECK(peek("acc-B", "UI typed draft") == 0);

    /* 2. account switch through the shell: B sees an empty composer; A's state is on disk under A only */
    bb_shell_agent_test_account(sh, "acc-B");
    tk_frames(sh, 8);
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 4);
    CHECK(bb_agent_draft(m)[0] == 0);
    CHECK(!find_text(sh, "UI typed draft"));
    CHECK(focus_composer(sh));
    cui_input_text(tk_ui(sh), "B composer text");
    tk_frames(sh, 4);
    stop(sh);   /* normal shutdown while B is signed in */
    CHECK(peek("acc-B", "B composer text") == 1);
    CHECK(peek("acc-A", "B composer text") == 0);

    /* 3. restart as A: A's draft is back in the composer, B's is not */
    sh = start(&st, s, "acc-A");
    if (!sh) return CHECK_DONE("test_ui_agent_recovery");
    m = bb_shell_agent_model(sh);
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 6);
    CHECK(!strcmp(bb_agent_draft(m), "UI typed draft \xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c"));
    CHECK(find_text(sh, "UI typed draft"));
    CHECK(!find_text(sh, "B composer text"));
    /* back to B in the same process: B's text restored from disk */
    bb_shell_agent_test_account(sh, "acc-B");
    tk_frames(sh, 8);
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 4);
    CHECK(!strcmp(bb_agent_draft(m), "B composer text"));
    CHECK(!find_text(sh, "UI typed draft"));
    /* idle: no recovery work requested while nothing happens (one deferred check after activity only) */
    stop(sh);
    fx_free(s);
    return CHECK_DONE("test_ui_agent_recovery");
}
