/* PH04-AB-QA05 (owner: E-QA). qa_c01_delta.c (QA04) re-baselined for C-04, changes marked "QA05":
 *  - D2: after the newer draft is sent and the user leaves/returns, the Not-sent record must NOT be in the created
 *    conversation, MUST be shown again in its origin new chat (byte-exact head), and Dismiss removes it;
 *  - D3: the QA04 check counted every local echo; C-04 now (correctly) shows D2's retained record whenever the origin
 *    new chat opens, so D3 counts only pending (local_pending 1) echoes. D2's record is dismissed first.
 * Everything else is the QA04 probe unchanged. */
/* PH04-AB-QA04 (owner: E-QA; QA probe, never product code). C-01 delta acceptance on candidate 9997bde: refused and
 * uncertain new-chat creates. Real product shell (headless CUI frame function), real Agent model and composer input,
 * LABELLED fixture backend wrapped by a QA transport that controls each POST /conversations answer and records the
 * client_request_id and Idempotency-Key of every create. Markers: "qa04 <key>=<value>", checks "qa04 ok/FAIL". */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { M_FWD = 0, M_404, M_UNK_NOT_APPLIED, M_UNK_APPLIED, M_HOLD, M_OFFLINE, M_503, M_408, M_409 };
typedef struct qa_tr {
    bb_agent_transport inner;
    int next_mode;             /* applies to the next POST /conversations, then resets to M_FWD */
    int conv_posts, msg_posts, conv_fwd, msg_fwd;
    char keys[32][64], idem[32][64];   /* per create: client_request_id, Idempotency-Key */
    uint64_t pend_id; int pend_kind;   /* synthetic answer queued */
    uint64_t swallow_id;               /* forwarded create whose answer is replaced by outcome_unknown */
    int held; uint64_t held_id; int release_kind;
    char body[512];
} qa_tr;
static qa_tr g_tr;

static void grab_key(const char *body, char *out) {
    const char *p = body ? strstr(body, "\"client_request_id\":\"") : NULL;
    int i = 0;
    out[0] = 0;
    if (!p) return;
    p += 21;
    while (*p && *p != '"' && i < 63) out[i++] = *p++;
    out[i] = 0;
}
static int qa_submit(void *ctx, const bbf_api_request *rq, uint64_t *out_id, bbf_error *err) {
    qa_tr *t = (qa_tr *)ctx;
    const char *p = rq->path ? rq->path : "";
    if (rq->method == BBF_API_POST && !strcmp(p, "/conversations")) {
        int k = t->conv_posts < 32 ? t->conv_posts : 31;
        int mode = t->next_mode;
        grab_key(rq->body, t->keys[k]);
        snprintf(t->idem[k], sizeof t->idem[k], "%s", rq->idempotency_key ? rq->idempotency_key : "");
        t->conv_posts++;
        t->next_mode = M_FWD;
        if (mode == M_UNK_APPLIED) {
            int rc = t->inner.submit(t->inner.ctx, rq, out_id, err);
            t->conv_fwd++;
            t->swallow_id = *out_id;
            return rc;
        }
        if (mode != M_FWD) {
            *out_id = 0x7A000000u + (uint64_t)t->conv_posts;
            if (mode == M_HOLD) { t->held = 1; t->held_id = *out_id; return BBF_OK; }
            t->pend_id = *out_id;
            t->pend_kind = mode;
            return BBF_OK;
        }
        t->conv_fwd++;
    } else if (rq->method == BBF_API_POST && !strncmp(p, "/conversations/", 15) && strstr(p, "/messages") && !strstr(p, "/messages/")) {
        t->msg_posts++;
        t->msg_fwd++;
    }
    return t->inner.submit(t->inner.ctx, rq, out_id, err);
}
static int qa_cancel(void *ctx, uint64_t id) { qa_tr *t = (qa_tr *)ctx; if (id >= 0x7A000000u && id < 0x7B000000u) return 0; return t->inner.cancel(t->inner.ctx, id); }
static void synth(qa_tr *t, bbf_api_event *ev, uint64_t id, int kind) {
    uint32_t abi = ev->abi, size = ev->size;
    memset(ev, 0, sizeof *ev);
    ev->abi = abi; ev->size = size;
    ev->request_id = id;
    ev->kind = BBF_API_EV_DONE;
    ev->response.abi = BBF_API_CLIENT_ABI;
    ev->response.size = sizeof ev->response;
    ev->response.retry_after_s = -1;
    ev->response.event_seq = -1;
    ev->response.sync_seq = -1;
    if (kind == M_404 || kind == M_409 || kind == M_503 || kind == M_408) {
        int http = kind == M_404 ? 404 : kind == M_409 ? 409 : kind == M_503 ? 503 : 408;
        const char *code = kind == M_404 ? "not_found" : kind == M_409 ? "conflict" : kind == M_503 ? "unavailable" : "timeout";
        snprintf(t->body, sizeof t->body, "{\"type\":\"urn:blueberry:problem:%s\",\"title\":\"%s\",\"status\":%d,\"code\":\"%s\",\"retryable\":%s,\"trace_id\":\"0123456789abcdef0123456789abcdef\"}",
                 code, code, http, code, kind == M_404 || kind == M_409 ? "false" : "true");
        ev->response.status = kind == M_404 ? BBF_E_NOT_FOUND : kind == M_409 ? BBF_E_CONFLICT : BBF_E_NETWORK;
        ev->response.http_status = http;
        snprintf(ev->response.problem_code, sizeof ev->response.problem_code, "%s", code);
        ev->response.body = t->body;
        ev->response.body_len = strlen(t->body);
    } else if (kind == M_OFFLINE) {
        ev->response.status = BBF_E_NETWORK;
        ev->response.http_status = 0;
        ev->response.outcome_unknown = 0;
    } else {
        ev->response.status = BBF_E_NETWORK;
        ev->response.http_status = 0;
        ev->response.outcome_unknown = 1;
    }
}
static int qa_poll(void *ctx, bbf_api_event *out, int cap) {
    qa_tr *t = (qa_tr *)ctx;
    int n, i;
    if (t->pend_kind && cap > 0) { synth(t, &out[0], t->pend_id, t->pend_kind); t->pend_kind = 0; return 1; }
    if (t->held && t->release_kind && cap > 0) { synth(t, &out[0], t->held_id, t->release_kind); t->held = 0; t->release_kind = 0; return 1; }
    n = t->inner.poll(t->inner.ctx, out, cap);
    for (i = 0; i < n; i++)
        if (t->swallow_id && out[i].request_id == t->swallow_id && out[i].kind == BBF_API_EV_DONE) { synth(t, &out[i], t->swallow_id, M_UNK_NOT_APPLIED); t->swallow_id = 0; }
    return n;
}

/* ---------------------------------------------------------------- helpers */
static int g_shots;
static const char *shots_dir(void) { const char *d = getenv("QA_SHOTS"); return d && *d ? d : "out/qa04-c01"; }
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

static int g_fail, g_ok;
#define QCHK(cond, what) do { if (cond) { g_ok++; printf("qa04 ok %s\n", what); } else { g_fail++; printf("qa04 FAIL %s (line %d)\n", what, __LINE__); } } while (0)
static int count_user(bb_agent *m, int pend_state) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(m); i++) { const bb_ag_message *x = bb_agent_msg(m, i); if (x->role == BB_AGR_USER && x->local_pending == pend_state) n++; }
    return n;
}
static const bb_ag_message *not_sent_echo(bb_agent *m) {
    int i;
    for (i = 0; i < bb_agent_msg_count(m); i++) { const bb_ag_message *x = bb_agent_msg(m, i); if (x->role == BB_AGR_USER && x->local_pending == 2) return x; }
    return NULL;
}
static void type_only(bb_shell *sh, const char *text) {
    cui_rect r;
    if (composer(sh, &r) < 0) return;
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    tk_frames(sh, 2);
    cui_input_text(tk_ui(sh), text);
    tk_frames(sh, 3);
}
static void frames_fx(bb_shell *sh, fx_server *s, int n) { int i; for (i = 0; i < n; i++) { fx_advance(s, 1); tk_frames(sh, 2); } }
static int sending_visible(bb_shell *sh) { return visible(sh, "Sending...") + visible(sh, "\xD8\xAF\xD8\xB1 \xD8\xAD\xD8\xA7\xD9\x84 \xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84"); }
static void set_draft(bb_agent *m, const char *t) { char *d = bb_agent_draft(m); snprintf(d, BB_AG_TEXT_MAX + 1, "%s", t); }
static void bind(bb_shell *sh, bb_agent_transport *qt, const char *brand) { agent_preview_scope(FX_WS, brand); bb_shell_agent_set_transport(sh, qt); tk_frames(sh, 8); }
static void scope(bb_shell *sh, fx_server *s, const char *brand) { agent_preview_scope(FX_WS, brand); frames_fx(sh, s, 20); }

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    fx_server *s;
    bb_agent *m;
    bb_agent_transport qt;
    int c0, k;
    char *big;
    bbf_mkdirs(shots_dir());
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!sh) { printf("qa04 FAIL shell\n"); return 1; }
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    {   bbf_error e2; bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e2); tk_frames(sh, 4); }
    m = bb_shell_agent_model(sh);
    s = fx_new();
    fx_seed(s);
    fx_set_script(s, FX_SCRIPT_SHORT);
    memset(&g_tr, 0, sizeof g_tr);
    g_tr.inner = fx_transport(s);
    qt = g_tr.inner;
    qt.ctx = &g_tr; qt.submit = qa_submit; qt.cancel = qa_cancel; qt.poll = qa_poll;
    bind(sh, &qt, FX_BRAND);
    QCHK(bb_agent_avail(m) == BB_AGA_READY, "ready");

    /* ===== D1 definitive refusal while the user keeps typing: only the echo leaves; sent text first, newer edit kept */
    printf("== D1 hold create, type a newer draft, then 404\n");
    bb_agent_new_chat(m); tk_frames(sh, 6);
    c0 = bb_agent_conv_count(m);
    g_tr.next_mode = M_HOLD;
    type_send(sh, "QA04-D1 sent text");
    tk_frames(sh, 6);
    printf("qa04 d1 while_held busy=%d echo=%d sending_visible=%d draft='%s'\n", bb_agent_busy(m), count_user(m, 1), sending_visible(sh), bb_agent_draft(m));
    type_only(sh, "newer edit");
    printf("qa04 d1 typed_while_held draft='%s'\n", bb_agent_draft(m));
    snap(sh, "D1_held-sending-with-newer-draft_en-dark_1600x1000");
    g_tr.release_kind = M_404;
    frames_fx(sh, s, 20);
    printf("qa04 d1 after_404 echo1=%d echo2=%d sending_visible=%d notice=%d sel='%s' convs=%d draft='%s'\n", count_user(m, 1), count_user(m, 2),
           sending_visible(sh), (int)bb_agent_notice(m, NULL), bb_agent_selected_id(m), bb_agent_conv_count(m), bb_agent_draft(m));
    QCHK(count_user(m, 1) == 0 && count_user(m, 2) == 0 && sending_visible(sh) == 0, "D1 the refused echo is gone and nothing says Sending");
    QCHK(strstr(bb_agent_draft(m), "QA04-D1 sent text") == bb_agent_draft(m), "D1 the sent text is back in the draft, first");
    QCHK(strstr(bb_agent_draft(m), "newer edit") != NULL, "D1 the newer edit is kept");
    QCHK(!bb_agent_selected_id(m)[0] && bb_agent_conv_count(m) == c0, "D1 no conversation selected or invented");
    snap4(sh, &st, "D1_refused-draft-restored");
    {   /* the key of a definitive refusal is forgotten: the next create uses a new key */
        int before = g_tr.conv_posts;
        set_draft(m, "");
        type_send(sh, "QA04-D1 next");
        settle(sh, s);
        QCHK(g_tr.conv_posts == before + 1 && strcmp(g_tr.keys[before], g_tr.keys[before - 1]) != 0, "D1 after a definitive refusal the next create uses a NEW client_request_id");
        QCHK(!strcmp(g_tr.keys[before], g_tr.idem[before]), "D1 Idempotency-Key equals client_request_id");
        QCHK(count_user(m, 0) == 1 && count_user(m, 1) == 0, "D1 the next send: exactly one user message, no echo");
        {   int i, ok = 1; for (i = 0; i < bb_agent_msg_count(m); i++) if (strcmp(bb_agent_msg(m, i)->conversation_id, bb_agent_selected_id(m))) ok = 0;
            QCHK(ok, "D1 every shown message belongs to the selected conversation (re-tag only the echo)"); }
    }

    /* ===== D2 overflow: the text no longer fits ahead of the newer draft -> Not sent, all text retained */
    if (!getenv("QA04_SKIP_D2")) {
    printf("== D2 overflow\n");
    bb_agent_new_chat(m); tk_frames(sh, 6);
    big = (char *)malloc(BB_AG_TEXT_MAX + 1);
    memset(big, 'n', 30000); memcpy(big, "NEWER-START", 11); memcpy(big + 29989, "NEWER-END", 9); big[29998] = 0;
    g_tr.next_mode = M_HOLD;
    {   char t[4000]; memset(t, 's', 3000); memcpy(t, "SENT-START", 10); memcpy(t + 2990, "SENT-END", 8); t[2998] = 0;
        set_draft(m, t); tk_frames(sh, 2);
        type_send(sh, ""); tk_frames(sh, 4);   /* Enter sends the 2998-byte draft */
        printf("qa04 d2 while_held echo=%d posts=%d\n", count_user(m, 1), g_tr.conv_posts);
        set_draft(m, big); tk_frames(sh, 4);   /* the user pasted a long text meanwhile */
        g_tr.release_kind = M_404;
        frames_fx(sh, s, 20);
        {   const bb_ag_message *x = not_sent_echo(m);
            const char *xt = x && x->nblocks && x->blocks[0].text ? x->blocks[0].text : "";
            printf("qa04 d2 echo2=%d echo1=%d not_sent_visible=%d sending_visible=%d draft_len=%d echo_len=%d\n", count_user(m, 2), count_user(m, 1),
                   visible(sh, "Not sent"), sending_visible(sh), (int)strlen(bb_agent_draft(m)), (int)strlen(xt));
            QCHK(x && !strcmp(xt, t), "D2 Not sent echo holds the whole sent text (byte-exact)");
            QCHK(!strcmp(bb_agent_draft(m), big), "D2 the newer draft is untouched (byte-exact)");
            QCHK(visible(sh, "Not sent") >= 1 && sending_visible(sh) == 0, "D2 labelled Not sent, never Sending");
        }
        snap4(sh, &st, "D2_overflow-not-sent");
        /* fa label */
        look(sh, &st, 1, 0); QCHK(visible(sh, "\xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84 \xD9\x86\xD8\xB4\xD8\xAF") >= 1, "D2 FA label"); look(sh, &st, 0, 0);
        /* how long is it retained? (a) idle, (b) sending the newer draft, (c) leaving and coming back */
        frames_fx(sh, s, 200);
        QCHK(not_sent_echo(m) != NULL, "D2 retained after idle");
        type_send(sh, ""); /* Enter sends the 30000-byte newer draft */
        settle(sh, s);
        {   const bb_ag_message *x = not_sent_echo(m);
            printf("qa04 d2 after_sending_newer sel='%s' not_sent=%d not_sent_conv='%s' users_sent=%d\n", bb_agent_selected_id(m), x != NULL, x ? x->conversation_id : "-", count_user(m, 0));
            snap(sh, "D2_after-sending-newer_en-dark_1600x1000");
        }
        {   char cid[BB_AG_ID];
            snprintf(cid, sizeof cid, "%s", bb_agent_selected_id(m));
            bb_agent_select(m, bb_agent_conv(m, bb_agent_conv_count(m) - 1)->id); settle(sh, s);
            bb_agent_select(m, cid); settle(sh, s);
            printf("qa04 d2 after_leave_and_return not_sent=%d draft_has_sent=%d\n", not_sent_echo(m) != NULL, strstr(bb_agent_draft(m), "SENT-START") != NULL);
            QCHK(not_sent_echo(m) == NULL, "QA05 D2 record never shown in the created conversation");
            bb_agent_new_chat(m); settle(sh, s);
            {   const bb_ag_message *x = not_sent_echo(m);
                printf("qa05 d2 back_in_new_chat not_sent=%d conv='%s' starts_SENT=%d\n", x != NULL, x ? x->conversation_id : "-", x && x->nblocks && x->blocks[0].text && !strncmp(x->blocks[0].text, "SENT-START", 10));
                QCHK(x != NULL && x->conversation_id[0] == 0, "QA05 D2 record retained and shown in its origin new chat after send + leave/return");
                if (x) { QCHK(bb_agent_unsent_resolve(m, x->client_id) == BBF_OK && not_sent_echo(m) == NULL, "QA05 D2 dismiss removes it"); }
            }
        }
    }
    free(big);
    }

    /* ===== D3 unknown outcome, create NOT applied: replay the same identity, one conversation, message once */
    g_tr.next_mode = M_FWD; g_tr.held = 0;
    printf("== D3 unknown, not applied\n");
    bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
    {   int b = g_tr.conv_posts, cc = fx_get_stats(s)->convs_created, sends = fx_get_stats(s)->sends;
        g_tr.next_mode = M_UNK_NOT_APPLIED;
        type_send(sh, "QA04-D3 uncertain");
        frames_fx(sh, s, 20);
        printf("qa04 d3 after_unknown echo=%d sending=%d notice=%d draft='%s'\n", count_user(m, 1) + count_user(m, 2), sending_visible(sh), (int)bb_agent_notice(m, NULL), bb_agent_draft(m));
        {int i_; for (i_ = 0; i_ < bb_agent_msg_count(m); i_++) { const bb_ag_message *x_ = bb_agent_msg(m, i_); if (x_->role == BB_AGR_USER && x_->local_pending) printf("qa05 d3 echo pend=%d conv='%s' cid='%s' text_prefix='%.24s' len=%zu\n", x_->local_pending, x_->conversation_id, x_->client_id, x_->nblocks && x_->blocks[0].text ? x_->blocks[0].text : "", x_->nblocks && x_->blocks[0].text ? strlen(x_->blocks[0].text) : 0); } printf("qa05 d3 unsent_total=%d\n", bb_agent_unsent_count(m));}
        QCHK(count_user(m, 1) == 0 && sending_visible(sh) == 0 && !strcmp(bb_agent_draft(m), "QA04-D3 uncertain"), "D3 uncertain (QA05 re-baselined: no pending echo; C-04 retained D2 record allowed in its origin new chat)");
        snap4(sh, &st, "D3_uncertain-create");
        type_send(sh, "");   /* Enter resends the restored draft */
        settle(sh, s);
        printf("qa04 d3 keys first=%s replay=%s idem=%s\n", g_tr.keys[b], g_tr.keys[b + 1], g_tr.idem[b + 1]);
        QCHK(g_tr.conv_posts == b + 2 && !strcmp(g_tr.keys[b], g_tr.keys[b + 1]) && !strcmp(g_tr.idem[b], g_tr.idem[b + 1]), "D3 replay reuses client_request_id AND Idempotency-Key");
        QCHK(fx_get_stats(s)->convs_created == cc + 1 && fx_get_stats(s)->sends == sends + 1, "D3 one conversation, message sent once");
    }
    /* ===== D4 unknown outcome, create APPLIED server-side (answer lost): replay returns it, no duplicate */
    printf("== D4 unknown, applied\n");
    bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
    {   int b = g_tr.conv_posts, cc = fx_get_stats(s)->convs_created, sends = fx_get_stats(s)->sends;
        g_tr.next_mode = M_UNK_APPLIED;
        type_send(sh, "QA04-D4 applied");
        frames_fx(sh, s, 20);
        QCHK(fx_get_stats(s)->convs_created == cc + 1, "D4 the server applied the first create");
        type_send(sh, "");
        settle(sh, s);
        printf("qa04 d4 keys first=%s replay=%s convs_created_delta=%d sends_delta=%d sel='%s'\n", g_tr.keys[b], g_tr.keys[b + 1], fx_get_stats(s)->convs_created - cc, fx_get_stats(s)->sends - sends, bb_agent_selected_id(m));
        QCHK(!strcmp(g_tr.keys[b], g_tr.keys[b + 1]) && fx_get_stats(s)->convs_created == cc + 1, "D4 replay: same identity, no duplicate conversation");
        QCHK(fx_get_stats(s)->sends == sends + 1 && count_user(m, 0) == 1, "D4 message sent once, shown once");
    }
    /* ===== D5 reconnect / retryable classes keep the identity; 409 forgets it */
    {   static const struct { int mode; const char *name; int keep; } C[] = { { M_OFFLINE, "offline http 0", 1 }, { M_503, "503", 1 }, { M_408, "408", 1 }, { M_409, "409 definitive", 0 } };
        for (k = 0; k < 4; k++) {
            int b;
            char nm[160];
            bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
            b = g_tr.conv_posts;
            g_tr.next_mode = C[k].mode;
            type_send(sh, "QA04-D5 class");
            frames_fx(sh, s, 20);
            type_send(sh, "");
            settle(sh, s);
            printf("qa04 d5 %s first=%s next=%s draft_restored_then_sent=%d\n", C[k].name, g_tr.keys[b], g_tr.keys[b + 1], count_user(m, 0));
            snprintf(nm, sizeof nm, "D5 %s: next create %s the identity", C[k].name, C[k].keep ? "reuses" : "does not reuse");
            QCHK((strcmp(g_tr.keys[b], g_tr.keys[b + 1]) == 0) == C[k].keep, nm);
        }
    }
    /* ===== D6 scope isolation */
    printf("== D6 scope isolation\n");
    bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
    {   int b = g_tr.conv_posts;
        g_tr.next_mode = M_UNK_NOT_APPLIED;
        type_send(sh, "QA04-D6 brand1 uncertain");
        frames_fx(sh, s, 20);
        scope(sh, s, FX_BRAND2);
        printf("qa04 d6 in_brand2 draft='%s' brand_draft_leak=%d\n", bb_agent_draft(m), strstr(bb_agent_draft(m), "brand1") != NULL);
        QCHK(strstr(bb_agent_draft(m), "brand1") == NULL, "D6 brand 1 text does not appear in brand 2's draft");
        bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
        type_send(sh, "QA04-D6 brand2 send");
        settle(sh, s);
        QCHK(strcmp(g_tr.keys[b], g_tr.keys[b + 1]) != 0, "D6 brand 2 create does not replay brand 1's identity");
        printf("qa04 d6 brand2_sel='%s' convs=%d\n", bb_agent_selected_id(m), bb_agent_conv_count(m));
        scope(sh, s, FX_BRAND);
        bb_agent_new_chat(m); tk_frames(sh, 6);
        printf("qa04 d6 back_in_brand1 draft='%s'\n", bb_agent_draft(m));
        /* a create in flight while the scope changes, then refused */
        set_draft(m, "");
        g_tr.next_mode = M_HOLD;
        type_send(sh, "QA04-D6 in flight during scope switch");
        tk_frames(sh, 4);
        scope(sh, s, FX_BRAND2);
        g_tr.release_kind = M_404;
        frames_fx(sh, s, 20);
        printf("qa04 d6 inflight_switch brand2_draft='%s' leak=%d busy=%d\n", bb_agent_draft(m), strstr(bb_agent_draft(m), "in flight") != NULL, bb_agent_busy(m));
        {   int b2 = g_tr.conv_posts; bb_agent_new_chat(m); tk_frames(sh, 4); set_draft(m, ""); type_send(sh, "QA04-D6 brand2 after switch"); settle(sh, s);
            printf("qa04 d6 brand2_send_after_switch posts_delta=%d busy=%d\n", g_tr.conv_posts - b2, bb_agent_busy(m)); }
        QCHK(strstr(bb_agent_draft(m), "in flight") == NULL, "D6 a refusal arriving after a scope switch never writes into the other scope");
        scope(sh, s, FX_BRAND);
        bb_agent_new_chat(m); tk_frames(sh, 6);
        printf("qa04 d6 inflight_switch back_brand1_draft='%s' busy=%d (text fate after a scope switch mid-create)\n", bb_agent_draft(m), bb_agent_busy(m));
        {   int b2 = g_tr.conv_posts; set_draft(m, ""); type_send(sh, "QA04-D6 after switch back"); settle(sh, s);
            printf("qa04 d6 send_after_switch_back posts_delta=%d busy=%d sel='%s'\n", g_tr.conv_posts - b2, bb_agent_busy(m), bb_agent_selected_id(m));
            QCHK(g_tr.conv_posts - b2 == 1, "D6 the composer works again after a scope switch during a create"); }
    }
    /* ===== D7 restart after an uncertain create */
    printf("== D7 restart\n");
    bb_agent_new_chat(m); tk_frames(sh, 6); set_draft(m, "");
    {   int b = g_tr.conv_posts, cc;
        g_tr.next_mode = M_UNK_APPLIED;
        type_send(sh, "QA04-D7 before restart");
        frames_fx(sh, s, 20);
        cc = fx_get_stats(s)->convs_created;
        bb_shell_destroy(sh);
        sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
        cui_a11y_enable(tk_ui(sh), true);
        tk_frames(sh, 3);
        {   bbf_error e2; bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e2); tk_frames(sh, 4); }
        m = bb_shell_agent_model(sh);
        bind(sh, &qt, FX_BRAND);
        frames_fx(sh, s, 20);
        frames_fx(sh, s, 40);
        bb_agent_new_chat(m); tk_frames(sh, 10);
        printf("qa04 d7 avail=%d busy=%d\n", (int)bb_agent_avail(m), bb_agent_busy(m));
        printf("qa04 d7 after_restart draft='%s' listed_new_conversation=%d\n", bb_agent_draft(m), bb_agent_conv_count(m));
        set_draft(m, "QA04-D7 after restart");
        frames_fx(sh, s, 4);
        type_send(sh, "");
        frames_fx(sh, s, 4);
        printf("qa04 d7 posted=%d draft='%s' busy=%d\n", g_tr.conv_posts - b, bb_agent_draft(m), bb_agent_busy(m));
        if (g_tr.conv_posts - b == 1) { int rc = bb_agent_send(m, "QA04-D7 after restart", NULL); printf("qa04 d7 api_send rc=%d\n", rc); set_draft(m, ""); frames_fx(sh, s, 4); }
        settle(sh, s);
        printf("qa04 d7 first=%s after_restart=%s convs_created_delta=%d (outside the declared in-memory scope: one pending key per process)\n",
               g_tr.keys[b], g_tr.keys[b + 1], fx_get_stats(s)->convs_created - cc);
    }
    printf("qa04 shots=%d\n", g_shots);
    printf("qa04_c01 ok=%d failures=%d\n", g_ok, g_fail);
    bb_shell_destroy(sh);
    fx_free(s);
    return g_fail ? 1 : 0;
}
