/* LABELLED fixture backend for the Agent UI — see bb_agent_fixture.h. Test / owner-preview code only. */
#include "bb_agent_fixture.h"
#include "bbf/bbf_crypto.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FX_CONVS 64
#define FX_MSGS 512
#define FX_BRANCHES 128
#define FX_RUNS 64
#define FX_EVENTS 512
#define FX_OUT 256
#define FX_STREAMS 8
#define FX_PROPS 64
#define FX_BLOCKS 24

typedef struct fx_block {
    char id[37], kind[24], fallback[300];
    int ordinal, required;
    char state[12];
    int64_t revision;
    char *payload;            /* JSON object text (markdown: rebuilt from text) */
    char *text;               /* markdown text */
    char sha[65];
} fx_block;

typedef struct fx_msg {
    char id[37], conv[37], branch[37], parent[37], role[16], status[12], run[37], client[37];
    fx_block b[FX_BLOCKS];
    int nb;
    int64_t revision;
} fx_msg;

typedef struct fx_conv { char id[37], ws[37], brand[37], title[200], active[37], creq[40]; int64_t rev; int archived, deleted; } fx_conv;
typedef struct fx_branch { char id[37], conv[37], head[37]; } fx_branch;

typedef struct fx_run {
    char id[37], conv[37], branch[37], input[37], output[37], attempt_of[37], state[20], job[16];
    int partial, cancel_req, script, step, done;
    char *ev[FX_EVENTS];      /* committed envelopes, ev[i] has seq i+1 */
    int nev;
    char error[400];          /* Problem JSON or "" */
    int md_block;             /* current markdown block index in the output message (-1 none) */
    int bad_hash_once;
} fx_run;

typedef struct fx_prop { char id[37], run[37], state[12]; char *json; } fx_prop;

typedef struct fx_stream { uint64_t rq; int run, active; int64_t cursor, wire_last; int sent; unsigned faults; } fx_stream;

typedef struct fx_out { bbf_api_event ev; char *buf; } fx_out;

struct fx_server {
    fx_conv convs[FX_CONVS]; int nconvs;
    fx_msg *msgs; int nmsgs;
    fx_branch br[FX_BRANCHES]; int nbr;
    fx_run runs[FX_RUNS]; int nruns;
    fx_prop props[FX_PROPS]; int nprops;
    fx_stream st[FX_STREAMS];
    fx_out out[FX_OUT]; int nout;
    char *freelist[FX_OUT * 2]; int nfree;
    uint64_t next_rq;
    int script, autoadv, ppstep, pollc, tamper;
    unsigned faults;
    char caps_state[20];
    char fail_code[48]; int fail_http, fail_ra;
    char create_fail_code[48]; int create_fail_http, create_lose_reply;
    fx_stats stats;
    int uuid_n;
    char art_id[37]; char art_bytes[512]; size_t art_len; char art_sha[65];
    char o11_job[16];
    char *la_request; char la_en[160], la_fa[160];   /* PH04-L02 local_action block of the next LOCAL_ACTION run */
    fx_la_stats la;
};

/* ------------------------------------------------------------------ helpers */
static void sc(char *d, size_t cap, const char *s) { size_t n = s ? strlen(s) : 0; if (n >= cap) n = cap - 1; if (s) memcpy(d, s, n); d[n] = 0; }
static char *dupf(const char *fmt, ...) {
    va_list ap;
    int n;
    char *p;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    p = (char *)malloc((size_t)n + 1);
    if (!p) return NULL;
    va_start(ap, fmt);
    vsnprintf(p, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return p;
}
static char *jq(const char *s) {   /* JSON string literal (quotes included), malloc'd */
    size_t n = strlen(s), i, o = 0;
    char *r = (char *)malloc(n * 6 + 3);
    r[o++] = '"';
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { r[o++] = '\\'; r[o++] = (char)c; }
        else if (c == '\n') { r[o++] = '\\'; r[o++] = 'n'; }
        else if (c < 0x20) o += (size_t)sprintf(r + o, "\\u%04x", c);
        else r[o++] = (char)c;
    }
    r[o++] = '"';
    r[o] = 0;
    return r;
}
static void fxid(fx_server *s, char out[37], unsigned tag) {
    unsigned n = (unsigned)++s->uuid_n;
    snprintf(out, 37, "%08x-%04x-4%03x-8%03x-%012x", 0xf1000000u + tag, n & 0xffff, n & 0xfff, (n * 7) & 0xfff, n * 2654435761u);
}
static const char *TS = "2026-12-09T09:30:00Z";

static fx_conv *conv_get(fx_server *s, const char *id) { int i; for (i = 0; i < s->nconvs; i++) if (!strcmp(s->convs[i].id, id)) return &s->convs[i]; return NULL; }
static fx_msg *msg_get(fx_server *s, const char *id) { int i; for (i = 0; i < s->nmsgs; i++) if (!strcmp(s->msgs[i].id, id)) return &s->msgs[i]; return NULL; }
static fx_branch *br_get(fx_server *s, const char *id) { int i; for (i = 0; i < s->nbr; i++) if (!strcmp(s->br[i].id, id)) return &s->br[i]; return NULL; }
static fx_run *run_get(fx_server *s, const char *id) { int i; for (i = 0; i < s->nruns; i++) if (!strcmp(s->runs[i].id, id)) return &s->runs[i]; return NULL; }

/* ------------------------------------------------------------------ JSON of the model */
static void md_payload(fx_block *b) {
    char *t = jq(b->text ? b->text : "");
    free(b->payload);
    b->payload = dupf("{\"text\":%s,\"direction\":\"auto\"}", t);
    free(t);
}
static char *block_json(const fx_block *b) {
    char *fb = jq(b->fallback);
    char *r = dupf("{\"block_id\":\"%s\",\"ordinal\":%d,\"kind\":\"%s\",\"schema_version\":1,\"state\":\"%s\",\"revision\":%lld,\"required\":%s,"
                   "\"fallback_text\":%s,\"payload\":%s}", b->id, b->ordinal, b->kind, b->state, (long long)b->revision, b->required ? "true" : "false",
                   fb, b->payload ? b->payload : "{}");
    free(fb);
    return r;
}
static char *msg_json(const fx_msg *m) {
    size_t cap = 256, n;
    char *r, *bl;
    int i;
    for (i = 0; i < m->nb; i++) { char *x = block_json(&m->b[i]); cap += strlen(x) + 2; free(x); }
    bl = (char *)malloc(cap);
    n = 0;
    bl[n++] = '[';
    for (i = 0; i < m->nb; i++) { char *x = block_json(&m->b[i]); n += (size_t)sprintf(bl + n, "%s%s", i ? "," : "", x); free(x); }
    bl[n++] = ']';
    bl[n] = 0;
    r = dupf("{\"id\":\"%s\",\"conversation_id\":\"%s\",\"branch_id\":\"%s\",\"parent_message_id\":%s%s%s,\"client_message_id\":%s%s%s,"
             "\"role\":\"%s\",\"schema_version\":1,\"revision\":%lld,\"status\":\"%s\",\"created_at\":\"%s\",\"run_id\":%s%s%s,\"blocks\":%s,\"attachments\":[]}",
             m->id, m->conv, m->branch, m->parent[0] ? "\"" : "", m->parent[0] ? m->parent : "null", m->parent[0] ? "\"" : "",
             m->client[0] ? "\"" : "", m->client[0] ? m->client : "null", m->client[0] ? "\"" : "", m->role, (long long)m->revision, m->status, TS,
             m->run[0] ? "\"" : "", m->run[0] ? m->run : "null", m->run[0] ? "\"" : "", bl);
    free(bl);
    return r;
}
static char *conv_json(const fx_conv *c) {
    char *t = jq(c->title);
    char *r = dupf("{\"id\":\"%s\",\"scope\":{\"workspace_id\":\"%s\",\"brand_id\":\"%s\"},\"owner_account_id\":\"0a0b0c0d-0e0f-4a0b-8c0d-0e0f0a0b0c0d\","
                   "\"title\":%s,\"content_id\":null,\"active_branch_id\":\"%s\",\"revision\":%lld,\"created_at\":\"%s\",\"updated_at\":\"%s\","
                   "\"archived_at\":%s,\"deleted_at\":%s}", c->id, c->ws, c->brand, t, c->active, (long long)c->rev, TS, TS,
                   c->archived ? "\"2026-12-09T09:31:00Z\"" : "null", c->deleted ? "\"2026-12-09T09:32:00Z\"" : "null");
    free(t);
    return r;
}
static char *run_json(const fx_run *r) {
    return dupf("{\"id\":\"%s\",\"conversation_id\":\"%s\",\"branch_id\":\"%s\",\"input_message_id\":\"%s\",\"output_message_id\":%s%s%s,"
                "\"attempt_of\":%s%s%s,\"state\":\"%s\",\"partial\":%s,\"last_event_seq\":%d,\"model_route\":{\"route_id\":\"mock\",\"config_version\":\"fixture\"},"
                "\"usage\":{\"input_tokens\":null,\"output_tokens\":null,\"measured\":false,\"cost_micro_usd\":null,\"cost_state\":\"unknown\"},"
                "\"error\":%s,\"created_at\":\"%s\",\"updated_at\":\"%s\"}",
                r->id, r->conv, r->branch, r->input, r->output[0] ? "\"" : "", r->output[0] ? r->output : "null", r->output[0] ? "\"" : "",
                r->attempt_of[0] ? "\"" : "", r->attempt_of[0] ? r->attempt_of : "null", r->attempt_of[0] ? "\"" : "", r->state,
                r->partial ? "true" : "false", r->nev, r->error[0] ? r->error : "null", TS, TS);
}
static char *problem_json(const char *code, int http, int ra) {
    char extra[48] = "";
    if (ra >= 0) snprintf(extra, sizeof extra, ",\"retry_after_s\":%d", ra);
    return dupf("{\"type\":\"urn:blueberry:problem:%s\",\"title\":\"%s\",\"status\":%d,\"code\":\"%s\",\"retryable\":%s,\"trace_id\":\"0123456789abcdef0123456789abcdef\"%s}",
                code, code, http, code, (!strcmp(code, "rate_limited") || !strcmp(code, "service_unavailable") || !strcmp(code, "capability_unavailable")) ? "true" : "false", extra);
}

/* ------------------------------------------------------------------ outbox */
static void keep(fx_server *s, char *p) { if (s->nfree < (int)(sizeof s->freelist / sizeof s->freelist[0])) s->freelist[s->nfree++] = p; else free(p); }
static fx_out *out_push(fx_server *s, uint64_t rq, int kind) {
    fx_out *o;
    if (s->nout >= FX_OUT) return NULL;
    o = &s->out[s->nout++];
    memset(o, 0, sizeof *o);
    o->ev.abi = BBF_API_CLIENT_ABI;
    o->ev.size = sizeof o->ev;
    o->ev.request_id = rq;
    o->ev.kind = kind;
    o->ev.response.abi = BBF_API_CLIENT_ABI;
    o->ev.response.size = sizeof o->ev.response;
    o->ev.response.retry_after_s = -1;
    o->ev.response.event_seq = -1;
    o->ev.response.sync_seq = -1;
    return o;
}
static void reply(fx_server *s, uint64_t rq, int http, char *body /* owned */) {
    fx_out *o = out_push(s, rq, BBF_API_EV_DONE);
    if (!o) { free(body); return; }
    o->ev.response.http_status = http;
    o->ev.response.status = http >= 200 && http < 300 ? BBF_OK : http == 404 ? BBF_E_NOT_FOUND : http == 409 ? BBF_E_CONFLICT
                          : http == 429 ? BBF_E_BUSY : http == 503 ? BBF_E_UNAVAILABLE : http == 410 ? BBF_E_STATE : BBF_E_ARG;
    o->buf = body;
    o->ev.response.body = body;
    o->ev.response.body_len = body ? strlen(body) : 0;
    if (http >= 400 && body) {
        const char *c = strstr(body, "\"code\":\"");
        if (c) { c += 8; { size_t k = 0; while (c[k] && c[k] != '"' && k < 47) { o->ev.response.problem_code[k] = c[k]; k++; } o->ev.response.problem_code[k] = 0; } }
        { const char *ra = strstr(body, "\"retry_after_s\":"); if (ra) o->ev.response.retry_after_s = atoi(ra + 16); }
    }
}
static void reply_problem(fx_server *s, uint64_t rq, const char *code, int http, int ra) { reply(s, rq, http, problem_json(code, http, ra)); }

/* ------------------------------------------------------------------ model mutations */
static fx_msg *msg_new(fx_server *s, const char *conv, const char *branch, const char *parent, const char *role, const char *status) {
    fx_msg *m;
    if (s->nmsgs >= FX_MSGS) return NULL;
    m = &s->msgs[s->nmsgs++];
    memset(m, 0, sizeof *m);
    fxid(s, m->id, 0x3);
    sc(m->conv, sizeof m->conv, conv);
    sc(m->branch, sizeof m->branch, branch);
    sc(m->parent, sizeof m->parent, parent);
    sc(m->role, sizeof m->role, role);
    sc(m->status, sizeof m->status, status);
    m->revision = 1;
    return m;
}
static fx_block *blk_add(fx_server *s, fx_msg *m, const char *kind, const char *payload, const char *fallback, int required, const char *state) {
    fx_block *b;
    if (m->nb >= FX_BLOCKS) return NULL;
    b = &m->b[m->nb];
    memset(b, 0, sizeof *b);
    fxid(s, b->id, 0x4);
    sc(b->kind, sizeof b->kind, kind);
    sc(b->fallback, sizeof b->fallback, fallback);
    sc(b->state, sizeof b->state, state);
    b->ordinal = m->nb;
    b->required = required;
    b->revision = 1;
    if (!strcmp(kind, "markdown")) { b->text = dupf("%s", payload ? payload : ""); md_payload(b); }
    else b->payload = dupf("%s", payload ? payload : "{}");
    m->nb++;
    return b;
}
static void branch_set(fx_server *s, const char *id, const char *conv, const char *head) {
    fx_branch *b = br_get(s, id);
    if (!b && s->nbr < FX_BRANCHES) { b = &s->br[s->nbr++]; sc(b->id, sizeof b->id, id); sc(b->conv, sizeof b->conv, conv); }
    if (b) sc(b->head, sizeof b->head, head);
}

static void ev_append(fx_server *s, fx_run *r, const char *type, char *data /* owned */, int must_understand) {
    (void)s;
    if (r->nev >= FX_EVENTS) { free(data); return; }
    r->ev[r->nev] = dupf("{\"schema_version\":1,\"stream\":\"run:%s\",\"seq\":%d,\"type\":\"%s\",\"created_at\":\"%s\",\"data\":%s%s}",
                         r->id, r->nev + 1, type, TS, data, must_understand ? ",\"must_understand\":true" : "");
    r->nev++;
    free(data);
}
/* run_json() returns an owned string: dupf() copies it into the event data (owned by ev_append), so it is freed here */
static void ev_run_status(fx_server *s, fx_run *r, const char *type) {
    char *run = run_json(r);
    if (!run) return;
    ev_append(s, r, type, dupf("{\"run\":%s}", run), 0);
    free(run);
}

/* ------------------------------------------------------------------ the MockProvider-like scripts */
static const char *const RICH_MD[] = {
    "## \xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\n\n",   /* ## برنامهٔ هفته */
    "\xD8\xA8\xD8\xB1\xD8\xA7\xDB\x8C \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\xE2\x80\x8C\xDB\x8C \xD8\xA2\xDB\x8C\xD9\x86\xD8\xAF\xD9\x87 ",   /* برای هفته‌ی آینده */
    "\xD8\xB3\xD9\x87 \xD9\x85\xD8\xAD\xD8\xAA\xD9\x88\xD8\xA7 \xD9\xBE\xDB\x8C\xD8\xB4\xD9\x86\xD9\x87\xD8\xA7\xD8\xAF \xD9\x85\xDB\x8C\xE2\x80\x8C\xDA\xA9\xD9\x86\xD9\x85 \xE2\x98\x95 ",   /* سه محتوا پیشنهاد می‌کنم ☕ */
    "(Reel, Story, Post).\n\n",
    "| \xD8\xB1\xD9\x88\xD8\xB2 | Format | Topic |\n|---|---|---|\n",
    "| \xD8\xB4\xD9\x86\xD8\xA8\xD9\x87 | Reel | \xD9\x85\xD8\xB9\xD8\xB1\xD9\x81\xDB\x8C \xD8\xAF\xD8\xA7\xD9\x86\xD9\x87 |\n",
    "| Monday | Story | Behind the scenes |\n| Wednesday | Post | Customer review |\n\n",
    "- **Hook:** first 3 seconds\n- *Caption* in Persian, hashtags in English\n- [ ] confirm filming date\n\n",
    "```json\n{\"reel\": \"intro\", \"length_s\": 30}\n```\n\n",
    "Inline `code`, a link <https://example.org/brief> and <b>raw html stays text</b>.\n",
};
static const char *const SHORT_MD[] = { "Sure. ", "Here is a short **answer** ", "in English with \xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C mixed in.\n" };
static const char *const FAIL_MD[] = { "Starting the plan: ", "\xD8\xA8\xD8\xAE\xD8\xB4 \xD8\xA7\xD9\x88\xD9\x84 ", "(partial)..." };

typedef struct fx_step { int kind; const char *s; } fx_step;   /* 0 md piece, 1 close md, 2 tool start, 3 tool done, 4 citation,
                                                                  5 artifact, 6 proposal, 7 file, 8 image, 9 unknown opt, 10 unknown req,
                                                                  11 error block, 12 local_action (PH04-L02), 20 complete,
                                                                  21 fail, 22 unknown */

static char g_fx_text[8192] = "";
void fx_set_text(fx_server *s, const char *markdown) { (void)s; snprintf(g_fx_text, sizeof g_fx_text, "%s", markdown ? markdown : ""); }

static int script_len(int sc_, const fx_step **steps) {
    static fx_step rich[32], shrt[8], fail[8], unk[8], unkb[8], slow[64], la[8], txt[4];
    static int init = 0;
    int i, n;
    if (!init) {
        n = 0;
        rich[n++] = (fx_step){ 2, "plan.read" };
        rich[n++] = (fx_step){ 3, "plan.read" };
        for (i = 0; i < (int)(sizeof RICH_MD / sizeof RICH_MD[0]); i++) rich[n++] = (fx_step){ 0, RICH_MD[i] };
        rich[n++] = (fx_step){ 1, NULL };
        rich[n++] = (fx_step){ 4, NULL };
        rich[n++] = (fx_step){ 5, NULL };
        rich[n++] = (fx_step){ 7, NULL };
        rich[n++] = (fx_step){ 8, NULL };
        rich[n++] = (fx_step){ 6, NULL };
        rich[n++] = (fx_step){ 20, NULL };
        rich[n] = (fx_step){ -1, NULL };
        n = 0;
        for (i = 0; i < 3; i++) shrt[n++] = (fx_step){ 0, SHORT_MD[i] };
        shrt[n++] = (fx_step){ 1, NULL };
        shrt[n++] = (fx_step){ 20, NULL };
        shrt[n] = (fx_step){ -1, NULL };
        n = 0;
        for (i = 0; i < 3; i++) fail[n++] = (fx_step){ 0, FAIL_MD[i] };
        fail[n++] = (fx_step){ 21, NULL };
        fail[n] = (fx_step){ -1, NULL };
        n = 0;
        unk[n++] = (fx_step){ 0, "Publishing request recorded; " };
        unk[n++] = (fx_step){ 2, "publish.external" };
        unk[n++] = (fx_step){ 22, NULL };
        unk[n] = (fx_step){ -1, NULL };
        n = 0;
        unkb[n++] = (fx_step){ 0, "Two blocks from a newer contract follow.\n" };
        unkb[n++] = (fx_step){ 1, NULL };
        unkb[n++] = (fx_step){ 9, NULL };
        unkb[n++] = (fx_step){ 10, NULL };
        unkb[n++] = (fx_step){ 11, NULL };
        unkb[n++] = (fx_step){ 20, NULL };
        unkb[n] = (fx_step){ -1, NULL };
        n = 0;
        for (i = 0; i < 40; i++) slow[n++] = (fx_step){ 0, "\xD9\x85\xD8\xAA\xD9\x86 \xD8\xB7\xD9\x88\xD9\x84\xD8\xA7\xD9\x86\xDB\x8C \xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C " };   /* متن طولانی فارسی */
        slow[n++] = (fx_step){ 1, NULL };
        slow[n++] = (fx_step){ 20, NULL };
        slow[n] = (fx_step){ -1, NULL };
        n = 0;
        la[n++] = (fx_step){ 0, "I can open that screen for you on this computer." };
        la[n++] = (fx_step){ 1, NULL };
        la[n++] = (fx_step){ 12, NULL };
        la[n++] = (fx_step){ 20, NULL };
        la[n] = (fx_step){ -1, NULL };
        txt[0] = (fx_step){ 0, g_fx_text };
        txt[1] = (fx_step){ 1, NULL };
        txt[2] = (fx_step){ 20, NULL };
        txt[3] = (fx_step){ -1, NULL };
        init = 1;
    }
    *steps = sc_ == FX_SCRIPT_SHORT ? shrt : sc_ == FX_SCRIPT_FAIL_PARTIAL ? fail : sc_ == FX_SCRIPT_UNKNOWN ? unk
           : sc_ == FX_SCRIPT_UNKNOWN_BLOCKS ? unkb : sc_ == FX_SCRIPT_SLOW ? slow : sc_ == FX_SCRIPT_LOCAL_ACTION ? la
           : sc_ == FX_SCRIPT_TEXT ? txt : rich;
    for (n = 0; (*steps)[n].kind >= 0; n++) {}
    return n;
}

static void close_md(fx_server *s, fx_run *r, fx_msg *m) {
    fx_block *b;
    char sha[65];
    if (r->md_block < 0) return;
    b = &m->b[r->md_block];
    sc(b->state, sizeof b->state, "complete");
    md_payload(b);
    bb_ag_jcs_sha256(b->payload, strlen(b->payload), sha);
    sc(b->sha, sizeof b->sha, sha);
    if (r->bad_hash_once) { sha[0] = sha[0] == '0' ? '1' : '0'; r->bad_hash_once = 0; }   /* fault: wrong hash on the wire once */
    ev_append(s, r, "block.completed", dupf("{\"message_id\":\"%s\",\"block_id\":\"%s\",\"revision\":1,\"sha256\":\"%s\"}", m->id, b->id, sha), 0);
    r->md_block = -1;
}

static void typed_block(fx_server *s, fx_run *r, fx_msg *m, const char *kind, const char *payload, const char *fb, int required) {
    fx_block *b = blk_add(s, m, kind, payload, fb, required, "complete");
    char *j;
    if (!b) return;
    j = block_json(b);
    ev_append(s, r, "block.snapshot", dupf("{\"message_id\":\"%s\",\"block\":%s}", m->id, j), 0);
    free(j);
}

static void finish_run(fx_server *s, fx_run *r, fx_msg *m, const char *state, const char *mstatus, const char *type) {
    char *mj;
    close_md(s, r, m);
    sc(m->status, sizeof m->status, mstatus);
    sc(r->state, sizeof r->state, state);
    sc(r->job, sizeof r->job, !strcmp(state, "completed") ? "succeeded" : state);
    mj = msg_json(m);
    ev_append(s, r, "message.snapshot", dupf("{\"message\":%s}", mj), 0);
    free(mj);
    ev_run_status(s, r, type);
    r->done = 1;
}

static int run_step(fx_server *s, fx_run *r) {
    const fx_step *st;
    int n = script_len(r->script, &st);
    fx_msg *m = msg_get(s, r->output);
    if (r->done || !m) return 0;
    if (!strcmp(r->state, "queued")) {
        sc(r->state, sizeof r->state, "running");
        sc(m->status, sizeof m->status, "streaming");
        ev_run_status(s, r, "run.started");
        return 1;
    }
    if (r->cancel_req) {   /* observed at the next flush: partial output kept */
        r->partial = m->nb > 0;
        finish_run(s, r, m, "cancelled", m->nb ? "partial" : "cancelled", "run.cancelled");
        return 1;
    }
    if (r->step >= n) return 0;
    {
        const fx_step *p = &st[r->step++];
        switch (p->kind) {
            case 0: {
                fx_block *b;
                size_t off;
                if (r->md_block < 0) {
                    b = blk_add(s, m, "markdown", "", "", 0, "streaming");
                    if (!b) return 0;
                    r->md_block = m->nb - 1;
                    ev_append(s, r, "block.started", dupf("{\"message_id\":\"%s\",\"block_id\":\"%s\",\"ordinal\":%d,\"kind\":\"markdown\"}", m->id, b->id, b->ordinal), 0);
                }
                b = &m->b[r->md_block];
                off = strlen(b->text);
                { char *t = dupf("%s%s", b->text, p->s); free(b->text); b->text = t; }
                md_payload(b);
                sc(b->fallback, sizeof b->fallback, "");
                {
                    char *q = jq(p->s);
                    ev_append(s, r, "message.delta", dupf("{\"message_id\":\"%s\",\"block_id\":\"%s\",\"byte_offset\":%zu,\"text\":%s}", m->id, b->id, off, q), 0);
                    free(q);
                }
                break;
            }
            case 1: close_md(s, r, m); break;
            case 2: case 3: {
                char call[37] = "c0ffee00-0000-4000-8000-000000000001";
                char *pl = dupf("{\"tool_call_id\":\"%s\",\"tool\":\"%s\",\"display_name\":{\"en\":\"%s\",\"fa\":\"%s\"},\"status\":\"%s\"}", call, p->s,
                                !strcmp(p->s, "plan.read") ? "Reading the content plan" : "External publish",
                                !strcmp(p->s, "plan.read") ? "\xD8\xAE\xD9\x88\xD8\xA7\xD9\x86\xD8\xAF\xD9\x86 \xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87 \xD9\x85\xD8\xAD\xD8\xAA\xD9\x88\xD8\xA7" : "\xD8\xA7\xD9\x86\xD8\xAA\xD8\xB4\xD8\xA7\xD8\xB1 \xD8\xA8\xDB\x8C\xD8\xB1\xD9\x88\xD9\x86\xDB\x8C",
                                p->kind == 2 ? "started" : "succeeded");
                close_md(s, r, m);
                if (p->kind == 2) {
                    typed_block(s, r, m, "tool_status", pl, "Tool running", 0);
                    ev_append(s, r, "tool.started", dupf("{\"tool_call_id\":\"%s\",\"tool\":\"%s\"}", call, p->s), 0);
                } else {   /* the same block at a new revision */
                    int i;
                    for (i = m->nb - 1; i >= 0; i--)
                        if (!strcmp(m->b[i].kind, "tool_status")) {
                            char *j;
                            free(m->b[i].payload);
                            m->b[i].payload = dupf("%s", pl);
                            m->b[i].revision++;
                            j = block_json(&m->b[i]);
                            ev_append(s, r, "block.snapshot", dupf("{\"message_id\":\"%s\",\"block\":%s}", m->id, j), 0);
                            free(j);
                            break;
                        }
                    ev_append(s, r, "tool.completed", dupf("{\"tool_call_id\":\"%s\",\"tool\":\"%s\",\"status\":\"succeeded\"}", call, p->s), 0);
                }
                free(pl);
                break;
            }
            case 4:
                typed_block(s, r, m, "citation",
                            "{\"source_id\":\"af0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a6b\",\"title\":\"Brand profile r3\",\"url\":null,\"excerpt\":\"Audience 25-34, Tehran\","
                            "\"retrieved_at\":\"2026-12-09T09:00:00Z\",\"provenance\":\"brand_memory\"}", "Source: brand profile", 0);
                break;
            case 5:
                typed_block(s, r, m, "artifact_ref",
                            "{\"ref\":{\"kind\":\"artifact\",\"id\":\"0b1c2d3e-4f5a-4b0c-8d1e-2f3a4b5c6d7e\",\"rev\":1,\"sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"},"
                            "\"artifact_kind\":\"content_plan\",\"summary\":\"7 posts, 22 Dec - 20 Jan\"}", "Content plan (open in Planning)", 1);
                break;
            case 6: {
                fx_prop *pp;
                char *pl;
                if (s->nprops >= FX_PROPS) break;
                pp = &s->props[s->nprops++];
                memset(pp, 0, sizeof *pp);
                fxid(s, pp->id, 0x6);
                sc(pp->run, sizeof pp->run, r->id);
                sc(pp->state, sizeof pp->state, "pending");
                {
                    char tmp[2048], dg[65];
                    snprintf(tmp, sizeof tmp,
                             "{\"id\":\"%s\",\"run_id\":\"%s\",\"scope\":{\"workspace_id\":\"%s\",\"brand_id\":\"%s\"},\"tool\":\"plan.update\",\"summary\":\"Rebalance pillars\","
                             "\"ops\":[{\"op\":\"update\",\"target\":{\"kind\":\"plan\",\"id\":\"3c4d5e6f-7a8b-4c3d-8e4f-5a6b7c8d9e0f\",\"base_rev\":2,"
                             "\"base_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\"},"
                             "\"data\":{\"title\":\"Plan v2\",\"status\":\"proposed\",\"horizon\":{\"start_date\":\"2026-12-22\",\"end_date\":\"2027-01-20\",\"time_zone\":\"Asia/Tehran\"},\"items\":[]},"
                             "\"sha256\":\"73c42714913fa53aab8716ad34c94c377c6ff1d6f28c7fe69e165845e4fc1abe\"}],"
                             "\"digest\":\"DIGEST\",\"state\":\"pending\",\"expires_at\":\"2026-12-10T09:30:00Z\",\"created_at\":\"%s\",\"decided_at\":null}",
                             pp->id, r->id, FX_WS, FX_BRAND, TS);
                    bb_ag_proposal_digest(tmp, strlen(tmp), dg);
                    {   /* replace the DIGEST placeholder in place (tmp has room for the 58 extra bytes) */
                        char *at = strstr(tmp, "DIGEST");
                        memmove(at + 64, at + 6, strlen(at + 6) + 1);
                        memcpy(at, dg, 64);
                    }
                    pp->json = dupf("%s", tmp);
                    pl = dupf("{\"proposal_id\":\"%s\",\"digest\":\"%s\",\"status\":\"pending\"}", pp->id, dg);
                }
                typed_block(s, r, m, "proposal_ref", pl, "A change awaits your approval", 1);
                ev_append(s, r, "proposal.created", dupf("{\"proposal_id\":\"%s\"}", pp->id), 0);
                free(pl);
                break;
            }
            case 7: {
                char *pl = dupf("{\"ref\":{\"kind\":\"artifact\",\"id\":\"%s\",\"rev\":1},\"display_name\":\"plan-week-51.md\",\"mime\":\"text/markdown\",\"size\":%zu,"
                                "\"sha256\":\"%s\",\"status\":\"ready\"}", s->art_id, s->art_len, s->art_sha);
                typed_block(s, r, m, "file_ref", pl, "plan-week-51.md", 0);
                free(pl);
                break;
            }
            case 8:
                typed_block(s, r, m, "image_ref",
                            "{\"ref\":{\"kind\":\"object\",\"id\":\"5e6f7a8b-9c0d-4e5f-8a6b-7c8d9e0f1a2b\",\"rev\":1},\"alt\":\"Moodboard: warm caf\xC3\xA9 light\",\"width\":1080,\"height\":1350,\"mime\":\"image/jpeg\"}",
                            "Moodboard image", 0);
                break;
            case 9: typed_block(s, r, m, "chart_v2", "{\"series\":[1,2,3]}", "A chart (needs a newer Blueberry)", 0); break;
            case 10: typed_block(s, r, m, "approval_v2", "{\"x\":1}", "", 1); break;
            case 11:
                typed_block(s, r, m, "error", "{\"problem\":{\"type\":\"urn:blueberry:problem:provider_error\",\"title\":\"Provider error\",\"status\":503,"
                                              "\"code\":\"provider_error\",\"retryable\":true,\"trace_id\":\"0123456789abcdef0123456789abcdef\"}}", "The model could not finish one part", 0);
                break;
            case 12:
                if (s->la_request) {
                    char *ne = jq(s->la_en), *nf = jq(s->la_fa);
                    char *pl = dupf("{\"request\":%s,\"display_name\":{\"en\":%s,\"fa\":%s}}", s->la_request, ne, nf);
                    typed_block(s, r, m, "local_action", pl, "A screen can be opened on this computer", 1);
                    free(pl); free(ne); free(nf);
                }
                break;
            case 20: finish_run(s, r, m, "completed", "completed", "run.completed"); break;
            case 21:
                r->partial = 1;
                sc(r->error, sizeof r->error, "{\"type\":\"urn:blueberry:problem:provider_error\",\"title\":\"Provider error\",\"status\":503,\"code\":\"provider_error\",\"retryable\":true,\"trace_id\":\"0123456789abcdef0123456789abcdef\"}");
                finish_run(s, r, m, "failed", "partial", "run.failed");
                break;
            case 22:
                close_md(s, r, m);
                sc(m->status, sizeof m->status, "partial");
                sc(r->state, sizeof r->state, "unknown");
                sc(r->job, sizeof r->job, "unknown");
                { char *mj = msg_json(m); ev_append(s, r, "message.snapshot", dupf("{\"message\":%s}", mj), 0); free(mj); }
                ev_run_status(s, r, "run.status");
                r->done = 1;
                break;
            default: break;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ server API */
fx_server *fx_new(void) {
    fx_server *s = (fx_server *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->msgs = (fx_msg *)calloc(FX_MSGS, sizeof *s->msgs);
    sc(s->caps_state, sizeof s->caps_state, "enabled");
    s->ppstep = 2;
    s->fail_ra = -1;
    sc(s->art_id, sizeof s->art_id, "1c2d3e4f-5a6b-4c1d-8e2f-3a4b5c6d7e8f");
    snprintf(s->art_bytes, sizeof s->art_bytes, "# Plan, week 51\n\n- Sat: Reel (intro)\n- Mon: Story\n- Wed: Post\n");
    s->art_len = strlen(s->art_bytes);
    bbf_sha256_hex(s->art_bytes, s->art_len, s->art_sha);
    return s;
}
void fx_free(fx_server *s) {
    int i, j;
    if (!s) return;
    for (i = 0; i < s->nmsgs; i++) for (j = 0; j < s->msgs[i].nb; j++) { free(s->msgs[i].b[j].payload); free(s->msgs[i].b[j].text); }
    for (i = 0; i < s->nruns; i++) for (j = 0; j < s->runs[i].nev; j++) free(s->runs[i].ev[j]);
    for (i = 0; i < s->nprops; i++) free(s->props[i].json);
    free(s->la_request);
    for (i = 0; i < s->nout; i++) free(s->out[i].buf);
    for (i = 0; i < s->nfree; i++) free(s->freelist[i]);
    free(s->msgs);
    free(s);
}
void fx_set_script(fx_server *s, fx_script x) { s->script = (int)x; }
void fx_set_local_action(fx_server *s, const char *request_json, const char *name_en, const char *name_fa) {
    free(s->la_request);
    s->la_request = request_json ? dupf("%s", request_json) : NULL;
    sc(s->la_en, sizeof s->la_en, name_en ? name_en : "");
    sc(s->la_fa, sizeof s->la_fa, name_fa ? name_fa : "");
}
const fx_la_stats *fx_get_la_stats(const fx_server *s) { return &s->la; }
void fx_set_id_base(fx_server *s, int base) { s->uuid_n = base; }
void fx_set_faults(fx_server *s, unsigned f) { s->faults = f; }
void fx_set_caps_state(fx_server *s, const char *st) { sc(s->caps_state, sizeof s->caps_state, st); }
void fx_fail_next_create(fx_server *s, const char *code, int http) { sc(s->create_fail_code, sizeof s->create_fail_code, code); s->create_fail_http = http; }
void fx_lose_next_create_reply(fx_server *s) { s->create_lose_reply = 1; }
void fx_fail_next_send(fx_server *s, const char *code, int http, int ra) { sc(s->fail_code, sizeof s->fail_code, code); s->fail_http = http; s->fail_ra = ra; }
void fx_set_auto(fx_server *s, int a, int pps) { s->autoadv = a; s->ppstep = pps > 0 ? pps : 1; }
void fx_set_tamper(fx_server *s, int t) { s->tamper = t; }
const fx_stats *fx_get_stats(const fx_server *s) { return &s->stats; }
const char *fx_last_run_id(const fx_server *s) { return s->nruns ? s->runs[s->nruns - 1].id : ""; }
const char *fx_job_state(const fx_server *s) { return s->o11_job[0] ? s->o11_job : s->nruns ? s->runs[s->nruns - 1].job : ""; }
void fx_o11_race(fx_server *s) { fx_finish(s); sc(s->o11_job, sizeof s->o11_job, "cancelled"); }
int fx_advance(fx_server *s, int n) {
    int k, i, did = 0;
    for (k = 0; k < n; k++) for (i = 0; i < s->nruns; i++) did += run_step(s, &s->runs[i]);
    return did;
}
void fx_finish(fx_server *s) { while (fx_advance(s, 1) > 0) {} }
void fx_proposal_force(fx_server *s, const char *state) {
    int i;
    for (i = s->nprops - 1; i >= 0; i--)   /* the newest pending proposal: the one just shown */
        if (!strcmp(s->props[i].state, "pending")) {
            char *at = strstr(s->props[i].json, "\"state\":\"pending\"");
            sc(s->props[i].state, sizeof s->props[i].state, state);
            if (at) {
                char *nj = (char *)malloc(strlen(s->props[i].json) + 16);
                size_t pre = (size_t)(at - s->props[i].json);
                memcpy(nj, s->props[i].json, pre);
                sprintf(nj + pre, "\"state\":\"%s\"%s", state, at + 17);
                free(s->props[i].json);
                s->props[i].json = nj;
            }
            return;
        }
}

static void seed_conv(fx_server *s, const char *brand, const char *title, const char *q, const char *a, int archived) {
    fx_conv *c = &s->convs[s->nconvs++];
    fx_msg *u, *m;
    memset(c, 0, sizeof *c);
    fxid(s, c->id, 0x1);
    sc(c->ws, sizeof c->ws, FX_WS);
    sc(c->brand, sizeof c->brand, brand);
    sc(c->title, sizeof c->title, title);
    fxid(s, c->active, 0x2);
    c->rev = 1;
    c->archived = archived;
    u = msg_new(s, c->id, c->active, "", "user", "completed");
    blk_add(s, u, "markdown", q, "", 0, "complete");
    m = msg_new(s, c->id, c->active, u->id, "assistant", "completed");
    blk_add(s, m, "markdown", a, "", 0, "complete");
    branch_set(s, c->active, c->id, m->id);
}
void fx_seed(fx_server *s) {
    seed_conv(s, FX_BRAND, "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD9\x85\xD8\xAD\xD8\xAA\xD9\x88\xD8\xA7\xDB\x8C \xD8\xAF\xDB\x8C",   /* برنامهٔ محتوای دی */
              "\xD8\xA8\xD8\xB1\xD8\xA7\xDB\x8C \xD8\xAF\xDB\x8C \xD9\x85\xD8\xA7\xD9\x87 \xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87 \xD8\xA8\xDB\x8C\xD8\xA7\xD9\x88\xD8\xB1",
              "**\xD8\xAE\xD9\x84\xD8\xA7\xD8\xB5\xD9\x87:** \xDB\xB1\xDB\xB2 \xD9\xBE\xD8\xB3\xD8\xAA\xD8\x8C \xDB\xB4 \xD8\xB1\xDB\x8C\xD9\x84\n\n- \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\xD9\x94 \xD8\xA7\xD9\x88\xD9\x84: \xD9\x85\xD8\xB9\xD8\xB1\xD9\x81\xDB\x8C", 0);
    seed_conv(s, FX_BRAND, "Caption ideas for the winter menu", "Give me three caption ideas for the winter menu.",
              "1. *Warm up with us* \xE2\x98\x95\n2. Winter, slow-brewed\n3. \xD9\x86\xD9\x88\xD8\xB4\xDB\x8C\xD8\xAF\xD9\x86\xDB\x8C \xD8\xB2\xD9\x85\xD8\xB3\xD8\xAA\xD8\xA7\xD9\x86\xDB\x8C", 0);
    seed_conv(s, FX_BRAND, "Script outline: cafe opening reel", "Outline a 30 s reel script.", "Scene 1 - exterior, 5 s\nScene 2 - barista close-up, 10 s", 0);
    seed_conv(s, FX_BRAND, "Old: launch checklist", "Launch checklist?", "- [x] Logo\n- [ ] Menu photos", 1);
    seed_conv(s, FX_BRAND2, "Other brand: never shown in this scope", "secret", "other brand content", 0);
}

/* path of a branch: from its head up the parents (shared prefix), oldest first */
static int branch_path(fx_server *s, const char *branch, fx_msg **out, int cap) {
    fx_branch *b = br_get(s, branch);
    fx_msg *chain[FX_MSGS];
    int n = 0, i;
    fx_msg *m = b ? msg_get(s, b->head) : NULL;
    while (m && n < FX_MSGS) { chain[n++] = m; m = m->parent[0] ? msg_get(s, m->parent) : NULL; }
    for (i = 0; i < n && i < cap; i++) out[i] = chain[n - 1 - i];
    return n < cap ? n : cap;
}

static fx_run *start_run(fx_server *s, fx_conv *c, const char *branch, fx_msg *input, const char *attempt_of) {
    fx_run *r;
    fx_msg *out;
    if (s->nruns >= FX_RUNS) return NULL;
    r = &s->runs[s->nruns++];
    memset(r, 0, sizeof *r);
    fxid(s, r->id, 0x5);
    sc(r->conv, sizeof r->conv, c->id);
    sc(r->branch, sizeof r->branch, branch);
    sc(r->input, sizeof r->input, input->id);
    sc(r->attempt_of, sizeof r->attempt_of, attempt_of);
    sc(r->state, sizeof r->state, "queued");
    sc(r->job, sizeof r->job, "queued");
    r->script = s->script;
    r->md_block = -1;
    r->bad_hash_once = (s->faults & FX_F_BAD_HASH) ? 1 : 0;
    s->faults &= ~(unsigned)FX_F_BAD_HASH;
    out = msg_new(s, c->id, branch, input->id, "assistant", "pending");
    sc(out->run, sizeof out->run, r->id);
    sc(r->output, sizeof r->output, out->id);
    sc(input->run, sizeof input->run, r->id);
    branch_set(s, branch, c->id, out->id);
    ev_run_status(s, r, "run.status");
    return r;
}

static int has_active_run(fx_server *s, const char *branch) {
    int i;
    for (i = 0; i < s->nruns; i++)
        if (!strcmp(s->runs[i].branch, branch) && !s->runs[i].done) return 1;
    return 0;
}

static const char *jget(const char *body, const char *key, char *out, size_t cap) {   /* tiny string reader for request bodies */
    char pat[64];
    const char *p;
    size_t n = 0;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    p = body ? strstr(body, pat) : NULL;
    out[0] = 0;
    if (!p) return NULL;
    p += strlen(pat);
    while (*p && *p != '"' && n + 1 < cap) {
        if (*p == '\\' && p[1]) { p++; out[n++] = *p == 'n' ? '\n' : *p; p++; continue; }
        out[n++] = *p++;
    }
    out[n] = 0;
    return out;
}

static void accepted(fx_server *s, uint64_t rq, fx_conv *c, fx_msg *in, const char *branch, fx_run *r) {
    reply(s, rq, 202, dupf("{\"conversation_id\":\"%s\",\"message_id\":\"%s\",\"branch_id\":\"%s\",\"run_id\":\"%s\",\"status\":\"queued\"}", c->id, in->id, branch, r ? r->id : ""));
}

static int send_refused(fx_server *s, uint64_t rq) {
    if (!s->fail_code[0]) return 0;
    reply_problem(s, rq, s->fail_code, s->fail_http, s->fail_ra);
    s->fail_code[0] = 0;
    return 1;
}

static void sse_open(fx_server *s, uint64_t rq, fx_run *r, const char *lei_s);

static int fx_submit(void *ctx, const bbf_api_request *q, uint64_t *out_id, bbf_error *err) {
    fx_server *s = (fx_server *)ctx;
    const char *p = q->path ? q->path : "";
    char id1[64] = "", id2[64] = "", tail[64] = "";
    uint64_t rq = ++s->next_rq;
    (void)err;
    *out_id = rq;
    if (s->faults & FX_F_OFFLINE) {   /* nothing reached the server */
        fx_out *o = out_push(s, rq, BBF_API_EV_DONE);
        s->faults &= ~(unsigned)FX_F_OFFLINE;
        if (o) { o->ev.response.status = BBF_E_NETWORK; o->ev.response.http_status = 0; }
        return BBF_OK;
    }
    if (q->mode == BBF_API_MODE_DOWNLOAD) {
        FILE *f = fopen(q->local_path, "wb");
        const char *bytes = s->art_bytes;
        size_t len = s->art_len;
        char tampered[512], sha[65];
        fx_out *o;
        if (s->tamper) { memcpy(tampered, s->art_bytes, len); tampered[0] = '!'; bytes = tampered; }
        if (f) { fwrite(bytes, 1, len, f); fclose(f); }
        bbf_sha256_hex(bytes, len, sha);
        o = out_push(s, rq, BBF_API_EV_DONE);
        if (!o) return BBF_OK;
        o->ev.response.http_status = 200;
        o->ev.response.transferred = len;
        sc(o->ev.response.sha256, sizeof o->ev.response.sha256, sha);
        /* like bbf_api DOWNLOAD: a mismatch is BBF_E_VERIFY and nothing is kept */
        if (!q->expected_sha256 || strcmp(sha, q->expected_sha256) || len != q->expected_size) {
            if (s->tamper < 2) { o->ev.response.status = BBF_E_VERIFY; remove(q->local_path); }
            else o->ev.response.status = BBF_OK;   /* tamper 2: a transport that did not verify (the UI re-check must catch it) */
        } else o->ev.response.status = BBF_OK;
        return BBF_OK;
    }
    if (q->mode == BBF_API_MODE_UPLOAD) {   /* like bbf_api UPLOAD: the bytes read must hash to the expected value */
        char sha[65] = "";
        uint64_t sz = 0;
        fx_out *o = out_push(s, rq, BBF_API_EV_DONE);
        s->stats.uploads++;
        if (!o) return BBF_OK;
        o->ev.response.http_status = 200;
        if (bbf_sha256_file(q->local_path, sha, &sz) != BBF_OK || !q->expected_sha256 || strcmp(sha, q->expected_sha256)) o->ev.response.status = BBF_E_VERIFY;
        else o->ev.response.status = BBF_OK;
        sc(o->ev.response.sha256, sizeof o->ev.response.sha256, sha);
        o->ev.response.transferred = sz;
        return BBF_OK;
    }
    if (!strcmp(p, "/objects/upload-intents")) {
        char sha[70], asset[70], oid[37];
        const char *cs = q->body ? strstr(q->body, "\"consent\":") : NULL;
        jget(q->body, "sha256", sha, sizeof sha);
        asset[0] = 0;
        if (cs) jget(cs, "asset_sha256", asset, sizeof asset);
        if (!cs || strcmp(sha, asset)) { reply_problem(s, rq, "consent_required", 422, -1); return BBF_OK; }
        fxid(s, oid, 0x7);
        reply(s, rq, 201, dupf("{\"object\":{\"id\":\"%s\",\"scope\":{\"workspace_id\":\"%s\",\"brand_id\":\"%s\"},\"purpose\":\"attachment\",\"state\":\"pending\","
                               "\"display_name\":\"f\",\"mime\":\"image/png\",\"size\":1,\"sha256\":\"%s\",\"source\":null,\"consent_id\":null,\"created_at\":\"%s\",\"expires_at\":null},"
                               "\"upload\":{\"method\":\"PUT\",\"url\":\"https://storage.fixture.invalid/u/%s?sig=synthetic\",\"headers\":{},\"expires_at\":\"2026-12-09T09:45:00Z\"}}",
                               oid, FX_WS, FX_BRAND, sha, TS, oid));
        return BBF_OK;
    }
    if (sscanf(p, "/objects/%36[^/]/%63s", id1, tail) == 2 && !strcmp(tail, "complete")) {
        reply(s, rq, 200, dupf("{\"id\":\"%s\",\"state\":\"ready\"}", id1));
        return BBF_OK;
    }
    if (sscanf(p, "/objects/%36s", id1) == 1) { reply(s, rq, 200, dupf("{\"id\":\"%s\",\"state\":\"ready\"}", id1)); return BBF_OK; }
    if (!strcmp(p, "/agent/capabilities")) {
        const char *modes = "[\"auto\"]";
        reply(s, rq, 200, dupf("{\"state\":\"%s\",\"modes\":%s,\"block_kinds\":[\"markdown\",\"image_ref\",\"file_ref\",\"citation\",\"tool_status\",\"artifact_ref\",\"proposal_ref\",\"error\"],"
                               "\"artifact_kinds\":[\"content_plan\",\"script\",\"shot_list\",\"generated_file\"],\"attachment_mimes\":[\"text/plain\",\"image/png\",\"image/jpeg\",\"application/pdf\"],"
                               "\"quotas\":[{\"name\":\"agent_runs_daily\",\"limit\":50,\"used\":3,\"reserved\":1,\"resets_at\":\"2026-12-10T00:00:00Z\"}],\"paid_fallback\":false}",
                               s->caps_state, modes));
        return BBF_OK;
    }
    if (!strcmp(p, "/conversations") && q->method == BBF_API_GET) {
        char brand[40] = "", qtext[200] = "";
        int archived = q->query && strstr(q->query, "archived=true") != NULL, i, first = 1;
        size_t cap = 512, n;
        char *body;
        const char *b = q->query ? strstr(q->query, "brand_id=") : NULL;
        if (b) { sc(brand, 37, b + 9); }
        if (q->query && strstr(q->query, "q=")) {   /* percent-decoded search */
            const char *x = strstr(q->query, "q=") + 2;
            size_t k = 0;
            while (*x && *x != '&' && k + 1 < sizeof qtext) {
                if (*x == '%' && x[1] && x[2]) { char h[3] = { x[1], x[2], 0 }; qtext[k++] = (char)strtol(h, NULL, 16); x += 3; }
                else qtext[k++] = *x++;
            }
            qtext[k] = 0;
        }
        for (i = 0; i < s->nconvs; i++) cap += 700;
        body = (char *)malloc(cap);
        n = (size_t)sprintf(body, "{\"items\":[");
        for (i = s->nconvs - 1; i >= 0; i--) {
            fx_conv *c = &s->convs[i];
            char *j;
            if (strcmp(c->brand, brand) || c->deleted || c->archived != archived) continue;   /* owner + brand scoped */
            if (qtext[0] && !strstr(c->title, qtext)) continue;
            j = conv_json(c);
            n += (size_t)sprintf(body + n, "%s%s", first ? "" : ",", j);
            first = 0;
            free(j);
        }
        sprintf(body + n, "],\"page\":{\"next_cursor\":null,\"has_more\":false}}");
        reply(s, rq, 200, body);
        return BBF_OK;
    }
    if (!strcmp(p, "/conversations") && q->method == BBF_API_POST) {
        fx_conv *c;
        char creq[40] = "";
        int k;
        s->stats.conv_posts++;
        if (s->create_fail_code[0]) {
            reply_problem(s, rq, s->create_fail_code, s->create_fail_http, -1);
            s->create_fail_code[0] = 0;
            return BBF_OK;
        }
        jget(q->body, "client_request_id", creq, sizeof creq);
        /* like the server: client_request_id is deduplicated per account; a replay returns the same conversation */
        for (k = 0; creq[0] && k < s->nconvs; k++)
            if (!strcmp(s->convs[k].creq, creq)) {
                if (s->create_lose_reply) {
                    fx_out *o = out_push(s, rq, BBF_API_EV_DONE);
                    s->create_lose_reply = 0;
                    if (o) { o->ev.response.status = BBF_E_NETWORK; o->ev.response.http_status = 0; o->ev.response.outcome_unknown = 1; }
                    return BBF_OK;
                }
                reply(s, rq, 201, conv_json(&s->convs[k]));
                return BBF_OK;
            }
        if (s->nconvs >= FX_CONVS) { reply_problem(s, rq, "payload_too_large", 413, -1); return BBF_OK; }
        c = &s->convs[s->nconvs++];
        memset(c, 0, sizeof *c);
        fxid(s, c->id, 0x1);
        sc(c->ws, sizeof c->ws, FX_WS);
        { char b[40]; jget(q->body, "brand_id", b, sizeof b); sc(c->brand, sizeof c->brand, b); }
        sc(c->title, sizeof c->title, "New conversation");
        fxid(s, c->active, 0x2);
        c->rev = 1;
        branch_set(s, c->active, c->id, "");
        sc(c->creq, sizeof c->creq, creq);
        s->stats.convs_created++;
        if (s->create_lose_reply) {   /* applied, but the answer never arrives */
            fx_out *o = out_push(s, rq, BBF_API_EV_DONE);
            s->create_lose_reply = 0;
            if (o) { o->ev.response.status = BBF_E_NETWORK; o->ev.response.http_status = 0; o->ev.response.outcome_unknown = 1; }
            return BBF_OK;
        }
        reply(s, rq, 201, conv_json(c));
        return BBF_OK;
    }
    if (sscanf(p, "/conversations/%36[^/]/messages/%36[^/]/%63s", id1, id2, tail) == 3) {
        fx_conv *c = conv_get(s, id1);
        fx_msg *t = msg_get(s, id2);
        s->stats.sends++;
        if (!c || !t) { reply_problem(s, rq, "not_found", 404, -1); return BBF_OK; }
        if (send_refused(s, rq)) return BBF_OK;
        if (!strcmp(tail, "edit")) {
            char text[4096], branch[37];
            fx_msg *u;
            fx_run *r;
            jget(q->body, "text", text, sizeof text);
            fxid(s, branch, 0x2);
            u = msg_new(s, c->id, branch, t->parent, "user", "completed");
            blk_add(s, u, "markdown", text, "", 0, "complete");
            { char cid[40]; jget(q->body, "client_message_id", cid, sizeof cid); sc(u->client, sizeof u->client, cid); }
            branch_set(s, branch, c->id, u->id);
            r = start_run(s, c, branch, u, "");
            sc(c->active, sizeof c->active, branch);
            c->rev++;
            accepted(s, rq, c, u, branch, r);
        } else if (!strcmp(tail, "regenerate")) {
            char branch[37];
            fx_msg *in = !strcmp(t->role, "assistant") ? msg_get(s, t->parent) : t;
            fx_run *r;
            if (!in) { reply_problem(s, rq, "validation_failed", 422, -1); return BBF_OK; }
            fxid(s, branch, 0x2);
            branch_set(s, branch, c->id, in->id);
            r = start_run(s, c, branch, in, "");
            sc(c->active, sizeof c->active, branch);
            c->rev++;
            accepted(s, rq, c, in, branch, r);
        } else reply_problem(s, rq, "not_found", 404, -1);
        return BBF_OK;
    }
    if (sscanf(p, "/conversations/%36[^/]/%63s", id1, tail) == 2 && !strcmp(tail, "messages")) {
        fx_conv *c = conv_get(s, id1);
        if (!c || c->deleted) { reply_problem(s, rq, "not_found", 404, -1); return BBF_OK; }
        if (q->method == BBF_API_GET) {
            char br[40];
            fx_msg *path[FX_MSGS];
            const char *b = q->query ? strstr(q->query, "branch_id=") : NULL;
            int n, i;
            size_t cap = 64, o;
            char *body;
            if (b) sc(br, 37, b + 10); else sc(br, sizeof br, c->active);
            n = branch_path(s, br, path, FX_MSGS);
            for (i = 0; i < n; i++) { char *j = msg_json(path[i]); cap += strlen(j) + 2; free(j); }
            body = (char *)malloc(cap + 80);
            o = (size_t)sprintf(body, "{\"items\":[");
            for (i = 0; i < n; i++) { char *j = msg_json(path[i]); o += (size_t)sprintf(body + o, "%s%s", i ? "," : "", j); free(j); }
            sprintf(body + o, "],\"page\":{\"next_cursor\":null,\"has_more\":false}}");
            reply(s, rq, 200, body);
        } else {
            char text[8192], cid[40];
            fx_branch *b = br_get(s, c->active);
            fx_msg *u;
            fx_run *r;
            s->stats.sends++;
            if (send_refused(s, rq)) return BBF_OK;
            if (has_active_run(s, c->active)) { reply_problem(s, rq, "active_run", 409, -1); return BBF_OK; }
            jget(q->body, "text", text, sizeof text);
            jget(q->body, "client_message_id", cid, sizeof cid);
            u = msg_new(s, c->id, c->active, b ? b->head : "", "user", "completed");
            sc(u->client, sizeof u->client, cid);
            blk_add(s, u, "markdown", text, "", 0, "complete");
            branch_set(s, c->active, c->id, u->id);
            if (!strcmp(c->title, "New conversation")) { size_t k = 0; while (text[k] && k < 60) k++; while (k > 0 && (((unsigned char)text[k]) & 0xC0) == 0x80) k--; text[k] = 0; sc(c->title, sizeof c->title, text); }
            r = start_run(s, c, c->active, u, "");
            accepted(s, rq, c, u, c->active, r);
        }
        return BBF_OK;
    }
    if (sscanf(p, "/conversations/%36s", id1) == 1 && !strchr(id1, '/')) {
        fx_conv *c = conv_get(s, id1);
        char want[32];
        if (!c || c->deleted) { reply_problem(s, rq, "not_found", 404, -1); return BBF_OK; }
        snprintf(want, sizeof want, "\"rev-%lld\"", (long long)c->rev);
        if (!q->if_match) { reply_problem(s, rq, "precondition_required", 428, -1); return BBF_OK; }
        if (strcmp(q->if_match, want)) { reply_problem(s, rq, "revision_conflict", 409, -1); return BBF_OK; }
        if (q->method == BBF_API_DELETE) c->deleted = 1;
        else {
            char v[200];
            if (jget(q->body, "title", v, sizeof v)) sc(c->title, sizeof c->title, v);
            if (jget(q->body, "active_branch_id", v, sizeof v)) sc(c->active, sizeof c->active, v);
            if (q->body && strstr(q->body, "\"archived\":true")) c->archived = 1;
            if (q->body && strstr(q->body, "\"archived\":false")) c->archived = 0;
        }
        c->rev++;
        reply(s, rq, q->method == BBF_API_DELETE ? 202 : 200, conv_json(c));
        return BBF_OK;
    }
    if (sscanf(p, "/agent/runs/%36[^/]/%63s", id1, tail) == 2) {
        fx_run *r = run_get(s, id1);
        if (!r) { reply_problem(s, rq, "not_found", 404, -1); return BBF_OK; }
        if (!strcmp(tail, "events")) { sse_open(s, rq, r, q->last_event_id); return BBF_OK; }
        if (!strcmp(tail, "cancel")) {
            s->stats.cancels++;
            if (r->done) { reply_problem(s, rq, "revision_conflict", 409, -1); return BBF_OK; }
            if (!strcmp(r->state, "queued")) {   /* queued -> cancelled immediately */
                fx_msg *m = msg_get(s, r->output);
                if (m) finish_run(s, r, m, "cancelled", "cancelled", "run.cancelled");
            } else { r->cancel_req = 1; sc(r->state, sizeof r->state, "cancel_requested"); ev_run_status(s, r, "run.status"); }
            reply(s, rq, 202, run_json(r));
            return BBF_OK;
        }
        if (!strcmp(tail, "retry")) {
            fx_conv *c = conv_get(s, r->conv);
            fx_msg *in = msg_get(s, r->input);
            fx_run *nr;
            char branch[37];
            s->stats.retries++;
            if (!strcmp(r->state, "unknown") || !r->done) { reply_problem(s, rq, "revision_conflict", 409, -1); return BBF_OK; }
            fxid(s, branch, 0x2);
            branch_set(s, branch, c->id, in->id);
            nr = start_run(s, c, branch, in, r->id);
            sc(c->active, sizeof c->active, branch);
            c->rev++;
            reply(s, rq, 202, run_json(nr));
            return BBF_OK;
        }
    }
    if (sscanf(p, "/agent/runs/%36s", id1) == 1) {
        fx_run *r = run_get(s, id1);
        s->stats.snapshots_run++;
        if (!r) reply_problem(s, rq, "not_found", 404, -1);
        else reply(s, rq, 200, run_json(r));
        return BBF_OK;
    }
    if (sscanf(p, "/agent/proposals/%36[^/]/%63s", id1, tail) == 2 && !strcmp(tail, "decision")) {
        int i;
        char dg[80], dec[16];
        s->stats.decisions++;
        jget(q->body, "digest", dg, sizeof dg);
        jget(q->body, "decision", dec, sizeof dec);
        sc(s->stats.last_digest, sizeof s->stats.last_digest, dg);
        sc(s->stats.last_decision, sizeof s->stats.last_decision, dec);
        for (i = 0; i < s->nprops; i++)
            if (!strcmp(s->props[i].id, id1)) {
                fx_prop *pp = &s->props[i];
                char cur[65] = "";
                const char *d = strstr(pp->json, "\"digest\":\"");
                if (d) sc(cur, 65, d + 10);
                if (!strcmp(pp->state, "expired")) { reply_problem(s, rq, "intent_expired", 410, -1); return BBF_OK; }
                if (!strcmp(pp->state, "stale") || strcmp(dg, cur)) { fx_proposal_force(s, "stale"); reply_problem(s, rq, "revision_conflict", 409, -1); return BBF_OK; }
                if (strcmp(pp->state, "pending")) { reply_problem(s, rq, "revision_conflict", 409, -1); return BBF_OK; }
                fx_proposal_force(s, !strcmp(dec, "approve") ? "applied" : "rejected");
                reply(s, rq, 200, dupf("%s", pp->json));
                return BBF_OK;
            }
        reply_problem(s, rq, "not_found", 404, -1);
        return BBF_OK;
    }
    if (sscanf(p, "/agent/proposals/%36s", id1) == 1) {
        int i;
        for (i = 0; i < s->nprops; i++) if (!strcmp(s->props[i].id, id1)) { reply(s, rq, 200, dupf("%s", s->props[i].json)); return BBF_OK; }
        reply_problem(s, rq, "not_found", 404, -1);
        return BBF_OK;
    }
    /* PH04-L02: the M1 local-action endpoints (acknowledge, outcome, record read), answered as accepted */
    if (sscanf(p, "/agent/local-actions/%36[^/]/%63s", id1, tail) == 2 && q->method == BBF_API_POST) {
        sc(s->la.last_action, sizeof s->la.last_action, id1);
        if (!strcmp(tail, "ack")) {
            s->la.acks++;
            reply(s, rq, 200, dupf("{\"action_id\":\"%s\",\"state\":\"acknowledged\"}", id1));
            return BBF_OK;
        }
        if (!strcmp(tail, "outcome")) {
            char st[24] = "";
            jget(q->body, "state", st, sizeof st);
            s->la.outcomes++;
            sc(s->la.last_state, sizeof s->la.last_state, st);
            reply(s, rq, 200, dupf("{\"action_id\":\"%s\",\"state\":\"%s\"}", id1, st));
            return BBF_OK;
        }
    }
    if (sscanf(p, "/agent/local-actions/%36s", id1) == 1 && q->method == BBF_API_GET) {
        s->la.reads++;
        reply(s, rq, 200, dupf("{\"action_id\":\"%s\",\"state\":\"%s\"}", id1, s->la.last_state[0] ? s->la.last_state : "acknowledged"));
        return BBF_OK;
    }
    if (sscanf(p, "/artifacts/%36[^/]/%63s", id1, tail) == 2 && !strcmp(tail, "download-intents")) {
        s->stats.intents++;
        if (strcmp(id1, s->art_id)) { reply_problem(s, rq, "not_found", 404, -1); return BBF_OK; }
        reply(s, rq, 201, dupf("{\"object_id\":\"%s\",\"sha256\":\"%s\",\"size\":%zu,\"mime\":\"text/markdown\",\"display_name\":\"plan-week-51.md\","
                               "\"download\":{\"method\":\"GET\",\"url\":\"https://storage.fixture.invalid/o/%s?sig=synthetic\",\"headers\":{},\"expires_at\":\"2026-12-09T09:35:00Z\"}}",
                               s->art_id, s->art_sha, s->art_len, s->art_id));
        return BBF_OK;
    }
    reply_problem(s, rq, "not_found", 404, -1);
    return BBF_OK;
}

/* ------------------------------------------------------------------ SSE */
static void sse_open(fx_server *s, uint64_t rq, fx_run *r, const char *lei_s) {
    int i;
    int64_t lei = lei_s ? atoll(lei_s) : -1;
    fx_stream *st = NULL;
    s->stats.subscribes++;
    if (lei_s) { s->stats.subscribes_with_lei++; s->stats.last_lei = lei; }
    if (lei_s && (s->faults & FX_F_SNAPSHOT_REQUIRED)) {
        s->faults &= ~(unsigned)FX_F_SNAPSHOT_REQUIRED;
        reply_problem(s, rq, "snapshot_required", 409, -1);
        return;
    }
    if (lei_s && lei > r->nev) { reply_problem(s, rq, "snapshot_required", 409, -1); return; }   /* client ahead */
    for (i = 0; i < FX_STREAMS; i++) if (!s->st[i].active) { st = &s->st[i]; break; }
    if (!st) { reply_problem(s, rq, "rate_limited", 429, 1); return; }
    memset(st, 0, sizeof *st);
    st->rq = rq;
    st->run = (int)(r - s->runs);
    st->active = 1;
    st->cursor = lei_s ? lei : r->nev;   /* fresh: watermark W */
    st->wire_last = st->cursor;
    st->faults = s->faults & (FX_F_GAP | FX_F_DUPLICATE | FX_F_MALFORMED | FX_F_RESET | FX_F_BAD_OFFSET | FX_F_MUST_UNDERSTAND | FX_F_CLOSE_EARLY | FX_F_SPLIT_OFFSET);
    s->faults &= ~st->faults;
    {
        fx_out *o = out_push(s, rq, BBF_API_EV_SSE_OPEN);
        if (o) { o->ev.seq = st->cursor; o->ev.response.http_status = 200; o->ev.response.event_seq = lei_s ? -1 : st->cursor; }
    }
}

static void sse_done(fx_server *s, fx_stream *st, const char *reason, int status) {
    fx_out *o = out_push(s, st->rq, BBF_API_EV_DONE);
    if (o) {
        o->ev.response.http_status = 200;
        o->ev.response.status = status;
        o->ev.response.event_seq = st->wire_last;
        sc(o->ev.response.stop_reason, sizeof o->ev.response.stop_reason, reason);
    }
    st->active = 0;
}

/* deliver one frame through the transport's classification (bbf_api_sse_frame) exactly like bbf_api.c on_frame */
static int sse_deliver(fx_server *s, fx_stream *st, const char *idtxt, const char *event, const char *data) {
    bbf_api_frame_info fi;
    char stream[48];
    fx_run *r = &s->runs[st->run];
    int res;
    snprintf(stream, sizeof stream, "run:%s", r->id);
    res = bbf_api_sse_frame(stream, &st->wire_last, idtxt, event, data, strlen(data), &fi);
    if (res == BBF_API_FRAME_DUPLICATE || res == BBF_API_FRAME_IGNORED) return 0;
    if (res == BBF_API_FRAME_GAP || res == BBF_API_FRAME_MALFORMED || res == BBF_API_FRAME_UNSUPPORTED) {
        const char *why = res == BBF_API_FRAME_GAP ? "gap" : res == BBF_API_FRAME_MALFORMED ? "malformed" : "unsupported";
        fx_out *o = out_push(s, st->rq, BBF_API_EV_SSE_GAP);
        if (o) { o->ev.seq = st->wire_last; sc(o->ev.type, sizeof o->ev.type, why); }
        sse_done(s, st, why, BBF_OK);
        return 1;
    }
    {
        fx_out *o = out_push(s, st->rq, BBF_API_EV_SSE);
        if (!o) return 1;
        o->ev.seq = fi.seq;
        sc(o->ev.type, sizeof o->ev.type, fi.type);
        o->buf = dupf("%s", data);
        o->ev.data = o->buf;
        o->ev.data_len = strlen(o->buf);
    }
    if (res == BBF_API_FRAME_RESET) { sse_done(s, st, "reset", BBF_OK); return 1; }
    return 0;
}

static void sse_pump(fx_server *s, fx_stream *st) {
    fx_run *r = &s->runs[st->run];
    while (st->active && st->cursor < r->nev) {
        char idtxt[24];
        const char *env = r->ev[st->cursor];
        char *alt = NULL;
        int64_t seq = st->cursor + 1;
        const char *type;
        char tbuf[40];
        {   /* the envelope's type */
            const char *t = strstr(env, "\"type\":\"");
            size_t k = 0;
            t += 8;
            while (t[k] && t[k] != '"' && k < 39) { tbuf[k] = t[k]; k++; }
            tbuf[k] = 0;
            type = tbuf;
        }
        snprintf(idtxt, sizeof idtxt, "%lld", (long long)seq);
        st->sent++;
        if ((st->faults & FX_F_GAP) && st->sent == 2) { st->faults &= ~(unsigned)FX_F_GAP; st->cursor++; continue; }   /* lost on the wire */
        if ((st->faults & FX_F_MALFORMED) && st->sent == 2) { st->faults &= ~(unsigned)FX_F_MALFORMED; snprintf(idtxt, sizeof idtxt, "%lld", (long long)seq + 7); }
        if ((st->faults & FX_F_RESET) && st->sent == 3) {   /* connection-local reset: seq = cursor + 1, never stored */
            char *rs = dupf("{\"schema_version\":1,\"stream\":\"run:%s\",\"seq\":%lld,\"type\":\"stream.reset\",\"created_at\":\"%s\",\"data\":{\"reason\":\"replay_expired\",\"snapshot_seq\":%lld}}",
                            r->id, (long long)seq, TS, (long long)st->cursor);
            st->faults &= ~(unsigned)FX_F_RESET;
            sse_deliver(s, st, idtxt, "stream.reset", rs);
            free(rs);
            return;
        }
        if ((st->faults & FX_F_MUST_UNDERSTAND) && st->sent == 2) {   /* an unknown, must_understand event takes this seq */
            char *mu = dupf("{\"schema_version\":1,\"stream\":\"run:%s\",\"seq\":%lld,\"type\":\"agent.future_kind\",\"created_at\":\"%s\",\"data\":{},\"must_understand\":true}", r->id, (long long)seq, TS);
            st->faults &= ~(unsigned)FX_F_MUST_UNDERSTAND;
            sse_deliver(s, st, idtxt, "agent.future_kind", mu);
            free(mu);
            return;
        }
        if (((st->faults & FX_F_BAD_OFFSET) || (st->faults & FX_F_SPLIT_OFFSET)) && !strcmp(type, "message.delta")) {
            const char *o = strstr(env, "\"byte_offset\":");
            if (o) {
                long long off = atoll(o + 14);
                long long bad = (st->faults & FX_F_BAD_OFFSET) ? off + 5 : off + 1;   /* split: inside a 2-byte character */
                size_t pre = (size_t)(o + 14 - env);
                const char *rest = o + 14;
                while (*rest >= '0' && *rest <= '9') rest++;
                alt = (char *)malloc(strlen(env) + 24);
                memcpy(alt, env, pre);
                sprintf(alt + pre, "%lld%s", bad, rest);
                st->faults &= ~(unsigned)((st->faults & FX_F_BAD_OFFSET) ? FX_F_BAD_OFFSET : FX_F_SPLIT_OFFSET);
                if (off == 0 && bad == 1) { /* still a mismatch */ }
            }
        }
        if (sse_deliver(s, st, idtxt, type, alt ? alt : env)) { free(alt); return; }
        free(alt);
        if ((st->faults & FX_F_DUPLICATE) && st->sent == 2) { st->faults &= ~(unsigned)FX_F_DUPLICATE; sse_deliver(s, st, idtxt, type, env); }
        st->cursor++;
        if ((st->faults & FX_F_CLOSE_EARLY) && st->sent == 2) { st->faults &= ~(unsigned)FX_F_CLOSE_EARLY; sse_done(s, st, "closed", BBF_OK); return; }
    }
    if (st->active && r->done && st->cursor >= r->nev) sse_done(s, st, "closed", BBF_OK);   /* after the terminal event */
}

static int fx_cancel(void *ctx, uint64_t id) {
    fx_server *s = (fx_server *)ctx;
    int i;
    for (i = 0; i < FX_STREAMS; i++)
        if (s->st[i].active && s->st[i].rq == id) { sse_done(s, &s->st[i], "cancelled", BBF_CANCELLED); }
    return BBF_OK;
}

static int fx_poll(void *ctx, bbf_api_event *out, int cap) {
    fx_server *s = (fx_server *)ctx;
    int i, n;
    for (i = 0; i < s->nfree; i++) free(s->freelist[i]);
    s->nfree = 0;
    if (s->autoadv && ++s->pollc % s->ppstep == 0) fx_advance(s, 1);
    for (i = 0; i < FX_STREAMS; i++) if (s->st[i].active) sse_pump(s, &s->st[i]);
    n = s->nout < cap ? s->nout : cap;
    for (i = 0; i < n; i++) { out[i] = s->out[i].ev; if (s->out[i].buf) keep(s, s->out[i].buf); }
    memmove(&s->out[0], &s->out[n], (size_t)(s->nout - n) * sizeof s->out[0]);
    s->nout -= n;
    return n;
}

bb_agent_transport fx_transport(fx_server *s) {
    bb_agent_transport t;
    memset(&t, 0, sizeof t);
    t.ctx = s;
    t.fixture = FX_LABEL;
    t.submit = fx_submit;
    t.cancel = fx_cancel;
    t.poll = fx_poll;
    return t;
}
