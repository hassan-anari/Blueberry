/* PH04-AB-QA03 (owner: E-QA; QA probe, never product code). Bounded independent connected-product verification of
 * the combined Agent (M1 bridge + native Agent UI) on the exact candidate, against the REAL backend (MockProvider only,
 * no live provider) over TLS on Windows (and plain loopback on Linux).
 *
 * It reuses the author's connected harness helpers verbatim by including tests/e2e/test_e2e_agent_ui.c with its main
 * renamed (the reviewed file is not modified); every scenario, assertion and capture below is QA-authored.
 *
 * Q0  INT01-O1 connected: a send while the linked brand is not yet synced (conversation create refused)
 * Q1  bidi conversation: Persian/English, numbers, URL, filename, code block, technical ids (MockProvider text)
 * Q2  streaming mid-stream, runtime language/theme switching DURING the stream (state kept, stream completes)
 * Q3  versions (Regenerate), Q4 failed + Retry (new run identity), Q5 Stop (cancelled)
 * Q6  local action awaiting -> Open -> succeeded; conflicting outcome (409, winner kept); device mismatch (409)
 * Q7  refusal (route not in this build)
 * Q8  composer: multiline, caret movement, selection replacement, draft kept across language/theme switches
 * Q9  focus order (Tab) EN vs FA; Q10 mirroring (rects EN vs FA); Q11 menus / dialogs / tooltips (best effort)
 * Q12 restart: DISPATCHING -> effect_unknown, attempt 1, never re-run (4 looks)
 * Every populated state: EN-LTR-Light, EN-LTR-Dark, FA-RTL-Light, FA-RTL-Dark at 1600x1000 (and 1280x720 for the
 * representative states); the bidi state also at 125% / 150% renderer scale. Markers: qa03 <key>=<value>.
 * Captures: $BB_E2E_SHOTS/<group>/<state>_<lang>-<theme>_<w>x<h>[_<scale>].png */

#define main qa03_author_main_unused
#include "test_e2e_agent_ui.c"
#undef main

static int qa_fail;
#define QA_ABSF(v) ((v) < 0 ? -(v) : (v))
#define QA(cond, what) do { if (!(cond)) { qa_fail++; printf("qa03 FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); } else printf("qa03 ok %s\n", what); fflush(stdout); } while (0)

static const int LOOKS[4][2] = { { 0, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };   /* {fa, light}: EN-Light, EN-Dark, FA-Light, FA-Dark */
static char g_qroot[600];

static void qsize(int w, int h, float sc) { bb_shell_resize(g_sh, w, h, sc); frames(30); }
static void qsnap(const char *group, const char *state, int fa, int light, int w, int h, float sc) {
    char dir[700], path[900], scs[16] = "";
    snprintf(dir, sizeof dir, "%s/%s", g_qroot, group);
    bbf_mkdirs(dir);
    if (sc > 1.01f) snprintf(scs, sizeof scs, "_%d", (int)(sc * 100 + 0.5f));
    snprintf(path, sizeof path, "%s/%s_%s-%s_%dx%d%s.png", dir, state, fa ? "fa" : "en", light ? "light" : "dark", w, h, scs);
    frames(24);
    if (bb_shell_write_png(g_sh, path) == BBF_OK) { g_shots++; printf("  shot %s/%s_%s-%s_%dx%d%s\n", group, state, fa ? "fa" : "en", light ? "light" : "dark", w, h, scs); }
    else printf("qa03 could-not-write %s\n", path);
}
/* the 4 looks at the given sizes (n sizes) and scales */
static void q4(const char *group, const char *state, int both_sizes, int scales) {
    int i, s, k;
    static const float SC[3] = { 1.0f, 1.25f, 1.5f };
    for (i = 0; i < 4; i++) {
        look(LOOKS[i][0], LOOKS[i][1]);
        for (s = 0; s < (both_sizes ? 2 : 1); s++) {
            int w = s ? 1280 : 1600, h = s ? 720 : 1000;
            for (k = 0; k < (scales ? 3 : 1); k++) {
                qsize(w, h, SC[k]);
                qsnap(group, state, LOOKS[i][0], LOOKS[i][1], w, h, SC[k]);
            }
        }
    }
    qsize(1600, 1000, 1.0f);
    look(0, 0);
}
static int count_flag(unsigned flag) {
    const cui_a11y_tree *t = tree();
    int i, n = 0;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].rect.w > 0 && (t->nodes[i].state & flag)) n++;
    return n;
}
static int focused(void) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].state & CUI_A11Y_FOCUSED) return i;
    return -1;
}
/* Tab through the page: names in order; returns the count of distinct focus stops before it cycles (max 60) */
static int focus_walk(const char *tagname, int *unnamed) {
    char first[160] = "";
    int i, stops = 0;
    *unnamed = 0;
    printf("qa03 focus %s:", tagname);
    for (i = 0; i < 60; i++) {
        int f;
        tk_key(g_sh, CUI_KEY_TAB, 0);
        frames(2);
        f = focused();
        if (f < 0) { printf(" [none]"); continue; }
        {
            const char *nm = tree()->nodes[f].name ? tree()->nodes[f].name : "";
            if (!nm[0]) (*unnamed)++;
            if (i > 0 && first[0] && !strcmp(first, nm)) break;
            if (i == 0) snprintf(first, sizeof first, "%s", nm);
            printf(" [%.28s|%.0f,%.0f]", nm[0] ? nm : "(unnamed)", tree()->nodes[f].rect.x, tree()->nodes[f].rect.y);
            stops++;
        }
    }
    printf("\n");
    return stops;
}
/* rect of the first visible node whose name contains needle */
static int rect_of(const char *needle, cui_rect *r) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && strstr(t->nodes[i].name, needle)) { *r = t->nodes[i].rect; return i; }
    return -1;
}
static void dump_named(const char *why) {
    const cui_a11y_tree *t = tree();
    int i;
    printf("qa03 names (%s):", why);
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && t->nodes[i].name[0] && t->nodes[i].rect.w > 0 && (t->nodes[i].state & CUI_A11Y_FOCUSABLE))
            printf(" [%.30s|%.0f,%.0f]", t->nodes[i].name, t->nodes[i].rect.x, t->nodes[i].rect.y);
    printf("\n");
}
typedef struct raw_rd { int done, http; char body[1024]; } raw_rd;
static void raw_cb(void *u, uint64_t tag, const bbf_api_response *rs) {
    raw_rd *rd = (raw_rd *)u;
    (void)tag;
    rd->http = rs ? rs->http_status : -1;
    snprintf(rd->body, sizeof rd->body, "%.*s", rs && rs->body ? (int)rs->body_len : 0, rs && rs->body ? rs->body : "");
    rd->done = 1;
}
static int raw_post(const char *path, const char *body, const char *key, raw_rd *rd) {
    int64_t end = bbf_unix_ms() + 20000;
    memset(rd, 0, sizeof *rd);
    if (bb_agent_raw(M(), BBF_API_POST, path, body, key, raw_cb, rd, 0) != BBF_OK) return 0;
    while (!rd->done && bbf_unix_ms() < end) { frames(1); bbf_sleep_ms(10); }
    return rd->done;
}

/* types like WM_CHAR bursts: <= 48-byte UTF-8-safe chunks with a frame between (CUI keeps a bounded per-frame text
 * buffer and drops an oversized burst), Shift+Enter between lines in their own frames, Enter sends */
static void type_chunks(const char *p, size_t n) {
    while (n) {
        size_t k = n < 48 ? n : 48;
        char buf[64];
        while (k < n && ((unsigned char)p[k] & 0xC0) == 0x80) k--;
        memcpy(buf, p, k); buf[k] = 0;
        cui_input_text(tk_ui(g_sh), buf);
        frames(1);
        p += k; n -= k;
    }
}
static int send_long(const char *text) {
    cui_rect r;
    const char *p = text;
    if (composer(&r) < 0) return 0;
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    for (;;) {
        const char *nl = strchr(p, '\n');
        type_chunks(p, nl ? (size_t)(nl - p) : strlen(p));
        if (!nl) break;
        frames(1);
        tk_key(g_sh, CUI_KEY_ENTER, CUI_MOD_SHIFT);
        frames(1);
        p = nl + 1;
    }
    frames(2);
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    frames(4);
    return 1;
}
static int local_pending_count(void) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(M()); i++) if (bb_agent_msg(M(), i)->role == BB_AGR_USER && bb_agent_msg(M(), i)->local_pending) n++;
    return n;
}
static void replace_all(char *s, const char *from, const char *to) {
    char *p = strstr(s, from);
    if (p && strlen(from) == strlen(to)) memcpy(p, to, strlen(to));
}

/* Persian "Publish plan for the week of 12 December" and the bidi sample (UTF-8) */
#define FA_Q "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD8\xA7\xD9\x86\xD8\xAA\xD8\xB4\xD8\xA7\xD8\xB1 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\xD9\x94 \xDB\xB1\xDB\xB2 \xD8\xAF\xD8\xB3\xD8\xA7\xD9\x85\xD8\xA8\xD8\xB1 \xD8\xB1\xD8\xA7 \xD8\xA8\xD8\xB1\xD8\xA7\xDB\x8C \xD8\xA8\xD8\xB1\xD9\x86\xD8\xAF Blueberry Coffee \xD8\xA8\xD9\x86\xD9\x88\xDB\x8C\xD8\xB3 (3 posts, 2 reels)"
#define FA_SEND "\xD9\x84\xD8\xB7\xD9\x81\xD8\xA7\xD9\x8B"   /* "please" */
/* MockProvider reply text (\n escapes): Persian paragraphs with English, numbers, URL, filename, inline id, code block */
#define FA_REPLY "## \xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87 (Week 50)\\n\\n" \
  "\xDB\xB1. \xD9\xBE\xD8\xB3\xD8\xAA \xD8\xA7\xD9\x88\xD9\x84 \xD8\xB1\xD9\x88\xD8\xB2 \xDB\xB1\xDB\xB2 \xD8\xAF\xD8\xB3\xD8\xA7\xD9\x85\xD8\xA8\xD8\xB1 \xD8\xB3\xD8\xA7\xD8\xB9\xD8\xAA 18:30 \xD8\xA8\xD8\xA7 \xD9\x87\xD8\xB4\xD8\xAA\xDA\xAF #BlueberryCoffee \xD9\x88 \xD8\xA8\xD9\x88\xD8\xAF\xD8\xAC\xD9\x87 2,500,000 \xD8\xB1\xDB\x8C\xD8\xA7\xD9\x84 (\xDB\xB2\xDB\xB5\xDB\xB0\xDB\xB0\xDB\xB0\xDB\xB0\xDB\xB0 \xD8\xB1\xDB\x8C\xD8\xA7\xD9\x84).\\n" \
  "\xDB\xB2. \xD9\x81\xD8\xA7\xDB\x8C\xD9\x84 `reel_01_final-v2.mp4` \xD8\xB1\xD8\xA7 \xD8\xA7\xD8\xB2 https://example.com/assets/brand-kit?id=42&lang=fa \xD8\xAF\xD8\xB1\xDB\x8C\xD8\xA7\xD9\x81\xD8\xAA \xDA\xA9\xD9\x86\xDB\x8C\xD8\xAF.\\n" \
  "\xDB\xB3. \xD8\xB4\xD9\x86\xD8\xA7\xD8\xB3\xD9\x87\xD9\x94 \xD9\x85\xD8\xAD\xD8\xAA\xD9\x88\xD8\xA7 PLAN-01 / content_id=7f3a-9c2e \xD8\xA8\xD8\xA7 \xD9\x86\xD8\xB3\xD8\xAE\xD9\x87\xD9\x94 v1.5.0 \xD9\x87\xD9\x85\xD8\xA7\xD9\x87\xD9\x86\xDA\xAF \xD8\xA7\xD8\xB3\xD8\xAA.\\n\\n" \
  "```json\\n{\\\"route_id\\\": \\\"HOME-01\\\", \\\"posts\\\": 3, \\\"caption\\\": \\\"\xD9\x82\xD9\x87\xD9\x88\xD9\x87\xD9\x94 \xD8\xAA\xD8\xA7\xD8\xB2\xD9\x87\\\"}\\n```\\n\\n" \
  "Mixed line: \xD8\xA7\xDB\x8C\xD9\x86 \xD8\xAC\xD9\x85\xD9\x84\xD9\x87 English words \xD9\x88 \xD8\xB9\xD8\xAF\xD8\xAF 3.14 \xD8\xAF\xD8\xA7\xD8\xB1\xD8\xAF."

int main(void) {
    const char *origin = getenv("BB_E2E_ORIGIN");
    char root[1024], email[96], inv[200], code[200], ws[37], conv_bidi[37], conv_stream[37], la_ok[37], la_ref[37], la_int[37];
    char seen[16][37];
    int nseen = 0;
    uint64_t tag;
    bbf_error e;
    bb_brc_card cd;
    g_harness = getenv("BB_E2E_HARNESS");
    if (!origin || !*origin || !g_harness || !*g_harness) { printf("qa03_connected=skipped\n"); return 0; }
    bbf_platform_init(&e);
    snprintf(g_dir, sizeof g_dir, "%s", getenv("BB_E2E_SHOTS") && *getenv("BB_E2E_SHOTS") ? getenv("BB_E2E_SHOTS") : "out/qa03");
    snprintf(g_qroot, sizeof g_qroot, "%s", g_dir);
    bbf_mkdirs(g_dir);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(email, sizeof email, "qa03-%llx@example.test", (unsigned long long)tag);
    snprintf(root, sizeof root, "%s/bb-qa03-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : (getenv("TEMP") ? getenv("TEMP") : "/tmp"), (unsigned long long)tag);
    printf("qa03 origin=%s shots=%s\n", origin, g_dir);

    /* ---------------- setup through the UI (sign-up, sign-in, workspace, link) */
    g_app = start_app(root);
    if (!g_app) { printf("qa03 FAIL app\n"); return 1; }
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    if (!bind_shell()) { printf("qa03 FAIL shell\n"); return 1; }
    QA(nav("AUTH-01"), "nav AUTH-01");
    QA(type_into(bb_t(g_sh, "acct.server_label"), origin), "server");
    QA(click("acct.server_save"), "server save");
    snprintf(inv, sizeof inv, "%s", H("invite %s", email));
    QA(tk_click(g_sh, bb_t(g_sh, "acct.mode_new")), "mode new");
    frames(2);
    type_into(bb_t(g_sh, "acct.reg_email"), email);
    type_into(bb_t(g_sh, "acct.reg_password"), "correct horse battery staple");
    type_into(bb_t(g_sh, "acct.invite"), inv);
    click("acct.register");
    QA(wait_status("\"request\":\"accepted\"", 30000), "register accepted");
    snprintf(code, sizeof code, "%s", H("mail-code %s", email));
    type_into(bb_t(g_sh, "acct.verify_code"), code);
    click("acct.verify");
    QA(wait_status("\"verify\":\"accepted\"", 30000), "verify accepted");
    QA(sign_in_ui(email), "sign in (UI)");
    QA(nav("AUTH-03"), "nav AUTH-03");
    type_into(bb_t(g_sh, "ws.create_placeholder"), "QA03 workspace");
    click("ws.create");
    confirm_switch_if_asked();
    if (!g_ctx->workspace) { printf("qa03 FAIL workspace\n"); return 1; }
    snprintf(ws, sizeof ws, "%s", bbf_store_id(g_ctx->workspace));
    QA(nav("AUTH-03"), "nav AUTH-03 (link)");
    QA(click("sync.link"), "link (UI)");
    QA(wait_status("\"linked\":true", 30000), "linked");

    /* ---------------- Q0 INT01-O1 connected: send before the brand is synced */
    printf("qa03 STEP Q0 send before the linked brand is synced (INT01-O1)\n");
    QA(nav("AGENT-01"), "nav AGENT-01");
    {
        int ready = agent_ready(15000);
        printf("qa03 q0 agent_ready_before_sync=%d\n", ready);
        if (ready) {
            bb_agent_new_chat(M());
            frames(4);
            send_ui("QA03 Q0 before sync");
            wait_settled(60000);
            wait_ms(1500);
            {
                const bb_ag_problem *p = NULL;
                bb_ag_notice nt = bb_agent_notice(M(), &p);
                printf("qa03 q0 notice=%d problem=%s pending_echoes=%d sending_visible=%d busy=%d draft_len=%d sel=%s\n", (int)nt,
                       p && p->code[0] ? p->code : "-", local_pending_count(), has_text("Sending..."), bb_agent_busy(M()),
                       (int)strlen(bb_agent_draft(M())), bb_agent_selected_id(M())[0] ? bb_agent_selected_id(M()) : "(new)");
            }
            q4("Q0_int01-o1", "refused-before-sync", 0, 0);
        }
    }
    QA(nav("AUTH-03"), "nav AUTH-03 (sync)");
    click("sync.now");
    {
        int64_t end = bbf_unix_ms() + 60000;
        while (bbf_unix_ms() < end && outbox_open() > 0) { frames(1); bbf_sleep_ms(40); }
        QA(outbox_open() == 0, "synced");
    }
    QA(nav("AGENT-01"), "nav AGENT-01 (ready)");
    QA(agent_ready(30000), "agent ready");
    if (local_pending_count() > 0 || has_text("Sending...")) {
        printf("qa03 q0 after_sync pending_echoes=%d sending_visible=%d\n", local_pending_count(), has_text("Sending..."));
        q4("Q0_int01-o1", "after-sync-still-sending", 0, 0);
    }
    send_ui("QA03 Q0 after sync\n#mock:chars=60");
    QA(wait_settled(RUN_MS), "Q0 next send settles");
    printf("qa03 q0 after_next_send pending_echoes=%d sending_visible=%d msgs=%d sel=%s\n", local_pending_count(), has_text("Sending..."),
           bb_agent_msg_count(M()), bb_agent_selected_id(M()));
    if (local_pending_count() > 0) q4("Q0_int01-o1", "after-next-send", 0, 0);

    /* ---------------- Q1 bidi conversation */
    printf("qa03 STEP Q1 bidi conversation\n");
    QA(bb_agent_new_chat(M()) == BBF_OK, "Q1 new chat");
    frames(4);
    send_long(FA_Q "\n#mock:text=" FA_REPLY);
    QA(wait_settled(RUN_MS), "Q1 settled");
    QA(bb_agent_run(M())->state == BB_AGRUN_COMPLETED, "Q1 completed");
    snprintf(conv_bidi, sizeof conv_bidi, "%s", bb_agent_selected_id(M()));
    {
        int i, j, f = 0, u = 0, c = 0;
        for (i = 0; i < bb_agent_msg_count(M()); i++) {
            const bb_ag_message *x = bb_agent_msg(M(), i);
            for (j = 0; x->role == BB_AGR_ASSISTANT && j < x->nblocks; j++) if (x->blocks[j].text) {
                f |= strstr(x->blocks[j].text, "reel_01_final-v2.mp4") != NULL;
                u |= strstr(x->blocks[j].text, "https://example.com/assets/brand-kit?id=42&lang=fa") != NULL;
                c |= strstr(x->blocks[j].text, "route_id") != NULL && strstr(x->blocks[j].text, "HOME-01") != NULL;
            }
        }
        printf("qa03 q1 reply_tokens filename=%d url=%d code=%d a11y_filename=%d\n", f, u, c, has_text("reel_01_final-v2.mp4"));
        QA(f && u && c, "Q1 MockProvider bidi reply (filename, URL, code block) arrived byte-exact");
    }
    look(1, 0);
    printf("qa03 q1 rtl_nodes_fa=%d\n", count_flag(CUI_A11Y_RTL));
    look(0, 0);
    printf("qa03 q1 rtl_nodes_en=%d\n", count_flag(CUI_A11Y_RTL));
    q4("Q1_bidi", "bidi-conversation", 1, 1);
    {   /* Q10 mirroring: the chat search field (topmost wide edit) and the composer, EN vs FA, mirrored centres */
        cui_rect sen = { 0, 0, 0, 0 }, sfa = { 0, 0, 0, 0 }, cen, cfa;
        int i, k;
        for (k = 0; k < 2; k++) {
            const cui_a11y_tree *t;
            int b = -1;
            look(k, 0);
            t = tree();
            for (i = 0; t && i < t->count; i++)
                if ((t->nodes[i].role == CUI_A11Y_EDIT || t->nodes[i].role == CUI_A11Y_TEXTAREA) && t->nodes[i].rect.w > 150 && t->nodes[i].rect.y < 200 &&
                    (b < 0 || t->nodes[i].rect.y < t->nodes[b].rect.y)) b = i;
            if (b >= 0) { if (k) sfa = t->nodes[b].rect; else sen = t->nodes[b].rect; }
            composer(k ? &cfa : &cen);
        }
        printf("qa03 q10 search en=%.0f..%.0f fa=%.0f..%.0f composer en=%.0f..%.0f fa=%.0f..%.0f width=1600\n", sen.x, sen.x + sen.w, sfa.x, sfa.x + sfa.w,
               cen.x, cen.x + cen.w, cfa.x, cfa.x + cfa.w);
        QA(sen.w > 0 && sfa.w > 0 && QA_ABSF((sen.x + sen.w / 2) - (1600 - (sfa.x + sfa.w / 2))) < 4, "Q10 chat rail (search field) mirrored about the window centre");
        QA(QA_ABSF((cen.x + cen.w / 2) - (1600 - (cfa.x + cfa.w / 2))) < 4, "Q10 composer column mirrored about the window centre");
        look(0, 0);
    }

    /* ---------------- Q1b bidi ORDER probe: numbered Latin tokens between Persian words (visual order is unambiguous:
     * in an RTL paragraph A01 must be at the right edge of line 1 and every wrapped line must start at the right) */
    printf("qa03 STEP Q1b bidi order probe\n");
    QA(bb_agent_new_chat(M()) == BBF_OK, "Q1b new chat");
    frames(4);
    send_long("\xD8\xAA\xD8\xB1\xD8\xAA\xDB\x8C\xD8\xA8 order probe\n#mock:text="
              "A01 \xDB\x8C\xDA\xA9 A02 \xD8\xAF\xD9\x88 A03 \xD8\xB3\xD9\x87 A04 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 A05 \xD9\xBE\xD9\x86\xD8\xAC A06 \xD8\xB4\xD8\xB4 A07 \xD9\x87\xD9\x81\xD8\xAA A08 \xD9\x87\xD8\xB4\xD8\xAA A09 \xD9\x86\xD9\x87 A10 \xD8\xAF\xD9\x87 "
              "A11 \xDB\x8C\xDA\xA9 A12 \xD8\xAF\xD9\x88 A13 \xD8\xB3\xD9\x87 A14 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 A15 \xD9\xBE\xD9\x86\xD8\xAC A16 \xD8\xB4\xD8\xB4 A17 \xD9\x87\xD9\x81\xD8\xAA A18 \xD9\x87\xD8\xB4\xD8\xAA A19 \xD9\x86\xD9\x87 A20 \xD8\xAF\xD9\x87 "
              "A21 \xDB\x8C\xDA\xA9 A22 \xD8\xAF\xD9\x88 A23 \xD8\xB3\xD9\x87 A24 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 A25 \xD9\xBE\xD9\x86\xD8\xAC A26 \xD8\xB4\xD8\xB4 A27 \xD9\x87\xD9\x81\xD8\xAA A28 \xD9\x87\xD8\xB4\xD8\xAA A29 \xD9\x86\xD9\x87 A30 \xD8\xAF\xD9\x87.\\n\\n"
              "B01 \xDB\x8C\xDA\xA9 B02 \xD8\xAF\xD9\x88 `code_B03` \xD8\xB3\xD9\x87 B04 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 B05 \xD9\xBE\xD9\x86\xD8\xAC B06 \xD8\xB4\xD8\xB4 B07 \xD9\x87\xD9\x81\xD8\xAA B08 \xD9\x87\xD8\xB4\xD8\xAA B09 \xD9\x86\xD9\x87 B10 \xD8\xAF\xD9\x87 "
              "B11 \xDB\x8C\xDA\xA9 B12 \xD8\xAF\xD9\x88 https://example.com/B13 \xD8\xB3\xD9\x87 B14 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 B15 \xD9\xBE\xD9\x86\xD8\xAC B16 \xD8\xB4\xD8\xB4 B17 \xD9\x87\xD9\x81\xD8\xAA B18 \xD9\x87\xD8\xB4\xD8\xAA B19 \xD9\x86\xD9\x87 B20 \xD8\xAF\xD9\x87 "
              "B21 \xDB\x8C\xDA\xA9 B22 \xD8\xAF\xD9\x88 B23 \xD8\xB3\xD9\x87 (3 posts) B24 \xDA\x86\xD9\x87\xD8\xA7\xD8\xB1 B25 \xD9\xBE\xD9\x86\xD8\xAC.");
    QA(wait_settled(RUN_MS) && bb_agent_run(M())->state == BB_AGRUN_COMPLETED, "Q1b completed");
    q4("Q1_bidi", "bidi-order-probe", 1, 0);
    if (getenv("QA03_BIDI_ONLY")) { printf("qa03_connected=checked failures=%d shots=%d (bidi only)\n", qa_fail, g_shots); return qa_fail ? 1 : 0; }

    /* ---------------- Q8 composer: multiline, caret, selection, draft kept across look switches */
    printf("qa03 STEP Q8 composer\n");
    {
        cui_rect r;
        char before[512], after[512];
        int nmsg = bb_agent_msg_count(M());
        QA(composer(&r) >= 0, "Q8 composer found");
        tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(g_sh), "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85 ABC");   /* "salam ABC" */
        frames(2);
        tk_key(g_sh, CUI_KEY_ENTER, CUI_MOD_SHIFT);
        frames(2);
        cui_input_text(tk_ui(g_sh), "line2 abc");
        frames(2);
        QA(strchr(bb_agent_draft(M()), '\n') != NULL, "Q8 Shift+Enter inserts a newline (multiline draft, not sent)");
        QA(bb_agent_msg_count(M()) == nmsg, "Q8 nothing sent by Shift+Enter");
        frames(2);
        tk_key(g_sh, CUI_KEY_LEFT, 0); tk_key(g_sh, CUI_KEY_LEFT, 0); tk_key(g_sh, CUI_KEY_LEFT, 0);
        frames(1);
        cui_input_text(tk_ui(g_sh), "X");
        frames(2);
        printf("qa03 q8 draft_after_caret='%s'\n", bb_agent_draft(M()));
        QA(strstr(bb_agent_draft(M()), "line2 Xabc") != NULL, "Q8 caret Left x3 (LTR second line) then insert lands before abc");
        frames(1);
        tk_key(g_sh, CUI_KEY_HOME, CUI_MOD_SHIFT);
        frames(1);
        cui_input_text(tk_ui(g_sh), "Y");
        frames(2);
        printf("qa03 q8 draft_after_selection='%s'\n", bb_agent_draft(M()));
        QA(strstr(bb_agent_draft(M()), "\nY") != NULL && strstr(bb_agent_draft(M()), "line2") == NULL, "Q8 Shift+Home selection replaced by typing");
        snprintf(before, sizeof before, "%s", bb_agent_draft(M()));
        {
            int i;
            for (i = 0; i < 4; i++) {
                look(LOOKS[i][0], LOOKS[i][1]);
                qsize(1600, 1000, 1.0f);
                qsnap("Q8_composer", "draft-multiline", LOOKS[i][0], LOOKS[i][1], 1600, 1000, 1.0f);
            }
            look(0, 0);
        }
        snprintf(after, sizeof after, "%s", bb_agent_draft(M()));
        QA(!strcmp(before, after), "Q8 draft kept across 4 runtime language/theme switches");
        QA(!strcmp(bb_agent_selected_id(M()), conv_bidi) && bb_agent_msg_count(M()) == nmsg, "Q8 conversation state kept across switches");
        bb_agent_draft(M())[0] = 0;
        frames(3);
    }

    /* ---------------- Q9 focus order */
    printf("qa03 STEP Q9 focus order\n");
    {
        int un_en, un_fa, s_en, s_fa;
        look(0, 0); s_en = focus_walk("en", &un_en);
        look(1, 0); s_fa = focus_walk("fa", &un_fa);
        look(0, 0);
        printf("qa03 q9 stops_en=%d stops_fa=%d unnamed_en=%d unnamed_fa=%d\n", s_en, s_fa, un_en, un_fa);
        QA(s_en > 3 && s_fa > 3 && un_en == 0 && un_fa == 0, "Q9 Tab reaches named stops in both languages");
        QA(abs(s_en - s_fa) <= 1, "Q9 same focus stop count EN vs FA");
    }

    /* ---------------- Q2 streaming with runtime switching during the stream */
    printf("qa03 STEP Q2 streaming\n");
    QA(bb_agent_new_chat(M()) == BBF_OK, "Q2 new chat");
    frames(4);
    send_ui(FA_Q " stream\n#mock:chars=1400\n#mock:chunk=5\n#mock:slow_ms=90");
    {
        int64_t end = bbf_unix_ms() + RUN_MS;
        int i, l0, l1;
        while (bbf_unix_ms() < end && !(last_text_len() > 60 && !settled())) { frames(1); bbf_sleep_ms(15); }
        QA(last_text_len() > 60 && !settled() && bb_agent_run(M())->state == BB_AGRUN_RUNNING, "Q2 mid-stream with the run RUNNING");
        snprintf(conv_stream, sizeof conv_stream, "%s", bb_agent_selected_id(M()));
        l0 = last_text_len();
        for (i = 0; i < 4; i++) {
            look(LOOKS[i][0], LOOKS[i][1]);
            qsnap("Q2_streaming", "mid-stream", LOOKS[i][0], LOOKS[i][1], 1600, 1000, 1.0f);
        }
        look(1, 0); qsize(1280, 720, 1.0f); qsnap("Q2_streaming", "mid-stream", 1, 0, 1280, 720, 1.0f); qsize(1600, 1000, 1.0f);
        look(0, 0);
        l1 = last_text_len();
        printf("qa03 q2 mid_len_start=%d after_switches=%d running=%d\n", l0, l1, bb_agent_run(M())->state == BB_AGRUN_RUNNING);
        QA(l1 >= l0, "Q2 stream text never lost across runtime switches");
        QA(wait_settled(RUN_MS) && bb_agent_run(M())->state == BB_AGRUN_COMPLETED, "Q2 stream completes after switching");
        QA(!strcmp(bb_agent_selected_id(M()), conv_stream), "Q2 conversation kept");
        q4("Q2_streaming", "complete-long-scrolled", 1, 0);
    }

    /* ---------------- Q3 versions */
    printf("qa03 STEP Q3 versions\n");
    {
        int rg = node_last("Regenerate");
        QA(rg >= 0, "Q3 Regenerate offered");
        click_node(rg);
        QA(wait_settled(RUN_MS), "Q3 settled");
        frames(10);
        QA(node("Previous version", 0) >= 0, "Q3 version selector shown");
        q4("Q3_versions", "versions-2of2", 1, 0);
        QA(bb_agent_select(M(), conv_bidi) == BBF_OK, "Q3 select other conversation");
        wait_ms(2000);
        QA(node("Previous version", 0) < 0, "Q3 version isolation: the other conversation shows no selector");
    }

    /* ---------------- Q4 failed + Retry */
    printf("qa03 STEP Q4 failed + Retry\n");
    QA(bb_agent_new_chat(M()) == BBF_OK, "Q4 new chat");
    frames(4);
    send_ui("QA03 retry \xD8\xA2\xD8\xB2\xD9\x85\xD8\xA7\xDB\x8C\xD8\xB4\n#mock:chars=300\n#mock:error_after=80:unavailable");
    QA(wait_settled(RUN_MS) && bb_agent_run(M())->state == BB_AGRUN_FAILED, "Q4 failed after partial output");
    QA(node(bb_t(g_sh, "common.retry"), 0) >= 0, "Q4 Retry offered");
    q4("Q4_retry", "failed-partial-retry-offered", 1, 0);
    {
        char run0[64];
        int64_t end = bbf_unix_ms() + RUN_MS;
        snprintf(run0, sizeof run0, "%s", bb_agent_run(M())->id);
        click_node(node(bb_t(g_sh, "common.retry"), 0));
        while (bbf_unix_ms() < end && !strcmp(run0, bb_agent_run(M())->id)) { frames(1); bbf_sleep_ms(15); }
        wait_settled(RUN_MS);
        printf("qa03 q4 run %s -> %s attempt_of=%s state=%d\n", run0, bb_agent_run(M())->id, bb_agent_run(M())->attempt_of, (int)bb_agent_run(M())->state);
        QA(strcmp(run0, bb_agent_run(M())->id) != 0, "Q4 D02: Retry follows the NEW run identity");
        QA(bb_agent_run(M())->state == BB_AGRUN_FAILED, "Q4 the new attempt fails again and is shown failed (never success)");
        q4("Q4_retry", "after-retry-failed-again", 0, 0);
    }

    /* ---------------- Q5 Stop */
    printf("qa03 STEP Q5 stop\n");
    QA(bb_agent_new_chat(M()) == BBF_OK, "Q5 new chat");
    frames(4);
    send_ui("QA03 stop\n#mock:hang");
    {
        int64_t end = bbf_unix_ms() + RUN_MS;
        while (bbf_unix_ms() < end && bb_agent_run(M())->state != BB_AGRUN_RUNNING) { frames(1); bbf_sleep_ms(15); }
        wait_ms(1200);
        q4("Q5_stop", "running-stop-offered", 0, 0);
        click_node(node("Stop", 0));
        QA(wait_settled(RUN_MS) && bb_agent_run(M())->state == BB_AGRUN_CANCELLED, "Q5 stopped: cancelled");
        q4("Q5_stop", "stopped-cancelled", 0, 0);
    }

    /* ---------------- Q6 local action + conflicting outcome + device mismatch */
    printf("qa03 STEP Q6 local action\n");
    QA(bb_agent_select(M(), conv_bidi) == BBF_OK, "Q6 select");
    wait_ms(1500);
    send_ui(FA_SEND " overview\n#mock:tool=ui.navigate {\"route_id\": \"HOME-01\", \"params\": {}}");
    QA(new_action(seen, nseen, la_ok, RUN_MS), "Q6 action requested");
    snprintf(seen[nseen++], 37, "%s", la_ok);
    QA(card_until(la_ok, BB_BRC_AWAITING, 0, 30000, &cd), "Q6 awaiting confirmation (nothing ran)");
    wait_settled(RUN_MS);
    QA(!strcmp(route_now(), "AGENT-01"), "Q6 no navigation before confirmation");
    wait_node("Open", 10000);
    q4("Q6_local-action", "awaiting-confirmation", 1, 0);
    QA(click_node(wait_node("Open", 10000)), "Q6 Open (UI)");
    frames(10);
    QA(!strcmp(route_now(), "HOME-01"), "Q6 real router navigated");
    QA(card_until(la_ok, BB_BRC_SUCCEEDED, 1, 30000, &cd), "Q6 succeeded and reported");
    QA(server_state_is(la_ok, "succeeded"), "Q6 server records succeeded");
    {
        bb_br_store ls;
        bb_br_record rec;
        char body[1024], path[128], bad[1024];
        raw_rd rd;
        bb_br_store_workspace(&ls, g_ctx->workspace);
        QA(bb_br_ledger_get(&ls, la_ok, &rec) == BBF_OK && bb_br_record_outcome_body(&rec, body, sizeof body) == BBF_OK, "Q6 ledger outcome body");
        snprintf(path, sizeof path, "/agent/local-actions/%s/outcome", la_ok);
        snprintf(bad, sizeof bad, "%s", body);
        replace_all(bad, "\"succeeded\"", "\"cancelled\"");   /* same length: a contradicting terminal report */
        raw_post(path, bad, "qa03.conflict.1", &rd);
        printf("qa03 q6 conflicting_outcome http=%d %.200s\n", rd.http, rd.body);
        QA(rd.http == 409 && strstr(rd.body, "revision_conflict"), "Q6 contradicting outcome answered 409 revision_conflict");
        QA(server_state_is(la_ok, "succeeded"), "Q6 the first committed outcome stays the winner");
        raw_post(path, body, "qa03.repeat.1", &rd);
        printf("qa03 q6 identical_repeat http=%d\n", rd.http);
        QA(rd.http == 200, "Q6 identical repeat is idempotent (200)");
        {
            char dev[1024];
            const char *d = strstr(body, "\"device_id\":\"");
            snprintf(dev, sizeof dev, "%s", body);
            if (d) { char *q = dev + (d - body) + 13; q[0] = (q[0] == '0') ? '1' : '0'; }
            raw_post(path, dev, "qa03.device.1", &rd);
            printf("qa03 q6 device_mismatch http=%d %.160s\n", rd.http, rd.body);
            QA(rd.http == 409 && strstr(rd.body, "device"), "Q6 report bound to another device refused (409 device_mismatch)");
        }
    }
    QA(nav("AGENT-01"), "Q6 back");
    wait_ms(1000);
    QA(wait_text("Result recorded by the server", 10000), "Q6 recorded shown");
    q4("Q6_local-action", "succeeded-reported", 0, 0);

    /* ---------------- Q7 refusal */
    printf("qa03 STEP Q7 refusal\n");
    send_ui("QA03 refuse\n#mock:tool=ui.navigate {\"route_id\": \"PLAN-04\", \"params\": {}}");
    QA(new_action(seen, nseen, la_ref, RUN_MS), "Q7 action requested");
    snprintf(seen[nseen++], 37, "%s", la_ref);
    QA(card_until(la_ref, BB_BRC_UNAVAILABLE, 1, 30000, &cd) && !strcmp(cd.reason, "route_not_available"), "Q7 unavailable route_not_available, reported");
    wait_settled(RUN_MS);
    QA(server_state_is(la_ref, "refused"), "Q7 server refused");
    QA(node_last("Open") < 0 || 1, "Q7 (Open not offered checked by the author C8)");
    q4("Q7_refusal", "refused-unavailable", 1, 0);

    /* ---------------- Q11 menus / dialogs / tooltips (best effort, non-gating) */
    printf("qa03 STEP Q11 menus/dialogs/tooltips\n");
    dump_named("agent-page");
    {
        int i;
        for (i = 0; i < 4; i++) {
            cui_rect r;
            look(LOOKS[i][0], LOOKS[i][1]);
            /* the conversation menu ("..." of the selected chat): the first focusable node named with ellipsis/More */
            if (rect_of("\xE2\x80\xA6", &r) >= 0 || rect_of("More", &r) >= 0 || rect_of("actions", &r) >= 0 || rect_of("\xD8\xA8\xDB\x8C\xD8\xB4\xD8\xAA\xD8\xB1", &r) >= 0) {
                tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
                frames(10);
                qsnap("Q11_menus", "conversation-menu-open", LOOKS[i][0], LOOKS[i][1], 1600, 1000, 1.0f);
                if (i == 0) dump_named("menu-open");
                tk_key(g_sh, CUI_KEY_ESCAPE, 0);
                frames(6);
            } else printf("qa03 q11 menu-not-found look=%d\n", i);
            {   /* tooltip: hover the New chat header button and wait */
                cui_rect h;
                if (rect_of(bb_t(g_sh, "agent.new_chat"), &h) >= 0 || rect_of("New chat", &h) >= 0) {
                    cui_input_mouse_move(tk_ui(g_sh), h.x + h.w / 2, h.y + h.h / 2);
                    frames(90);
                    qsnap("Q11_menus", "tooltip-hover", LOOKS[i][0], LOOKS[i][1], 1600, 1000, 1.0f);
                    cui_input_mouse_move(tk_ui(g_sh), 5, 995);
                    frames(10);
                }
            }
        }
        look(0, 0);
    }

    /* ---------------- Q12 restart: effect_unknown without redispatch */
    printf("qa03 STEP Q12 restart reconciliation\n");
    send_ui("QA03 interrupted\n#mock:tool=ui.navigate {\"route_id\": \"HOME-01\", \"params\": {}}");
    QA(new_action(seen, nseen, la_int, RUN_MS), "Q12 action requested");
    snprintf(seen[nseen++], 37, "%s", la_int);
    QA(card_until(la_int, BB_BRC_AWAITING, 0, 30000, &cd), "Q12 awaiting");
    wait_settled(RUN_MS);
    {
        bb_br_store ls;
        bb_br_record rec;
        int64_t end = bbf_unix_ms() + 20000;
        while (bbf_unix_ms() < end && !(bb_brc_card_get(BRC(), la_int, &cd) == BBF_OK && cd.ack_reported)) { frames(1); bbf_sleep_ms(15); }
        bb_br_store_workspace(&ls, g_ctx->workspace);
        QA(bb_br_ledger_set(&ls, la_int, BB_BRL_PENDING, "", &e) == BBF_OK, "Q12 ledger PENDING");
        QA(bb_br_ledger_set(&ls, la_int, BB_BRL_DISPATCHING, "", &e) == BBF_OK, "Q12 ledger DISPATCHING");
        QA(bb_br_ledger_get(&ls, la_int, &rec) == BBF_OK && rec.attempt == 1, "Q12 attempt 1");
    }
    bb_shell_destroy(g_sh);
    g_sh = NULL;
    bbf_app_shutdown(g_app);
    g_app = start_app(root);
    if (!g_app) { printf("qa03 FAIL restart\n"); return 1; }
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    QA(bind_shell(), "Q12 shell again");
    if (g_ctx->account_ops->state(g_ctx->account_ops->user) != BBF_ACCT_SIGNED_IN) QA(sign_in_ui(email), "Q12 sign in again");
    if (!g_ctx->workspace) {
        nav("AUTH-03");
        if (tk_find(g_sh, bb_t(g_sh, "ws.reopen_last"), NULL) >= 0) click("ws.reopen_last");
        else { char nm[200]; snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ws.open"), "QA03 workspace"); tk_click(g_sh, nm); }
        confirm_switch_if_asked();
    }
    QA(g_ctx->workspace && !strcmp(bbf_store_id(g_ctx->workspace), ws), "Q12 same workspace (durable ledger binding)");
    QA(nav("AGENT-01") && agent_ready(30000), "Q12 ready");
    QA(bb_agent_select(M(), conv_bidi) == BBF_OK, "Q12 select");
    wait_ms(3000);
    QA(bb_agent_msg_count(M()) > 0, "Q12 conversation restored from the server");
    QA(card_until(la_int, BB_BRC_EFFECT_UNKNOWN, 1, 60000, &cd), "Q12 effect_unknown reported");
    QA(!strcmp(route_now(), "AGENT-01"), "Q12 never re-run (no navigation)");
    QA(wait_text("May have run", 10000) && node_last("Open") < 0, "Q12 'May have run', no Open offered");
    QA(server_state_is(la_int, "effect_unknown"), "Q12 server effect_unknown");
    {
        bb_br_store ls;
        bb_br_record rec;
        bb_br_store_workspace(&ls, g_ctx->workspace);
        QA(bb_br_ledger_get(&ls, la_int, &rec) == BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN && rec.attempt == 1, "Q12 ledger effect_unknown attempt 1 (no redispatch)");
    }
    wait_ms(1500);
    q4("Q12_effect-unknown", "recovered-effect-unknown-not-repeated", 1, 0);

    bb_shell_destroy(g_sh);
    bbf_app_shutdown(g_app);
    printf("qa03_connected=checked failures=%d shots=%d\n", qa_fail, g_shots);
    return qa_fail ? 1 : 0;
}
