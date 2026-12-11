/* PH04-AB-QA05 (owner: E-QA). Targeted R03 account-isolation cases the author regressions do not close:
 *  P1 send in flight at an account switch: B never sees it; back in A it is reconciled, never re-sent
 *  P2 edit in flight at an account switch: B not busy and sees nothing; back in A reconciled, sent once
 *  P3 uncertain create (reply lost) under A, then B creates in the same scope: B never replays A's identity;
 *     back in A the replay reuses A's identity (no second conversation)
 *  P4 successful create answering after the switch: the late answer never selects/creates anything for B
 *  P5 signed-out ("" account) scope-less draft vs account A: isolated both ways
 *  P6 draft table capacity across accounts (observation only: eviction is loss, not a leak)
 * Model + labelled fixture only. Exit code = number of failed checks. */
#include "bb_agent.h"
#include "bb_agent_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_ok;
static double T;
#define QCHK(c, name) do { if (c) { g_ok++; printf("qa05 ok %s\n", name); } else { g_fail++; printf("qa05 FAIL %s (line %d)\n", name, __LINE__); } } while (0)

static void pump(bb_agent *a, int n) { int i; for (i = 0; i < n; i++) { T += 0.05; bb_agent_tick(a, T); } }
static void pump_until_idle(bb_agent *a, fx_server *s) {
    int i;
    for (i = 0; i < 400; i++) {
        fx_advance(s, 1);
        pump(a, 2);
        if (bb_agent_stream_phase(a) == BB_AGS_TERMINAL && !bb_agent_busy(a)) break;
        if (bb_agent_stream_phase(a) == BB_AGS_WAIT || bb_agent_stream_phase(a) == BB_AGS_DEGRADED) T += 70;
    }
    pump(a, 4);
}
static int any_msg_contains(const bb_agent *a, const char *needle) {
    int i;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)) return 1;
    }
    return 0;
}
static int count_contains(const bb_agent *a, const char *needle, int pend) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (pend >= 0 && m->local_pending != pend) continue;
        if (m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)) n++;
    }
    return n;
}
static const char *first_conv(bb_agent *a) { return bb_agent_conv_count(a) ? bb_agent_conv(a, 0)->id : ""; }
/* the shell's order (host_bind): unbind (settles), change account, bind */
static void switch_host(bb_agent *a, const bb_agent_transport *t, const char *acc) {
    bb_agent_set_transport(a, NULL);
    bb_agent_set_account(a, acc);
    if (acc[0]) bb_agent_set_transport(a, t);
}

int main(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    bb_agent_transport t;
    char conv_x[BB_AG_ID];
    fx_seed(s);
    t = fx_transport(s);
    a = bb_agent_new();
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_transport(a, &t);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    snprintf(conv_x, sizeof conv_x, "%s", first_conv(a));
    QCHK(conv_x[0] != 0, "setup: a conversation X exists");

    /* ---- P1: send in flight in X, host-order switch to B, back to A */
    for (int variant = 0; variant < 2; variant++) {
        int sends0;
        const char *txt = variant ? "QA05-P1 direct switch send" : "QA05-P1 host switch send";
        printf("== P1 send in flight, %s switch\n", variant ? "direct" : "host-order");
        bb_agent_select(a, conv_x); pump(a, 6);
        bb_agent_draft(a)[0] = 0;
        sends0 = fx_get_stats(s)->sends;
        QCHK(bb_agent_send(a, txt, NULL) == BBF_OK, "P1 send accepted locally");
        if (variant) bb_agent_set_account(a, "acc-B"); else switch_host(a, &t, "acc-B");
        QCHK(!bb_agent_busy(a), "P1 B not busy after the switch");
        pump(a, 20);
        bb_agent_select(a, conv_x); pump(a, 8);
        QCHK(count_contains(a, txt, 3) == 0 && count_contains(a, txt, 1) == 0 && count_contains(a, txt, 2) == 0,
             "P1 B never sees A's in-flight text as a local record");
        QCHK(bb_agent_draft(a)[0] == 0 || !strstr(bb_agent_draft(a), "QA05"), "P1 B's draft carries nothing of A");
        if (variant) bb_agent_set_account(a, "acc-A"); else switch_host(a, &t, "acc-A");
        pump(a, 4);
        bb_agent_select(a, conv_x);
        pump_until_idle(a, s);
        printf("qa05 p1 back_in_A shown_server=%d shown_unconfirmed=%d unsent_total=%d sends_delta=%d\n",
               count_contains(a, txt, 0), count_contains(a, txt, 3), bb_agent_unsent_count(a), fx_get_stats(s)->sends - sends0);
        QCHK(fx_get_stats(s)->sends == sends0 + 1, "P1 sent exactly once (never re-sent automatically)");
        QCHK(count_contains(a, txt, 0) + count_contains(a, txt, 3) == 1, "P1 back in A: shown once (server or Not confirmed), not lost");
    }

    /* ---- P2: edit in flight at an account switch */
    printf("== P2 edit in flight, direct switch\n");
    {
        int i, sends1 = fx_get_stats(s)->sends;
        char mid[BB_AG_ID] = "";
        bb_agent_select(a, conv_x); pump_until_idle(a, s);
        for (i = 0; i < bb_agent_msg_count(a); i++)
            if (bb_agent_msg(a, i)->role == BB_AGR_USER && !bb_agent_msg(a, i)->local_pending) snprintf(mid, sizeof mid, "%s", bb_agent_msg(a, i)->id);
        QCHK(mid[0] != 0, "P2 a sent user message exists");
        QCHK(bb_agent_edit(a, mid, "QA05-P2 edited at switch") == BBF_OK, "P2 edit accepted locally");
        bb_agent_set_account(a, "acc-B");
        QCHK(!bb_agent_busy(a), "P2 B not busy");
        pump(a, 20);
        bb_agent_select(a, conv_x); pump(a, 8);
        QCHK(!any_msg_contains(a, "QA05-P2") || count_contains(a, "QA05-P2", 0) > 0, "P2 B sees no local record of A's edit");
        bb_agent_set_account(a, "acc-A"); pump(a, 4);
        bb_agent_select(a, conv_x); pump_until_idle(a, s);
        printf("qa05 p2 back_in_A server=%d unconfirmed=%d sends_delta=%d\n", count_contains(a, "QA05-P2", 0), count_contains(a, "QA05-P2", 3), fx_get_stats(s)->sends - sends1);
        QCHK(fx_get_stats(s)->sends == sends1 + 1, "P2 edit sent once, never re-sent");
        QCHK(count_contains(a, "QA05-P2", 0) + count_contains(a, "QA05-P2", 3) >= 1, "P2 edit text not lost in A");
    }

    /* ---- P3: uncertain create under A, B creates in the same scope, A replays */
    printf("== P3 uncertain create, cross-account identity\n");
    {
        int cc0 = fx_get_stats(s)->convs_created, posts0 = fx_get_stats(s)->conv_posts, sends0 = fx_get_stats(s)->sends;
        bb_agent_new_chat(a); pump(a, 2); bb_agent_draft(a)[0] = 0;
        fx_lose_next_create_reply(s);
        QCHK(bb_agent_send(a, "QA05-P3 A uncertain", NULL) == BBF_OK, "P3 A send");
        pump(a, 20);
        printf("qa05 p3 after_lost_reply cc_delta=%d draft='%s' busy=%d\n", fx_get_stats(s)->convs_created - cc0, bb_agent_draft(a), bb_agent_busy(a));
        bb_agent_set_account(a, "acc-B"); pump(a, 4);
        bb_agent_new_chat(a); pump(a, 2);
        QCHK(!strstr(bb_agent_draft(a), "QA05-P3"), "P3 B's new-chat draft has nothing of A");
        bb_agent_draft(a)[0] = 0;
        QCHK(bb_agent_send(a, "QA05-P3 B own", NULL) == BBF_OK, "P3 B send");
        pump_until_idle(a, s);
        printf("qa05 p3 after_B cc_delta=%d posts_delta=%d\n", fx_get_stats(s)->convs_created - cc0, fx_get_stats(s)->conv_posts - posts0);
        QCHK(fx_get_stats(s)->convs_created - cc0 == 2, "P3 B's create is a new conversation (no replay of A's identity)");
        QCHK(!any_msg_contains(a, "QA05-P3 A"), "P3 nothing of A in B's conversation");
        bb_agent_set_account(a, "acc-A"); pump(a, 4);
        bb_agent_new_chat(a); pump(a, 2);
        printf("qa05 p3 back_in_A draft='%s'\n", bb_agent_draft(a));
        if (bb_agent_draft(a)[0]) { bb_agent_send(a, bb_agent_draft(a), NULL); pump_until_idle(a, s); }
        printf("qa05 p3 after_A_replay cc_delta=%d sends_delta=%d\n", fx_get_stats(s)->convs_created - cc0, fx_get_stats(s)->sends - sends0);
        QCHK(fx_get_stats(s)->convs_created - cc0 == 2, "P3 A's replay reuses A's identity (no third conversation)");
        QCHK(fx_get_stats(s)->sends - sends0 == 2, "P3 one message per account, no duplicate");
    }

    /* ---- P4: successful create answering after the switch */
    printf("== P4 late successful create\n");
    {
        int cc0 = fx_get_stats(s)->convs_created;
        char bsel[BB_AG_ID];
        bb_agent_new_chat(a); pump(a, 2); bb_agent_draft(a)[0] = 0;
        QCHK(bb_agent_send(a, "QA05-P4 A late ok", NULL) == BBF_OK, "P4 A send");
        bb_agent_set_account(a, "acc-B");
        bb_agent_new_chat(a);
        snprintf(bsel, sizeof bsel, "%s", bb_agent_selected_id(a));
        pump(a, 30);
        QCHK(!strcmp(bsel, bb_agent_selected_id(a)), "P4 late answer does not change B's selection");
        QCHK(!any_msg_contains(a, "QA05-P4"), "P4 late answer shows nothing of A in B");
        QCHK(!strstr(bb_agent_draft(a), "QA05-P4"), "P4 B's draft untouched");
        bb_agent_set_account(a, "acc-A"); pump(a, 4);
        bb_agent_new_chat(a); pump(a, 2);
        if (bb_agent_draft(a)[0]) { bb_agent_send(a, bb_agent_draft(a), NULL); pump_until_idle(a, s); }
        printf("qa05 p4 cc_delta=%d\n", fx_get_stats(s)->convs_created - cc0);
        QCHK(fx_get_stats(s)->convs_created - cc0 <= 1, "P4 at most one conversation for A's text");
    }

    /* ---- P5: signed-out scope-less draft vs account A */
    printf("== P5 signed-out scope-less\n");
    switch_host(a, &t, "");
    bb_agent_set_scope(a, "", "");
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "QA05-P5 signed-out text");
    switch_host(a, &t, "acc-A");
    QCHK(!strstr(bb_agent_draft(a), "QA05-P5"), "P5 A cannot see the signed-out scope-less draft");
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "QA05-P5 A text");
    switch_host(a, &t, "");
    QCHK(!strcmp(bb_agent_draft(a), "QA05-P5 signed-out text"), "P5 signed-out draft restored after A signs out");
    switch_host(a, &t, "acc-A");
    QCHK(!strcmp(bb_agent_draft(a), "QA05-P5 A text"), "P5 A's scope-less draft restored");

    /* ---- P6: capacity across accounts (observation) */
    printf("== P6 draft capacity across accounts (observation)\n");
    {
        int i, kept;
        char b[32];
        bb_agent_set_transport(a, NULL);
        bb_agent_set_account(a, "acc-A");
        bb_agent_set_scope(a, "ws-q", "brand-a");
        snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "QA05-P6 A keep");
        bb_agent_set_account(a, "acc-B");
        for (i = 0; i < BB_AG_DRAFTS + 2; i++) {
            snprintf(b, sizeof b, "brand-b%02d", i);
            bb_agent_set_scope(a, "ws-q", b);
            snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "B %d", i);
        }
        bb_agent_set_account(a, "acc-A");
        bb_agent_set_scope(a, "ws-q", "brand-a");
        kept = !strcmp(bb_agent_draft(a), "QA05-P6 A keep");
        printf("qa05 observation P6 A_draft_kept_after_B_wrote_%d_drafts=%d (BB_AG_DRAFTS=%d, shared table)\n", BB_AG_DRAFTS + 2, kept, BB_AG_DRAFTS);
    }

    bb_agent_free(a);
    fx_free(s);
    printf("qa05_r03 ok=%d failures=%d\n", g_ok, g_fail);
    return g_fail;
}
