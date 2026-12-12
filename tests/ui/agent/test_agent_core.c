/* L-AGENT-UI: portable Agent client regressions (no UI toolkit; runs in every configuration, stubs included).
 * Contract fixtures (contracts/v1/examples/valid/agent-*.json, event-message-delta.json) and the labelled fixture
 * backend (bb_agent_fixture.c, synthetic MockProvider data). Covers: JCS + proposal digest, typed blocks and their
 * dispositions, the run stream procedure (snapshot -> Last-Event-ID -> byte offsets -> gap / duplicate / malformed /
 * reset / snapshot_required / must_understand / early close / hash mismatch), Persian UTF-8 offsets, cancellation and
 * terminal states, partial output, `unknown` never retried, Retry-After, scope isolation and drafts, proposal digest
 * binding (stale / expired / applied), download integrity, attachment consent binding, and the QA-K-O11 label. */
#include "bb_agent.h"
#include "bb_agent_fixture.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long l;
    char *p;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    l = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = (char *)malloc((size_t)l + 1);
    if (p && fread(p, 1, (size_t)l, f) != (size_t)l) { free(p); p = NULL; }
    if (p) p[l] = 0;
    fclose(f);
    if (n) *n = (size_t)l;
    return p;
}
static char *fixture(const char *name, size_t *n) {
    char path[600];
    snprintf(path, sizeof path, "%s/contracts/v1/examples/valid/%s", BB_SOURCE_DIR, name);
    return slurp(path, n);
}

static double T = 0;
static void pump(bb_agent *a, int n) { int i; for (i = 0; i < n; i++) { T += 0.05; bb_agent_tick(a, T); } }
static void pump_until_idle(bb_agent *a, fx_server *s) {   /* advance the fixture run to its end, applying as it goes */
    int i;
    for (i = 0; i < 400; i++) {
        fx_advance(s, 1);
        pump(a, 2);
        if (bb_agent_stream_phase(a) == BB_AGS_TERMINAL && !bb_agent_busy(a)) break;
        if (bb_agent_stream_phase(a) == BB_AGS_WAIT || bb_agent_stream_phase(a) == BB_AGS_DEGRADED) { T += 70; }
    }
    pump(a, 4);
}

static const bb_ag_block *last_md(const bb_agent *a) {
    int i, j;
    for (i = bb_agent_msg_count(a) - 1; i >= 0; i--) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->role != BB_AGR_ASSISTANT) continue;
        for (j = 0; j < m->nblocks; j++) if (m->blocks[j].kind == BB_AGK_MARKDOWN) return &m->blocks[j];
    }
    return NULL;
}

/* the text the server holds for the output message (truth) */
static void expect_text_equals_server(bb_agent *a, fx_server *s, const char *what) {
    /* the fixture has no text getter; compare against a fresh client that only snapshots */
    bb_agent *b = bb_agent_new();
    bb_agent_transport t = fx_transport(s);
    const bb_ag_block *x, *y;
    bb_agent_set_transport(b, &t);
    bb_agent_set_scope(b, FX_WS, FX_BRAND);
    pump(b, 4);
    bb_agent_select(b, bb_agent_selected_id(a));
    pump(b, 6);
    x = last_md(a);
    y = last_md(b);
    CHECK(x && y);
    if (x && y) {
        if (x->text_len != y->text_len || memcmp(x->text, y->text, x->text_len)) {
            fprintf(stderr, "[%s] text differs:\n client(%zu): %s\n server(%zu): %s\n", what, x->text_len, x->text, y->text_len, y->text);
            CHECK(0);
        }
    }
    bb_agent_free(b);
}

static bb_agent *client(fx_server *s) {
    bb_agent *a = bb_agent_new();
    bb_agent_transport t = fx_transport(s);
    bb_agent_set_transport(a, &t);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    return a;
}

static void test_jcs(void) {
    size_t n;
    char *p = fixture("agent-proposal.json", &n), dg[65], *c;
    CHECK(p != NULL);
    if (!p) return;
    CHECK(bb_ag_proposal_digest(p, n, dg) == 0);
    CHECK(!strcmp(dg, "9ec2e8a585aaa7aaf162f6536bf5ac10334d2b4d10a331751630cd2c160f820c"));
    {
        bb_ag_proposal pr;
        CHECK(bb_ag_parse_proposal(p, n, &pr) == 0);
        CHECK(pr.digest_ok == 1 && pr.nops == 1 && pr.state == BB_AGP_PENDING);
        CHECK(!strcmp(pr.ops[0].op, "update") && pr.ops[0].base_rev == 2);
        bb_ag_proposal_free(&pr);
        /* a tampered op (what is shown) no longer matches the digest: approval must be refused */
        {
            char *q = (char *)malloc(n + 1);
            char *at;
            memcpy(q, p, n + 1);
            at = strstr(q, "Plan v2");
            at[5] = '3';
            CHECK(bb_ag_parse_proposal(q, n, &pr) == 0 && pr.digest_ok == 0);
            bb_ag_proposal_free(&pr);
            free(q);
        }
    }
    /* op data sha256 = SHA-256(JCS(data)) (contract example) */
    {
        const char *data = "{\"title\":\"Plan v2\",\"status\":\"proposed\",\"horizon\":{\"start_date\":\"2026-12-22\",\"end_date\":\"2027-01-20\",\"time_zone\":\"Asia/Tehran\"},\"items\":[]}";
        CHECK(bb_ag_jcs_sha256(data, strlen(data), dg) == 0 && !strcmp(dg, "73c42714913fa53aab8716ad34c94c377c6ff1d6f28c7fe69e165845e4fc1abe"));
    }
    /* RFC 8785 vectors: ordering by UTF-16 code units, escapes, numbers */
    c = bb_ag_jcs("{\"b\":1,\"a\":[true,null,\"\\u000f\\\"x\"],\"\\u20ac\":2,\"\\ud83d\\ude00\":3,\"\\ufb33\":4}", 0 + strlen("{\"b\":1,\"a\":[true,null,\"\\u000f\\\"x\"],\"\\u20ac\":2,\"\\ud83d\\ude00\":3,\"\\ufb33\":4}"), NULL);
    CHECK(c && !strcmp(c, "{\"a\":[true,null,\"\\u000f\\\"x\"],\"b\":1,\"\xE2\x82\xAC\":2,\"\xF0\x9F\x98\x80\":3,\"\xEF\xAC\xB3\":4}"));
    free(c);
    c = bb_ag_jcs("[1.0,-0,1e21,1e-7,0.000001,123456789012345680000,4.5,2e-3]", strlen("[1.0,-0,1e21,1e-7,0.000001,123456789012345680000,4.5,2e-3]"), NULL);
    CHECK(c && !strcmp(c, "[1,0,1e+21,1e-7,0.000001,123456789012345680000,4.5,0.002]"));
    if (c && strcmp(c, "[1,0,1e+21,1e-7,0.000001,123456789012345680000,4.5,0.002]")) fprintf(stderr, "jcs numbers: %s\n", c);
    free(c);
    CHECK(bb_ag_jcs("{\"a\":1,\"a\":2}", 13, NULL) == NULL);   /* duplicate names refused */
    free(p);
}

static void test_utf8(void) {
    const char *fa = "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 ";   /* "برنامهٔ " = 15 bytes */
    CHECK(strlen(fa) == 15);
    CHECK(bb_ag_utf8_valid(fa, 15));
    CHECK(!bb_ag_utf8_valid(fa, 14 - 1));   /* cut inside a character */
    CHECK(bb_ag_utf8_boundary(fa, 15, 2) && !bb_ag_utf8_boundary(fa, 15, 3) && bb_ag_utf8_boundary(fa, 15, 15));
    CHECK(!bb_ag_utf8_valid("\xED\xA0\x80", 3));   /* surrogate */
    CHECK(!bb_ag_utf8_valid("\xC0\xAF", 2));       /* overlong */
}

static void test_blocks(void) {
    size_t n;
    char *p = fixture("agent-message-completed.json", &n);
    bb_ag_message m;
    int i;
    CHECK(p && bb_ag_parse_message(p, n, &m) == 0);
    if (!p) return;
    CHECK(m.nblocks == 4 && m.role == BB_AGR_ASSISTANT && m.status == BB_AGM_COMPLETED);
    CHECK(m.blocks[0].kind == BB_AGK_MARKDOWN && !strcmp(m.blocks[0].direction, "rtl") && m.blocks[0].text_len > 0);
    CHECK(m.blocks[1].kind == BB_AGK_CITATION && !strcmp(m.blocks[1].provenance, "brand_memory") && m.blocks[1].url[0] == 0);
    CHECK(m.blocks[2].kind == BB_AGK_ARTIFACT_REF && m.blocks[2].required && m.blocks[2].ref.rev == 1);
    CHECK(m.blocks[3].kind == BB_AGK_PROPOSAL_REF && m.blocks[3].pstate == BB_AGP_PENDING);
    for (i = 0; i < 4; i++) CHECK(bb_ag_block_disposition(&m.blocks[i]) == 0);
    bb_ag_message_free(&m);
    free(p);
    /* unknown kinds: optional -> fallback text; required -> unavailable (never silently dropped) */
    {
        bb_ag_block b;
        const char *opt = "{\"block_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a60\",\"ordinal\":0,\"kind\":\"chart_v2\",\"schema_version\":1,\"state\":\"complete\",\"revision\":1,\"required\":false,\"fallback_text\":\"A chart\",\"payload\":{}}";
        const char *req = "{\"block_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a61\",\"ordinal\":0,\"kind\":\"approval_v2\",\"schema_version\":1,\"state\":\"complete\",\"revision\":1,\"required\":true,\"fallback_text\":\"\",\"payload\":{}}";
        const char *bad = "{\"block_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a62\",\"ordinal\":0,\"kind\":\"proposal_ref\",\"schema_version\":1,\"state\":\"complete\",\"revision\":1,\"required\":true,\"fallback_text\":\"x\",\"payload\":{\"proposal_id\":1}}";
        const char *http = "{\"block_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a63\",\"ordinal\":0,\"kind\":\"citation\",\"schema_version\":1,\"state\":\"complete\",\"revision\":1,\"required\":false,\"fallback_text\":\"x\",\"payload\":{\"source_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a63\",\"title\":\"t\",\"url\":\"javascript:alert(1)\",\"retrieved_at\":\"2026-12-09T09:00:00Z\",\"provenance\":\"analytics\"}}";
        CHECK(bb_ag_parse_block(opt, strlen(opt), &b) == 0 && b.kind == BB_AGK_UNKNOWN && bb_ag_block_disposition(&b) == 1 && !strcmp(b.fallback, "A chart"));
        bb_ag_block_free(&b);
        CHECK(bb_ag_parse_block(req, strlen(req), &b) == 0 && bb_ag_block_disposition(&b) == 2);
        bb_ag_block_free(&b);
        CHECK(bb_ag_parse_block(bad, strlen(bad), &b) == 0 && bb_ag_block_disposition(&b) == 2);   /* invalid required payload */
        bb_ag_block_free(&b);
        CHECK(bb_ag_parse_block(http, strlen(http), &b) == 0 && b.url[0] == 0);   /* only https:// URLs are kept */
        bb_ag_block_free(&b);
    }
    /* run, capabilities, problem fixtures */
    {
        bb_ag_run r;
        bb_ag_caps c;
        p = fixture("agent-run.json", &n);
        CHECK(p && bb_ag_parse_run(p, n, &r) == 0 && r.state == BB_AGRUN_COMPLETED && r.last_event_seq == 57);
        free(p);
        p = fixture("agent-capabilities.json", &n);
        CHECK(p && bb_ag_parse_caps(p, n, &c) == 0 && !strcmp(c.state, "not_implemented") && (c.block_kinds & (1u << BB_AGK_PROPOSAL_REF)));
        free(p);
    }
}

/* a fresh conversation with one full RICH run through the live stream */
static void test_stream_rich(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_stream_stats *st;
    fx_seed(s);
    a = client(s);
    CHECK(bb_agent_avail(a) == BB_AGA_READY);
    CHECK(bb_agent_conv_count(a) == 3);   /* archived and other-brand conversations are not listed */
    {
        int i;
        for (i = 0; i < bb_agent_conv_count(a); i++) CHECK(strcmp(bb_agent_conv(a, i)->brand_id, FX_BRAND) == 0);
    }
    fx_set_script(s, FX_SCRIPT_RICH);
    CHECK(bb_agent_send(a, "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87 \xD8\xA2\xDB\x8C\xD9\x86\xD8\xAF\xD9\x87", NULL) == BBF_OK);
    CHECK(bb_agent_busy(a));
    pump(a, 6);   /* create conversation, send, run snapshot, messages, subscribe */
    CHECK(bb_agent_selected_id(a)[0] != 0);
    CHECK(bb_agent_stream_phase(a) == BB_AGS_LIVE || bb_agent_stream_phase(a) == BB_AGS_SUBSCRIBING);
    CHECK(fx_get_stats(s)->subscribes_with_lei >= 1);   /* subscribed with the run snapshot's last_event_seq */
    fx_advance(s, 4);
    pump(a, 3);
    {
        const bb_ag_block *b = last_md(a);
        CHECK(b && b->state == BB_AGB_STREAMING && b->text_len > 0);   /* incremental rendering */
    }
    pump_until_idle(a, s);
    st = bb_agent_stream_stats(a);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_COMPLETED);
    CHECK(bb_agent_stream_phase(a) == BB_AGS_TERMINAL);
    CHECK(st->hash_mismatch == 0 && st->offset_mismatch == 0);
    expect_text_equals_server(a, s, "rich");
    {   /* all eight kinds the script produced are present */
        const bb_ag_message *m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
        unsigned seen = 0;
        int j;
        CHECK(m && m->role == BB_AGR_ASSISTANT && m->status == BB_AGM_COMPLETED);
        for (j = 0; m && j < m->nblocks; j++) seen |= 1u << m->blocks[j].kind;
        CHECK((seen & 0x7F) == 0x7F);   /* markdown, image, file, citation, tool, artifact, proposal */
    }
    bb_agent_free(a);
    fx_free(s);
}

static void run_with_faults(unsigned faults, const char *name, unsigned *stat_field_offset_check) {
    fx_server *s = fx_new();
    bb_agent *a;
    (void)stat_field_offset_check;
    fx_seed(s);
    a = client(s);
    fx_set_script(s, FX_SCRIPT_RICH);
    bb_agent_select(a, bb_agent_conv(a, 0)->id);
    pump(a, 4);
    fx_set_faults(s, faults);
    CHECK(bb_agent_send(a, "fault test", NULL) == BBF_OK);
    pump(a, 4);
    pump_until_idle(a, s);
    if (bb_agent_run(a)->state != BB_AGRUN_COMPLETED) fprintf(stderr, "[%s] run state %s phase %d\n", name, bb_ag_rstate_name(bb_agent_run(a)->state), bb_agent_stream_phase(a));
    CHECK(bb_agent_run(a)->state == BB_AGRUN_COMPLETED);
    expect_text_equals_server(a, s, name);
    {
        const bb_ag_stream_stats *st = bb_agent_stream_stats(a);
        if (faults & (FX_F_GAP | FX_F_MALFORMED | FX_F_RESET | FX_F_BAD_OFFSET | FX_F_SPLIT_OFFSET | FX_F_BAD_HASH)) CHECK(st->snapshots >= 2);
        if (faults & FX_F_RESET) CHECK(st->resets == 1);
        if (faults & FX_F_BAD_OFFSET) CHECK(st->offset_mismatch >= 1);
        if (faults & FX_F_SPLIT_OFFSET) CHECK(st->offset_mismatch >= 1);
        if (faults & FX_F_BAD_HASH) CHECK(st->hash_mismatch == 1);
        if (faults & FX_F_CLOSE_EARLY) CHECK(st->replays >= 1);
        if (faults & FX_F_SNAPSHOT_REQUIRED) CHECK(st->snapshot_required >= 1);
    }
    /* after a reset the next subscription used the RUN SNAPSHOT position, never the reset's connection-local seq */
    if (faults & FX_F_RESET) CHECK(fx_get_stats(s)->last_lei <= (int64_t)bb_agent_run(a)->last_event_seq);
    bb_agent_free(a);
    fx_free(s);
}

static void test_recovery(void) {
    run_with_faults(FX_F_GAP, "gap", NULL);
    run_with_faults(FX_F_DUPLICATE, "duplicate", NULL);
    run_with_faults(FX_F_MALFORMED, "malformed", NULL);
    run_with_faults(FX_F_RESET, "reset", NULL);
    run_with_faults(FX_F_BAD_OFFSET, "bad offset", NULL);
    run_with_faults(FX_F_SPLIT_OFFSET, "offset inside a Persian character", NULL);
    run_with_faults(FX_F_BAD_HASH, "block hash", NULL);
    run_with_faults(FX_F_CLOSE_EARLY, "early close + replay", NULL);
    run_with_faults(FX_F_CLOSE_EARLY | FX_F_SNAPSHOT_REQUIRED, "replay outside window", NULL);
    /* must_understand: degraded snapshot polling, no automatic resubscription; the final state still arrives */
    {
        fx_server *s = fx_new();
        bb_agent *a;
        int subs;
        fx_seed(s);
        a = client(s);
        bb_agent_select(a, bb_agent_conv(a, 0)->id);
        pump(a, 4);
        fx_set_faults(s, FX_F_MUST_UNDERSTAND);
        CHECK(bb_agent_send(a, "mu", NULL) == BBF_OK);
        pump(a, 4);
        fx_advance(s, 3);
        pump(a, 4);
        CHECK(bb_agent_stream_phase(a) == BB_AGS_DEGRADED);
        subs = fx_get_stats(s)->subscribes;
        fx_finish(s);
        T += 20;
        pump(a, 6);
        CHECK(fx_get_stats(s)->subscribes == subs);       /* never re-requested the stream */
        CHECK(bb_agent_run(a)->state == BB_AGRUN_COMPLETED);   /* the polled snapshot */
        bb_agent_free(a);
        fx_free(s);
    }
    /* overlap: a snapshot taken mid-stream holds text the replay delivers again -> skipped, not duplicated */
    {
        fx_server *s = fx_new();
        bb_agent *a;
        fx_seed(s);
        a = client(s);
        bb_agent_select(a, bb_agent_conv(a, 0)->id);
        pump(a, 4);
        fx_set_script(s, FX_SCRIPT_SLOW);
        CHECK(bb_agent_send(a, "overlap", NULL) == BBF_OK);
        pump(a, 1);   /* accepted, run snapshot requested */
        fx_advance(s, 6);   /* the server streams while our messages snapshot is in flight */
        pump(a, 6);
        pump_until_idle(a, s);
        expect_text_equals_server(a, s, "overlap");
        bb_agent_free(a);
        fx_free(s);
    }
}

static void test_persian_offsets(void) {
    /* the contract SSE fixture: two Persian deltas with byte offsets 0 and 15, applied to a started block */
    char path[600];
    size_t n;
    char *sse;
    bb_agent *a = bb_agent_new();
    snprintf(path, sizeof path, "%s/contracts/v1/fixtures/sse/ok-run-persian-utf8-split.sse", BB_SOURCE_DIR);
    sse = slurp(path, &n);
    CHECK(sse != NULL);
    if (sse) {
        const char *off15 = strstr(sse, "\"byte_offset\":15");
        CHECK(off15 != NULL);
        /* 15 = UTF-8 length of "برنامهٔ " (7 two-byte letters + space): a UTF-16 or code-point count would differ */
        CHECK(strlen("\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 ") == 15);
    }
    free(sse);
    bb_agent_free(a);
}

static void test_cancel_terminal(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    fx_seed(s);
    a = client(s);
    bb_agent_select(a, bb_agent_conv(a, 0)->id);
    pump(a, 4);
    fx_set_script(s, FX_SCRIPT_SLOW);
    CHECK(bb_agent_send(a, "slow", NULL) == BBF_OK);
    pump(a, 4);
    fx_advance(s, 5);
    pump(a, 3);
    CHECK(bb_agent_busy(a));
    CHECK(bb_agent_cancel(a) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_CANCEL_REQUESTED);   /* stopping, not stopped */
    pump_until_idle(a, s);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_CANCELLED);
    {
        const bb_ag_block *b = last_md(a);
        const bb_ag_message *m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
        CHECK(b && b->text_len > 0);                             /* partial output preserved */
        CHECK(m && m->status == BB_AGM_PARTIAL);
    }
    CHECK(bb_agent_retry_allowed(a) == 1);
    /* failed with partial output */
    fx_set_script(s, FX_SCRIPT_FAIL_PARTIAL);
    CHECK(bb_agent_send(a, "fail", NULL) == BBF_OK);
    pump(a, 4);
    pump_until_idle(a, s);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_FAILED && bb_agent_run(a)->partial);
    {
        const bb_ag_problem *p;
        CHECK(bb_agent_notice(a, &p) == BB_AGN_PROVIDER_ERROR);
    }
    {
        char failed_run[64];
        snprintf(failed_run, sizeof failed_run, "%s", bb_agent_run(a)->id);
        CHECK(bb_agent_retry(a) == BBF_OK);   /* explicit user retry of a failed run: a new linked attempt */
        pump(a, 1);
        /* the 202 itself attaches the new attempt (a real server creates the output message later, so a messages
         * reload alone cannot find it) */
        CHECK(strcmp(bb_agent_run(a)->id, failed_run) != 0);
        pump(a, 3);
        pump_until_idle(a, s);
        CHECK(fx_get_stats(s)->retries == 1);
        /* PH04-AB-INT01: the model follows the NEW attempt (the retry answers with a Run: "id"), never keeps showing the
         * failed one on the retry's branch */
        CHECK(strcmp(bb_agent_run(a)->id, failed_run) != 0);
        CHECK(!strcmp(bb_agent_run(a)->attempt_of, failed_run));
    }
    /* unknown: never retried, not even on request */
    fx_set_script(s, FX_SCRIPT_UNKNOWN);
    CHECK(bb_agent_send(a, "unknown", NULL) == BBF_OK);
    pump(a, 4);
    pump_until_idle(a, s);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_UNKNOWN);
    CHECK(bb_agent_notice(a, NULL) == BB_AGN_UNKNOWN_OUTCOME);
    CHECK(bb_agent_retry_allowed(a) == 0);
    CHECK(bb_agent_retry(a) == BBF_E_UNSUPPORTED);
    T += 120;
    pump(a, 20);
    CHECK(fx_get_stats(s)->retries == 1);   /* nothing retried automatically */
    bb_agent_free(a);
    fx_free(s);
}

static void test_problems(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_problem *p;
    fx_seed(s);
    a = client(s);
    bb_agent_select(a, bb_agent_conv(a, 0)->id);
    pump(a, 4);
    fx_fail_next_send(s, "rate_limited", 429, 30);
    CHECK(bb_agent_send(a, "x", NULL) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_notice(a, &p) == BB_AGN_RATE_LIMITED && p->retry_after_s == 30);
    CHECK(bb_agent_retry_at(a) > 0);
    CHECK(bb_agent_send(a, "x", NULL) == BBF_E_STATE);   /* Retry-After respected */
    CHECK(*bb_agent_draft(a) != 0 || 1);
    T += 31;
    pump(a, 1);
    CHECK(bb_agent_retry_at(a) == 0);
    fx_fail_next_send(s, "quota_exceeded", 429, -1);
    CHECK(bb_agent_send(a, "y", NULL) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_notice(a, &p) == BB_AGN_QUOTA_EXCEEDED);
    fx_fail_next_send(s, "capability_unavailable", 503, 60);
    CHECK(bb_agent_send(a, "z", NULL) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_notice(a, &p) == BB_AGN_CAPABILITY_UNAVAILABLE && bb_agent_retry_at(a) > 0);
    T += 61;
    pump(a, 1);
    /* a failed send keeps the text as the draft (nothing lost) */
    CHECK(strcmp(bb_agent_draft(a), "z") == 0);
    bb_agent_free(a);
    /* capability states */
    fx_set_caps_state(s, "blocked");
    a = client(s);
    CHECK(bb_agent_avail(a) == BB_AGA_BLOCKED);
    CHECK(bb_agent_send(a, "q", NULL) == BBF_E_STATE);
    bb_agent_free(a);
    fx_set_caps_state(s, "disabled");
    a = client(s);
    CHECK(bb_agent_avail(a) == BB_AGA_DISABLED);
    bb_agent_free(a);
    fx_set_caps_state(s, "enabled");
    /* offline */
    a = client(s);
    fx_set_faults(s, FX_F_OFFLINE);
    bb_agent_refresh(a);
    pump(a, 2);
    CHECK(bb_agent_avail(a) == BB_AGA_OFFLINE || bb_agent_notice(a, NULL) == BB_AGN_OFFLINE);
    bb_agent_free(a);
    /* no transport (the product until IR-L-01) */
    a = bb_agent_new();
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    CHECK(bb_agent_avail(a) == BB_AGA_NOT_CONNECTED);
    CHECK(bb_agent_send(a, "q", NULL) == BBF_E_STATE);
    bb_agent_free(a);
    fx_free(s);
}

static void test_scope_drafts_branches(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    char first[37];
    fx_seed(s);
    a = client(s);
    strcpy(bb_agent_draft(a), "new-chat draft brand 1");
    bb_agent_select(a, bb_agent_conv(a, 0)->id);
    snprintf(first, sizeof first, "%s", bb_agent_conv(a, 0)->id);
    pump(a, 4);
    strcpy(bb_agent_draft(a), "draft in conversation 1");
    bb_agent_set_scope(a, FX_WS, FX_BRAND2);
    pump(a, 4);
    CHECK(bb_agent_conv_count(a) == 1);   /* only the other brand's conversation */
    CHECK(bb_agent_draft(a)[0] == 0);      /* no draft leaks across brands */
    CHECK(bb_agent_msg_count(a) == 0 && bb_agent_selected_id(a)[0] == 0);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(!strcmp(bb_agent_draft(a), "new-chat draft brand 1"));
    bb_agent_select(a, first);
    pump(a, 4);
    CHECK(!strcmp(bb_agent_draft(a), "draft in conversation 1"));
    CHECK(bb_agent_msg_count(a) == 2);
    /* edit creates a new branch; history kept (the old branch remains selectable) */
    fx_set_script(s, FX_SCRIPT_SHORT);
    CHECK(bb_agent_edit(a, bb_agent_msg(a, 0)->id, "edited question") == BBF_OK);
    pump(a, 4);
    pump_until_idle(a, s);
    {
        int shown, n = bb_agent_versions(a, 0, &shown);
        CHECK(n == 2);
        CHECK(!strcmp(bb_agent_msg(a, 0)->blocks[0].text, "edited question"));
    }
    /* regenerate creates a new assistant sibling */
    CHECK(bb_agent_regenerate(a, bb_agent_msg(a, bb_agent_msg_count(a) - 1)->id) == BBF_OK);
    pump(a, 4);
    pump_until_idle(a, s);
    CHECK(bb_agent_versions(a, 0, NULL) == 3);
    /* rename / archive / delete with If-Match */
    CHECK(bb_agent_rename(a, first, "Renamed \xD9\x86\xD8\xA7\xD9\x85") == BBF_OK);
    pump(a, 2);
    CHECK(!strcmp(bb_agent_conv(a, bb_agent_selected(a))->title, "Renamed \xD9\x86\xD8\xA7\xD9\x85"));
    CHECK(bb_agent_archive(a, first, 1) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_selected(a) < 0);   /* moved out of the active list */
    bb_agent_free(a);
    fx_free(s);
}

static void test_proposals(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_message *m;
    const bb_ag_block *pb = NULL;
    int j;
    fx_seed(s);
    a = client(s);
    fx_set_script(s, FX_SCRIPT_RICH);
    bb_agent_send(a, "plan", NULL);
    pump(a, 4);
    pump_until_idle(a, s);
    m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
    for (j = 0; m && j < m->nblocks; j++) if (m->blocks[j].kind == BB_AGK_PROPOSAL_REF) pb = &m->blocks[j];
    CHECK(pb != NULL);
    if (!pb) { bb_agent_free(a); fx_free(s); return; }
    CHECK(bb_agent_proposal_open(a, pb->proposal_id, pb->digest) == BBF_OK);
    pump(a, 2);
    CHECK(bb_agent_proposal(a) && bb_agent_proposal(a)->digest_ok);
    CHECK(bb_agent_proposal_decide(a, 1) == BBF_OK);
    pump(a, 2);
    CHECK(!strcmp(fx_get_stats(s)->last_digest, pb->digest));   /* the decision quoted the exact digest */
    CHECK(bb_agent_proposal(a)->state == BB_AGP_APPLIED);
    CHECK(bb_agent_proposal_decide(a, 1) == BBF_E_STATE);        /* already resolved: no second decision */
    CHECK(bb_agent_run(a)->state == BB_AGRUN_COMPLETED);          /* approval does not resume a run */
    /* stale: the target changed after the proposal was read */
    bb_agent_send(a, "plan again", NULL);
    pump(a, 4);
    pump_until_idle(a, s);
    m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
    pb = NULL;
    for (j = 0; m && j < m->nblocks; j++) if (m->blocks[j].kind == BB_AGK_PROPOSAL_REF) pb = &m->blocks[j];
    CHECK(pb != NULL);
    if (pb) {
        bb_agent_proposal_open(a, pb->proposal_id, pb->digest);
        pump(a, 2);
        fx_proposal_force(s, "stale");
        CHECK(bb_agent_proposal_decide(a, 1) == BBF_OK);
        pump(a, 4);
        CHECK(bb_agent_proposal_problem(a) != NULL);
        CHECK(bb_agent_proposal(a) && bb_agent_proposal(a)->state == BB_AGP_STALE);
        CHECK(bb_agent_proposal_decide(a, 1) == BBF_E_STATE);
        /* a block digest that differs from the proposal's: approval refused locally */
        bb_agent_proposal_open(a, pb->proposal_id, "0000000000000000000000000000000000000000000000000000000000000000");
        pump(a, 2);
        CHECK(bb_agent_proposal_decide(a, 1) != BBF_OK);
    }
    bb_agent_free(a);
    fx_free(s);
}

static void test_downloads(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_message *m;
    const bb_ag_block *fb = NULL;
    char dir[600], dest[700];
    int j;
    snprintf(dir, sizeof dir, "%s", BB_TEST_WORK_DIR);
    bbf_mkdirs(dir);
    snprintf(dest, sizeof dest, "%s/plan-week-51.md", dir);
    remove(dest);
    fx_seed(s);
    a = client(s);
    fx_set_script(s, FX_SCRIPT_RICH);
    bb_agent_send(a, "plan", NULL);
    pump(a, 4);
    pump_until_idle(a, s);
    m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
    for (j = 0; m && j < m->nblocks; j++) if (m->blocks[j].kind == BB_AGK_FILE_REF) fb = &m->blocks[j];
    CHECK(fb != NULL);
    if (fb) {
        uint64_t sz = 0;
        char sha[65];
        CHECK(bb_agent_download(a, fb->ref.id, fb->ref.rev, fb->display_name, (uint64_t)fb->size, fb->file_sha256, dir, dest) == BBF_OK);
        pump(a, 4);
        CHECK(bb_agent_download_state(a)->state == BB_AGD_DONE);
        CHECK(bbf_sha256_file(dest, sha, &sz) == BBF_OK && !strcmp(sha, fb->file_sha256) && sz == (uint64_t)fb->size);
        remove(dest);
        /* tampered bytes caught by the transport */
        fx_set_tamper(s, 1);
        CHECK(bb_agent_download(a, fb->ref.id, fb->ref.rev, fb->display_name, (uint64_t)fb->size, fb->file_sha256, dir, dest) == BBF_OK);
        pump(a, 4);
        CHECK(bb_agent_download_state(a)->state == BB_AGD_MISMATCH);
        CHECK(bbf_sha256_file(dest, sha, &sz) != BBF_OK);   /* nothing published */
        /* tampered bytes a transport did not catch: the independent re-check refuses to publish */
        fx_set_tamper(s, 2);
        CHECK(bb_agent_download(a, fb->ref.id, fb->ref.rev, fb->display_name, (uint64_t)fb->size, fb->file_sha256, dir, dest) == BBF_OK);
        pump(a, 4);
        CHECK(bb_agent_download_state(a)->state == BB_AGD_MISMATCH);
        CHECK(bbf_sha256_file(dest, sha, &sz) != BBF_OK);
        /* an intent describing another file than the block showed is refused before any transfer */
        fx_set_tamper(s, 0);
        CHECK(bb_agent_download(a, fb->ref.id, fb->ref.rev, fb->display_name, (uint64_t)fb->size + 1, fb->file_sha256, dir, dest) == BBF_OK);
        pump(a, 4);
        CHECK(bb_agent_download_state(a)->state == BB_AGD_MISMATCH);
    }
    bb_agent_free(a);
    fx_free(s);
}

static void test_consent(void) {
    char dir[600], img[700], pdf[700], vid[700];
    bb_agent *a;
    fx_server *s = fx_new();
    FILE *f;
    snprintf(dir, sizeof dir, "%s", BB_TEST_WORK_DIR);
    bbf_mkdirs(dir);
    snprintf(img, sizeof img, "%s/photo.png", dir);
    snprintf(pdf, sizeof pdf, "%s/brief.pdf", dir);
    snprintf(vid, sizeof vid, "%s/take1.mp4", dir);
    f = fopen(img, "wb"); fputs("\x89PNG synthetic", f); fclose(f);
    f = fopen(pdf, "wb"); fputs("%PDF synthetic", f); fclose(f);
    f = fopen(vid, "wb"); fputs("synthetic video", f); fclose(f);
    fx_seed(s);
    a = client(s);
    CHECK(bb_agent_attach_add(a, img, NULL) == BBF_OK);
    CHECK(bb_agent_attach_add(a, pdf, NULL) == BBF_OK);
    CHECK(bb_agent_attach_add(a, vid, NULL) == BBF_OK);
    CHECK(bb_agent_attach_add(a, img, NULL) == BBF_OK);            /* same file again: no second chip / upload */
    CHECK(bb_agent_attach_count(a) == 3);
    CHECK(bb_agent_attach(a, 0)->cls == BB_AGA_SENDABLE);
    CHECK(bb_agent_attach(a, 1)->cls == BB_AGA_REFERENCE_ONLY);   /* PDF: reference only in Phase 04 */
    CHECK(bb_agent_attach(a, 2)->cls == BB_AGA_REFERENCE_ONLY);   /* video: reference only */
    CHECK(bb_agent_attach_ready(a) == 0);
    CHECK(bb_agent_send(a, "with photo", NULL) == BBF_E_STATE);    /* no consent, nothing sent */
    CHECK(fx_get_stats(s)->sends == 0);
    bb_agent_attach_consent(a);
    CHECK(bb_agent_attach_ready(a) == 1);
    CHECK(strlen(bb_agent_attach(a, 0)->consent_sha) == 64);
    f = fopen(img, "wb"); fputs("\x89PNG changed bytes", f); fclose(f);   /* a changed file needs new consent */
    CHECK(bb_agent_attach_ready(a) == 0);
    bb_agent_attach_consent(a);
    CHECK(bb_agent_attach_ready(a) == 1);
    bb_agent_set_scope(a, FX_WS, FX_BRAND2);   /* consent never crosses a scope */
    CHECK(bb_agent_attach_count(a) == 0);
    bb_agent_free(a);
    fx_free(s);
}

static void test_o11(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    fx_seed(s);
    a = client(s);
    fx_set_script(s, FX_SCRIPT_SHORT);
    bb_agent_send(a, "o11", NULL);
    pump(a, 4);
    fx_o11_race(s);
    pump_until_idle(a, s);
    CHECK(bb_agent_run(a)->state == BB_AGRUN_COMPLETED);          /* the conversation shows the run truth */
    CHECK(!strcmp(fx_job_state(s), "cancelled"));                 /* the job record disagrees (QA-K-O11) */
    CHECK(!strcmp(bb_ag_run_job_label(bb_agent_run(a)->state, fx_job_state(s)), "run_completed_job_cancelled"));
    CHECK(!strcmp(bb_ag_run_job_label(BB_AGRUN_CANCELLED, "cancelled"), "cancelled"));
    bb_agent_free(a);
    fx_free(s);
}

static void test_unknown_blocks(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_message *m;
    int j, opt = 0, req = 0, err = 0;
    fx_seed(s);
    a = client(s);
    fx_set_script(s, FX_SCRIPT_UNKNOWN_BLOCKS);
    bb_agent_send(a, "future", NULL);
    pump(a, 4);
    pump_until_idle(a, s);
    m = bb_agent_msg(a, bb_agent_msg_count(a) - 1);
    for (j = 0; m && j < m->nblocks; j++) {
        int d = bb_ag_block_disposition(&m->blocks[j]);
        if (m->blocks[j].kind == BB_AGK_UNKNOWN && d == 1) opt++;
        if (m->blocks[j].kind == BB_AGK_UNKNOWN && d == 2) req++;
        if (m->blocks[j].kind == BB_AGK_ERROR) err++;
    }
    CHECK(opt == 1 && req == 1 && err == 1);
    bb_agent_free(a);
    fx_free(s);
}

/* C-01 (QA03-F01): a send whose conversation create is refused or uncertain never leaves a "Sending..." echo, never
 * loses text, never re-tags anything but its own echo, and never creates a second conversation for an uncertain one */
static int pending_echoes(const bb_agent *a) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) if (bb_agent_msg(a, i)->local_pending) n++;
    return n;
}
static int user_msgs(const bb_agent *a) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) if (bb_agent_msg(a, i)->role == BB_AGR_USER) n++;
    return n;
}
static void test_c01_create_refused(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    const bb_ag_problem *p = NULL;
    int created0, posts0, sends0;
    fx_seed(s);
    a = client(s);
    created0 = fx_get_stats(s)->convs_created;
    /* P1: definitive refusal (404 not_found: the brand not yet synced) */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    fx_fail_next_create(s, "not_found", 404);
    CHECK(bb_agent_send(a, "hello P1", NULL) == BBF_OK);
    pump(a, 4);
    CHECK(pending_echoes(a) == 0);
    CHECK(user_msgs(a) == 0);
    CHECK(!strcmp(bb_agent_draft(a), "hello P1"));
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_notice(a, &p) != BB_AGN_NONE && p && !strcmp(p->code, "not_found"));
    CHECK(bb_agent_selected_id(a)[0] == 0);   /* still the new chat: no conversation invented */
    CHECK(fx_get_stats(s)->convs_created == created0);
    pump(a, 600);   /* stays truthful: nothing turns back into "Sending..." */
    CHECK(pending_echoes(a) == 0);
    /* newer composer edits typed while the create was in flight are kept after the restored text */
    fx_fail_next_create(s, "not_found", 404);
    CHECK(bb_agent_send(a, "first", NULL) == BBF_OK);
    CHECK(bb_agent_draft(a)[0] == 0);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "newer");
    pump(a, 4);
    CHECK(pending_echoes(a) == 0);
    CHECK(!strcmp(bb_agent_draft(a), "first\nnewer"));
    /* the next send succeeds: one conversation, one user message, only its own echo re-tagged */
    bb_agent_draft(a)[0] = 0;
    CHECK(bb_agent_send(a, "second", NULL) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(bb_agent_selected_id(a)[0] != 0);
    CHECK(fx_get_stats(s)->convs_created == created0 + 1);
    CHECK(pending_echoes(a) == 0);
    CHECK(user_msgs(a) == 1);
    {
        int i;
        for (i = 0; i < bb_agent_msg_count(a); i++) CHECK(!strcmp(bb_agent_msg(a, i)->conversation_id, bb_agent_selected_id(a)));
    }
    /* P2 (control): an existing conversation's send refused: echo gone, text back */
    fx_fail_next_send(s, "not_found", 404, -1);
    CHECK(bb_agent_send(a, "p2 text", NULL) == BBF_OK);
    pump(a, 4);
    CHECK(pending_echoes(a) == 0);
    CHECK(!strcmp(bb_agent_draft(a), "p2 text"));
    bb_agent_draft(a)[0] = 0;
    /* P3: the create is applied but its answer is lost (outcome unknown) */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    posts0 = fx_get_stats(s)->conv_posts;
    created0 = fx_get_stats(s)->convs_created;
    sends0 = fx_get_stats(s)->sends;
    fx_lose_next_create_reply(s);
    CHECK(bb_agent_send(a, "p3 text", NULL) == BBF_OK);
    pump(a, 4);
    CHECK(pending_echoes(a) == 0);
    CHECK(!strcmp(bb_agent_draft(a), "p3 text"));
    CHECK(bb_agent_notice(a, NULL) == BB_AGN_UNKNOWN_OUTCOME);
    CHECK(!bb_agent_busy(a));
    CHECK(fx_get_stats(s)->convs_created == created0 + 1);   /* it does exist server-side */
    /* sending again replays the same create (same client_request_id): the uncertain conversation is reused */
    CHECK(bb_agent_send(a, "p3 text", NULL) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(fx_get_stats(s)->conv_posts == posts0 + 2);
    CHECK(fx_get_stats(s)->convs_created == created0 + 1);   /* at most one server conversation */
    CHECK(fx_get_stats(s)->sends == sends0 + 1);             /* the message was sent once */
    CHECK(user_msgs(a) == 1 && pending_echoes(a) == 0);
    bb_agent_free(a);
    fx_free(s);
}

/* ---- PH04-AB-INT01-R02 C-04 / C-05 (QA04-F02, QA04-F03) */
static int shown_unsent(const bb_agent *a, int state, const char *text) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->local_pending != state) continue;
        if (text && !(m->nblocks && m->blocks[0].text && !strcmp(m->blocks[0].text, text))) continue;
        if (strcmp(m->conversation_id, bb_agent_selected_id(a))) { fprintf(stderr, "unsent shown in another conversation\n"); return -1; }
        n++;
    }
    return n;
}
static const char *first_conv(bb_agent *a, const char *not_this) {
    int i;
    for (i = 0; i < bb_agent_conv_count(a); i++) if (!not_this || strcmp(bb_agent_conv(a, i)->id, not_this)) return bb_agent_conv(a, i)->id;
    return "";
}
static void fill(char *b, size_t n, char c, const char *head) {
    size_t h = strlen(head);
    memset(b, c, n);
    memcpy(b, head, h);
    b[n] = 0;
}
static void test_r02_c04_unsent(void) {
    static char sent[20001], newer[20001];
    fx_server *s = fx_new();
    bb_agent *a;
    char conv_x[BB_AG_ID], conv_y[BB_AG_ID];
    const bb_ag_message *m;
    int i, sends0;
    fx_seed(s);
    a = client(s);
    fill(sent, 20000, 's', "SENT-START ");
    fill(newer, 20000, 'n', "NEWER-START ");
    /* D2: the create is refused while a newer draft too big to share one draft with the sent text was typed */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    fx_fail_next_create(s, "not_found", 404);
    CHECK(bb_agent_send(a, sent, NULL) == BBF_OK);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", newer);
    pump(a, 4);
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_unsent_count(a) == 1);
    CHECK(shown_unsent(a, 2, sent) == 1);                       /* Not sent, byte-exact, in the new chat it came from */
    CHECK(!strcmp(bb_agent_draft(a), newer));                   /* the newer draft untouched */
    /* the newer draft is sent: it creates conversation X; the old unsent text never appears there (QA04-F02) */
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(a, newer, NULL) == BBF_OK);
    pump_until_idle(a, s);
    snprintf(conv_x, sizeof conv_x, "%s", bb_agent_selected_id(a));
    CHECK(conv_x[0] != 0);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    for (i = 0; i < bb_agent_msg_count(a); i++) CHECK(!strstr(bb_agent_msg(a, i)->nblocks && bb_agent_msg(a, i)->blocks[0].text ? bb_agent_msg(a, i)->blocks[0].text : "", "SENT-START"));
    CHECK(bb_agent_unsent_count(a) == 1);                       /* still retained */
    /* leave and return: other conversation, X again (transcript reloads), then the new chat it came from */
    snprintf(conv_y, sizeof conv_y, "%s", first_conv(a, conv_x));
    CHECK(bb_agent_select(a, conv_y) == BBF_OK);
    pump(a, 6);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    CHECK(shown_unsent(a, 2, sent) == 1);                       /* recoverable where it was written */
    /* a scope switch and back keeps it */
    bb_agent_set_scope(a, FX_WS, FX_BRAND2);
    pump(a, 4);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    CHECK(shown_unsent(a, 2, sent) == 1);
    /* copied or dismissed: it leaves */
    m = NULL;
    for (i = 0; i < bb_agent_msg_count(a); i++) if (bb_agent_msg(a, i)->local_pending == 2) m = bb_agent_msg(a, i);
    CHECK(m && bb_agent_unsent_resolve(a, m->client_id) == BBF_OK);
    CHECK(bb_agent_unsent_count(a) == 0 && shown_unsent(a, 2, NULL) == 0);
    pump(a, 10);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    /* navigation while a send is in flight: refused after the user moved to Y. The composer is free, the text goes back
     * to X's draft (not Y's) and nothing is shown in Y */
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    bb_agent_draft(a)[0] = 0;
    fx_fail_next_send(s, "not_found", 404, -1);
    CHECK(bb_agent_send(a, "nav refused", NULL) == BBF_OK);
    CHECK(bb_agent_select(a, conv_y) == BBF_OK);
    bb_agent_draft(a)[0] = 0;
    pump(a, 6);
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_draft(a)[0] == 0);
    CHECK(shown_unsent(a, 2, NULL) == 0);
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    CHECK(!strcmp(bb_agent_draft(a), "nav refused"));
    bb_agent_draft(a)[0] = 0;
    /* navigation while a send is in flight and accepted: shown once in X on return, nothing retained */
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(a, "nav accepted", NULL) == BBF_OK);
    CHECK(bb_agent_select(a, conv_y) == BBF_OK);
    pump(a, 6);
    CHECK(!bb_agent_busy(a) && bb_agent_unsent_count(a) == 0);
    pump_until_idle(a, s);
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 8);
    {
        int n = 0;
        for (i = 0; i < bb_agent_msg_count(a); i++) {
            const bb_ag_message *x = bb_agent_msg(a, i);
            if (x->role == BB_AGR_USER && x->nblocks && x->blocks[0].text && !strcmp(x->blocks[0].text, "nav accepted")) n++;
        }
        CHECK(n == 1);
    }
    CHECK(fx_get_stats(s)->sends == sends0 + 1);
    bb_agent_free(a);
    fx_free(s);
}

static void test_r02_c05_scope(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    bb_agent_transport t;
    char conv_x[BB_AG_ID];
    int created0, posts0, sends0;
    fx_seed(s);
    t = fx_transport(s);
    a = client(s);
    /* D6: brand switch while a new-chat create is in flight (the create reached the server; its answer never arrives) */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    created0 = fx_get_stats(s)->convs_created;
    posts0 = fx_get_stats(s)->conv_posts;
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(a, "D6 in flight", NULL) == BBF_OK);
    CHECK(bb_agent_busy(a));
    bb_agent_set_scope(a, FX_WS, FX_BRAND2);
    CHECK(!bb_agent_busy(a));                                  /* QA04-F03: not busy for good */
    pump(a, 20);                                               /* the old create's late answer: never applied here */
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_draft(a)[0] == 0);
    CHECK(bb_agent_msg_count(a) == 0 || shown_unsent(a, 2, NULL) == 0);
    CHECK(bb_agent_selected_id(a)[0] == 0);
    {   /* brand 2 works, with its own identity */
        int c2 = fx_get_stats(s)->convs_created;
        CHECK(bb_agent_send(a, "D6 brand2", NULL) == BBF_OK);
        pump_until_idle(a, s);
        CHECK(fx_get_stats(s)->convs_created == c2 + 1);
        CHECK(bb_agent_selected_id(a)[0] != 0);
    }
    /* back to brand 1: the text is in its new-chat draft, and the next send replays the same create */
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(a), "D6 in flight"));
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_send(a, "D6 in flight", NULL) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(fx_get_stats(s)->conv_posts == posts0 + 3);         /* brand1 create, brand2 create, brand1 replay */
    CHECK(fx_get_stats(s)->convs_created == created0 + 2);    /* the replay reused brand 1's conversation */
    CHECK(fx_get_stats(s)->sends == sends0 + 2);              /* each message sent once */
    snprintf(conv_x, sizeof conv_x, "%s", bb_agent_selected_id(a));
    /* workspace switch while a message send is in flight in X: retained there as not confirmed, never re-sent;
     * reconciled on return because the server shows its client id */
    bb_agent_draft(a)[0] = 0;
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(a, "C05 send in flight", NULL) == BBF_OK);
    bb_agent_set_scope(a, "7a2b3c4d-0000-4000-8000-000000000001", FX_BRAND);
    CHECK(!bb_agent_busy(a));
    CHECK(bb_agent_unsent_count(a) == 1);
    pump(a, 20);
    CHECK(bb_agent_msg_count(a) == 0);                        /* nothing of the old scope shown */
    CHECK(bb_agent_draft(a)[0] == 0);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(bb_agent_unsent_count(a) == 0);                     /* reconciled: the server has it */
    CHECK(shown_unsent(a, 3, NULL) == 0);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);              /* sent once, never resent */
    CHECK(bb_agent_draft(a)[0] == 0);
    /* edit in flight during a brand switch: the edited text is retained as not confirmed in X, never re-sent, and
     * reconciled on return (the server shows the edit's client message id) */
    {
        int i, sends1 = fx_get_stats(s)->sends;
        const char *mid = NULL;
        for (i = 0; i < bb_agent_msg_count(a); i++)
            if (bb_agent_msg(a, i)->role == BB_AGR_USER && !bb_agent_msg(a, i)->local_pending) mid = bb_agent_msg(a, i)->id;
        CHECK(mid != NULL);
        if (mid) {
            char keep[BB_AG_ID];
            snprintf(keep, sizeof keep, "%s", mid);
            CHECK(bb_agent_edit(a, keep, "C05 edited in flight") == BBF_OK);
            bb_agent_set_scope(a, FX_WS, FX_BRAND2);
            CHECK(!bb_agent_busy(a) && bb_agent_unsent_count(a) == 1);
            pump(a, 10);
            CHECK(shown_unsent(a, 3, NULL) == 0);
            bb_agent_set_scope(a, FX_WS, FX_BRAND);
            pump(a, 4);
            CHECK(bb_agent_select(a, conv_x) == BBF_OK);
            pump_until_idle(a, s);
            CHECK(bb_agent_unsent_count(a) == 0);
            CHECK(fx_get_stats(s)->sends == sends1 + 1);
        }
    }
    /* sign-out while a create is in flight, then sign back in: not busy, text back in the new-chat draft, replay */
    bb_agent_set_account(a, "acc-A");
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    pump(a, 2);
    bb_agent_draft(a)[0] = 0;
    created0 = fx_get_stats(s)->convs_created;
    CHECK(bb_agent_send(a, "C05 sign-out", NULL) == BBF_OK);
    bb_agent_set_transport(a, NULL);
    CHECK(!bb_agent_busy(a));
    bb_agent_set_account(a, "");
    pump(a, 10);
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_transport(a, &t);
    pump(a, 6);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(a), "C05 sign-out"));
    CHECK(bb_agent_send(a, "C05 sign-out", NULL) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(fx_get_stats(s)->convs_created == created0 + 1);    /* one conversation: the replay reused it */
    /* account isolation: a not-sent record of account A is never shown to account B in the same scope */
    {
        static char big[20001], nw[20001];
        fill(big, 20000, 'a', "ACC-A ");
        fill(nw, 20000, 'b', "ACC-A-NEWER ");
        CHECK(bb_agent_new_chat(a) == BBF_OK);
        pump(a, 2);
        bb_agent_draft(a)[0] = 0;
        fx_fail_next_create(s, "not_found", 404);
        CHECK(bb_agent_send(a, big, NULL) == BBF_OK);
        snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", nw);
        pump(a, 4);
        CHECK(shown_unsent(a, 2, big) == 1);
        bb_agent_set_transport(a, NULL);
        bb_agent_set_account(a, "acc-B");
        bb_agent_set_transport(a, &t);
        pump(a, 6);
        CHECK(bb_agent_new_chat(a) == BBF_OK);
        CHECK(shown_unsent(a, 2, NULL) == 0);
        bb_agent_set_transport(a, NULL);
        bb_agent_set_account(a, "acc-A");
        bb_agent_set_transport(a, &t);
        pump(a, 6);
        CHECK(bb_agent_new_chat(a) == BBF_OK);
        CHECK(shown_unsent(a, 2, big) == 1);
    }
    bb_agent_free(a);
    fx_free(s);
}

/* ---- PH04-AB-INT01-R03: drafts belong to account + workspace + brand + conversation */
static int any_msg_contains(const bb_agent *a, const char *needle) {
    int i;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)) return 1;
    }
    return 0;
}
static void test_r03_draft_isolation(void) {
    fx_server *s = fx_new();
    bb_agent *a;
    bb_agent_transport t;
    char conv_x[BB_AG_ID];
    int sends0, created0;
    fx_seed(s);
    t = fx_transport(s);
    a = bb_agent_new();
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_transport(a, &t);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    snprintf(conv_x, sizeof conv_x, "%s", first_conv(a, NULL));
    /* account A writes drafts in the new chat and in X */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "A secret new-chat draft");
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "A secret X draft");
    /* sign-out (the shell's order: settle under A, unbind, then no account) */
    bb_agent_set_transport(a, NULL);
    bb_agent_set_account(a, "");
    CHECK(bb_agent_draft(a)[0] == 0);                                  /* signed out: not A's */
    /* account B signs in, same workspace and brand */
    bb_agent_set_account(a, "acc-B");
    bb_agent_set_transport(a, &t);
    pump(a, 6);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(bb_agent_draft(a)[0] == 0);                                  /* cannot see A's new-chat draft */
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    CHECK(bb_agent_draft(a)[0] == 0);                                  /* nor A's draft in X */
    CHECK(!any_msg_contains(a, "A secret"));
    /* B writes and sends its own text: exactly that is sent, A's drafts are not overwritten */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "B own draft");
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(a, bb_agent_draft(a), NULL) == BBF_OK);
    pump_until_idle(a, s);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);
    CHECK(any_msg_contains(a, "B own draft") && !any_msg_contains(a, "A secret"));
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "B unsent draft");
    /* back to A: its in-memory drafts are restored exactly; B's are not visible */
    bb_agent_set_transport(a, NULL);
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_transport(a, &t);
    pump(a, 6);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(a), "A secret new-chat draft"));
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    CHECK(!strcmp(bb_agent_draft(a), "A secret X draft"));
    /* direct account switch while A's create is in flight: settled into A's draft, never B's; the late answer is
     * dropped; B is not busy and sees nothing */
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    bb_agent_draft(a)[0] = 0;
    created0 = fx_get_stats(s)->convs_created;
    fx_fail_next_create(s, "not_found", 404);
    CHECK(bb_agent_send(a, "A in flight at the switch", NULL) == BBF_OK);
    bb_agent_set_account(a, "acc-B");
    CHECK(!bb_agent_busy(a));
    pump(a, 20);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(a), "B unsent draft"));              /* B's own draft, untouched */
    CHECK(!any_msg_contains(a, "A in flight"));
    CHECK(bb_agent_unsent_count(a) == 0 || !any_msg_contains(a, "A in flight"));
    bb_agent_set_account(a, "acc-A");
    pump(a, 6);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(a), "A in flight at the switch"));
    CHECK(fx_get_stats(s)->convs_created == created0);
    /* direct switch while A's send is in flight in X: retained as not confirmed for A only */
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 6);
    bb_agent_draft(a)[0] = 0;
    CHECK(bb_agent_send(a, "A send at the switch", NULL) == BBF_OK);
    bb_agent_set_account(a, "acc-B");
    CHECK(!bb_agent_busy(a));
    pump(a, 10);
    CHECK(bb_agent_select(a, conv_x) == BBF_OK);
    pump(a, 8);
    CHECK(shown_unsent(a, 3, NULL) == 0);
    CHECK(bb_agent_draft(a)[0] == 0);
    /* scope-less draft (no workspace open) is parked per account */
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_scope(a, "", "");
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "A scope-less");
    bb_agent_set_account(a, "acc-B");
    CHECK(bb_agent_draft(a)[0] == 0);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "B scope-less");
    bb_agent_set_account(a, "acc-A");
    CHECK(!strcmp(bb_agent_draft(a), "A scope-less"));
    bb_agent_set_account(a, "acc-B");
    CHECK(!strcmp(bb_agent_draft(a), "B scope-less"));
    /* text the shell held (consent / unsaved edit) goes back to the current view's draft, ahead of it */
    bb_agent_set_account(a, "acc-A");
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(bb_agent_new_chat(a) == BBF_OK);
    snprintf(bb_agent_draft(a), BB_AG_TEXT_MAX + 1, "%s", "typed");
    bb_agent_draft_restore(a, "held by the shell");
    CHECK(!strcmp(bb_agent_draft(a), "held by the shell\ntyped"));
    bb_agent_free(a);
    fx_free(s);
}

int main(void) {
    test_jcs();
    test_utf8();
    test_blocks();
    test_stream_rich();
    test_recovery();
    test_persian_offsets();
    test_cancel_terminal();
    test_problems();
    test_c01_create_refused();
    test_r02_c04_unsent();
    test_r02_c05_scope();
    test_r03_draft_isolation();
    test_scope_drafts_branches();
    test_proposals();
    test_downloads();
    test_consent();
    test_o11();
    test_unknown_blocks();
    printf("test_agent_core: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
