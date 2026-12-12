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

/* what another process could read for account acc right now (a separate store on the same directory): -2 when the
 * account is owned (I02 single writer: a second reader gets nothing) */
static int peek(const char *acc, const char *needle) {
    bbf_error e;
    bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
    char *j = NULL;
    size_t n = 0;
    int hit = 0;
    if (!r) return -1;
    if (bb_agrec_acquire(r, acc) == BBF_E_BUSY) { bb_agrec_close(r); return -2; }
    if (bb_agrec_load(r, acc, &j, &n, NULL) == BBF_OK && j) hit = strstr(j, needle) != NULL;
    free(j);
    bb_agrec_close(r);
    return hit;
}

static char *raw_file(const char *acc) {
    bbf_error e;
    bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
    char path[1100], *d = NULL;
    size_t n = 0;
    if (!r) return NULL;
    bb_agrec_path(r, acc, path, sizeof path);
    bb_agrec_close(r);
    if (bbf_read_file(path, &d, &n) != BBF_OK) return NULL;
    return d;
}
static int press_named(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && !strcmp(t->nodes[i].name, name)) {
            cui_a11y_request(tk_ui(sh), t->nodes[i].id, CUI_A11Y_ACT_INVOKE);
            tk_frames(sh, 4);
            return 1;
        }
    return 0;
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
        if (r) {
            if (bb_agrec_acquire(r, "acc-A") == BBF_OK) bb_agrec_purge(r, "acc-A");
            if (bb_agrec_acquire(r, "acc-B") == BBF_OK) bb_agrec_purge(r, "acc-B");
            if (bb_agrec_acquire(r, "acc-C") == BBF_OK) bb_agrec_purge(r, "acc-C");
            bb_agrec_close(r);
        }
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
    {
        char *before = raw_file("acc-A"), *after;
        tk_frames(sh, 90);   /* > 1 s of UI time */
        after = raw_file("acc-A");
        CHECK(after != NULL && (!before || strcmp(before, after)));   /* written without a shutdown */
        bbf_free(before);
        bbf_free(after);
    }
    CHECK(peek("acc-A", "UI typed draft") == -2);   /* owned by this window: no second reader or writer */
    CHECK(bb_shell_agent_test_recovery_reason(sh) == 0);
    CHECK(!find_text(sh, "Draft recovery is unavailable"));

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
    stop(sh);   /* normal shutdown while B is signed in: ownership released */
    CHECK(peek("acc-B", "B composer text") == 1);
    CHECK(peek("acc-A", "B composer text") == 0);
    CHECK(peek("acc-A", "UI typed draft") == 1);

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
    /* 4. I02: another window owns acc-C: recovery unavailable is shown persistently (EN, FA), nothing is sent, the
     * text stays; once the other window ends, Retry makes it available and the send goes out once */
    {
        bbf_error e2;
        bb_agrec *other = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e2);
        int sends0;
        CHECK(other && bb_agrec_acquire(other, "acc-C") == BBF_OK);
        bb_shell_agent_test_account(sh, "acc-C");
        tk_frames(sh, 8);
        CHECK(bb_shell_agent_test_recovery_reason(sh) == 2);   /* BB_AGRS_BUSY */
        CHECK(bb_agent_select(m, bb_agent_conv(m, 0)->id) == BBF_OK);
        tk_frames(sh, 8);
        CHECK(find_text(sh, "Draft recovery is unavailable on this device"));
        CHECK(find_text(sh, "Another Blueberry window is using this account"));
        sends0 = fx_get_stats(s)->sends;
        CHECK(focus_composer(sh));
        cui_input_text(tk_ui(sh), "C must wait");
        tk_frames(sh, 4);
        CHECK(bb_agent_send(m, bb_agent_draft(m), NULL) == BBF_E_UNAVAILABLE);
        tk_frames(sh, 6);
        CHECK(fx_get_stats(s)->sends == sends0);                 /* zero POSTs */
        CHECK(!strcmp(bb_agent_draft(m), "C must wait"));       /* the text stays in the composer */
        CHECK(find_text(sh, "Not sent: this message could not be saved"));
        bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
        tk_frames(sh, 8);
        CHECK(find_text(sh, "\xD8\xA8\xD8\xA7\xD8\xB2\xDB\x8C\xD8\xA7\xD8\xA8\xDB\x8C \xD9\xBE\xDB\x8C\xD8\xB4"));   /* FA banner */
        bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
        tk_frames(sh, 8);
        CHECK(press_named(sh, "Try again"));
        CHECK(bb_shell_agent_test_recovery_reason(sh) == 2);     /* still owned elsewhere */
        bb_agrec_close(other);                                   /* the other window ends */
        CHECK(press_named(sh, "Try again"));
        CHECK(bb_shell_agent_test_recovery_reason(sh) == 0);
        CHECK(!find_text(sh, "Draft recovery is unavailable"));
        fx_set_script(s, FX_SCRIPT_SHORT);
        CHECK(bb_agent_send(m, bb_agent_draft(m), NULL) == BBF_OK);
        { int i; for (i = 0; i < 300 && bb_agent_busy(m); i++) { fx_advance(s, 1); tk_frames(sh, 2); } }
        CHECK(fx_get_stats(s)->sends == sends0 + 1);
    }
    /* idle: no recovery work requested while nothing happens (one deferred check after activity only) */
    stop(sh);
    fx_free(s);
    return CHECK_DONE("test_ui_agent_recovery");
}
