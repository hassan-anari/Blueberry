/* PH04-AB-QA03 (owner: E-QA; QA probe, never product code). INT01-O1 reproduction: the persistent "Sending..." user
 * bubble after a refused send. Real product shell (headless CUI, the same frame function the Win32 window uses), real
 * Agent model and composer input, LABELLED fixture backend wrapped by a QA transport that refuses the exact request.
 *
 * Paths:
 *   P1  new chat: POST /conversations refused 404 not_found (definitive; the INT01-O1 shape "brand not yet synced")
 *   P2  existing conversation: POST /conversations/{id}/messages refused 404 not_found (control path)
 *   P3  new chat: POST /conversations with no response and outcome_unknown=1 (uncertain)
 * For each: is the pending echo still labelled "Sending..."; is the composer still usable (busy, a new send accepted);
 * is the user's text kept (draft); what is actually submitted next (duplicate submission?); what the label says after
 * the next successful send / a reselect. Markers: qa_sending <key>=<value>. Captures: $QA_SHOTS/<name>.png. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- QA wrapping transport */
typedef struct qa_tr {
    bb_agent_transport inner;
    int refuse_conv_create;    /* 1: 404 not_found, 2: no response + outcome_unknown */
    int refuse_send;           /* 1: 404 not_found on POST /conversations/{id}/messages */
    int conv_posts, msg_posts; /* every POST seen (refused or forwarded) */
    int conv_fwd, msg_fwd;     /* forwarded to the fixture (= reached "the server") */
    uint64_t pend_id;
    int pend_kind;             /* 0 none, 1 404, 2 unknown */
    char body[512];
} qa_tr;
static qa_tr g_tr;

static int qa_submit(void *ctx, const bbf_api_request *rq, uint64_t *out_id, bbf_error *err) {
    qa_tr *t = (qa_tr *)ctx;
    const char *p = rq->path ? rq->path : "";
    if (rq->method == BBF_API_POST && !strcmp(p, "/conversations")) {
        t->conv_posts++;
        if (t->refuse_conv_create) {
            *out_id = 0x7A000000u + (uint64_t)t->conv_posts;
            t->pend_id = *out_id;
            t->pend_kind = t->refuse_conv_create;
            t->refuse_conv_create = 0;
            return BBF_OK;
        }
        t->conv_fwd++;
    } else if (rq->method == BBF_API_POST && !strncmp(p, "/conversations/", 15) && strstr(p, "/messages") && !strstr(p, "/messages/")) {
        t->msg_posts++;
        if (t->refuse_send) {
            *out_id = 0x7B000000u + (uint64_t)t->msg_posts;
            t->pend_id = *out_id;
            t->pend_kind = 1;
            t->refuse_send = 0;
            return BBF_OK;
        }
        t->msg_fwd++;
    }
    return t->inner.submit(t->inner.ctx, rq, out_id, err);
}
static int qa_cancel(void *ctx, uint64_t id) { qa_tr *t = (qa_tr *)ctx; return t->inner.cancel(t->inner.ctx, id); }
static int qa_poll(void *ctx, bbf_api_event *out, int cap) {
    qa_tr *t = (qa_tr *)ctx;
    if (t->pend_kind && cap > 0) {
        bbf_api_event *ev = &out[0];
        uint32_t abi = ev->abi, size = ev->size;
        memset(ev, 0, sizeof *ev);
        ev->abi = abi; ev->size = size;
        ev->request_id = t->pend_id;
        ev->kind = BBF_API_EV_DONE;
        ev->response.abi = BBF_API_CLIENT_ABI;
        ev->response.size = sizeof ev->response;
        ev->response.retry_after_s = -1;
        ev->response.event_seq = -1;
        ev->response.sync_seq = -1;
        if (t->pend_kind == 1) {
            snprintf(t->body, sizeof t->body, "{\"type\":\"urn:blueberry:problem:not_found\",\"title\":\"not_found\",\"status\":404,\"code\":\"not_found\",\"retryable\":false,\"trace_id\":\"0123456789abcdef0123456789abcdef\"}");
            ev->response.status = BBF_E_NOT_FOUND;
            ev->response.http_status = 404;
            snprintf(ev->response.problem_code, sizeof ev->response.problem_code, "not_found");
            ev->response.body = t->body;
            ev->response.body_len = strlen(t->body);
        } else {
            ev->response.status = BBF_E_NETWORK;
            ev->response.http_status = 0;
            ev->response.outcome_unknown = 1;
        }
        t->pend_kind = 0;
        return 1;
    }
    return t->inner.poll(t->inner.ctx, out, cap);
}

/* ---------------------------------------------------------------- helpers */
static int g_shots;
static const char *shots_dir(void) { const char *d = getenv("QA_SHOTS"); return d && *d ? d : "out/qa-sending"; }
static void snap(bb_shell *sh, const char *name) {
    char path[700];
    tk_frames(sh, 30);
    snprintf(path, sizeof path, "%s/%s.png", shots_dir(), name);
    if (bb_shell_write_png(sh, path) == BBF_OK) { g_shots++; printf("  shot %s\n", name); }
}
static void look(bb_shell *sh, bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    tk_frames(sh, 20);
}
static void snap4(bb_shell *sh, bb_ui_state *st, const char *base) {
    static const int L[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
    int i;
    char n[200];
    for (i = 0; i < 4; i++) {
        look(sh, st, L[i][0], L[i][1]);
        snprintf(n, sizeof n, "%s_%s-%s_1600x1000", base, L[i][0] ? "fa" : "en", L[i][1] ? "light" : "dark");
        snap(sh, n);
    }
    look(sh, st, 0, 0);
}
static int visible(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && ((t->nodes[i].name && strstr(t->nodes[i].name, needle)) || (t->nodes[i].value && strstr(t->nodes[i].value, needle)))) n++;
    return n;
}
static int composer(bb_shell *sh, cui_rect *out) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, b = -1;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].role == CUI_A11Y_TEXTAREA || t->nodes[i].role == CUI_A11Y_EDIT) && t->nodes[i].rect.w > 200 && (b < 0 || t->nodes[i].rect.y > t->nodes[b].rect.y)) b = i;
    if (b >= 0 && out) *out = t->nodes[b].rect;
    return b;
}
/* the user's path: click the composer, type (WM_CHAR equivalent), Enter */
static int type_send(bb_shell *sh, const char *text) {
    cui_rect r;
    if (composer(sh, &r) < 0) return 0;
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(sh), text);
    tk_frames(sh, 2);
    tk_key(sh, CUI_KEY_ENTER, 0);
    tk_frames(sh, 4);
    return 1;
}
static void settle(bb_shell *sh, fx_server *s) {
    int i;
    bb_agent *m = bb_shell_agent_model(sh);
    for (i = 0; i < 400; i++) {
        fx_advance(s, 1);
        tk_frames(sh, 2);
        if (!bb_agent_busy(m) && i > 6) break;
    }
    tk_frames(sh, 8);
}
static int pending_echoes(bb_agent *m, int *with_text) {
    int i, n = 0;
    if (with_text) *with_text = 0;
    for (i = 0; i < bb_agent_msg_count(m); i++) {
        const bb_ag_message *x = bb_agent_msg(m, i);
        if (x->role == BB_AGR_USER && x->local_pending) { n++; if (with_text && x->nblocks && x->blocks[0].text && x->blocks[0].text[0]) (*with_text)++; }
    }
    return n;
}
static void report(const char *path, bb_shell *sh, bb_agent *m, const char *phase) {
    const bb_ag_problem *p = NULL;
    int wt;
    int pe = pending_echoes(m, &wt);
    bb_ag_notice nt = bb_agent_notice(m, &p);
    printf("qa_sending path=%s phase=%s pending_echoes=%d sending_label_visible=%d busy=%d notice=%d problem=%s draft_len=%d "
           "sel=%s msgs=%d conv_posts=%d conv_fwd=%d msg_posts=%d msg_fwd=%d\n",
           path, phase, pe, visible(sh, "Sending...") + visible(sh, "\xD8\xAF\xD8\xB1 \xD8\xAD\xD8\xA7\xD9\x84 \xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84"),
           bb_agent_busy(m), (int)nt, p && p->code[0] ? p->code : "-", (int)strlen(bb_agent_draft(m)), bb_agent_selected_id(m)[0] ? bb_agent_selected_id(m) : "(new)",
           bb_agent_msg_count(m), g_tr.conv_posts, g_tr.conv_fwd, g_tr.msg_posts, g_tr.msg_fwd);
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    fx_server *s;
    bb_agent *m;
    bb_agent_transport qt;
    int conv_before;
    bbf_mkdirs(shots_dir());
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("qa_sending_probe");
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    {   bbf_error e2; bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e2); tk_frames(sh, 4); }
    m = bb_shell_agent_model(sh);
    s = fx_new();
    fx_seed(s);
    fx_set_script(s, FX_SCRIPT_SHORT);
    memset(&g_tr, 0, sizeof g_tr);
    g_tr.inner = fx_transport(s);
    qt = g_tr.inner;   /* keep the fixture label: the UI shows the "Test fixture" badge */
    qt.ctx = &g_tr;
    qt.submit = qa_submit;
    qt.cancel = qa_cancel;
    qt.poll = qa_poll;
    agent_preview_scope(FX_WS, FX_BRAND);
    bb_shell_agent_set_transport(sh, &qt);
    tk_frames(sh, 8);
    CHECK(bb_agent_avail(m) == BB_AGA_READY);
    conv_before = bb_agent_conv_count(m);

    /* ===== P1: new chat, conversation create refused 404 (definitive) */
    printf("== P1 new chat, POST /conversations -> 404 not_found\n");
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 6);
    g_tr.refuse_conv_create = 1;
    CHECK(type_send(sh, "QA-P1 first message"));
    settle(sh, s);
    report("P1", sh, m, "after_refusal");
    printf("qa_sending P1 conversations_listed=%d (before %d)\n", bb_agent_conv_count(m), conv_before);
    snap4(sh, &st, "QA03_S1_refused-new-chat-after-refusal");
    {   /* is it presentation-only? does it block? does the next send duplicate the refused text? */
        int pe = pending_echoes(m, NULL);
        printf("qa_sending P1 verdict_inputs: echo_kept=%d sending_visible=%d composer_enabled=%d draft_restored=%d\n", pe,
               visible(sh, "Sending..."), !bb_agent_busy(m), strstr(bb_agent_draft(m), "QA-P1") != NULL);
    }
    {   /* wait: does anything clear it on its own (time / ticks)? */
        int i;
        for (i = 0; i < 300; i++) { fx_advance(s, 1); tk_frames(sh, 2); }
        report("P1", sh, m, "after_600_frames_idle");
    }
    /* the user sends again (the condition is gone) */
    CHECK(type_send(sh, "QA-P1 second message"));
    settle(sh, s);
    report("P1", sh, m, "after_next_successful_send");
    snap4(sh, &st, "QA03_S2_refused-new-chat-after-next-send");
    {   /* what reached the server: exactly one conversation, one message (the second); the refused text never re-sent */
        int i, n1 = 0, n2 = 0;
        for (i = 0; i < bb_agent_msg_count(m); i++) {
            const bb_ag_message *x = bb_agent_msg(m, i);
            if (x->role == BB_AGR_USER && x->nblocks && x->blocks[0].text) {
                if (strstr(x->blocks[0].text, "QA-P1 first")) n1 += 1 + (x->local_pending ? 100 : 0);
                if (strstr(x->blocks[0].text, "QA-P1 second")) n2++;
            }
        }
        printf("qa_sending P1 transcript_first=%d transcript_second=%d (first>=100: still a local pending echo)\n", n1, n2);
        printf("qa_sending P1 server_sends=%d conv_fwd=%d msg_fwd=%d\n", fx_get_stats(s)->sends, g_tr.conv_fwd, g_tr.msg_fwd);
    }
    {   /* reselect: leave and come back */
        char cid[BB_AG_ID];
        snprintf(cid, sizeof cid, "%s", bb_agent_selected_id(m));
        bb_agent_new_chat(m); tk_frames(sh, 6);
        bb_agent_select(m, cid); settle(sh, s);
        report("P1", sh, m, "after_reselect");
    }

    /* ===== P2: existing conversation, message send refused 404 (control) */
    printf("== P2 existing conversation, POST /conversations/{id}/messages -> 404 not_found\n");
    g_tr.refuse_send = 1;
    CHECK(type_send(sh, "QA-P2 refused message"));
    settle(sh, s);
    report("P2", sh, m, "after_refusal");
    snap(sh, "QA03_S3_refused-existing-conversation_en-dark_1600x1000");

    /* ===== P3: new chat, conversation create with an uncertain outcome */
    printf("== P3 new chat, POST /conversations -> no response, outcome_unknown\n");
    CHECK(bb_agent_new_chat(m) == BBF_OK);
    tk_frames(sh, 6);
    g_tr.refuse_conv_create = 2;
    CHECK(type_send(sh, "QA-P3 uncertain"));
    settle(sh, s);
    report("P3", sh, m, "after_unknown");
    snap4(sh, &st, "QA03_S4_uncertain-new-chat");
    CHECK(type_send(sh, "QA-P3 again"));
    settle(sh, s);
    report("P3", sh, m, "after_next_send");
    printf("qa_sending P3 conv_posts=%d (2 = a second conversation create; the first may exist server-side)\n", g_tr.conv_posts);

    printf("qa_sending shots=%d\n", g_shots);
    bb_shell_destroy(sh);
    fx_free(s);
    return CHECK_DONE("qa_sending_probe");
}
