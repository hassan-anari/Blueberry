#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* Agent client session: contract requests, the run stream procedure, drafts, proposals, downloads and attachments
 * (owner: L-AGENT-UI). Every request is a bbf_api_request through the bound transport; nothing here opens a socket.
 *
 * Run stream procedure (SPEC §5.3 "Run streams", §5.4; K INTEGRATION.md; QA-K-O3):
 *   1. GET /agent/runs/{id}                -> run snapshot (authoritative state, last_event_seq S)
 *   2. GET /conversations/{c}/messages?branch_id=  -> output message content (committed with its events, so >= S)
 *   3. GET /agent/runs/{id}/events with Last-Event-ID = S   (never a locally advanced cursor after a reset)
 *   4. apply frames: message.delta only when byte_offset == local UTF-8 length of the block (or the delta is
 *      already contained in the snapshot byte-for-byte: overlap, skipped); anything else (offset beyond the text,
 *      offset not on a code point boundary, invalid UTF-8, unknown block, mismatching overlap) -> back to 1.
 *      block.completed hash must equal SHA-256(JCS(payload)) of the local block, else -> 1.
 *      Terminal events (run.completed/failed/cancelled, run.status unknown) end the stream; the server closes it.
 *   5. a gap / malformed frame (transport EV_SSE_GAP), stream.reset, 409 snapshot_required -> 1 (bounded attempts,
 *      exponential backoff); a stream that merely closed before the terminal event -> replay with Last-Event-ID =
 *      last applied seq; must_understand / attempts exhausted -> DEGRADED (snapshot polling until a user action).
 *   Disconnect is not cancel. An `unknown` run is never retried by the client. */
#include "bb_agent.h"
#include "bbf_json.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

int bb_ag__md_sha(const bb_ag_block *b, char out[BB_AG_SHA]);

enum {
    RQ_NONE = 0, RQ_CAPS, RQ_CONVS, RQ_CONV_CREATE, RQ_MSGS, RQ_SEND, RQ_EDIT, RQ_REGEN, RQ_RETRY, RQ_CANCEL,
    RQ_RUN_SNAP, RQ_MSG_SNAP, RQ_EVENTS, RQ_PATCH, RQ_DELETE, RQ_PROP_GET, RQ_DECIDE, RQ_DL_INTENT, RQ_DL_XFER,
    RQ_UP_INTENT, RQ_UP_PUT, RQ_UP_COMPLETE, RQ_OBJ_GET, RQ_POLL_RUN,
    RQ_RAW                     /* PH04-AB-M1 R5: a request owned by another main-thread client (the bridge controller) */
};

typedef struct rq {
    uint64_t id;
    int kind;
    unsigned gen;              /* scope/conversation generation at submit (stale answers are dropped) */
    char ref[BB_AG_ID];        /* conversation / run / proposal / object id the request is about */
    int aux;                   /* attachment index, patch kind... */
    bb_agent_raw_cb cb;        /* RQ_RAW: completion (owner's callback; response lent for the call) */
    void *cbu;
    uint64_t tag;
} rq;

#define MAX_BRANCHES 16

struct bb_agent {
    bb_agent_transport t;
    int has_t;
    double now;
    unsigned gen;              /* bumped on scope change */
    unsigned cgen;             /* bumped on conversation change */
    char ws[BB_AG_ID], brand[BB_AG_ID];
    bb_ag_avail avail;
    bb_ag_caps caps;
    /* conversations */
    bb_ag_conv convs[BB_AG_MAX_CONVS];
    int nconvs, conv_loading;
    char search[201];
    int show_archived;
    char sel[BB_AG_ID];        /* selected conversation ("" new chat) */
    char branch[BB_AG_ID];     /* branch shown */
    char known_branches[MAX_BRANCHES][BB_AG_ID];
    int nbranches;
    /* messages of the shown branch */
    bb_ag_message msgs[BB_AG_MAX_MSGS];
    int nmsgs, msgs_loading;
    /* run + stream */
    bb_ag_run run;
    bb_ag_stream_phase phase;
    int64_t last;              /* last applied run seq on the live stream */
    int attempts;              /* consecutive recoveries without a clean live period */
    double wake_at;            /* WAIT: when to act */
    int wait_action;           /* 1 snapshot, 2 replay subscribe */
    uint64_t events_rq;
    bb_ag_stream_stats stats;
    int run_unknown_send;      /* a send whose outcome is unknown: never re-sent */
    /* notices */
    bb_ag_notice notice;
    bb_ag_problem notice_p;
    double retry_at;
    int inflight_mut;          /* send/edit/regenerate/retry/create in flight */
    /* pending send (new chat: create conversation first) */
    char pend_text[BB_AG_TEXT_MAX + 1], pend_mode[16];
    int pend_nattach;
    char pend_attach[BB_AG_MAX_ATTACH][BB_AG_ID];
    char pend_client_id[BB_AG_ID];
    char pend_conv[BB_AG_ID];  /* R02: the conversation the pending send belongs to ("" = the new chat it came from) */
    /* C-01: a conversation create whose outcome is unknown (it may exist on the server). The next create in the same
     * scope reuses its client_request_id and Idempotency-Key, which the server deduplicates durably per account
     * (contracts/v1 CreateConversation.client_request_id), so an uncertain create is never duplicated. */
    /* R02 C-05: one uncertain-create identity per origin (account + workspace + brand), so a create in another scope
     * never displaces it; at most BB_AG_CONV_KEYS origins (the oldest is forgotten beyond that). In memory only. */
    struct { char key[BB_AG_ID], ws[BB_AG_ID], brand[BB_AG_ID], acc[BB_AG_ID]; } conv_keys[16];
    int nconv_keys;
    /* R02 C-05: the edit in flight (its text and client id), so a scope change can retain it */
    char pend_edit_cid[BB_AG_ID], pend_edit_conv[BB_AG_ID];
    char *pend_edit_text;
    /* R02 C-04/C-05: retained unsent text, each with its origin (bb_agent.h) */
    struct bb_ag_unsent { char acc[BB_AG_ID], ws[BB_AG_ID], brand[BB_AG_ID], conv[BB_AG_ID], client_id[BB_AG_ID]; char *text; int state; } *unsent;
    int nunsent, cap_unsent;
    char account[BB_AG_ID];
    /* drafts */
    bb_ag_draft drafts[BB_AG_DRAFTS];
    int ndrafts;
    char scratch_draft[BB_AG_TEXT_MAX + 1];   /* no scope: never stored; R03: owned by `account`, parked on a change */
    /* proposal */
    bb_ag_proposal prop;
    int prop_loaded, prop_loading, prop_keep_problem;
    char prop_expect[BB_AG_SHA];
    bb_ag_problem prop_problem;
    int prop_has_problem;
    /* download */
    bb_ag_download dl;
    uint64_t dl_rq;
    /* attachments */
    bb_ag_attachment att[BB_AG_MAX_ATTACH];
    int natt;
    /* requests */
    rq rqs[BB_AG_PENDING_RQ];
    /* PH04-AB-M1 R5.1: SendMessage.context provider (surface, capability snapshot, originating device) */
    int (*ctx_fn)(void *user, char *out, size_t cap);
    void *ctx_user;
    /* PH04-AB-M1-R01 (QA-M1-F02): main-thread clients whose raw requests / context provider reference them; each is
     * told once when the model goes away (after its raw requests ended), so it never keeps a dangling model pointer */
    struct { void *user; bb_agent_owner_gone_fn gone; } owners[BB_AG_RAW_OWNERS];
    /* PH04-AG-DRAFT-PERSIST: durability hook (bb_agent_set_durable_fn) and the state it needs */
    int (*dur_fn)(void *user, int urgent);
    void *dur_user;
    unsigned rec_gen;          /* bumped whenever durable state changed (drafts are read by the owner's dirty check) */
    int send_posted;           /* the pending send's POST is (about to be) submitted: its outcome may become unknown */
    int edit_posted;           /* the pending edit's POST is (about to be) submitted */
};

/* ------------------------------------------------------------------ helpers */
static void scpy(char *d, size_t cap, const char *s) {
    size_t n;
    if (!cap) return;
    if (!s) s = "";
    n = strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(d, s, n);
    d[n] = 0;
}

static void uuid4(char out[BB_AG_ID]) {
    unsigned char b[16];
    int i, n = 0;
    if (bbf_random_bytes(b, sizeof b) != BBF_OK) {   /* never expected; still unique enough for idempotency */
        unsigned long long x = (unsigned long long)time(NULL) ^ (unsigned long long)(size_t)out;
        for (i = 0; i < 16; i++) { x = x * 6364136223846793005ULL + 1442695040888963407ULL; b[i] = (unsigned char)(x >> 56); }
    }
    b[6] = (unsigned char)((b[6] & 0x0F) | 0x40);
    b[8] = (unsigned char)((b[8] & 0x3F) | 0x80);
    for (i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out[n++] = '-';
        n += snprintf(out + n, 3, "%02x", b[i]);
    }
    out[n] = 0;
}

static void utc_now(char out[32]) {
    time_t t = time(NULL);
    struct tm g;
#if defined(_WIN32)
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    strftime(out, 32, "%Y-%m-%dT%H:%M:%SZ", &g);
}

static rq *rq_alloc(bb_agent *a) {
    int i;
    for (i = 0; i < BB_AG_PENDING_RQ; i++) if (!a->rqs[i].kind) return &a->rqs[i];
    return NULL;
}
static rq *rq_find(bb_agent *a, uint64_t id) {
    int i;
    for (i = 0; i < BB_AG_PENDING_RQ; i++) if (a->rqs[i].kind && a->rqs[i].id == id) return &a->rqs[i];
    return NULL;
}
static int rq_pending(const bb_agent *a, int kind) {
    int i;
    for (i = 0; i < BB_AG_PENDING_RQ; i++) if (a->rqs[i].kind == kind) return 1;
    return 0;
}

static void set_notice_problem(bb_agent *a, const bb_ag_problem *p);
/* PH04-AG-DRAFT-PERSIST: durable state changed. urgent = 1: before a request that may take effect remotely is submitted
 * (write-ahead), or a retained record changed; the owner writes synchronously and returns whether it is now durable.
 * No hook: BBF_OK, nothing happens (unchanged behaviour). I02 B-2: a write-ahead that did not reach the device stops the
 * submission (write_ahead_refused): nothing is POSTed, the text stays with the user as not sent. */
static int durable(bb_agent *a, int urgent) {
    a->rec_gen++;
    return a->dur_fn ? a->dur_fn(a->dur_user, urgent) : BBF_OK;
}

/* submit a request; returns BBF_OK or an error (BBF_E_STATE when no transport) */
static int submit(bb_agent *a, int kind, const char *ref, int aux, bbf_api_request *r, uint64_t *out_id) {
    rq *q;
    uint64_t id = 0;
    bbf_error e;
    int rc;
    if (!a->has_t) return BBF_E_STATE;
    q = rq_alloc(a);
    if (!q) return BBF_E_BUSY;
    r->abi = BBF_API_CLIENT_ABI;
    r->size = (uint32_t)sizeof *r;
    if (!r->auth) r->auth = BBF_API_AUTH_BEARER;
    if (!r->max_bytes) r->max_bytes = 4u << 20;
    rc = a->t.submit(a->t.ctx, r, &id, &e);
    if (rc != BBF_OK) {
        if (rc == BBF_E_FORBIDDEN || rc == BBF_E_NETWORK) { a->notice = BB_AGN_OFFLINE; memset(&a->notice_p, 0, sizeof a->notice_p); }
        return rc;
    }
    q->id = id;
    q->kind = kind;
    q->gen = a->gen;
    q->aux = aux;
    scpy(q->ref, sizeof q->ref, ref);
    if (out_id) *out_id = id;
    return BBF_OK;
}

static int get(bb_agent *a, int kind, const char *ref, const char *path, const char *query) {
    bbf_api_request r;
    memset(&r, 0, sizeof r);
    r.method = BBF_API_GET;
    r.mode = BBF_API_MODE_JSON;
    r.path = path;
    r.query = query;
    return submit(a, kind, ref, 0, &r, NULL);
}
static int post(bb_agent *a, int kind, const char *ref, int aux, const char *path, const char *body, const char *if_match, int method) {
    bbf_api_request r;
    char key[BB_AG_ID];
    memset(&r, 0, sizeof r);
    uuid4(key);
    r.method = method ? method : BBF_API_POST;
    r.mode = BBF_API_MODE_JSON;
    r.path = path;
    r.body = body;
    r.body_len = body ? strlen(body) : 0;
    r.idempotency_key = key;
    r.if_match = if_match;
    return submit(a, kind, ref, aux, &r, NULL);
}

/* JSON string literal (quotes included) of s into a malloc'd buffer */
static char *jstr(const char *s) {
    size_t cap = strlen(s) * 6 + 3;
    char *o = (char *)malloc(cap);
    if (o && !bj_escape(o, cap, s)) { free(o); o = NULL; }
    return o;
}

/* ------------------------------------------------------------------ lifecycle */
bb_agent *bb_agent_new(void) {
    bb_agent *a = (bb_agent *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->avail = BB_AGA_NOT_CONNECTED;
    a->run.state = BB_AGRUN_NONE;
    return a;
}

static void msgs_clear(bb_agent *a) {
    int i;
    for (i = 0; i < a->nmsgs; i++) bb_ag_message_free(&a->msgs[i]);
    a->nmsgs = 0;
}

static void stream_stop(bb_agent *a) {
    if (a->events_rq && a->has_t) a->t.cancel(a->t.ctx, a->events_rq);
    a->events_rq = 0;
    a->phase = BB_AGS_IDLE;
    a->attempts = 0;
    a->wake_at = 0;
    a->last = 0;
    memset(&a->run, 0, sizeof a->run);
    a->run.state = BB_AGRUN_NONE;
}

/* raw requests belong to their owner, not to the shown scope: they survive scope changes and end (callback with a NULL
 * response: outcome unknown to this client) only when the transport goes away */
static void raw_end(rq *q) {
    bb_agent_raw_cb cb = q->cb;
    void *u = q->cbu;
    uint64_t tag = q->tag;
    q->kind = 0;
    q->cb = NULL;
    if (cb) cb(u, tag, NULL);
}
static void drop_requests_ex(bb_agent *a, int all) {
    int i;
    for (i = 0; i < BB_AG_PENDING_RQ; i++) {
        if (!a->rqs[i].kind || (a->rqs[i].kind == RQ_RAW && !all)) continue;
        if (a->has_t) a->t.cancel(a->t.ctx, a->rqs[i].id);
        if (a->rqs[i].kind == RQ_RAW) raw_end(&a->rqs[i]);
        else a->rqs[i].kind = 0;
    }
    a->events_rq = 0;
}
static void drop_requests(bb_agent *a) { drop_requests_ex(a, 0); }

void bb_agent_free(bb_agent *a) {
    int i;
    if (!a) return;
    drop_requests_ex(a, 1);   /* every owner's raw request ends first (callback, rs == NULL: outcome unknown) */
    for (i = 0; i < BB_AG_RAW_OWNERS; i++) {   /* then each owner forgets this model (it may be freed after us) */
        bb_agent_owner_gone_fn gone = a->owners[i].gone;
        void *u = a->owners[i].user;
        a->owners[i].user = NULL;
        a->owners[i].gone = NULL;
        if (gone) gone(u, a);
    }
    msgs_clear(a);
    bb_ag_proposal_free(&a->prop);
    for (i = 0; i < a->nunsent; i++) free(a->unsent[i].text);
    free(a->unsent);
    free(a->pend_edit_text);
    free(a);
}

static void avail_eval(bb_agent *a) {
    if (!a->has_t) a->avail = BB_AGA_NOT_CONNECTED;
    else if (!a->ws[0] || !a->brand[0]) a->avail = BB_AGA_NO_SCOPE;
}

static void settle_inflight(bb_agent *a);
static bb_ag_draft *draft_for(bb_agent *a, int create);
static int unsent_sync(bb_agent *a);
static void run_reset(bb_agent *a) {
    memset(&a->run, 0, sizeof a->run);
    a->run.state = BB_AGRUN_NONE;
    a->run_unknown_send = 0;
}

/* R03: scope-less draft of an account that is not the current one: parked as a draft record with no scope */
static void scratch_park(bb_agent *a) {
    char kw[BB_AG_ID], kb[BB_AG_ID], ks[BB_AG_ID];
    bb_ag_draft *d;
    if (!a->scratch_draft[0]) return;
    scpy(kw, sizeof kw, a->ws); scpy(kb, sizeof kb, a->brand); scpy(ks, sizeof ks, a->sel);
    a->ws[0] = a->brand[0] = a->sel[0] = 0;
    d = draft_for(a, 1);
    if (d) { scpy(d->text, sizeof d->text, a->scratch_draft); a->scratch_draft[0] = 0; }
    scpy(a->ws, sizeof a->ws, kw); scpy(a->brand, sizeof a->brand, kb); scpy(a->sel, sizeof a->sel, ks);
}
static void scratch_unpark(bb_agent *a) {
    int i;
    for (i = 0; i < a->ndrafts; i++)
        if (!strcmp(a->drafts[i].acc, a->account) && !a->drafts[i].ws[0] && !a->drafts[i].brand[0] && !a->drafts[i].conv_id[0]) {
            scpy(a->scratch_draft, sizeof a->scratch_draft, a->drafts[i].text);
            memmove(&a->drafts[i], &a->drafts[i + 1], (size_t)(a->ndrafts - i - 1) * sizeof a->drafts[0]);
            a->ndrafts--;
            return;
        }
}

void bb_agent_set_account(bb_agent *a, const char *account_id) {
    if (!account_id) account_id = "";
    if (!strcmp(account_id, a->account)) return;
    /* the old account's work in flight settles under the old account, and nothing it started can answer here */
    settle_inflight(a);
    drop_requests(a);
    stream_stop(a);
    a->gen++;
    a->cgen++;
    scratch_park(a);
    scpy(a->account, sizeof a->account, account_id);
    scratch_unpark(a);
    a->nconvs = 0;
    a->sel[0] = a->branch[0] = 0;
    a->nbranches = 0;
    msgs_clear(a);
    run_reset(a);
    bb_ag_proposal_free(&a->prop);
    a->prop_loaded = a->prop_loading = 0;
    a->natt = 0;   /* consent never crosses an account */
    a->notice = BB_AGN_NONE;
    a->search[0] = 0;
    memset(&a->caps, 0, sizeof a->caps);
    avail_eval(a);
    unsent_sync(a);
    if (a->has_t && a->ws[0] && a->brand[0]) bb_agent_refresh(a);
}

void bb_agent_set_transport(bb_agent *a, const bb_agent_transport *t) {
    settle_inflight(a);   /* R02 C-05: sign-out / account change settles a send in flight in its origin scope */
    drop_requests_ex(a, 1);
    stream_stop(a);
    if (t && t->submit && t->poll && t->cancel) { a->t = *t; a->has_t = 1; }
    else { memset(&a->t, 0, sizeof a->t); a->has_t = 0; }
    a->gen++;
    a->nconvs = 0;
    a->sel[0] = a->branch[0] = 0;
    a->nbranches = 0;   /* PH04-L02 (L02-N1): device-local versions never outlive the conversation / binding they came from */
    msgs_clear(a);
    run_reset(a);
    memset(&a->caps, 0, sizeof a->caps);
    a->notice = BB_AGN_NONE;
    avail_eval(a);
    unsent_sync(a);
    if (a->has_t && a->ws[0] && a->brand[0]) bb_agent_refresh(a);
}
const bb_agent_transport *bb_agent_transport_get(const bb_agent *a) { return a->has_t ? &a->t : NULL; }

void bb_agent_set_scope(bb_agent *a, const char *ws, const char *brand) {
    if (!ws) ws = "";
    if (!brand) brand = "";
    if (!strcmp(ws, a->ws) && !strcmp(brand, a->brand)) return;
    /* R02 C-05: the old scope's send/create/edit in flight is settled in that scope before anything changes: its text
     * goes back to that scope's draft (or is retained there), the busy state ends, and a create's identity stays bound
     * to that scope. Its late answer can no longer reach this model: the request is dropped and gen moves on. */
    settle_inflight(a);
    drop_requests(a);
    stream_stop(a);
    a->gen++;
    a->cgen++;
    scpy(a->ws, sizeof a->ws, ws);
    scpy(a->brand, sizeof a->brand, brand);
    a->nconvs = 0;
    a->sel[0] = a->branch[0] = 0;
    a->nbranches = 0;
    msgs_clear(a);
    bb_ag_proposal_free(&a->prop);
    a->prop_loaded = a->prop_loading = 0;
    a->natt = 0;                       /* consent never crosses a scope */
    a->notice = BB_AGN_NONE;
    a->search[0] = 0;
    run_reset(a);   /* the old scope's run is not this scope's: it never keeps the composer busy here */
    memset(&a->caps, 0, sizeof a->caps);
    avail_eval(a);
    unsent_sync(a);
    if (a->has_t && a->ws[0] && a->brand[0]) bb_agent_refresh(a);
}

/* ------------------------------------------------------------------ accessors */
bb_ag_avail bb_agent_avail(const bb_agent *a) { return a->avail; }
const bb_ag_caps *bb_agent_caps(const bb_agent *a) { return &a->caps; }
int bb_agent_conv_count(const bb_agent *a) { return a->nconvs; }
const bb_ag_conv *bb_agent_conv(const bb_agent *a, int i) { return i >= 0 && i < a->nconvs ? &a->convs[i] : NULL; }
int bb_agent_conv_loading(const bb_agent *a) { return a->conv_loading; }
int bb_agent_selected(const bb_agent *a) {
    int i;
    for (i = 0; a->sel[0] && i < a->nconvs; i++) if (!strcmp(a->convs[i].id, a->sel)) return i;
    return -1;
}
const char *bb_agent_selected_id(const bb_agent *a) { return a->sel; }
int bb_agent_msg_count(const bb_agent *a) { return a->nmsgs; }
const bb_ag_message *bb_agent_msg(const bb_agent *a, int i) { return i >= 0 && i < a->nmsgs ? &a->msgs[i] : NULL; }
int bb_agent_msgs_loading(const bb_agent *a) { return a->msgs_loading; }
const bb_ag_run *bb_agent_run(const bb_agent *a) { return &a->run; }
bb_ag_stream_phase bb_agent_stream_phase(const bb_agent *a) { return a->phase; }
const bb_ag_stream_stats *bb_agent_stream_stats(const bb_agent *a) { return &a->stats; }
bb_ag_notice bb_agent_notice(const bb_agent *a, const bb_ag_problem **p) { if (p) *p = &a->notice_p; return a->notice; }
double bb_agent_retry_at(const bb_agent *a) { return a->retry_at > a->now ? a->retry_at : 0; }
const char *bb_agent_search(const bb_agent *a) { return a->search; }
int bb_agent_show_archived(const bb_agent *a) { return a->show_archived; }
int bb_agent_busy(const bb_agent *a) {
    if (a->inflight_mut) return 1;
    return a->run.state == BB_AGRUN_QUEUED || a->run.state == BB_AGRUN_RUNNING || a->run.state == BB_AGRUN_CANCEL_REQUESTED ||
           a->run.state == BB_AGRUN_WAITING_APPROVAL;
}
int bb_agent_retry_allowed(const bb_agent *a) {
    if (a->run_unknown_send) return 0;
    return a->run.state == BB_AGRUN_FAILED || a->run.state == BB_AGRUN_CANCELLED;
}

/* ------------------------------------------------------------------ notices */
static void set_notice_problem(bb_agent *a, const bb_ag_problem *p) {
    const char *c = p->code;
    a->notice_p = *p;
    if (!strcmp(c, "capability_unavailable")) a->notice = BB_AGN_CAPABILITY_UNAVAILABLE;
    else if (!strcmp(c, "quota_exceeded")) a->notice = BB_AGN_QUOTA_EXCEEDED;
    else if (!strcmp(c, "rate_limited")) a->notice = BB_AGN_RATE_LIMITED;
    else if (!strcmp(c, "active_run")) a->notice = BB_AGN_ACTIVE_RUN;
    else if (!strcmp(c, "revision_conflict")) a->notice = BB_AGN_CONFLICT;
    else if (!strcmp(c, "provider_error")) a->notice = BB_AGN_PROVIDER_ERROR;
    else if (!strcmp(c, "not_found")) a->notice = BB_AGN_NOT_FOUND;
    else if (!strcmp(c, "consent_required")) a->notice = BB_AGN_CONSENT_REQUIRED;
    else if (!strcmp(c, "forbidden") || !strcmp(c, "agent_blocked") || !strcmp(c, "blocked")) a->notice = BB_AGN_BLOCKED;
    else if (!strcmp(c, "validation_failed") || !strcmp(c, "invalid_request") || !strcmp(c, "payload_too_large")) a->notice = BB_AGN_INVALID;
    else if (!strcmp(c, "service_unavailable")) a->notice = BB_AGN_CAPABILITY_UNAVAILABLE;
    else a->notice = BB_AGN_FAILED;
    /* Retry-After is respected for every Problem that carries it (rate_limited, quota, unavailable) */
    a->retry_at = p->retry_after_s >= 0 ? a->now + (double)p->retry_after_s : 0;
}

static void notice_from_done(bb_agent *a, const bbf_api_response *rs) {
    bb_ag_problem p;
    if (rs->http_status == 0) {   /* nothing reached the server or it did not answer */
        memset(&a->notice_p, 0, sizeof a->notice_p);
        a->notice = rs->outcome_unknown ? BB_AGN_UNKNOWN_OUTCOME : BB_AGN_OFFLINE;
        return;
    }
    if (rs->body && bb_ag_parse_problem(rs->body, rs->body_len, &p) == 0) {
        if (p.retry_after_s < 0 && rs->retry_after_s >= 0) p.retry_after_s = rs->retry_after_s;
        set_notice_problem(a, &p);
        return;
    }
    memset(&p, 0, sizeof p);
    scpy(p.code, sizeof p.code, rs->problem_code[0] ? rs->problem_code : "unknown");
    p.status = rs->http_status;
    p.retryable = rs->retryable;
    p.retry_after_s = rs->retry_after_s;
    set_notice_problem(a, &p);
}

/* ------------------------------------------------------------------ drafts */
/* the draft record of exactly (account, workspace, brand, conversation); created under the capacity policy below */
static bb_ag_draft *draft_at(bb_agent *a, const char *acc, const char *ws, const char *brand, const char *conv, int create) {
    int i;
    for (i = 0; i < a->ndrafts; i++)
        if (!strcmp(a->drafts[i].acc, acc) && !strcmp(a->drafts[i].ws, ws) && !strcmp(a->drafts[i].brand, brand) &&
            !strcmp(a->drafts[i].conv_id, conv)) return &a->drafts[i];   /* R03: the account is part of the identity */
    if (!create) return NULL;
    if (a->ndrafts == BB_AG_DRAFTS) {   /* evict the oldest empty one, else the oldest */
        int k = 0;
        for (i = 0; i < a->ndrafts; i++) if (!a->drafts[i].text[0]) { k = i; break; }
        memmove(&a->drafts[k], &a->drafts[k + 1], (size_t)(a->ndrafts - k - 1) * sizeof a->drafts[0]);
        a->ndrafts--;
    }
    memset(&a->drafts[a->ndrafts], 0, sizeof a->drafts[0]);
    scpy(a->drafts[a->ndrafts].ws, BB_AG_ID, ws);
    scpy(a->drafts[a->ndrafts].brand, BB_AG_ID, brand);
    scpy(a->drafts[a->ndrafts].conv_id, BB_AG_ID, conv);
    scpy(a->drafts[a->ndrafts].acc, BB_AG_ID, acc);
    return &a->drafts[a->ndrafts++];
}
static bb_ag_draft *draft_for(bb_agent *a, int create) { return draft_at(a, a->account, a->ws, a->brand, a->sel, create); }
/* C-01: the pending echo of the send in flight (client_id == pend_client_id), or NULL */
static bb_ag_message *pending_echo(bb_agent *a) {
    int i;
    for (i = 0; a->pend_client_id[0] && i < a->nmsgs; i++)
        if (a->msgs[i].local_pending == 1 && !strcmp(a->msgs[i].client_id, a->pend_client_id)) return &a->msgs[i];
    return NULL;
}

/* ------------------------------------------------------------------ R02 C-04/C-05: retained unsent text */
static bb_ag_block *block_insert(bb_ag_message *m, bb_ag_block *b);
static int unsent_add_at(bb_agent *a, const char *acc, const char *ws, const char *brand, const char *conv, const char *client_id,
                         const char *text, int state) {
    struct bb_ag_unsent *u;
    int i;
    for (i = 0; i < a->nunsent; i++)
        if (!strcmp(a->unsent[i].client_id, client_id) && !strcmp(a->unsent[i].ws, ws) && !strcmp(a->unsent[i].brand, brand)) return 0;
    if (a->nunsent == a->cap_unsent) {
        int nc = a->cap_unsent ? a->cap_unsent * 2 : 4;
        struct bb_ag_unsent *nu = (struct bb_ag_unsent *)realloc(a->unsent, (size_t)nc * sizeof *nu);
        if (!nu) return -1;
        a->unsent = nu;
        a->cap_unsent = nc;
    }
    u = &a->unsent[a->nunsent];
    memset(u, 0, sizeof *u);
    u->text = (char *)malloc(strlen(text) + 1);
    if (!u->text) return -1;
    memcpy(u->text, text, strlen(text) + 1);
    scpy(u->acc, sizeof u->acc, acc);
    scpy(u->ws, sizeof u->ws, ws);
    scpy(u->brand, sizeof u->brand, brand);
    scpy(u->conv, sizeof u->conv, conv);
    scpy(u->client_id, sizeof u->client_id, client_id);
    u->state = state;
    a->nunsent++;
    durable(a, 1);
    return 0;
}
static int unsent_add(bb_agent *a, const char *conv, const char *client_id, const char *text, int state) {
    return unsent_add_at(a, a->account, a->ws, a->brand, conv, client_id, text, state);
}
static void unsent_remove(bb_agent *a, int i) {
    free(a->unsent[i].text);
    memmove(&a->unsent[i], &a->unsent[i + 1], (size_t)(a->nunsent - i - 1) * sizeof a->unsent[0]);
    a->nunsent--;
    durable(a, 1);
}
/* shown only in its origin: same account, workspace, brand and conversation (or the new chat it came from) */
static int unsent_here(const bb_agent *a, const struct bb_ag_unsent *u) {
    return a->ws[0] && a->brand[0] && !strcmp(u->acc, a->account) && !strcmp(u->ws, a->ws) && !strcmp(u->brand, a->brand) && !strcmp(u->conv, a->sel);
}
static void msg_remove(bb_agent *a, int i) {
    bb_ag_message_free(&a->msgs[i]);
    memmove(&a->msgs[i], &a->msgs[i + 1], (size_t)(a->nmsgs - i - 1) * sizeof a->msgs[0]);
    a->nmsgs--;
}
/* Reconciles and shows the retained records of the view: a state-3 record whose client id the server's messages now
 * carry is resolved (it was applied); the transcript then shows exactly this view's records, after the server's
 * messages. Never shows a record outside its origin. Idempotent; called whenever the view or its messages change. */
static int unsent_sync(bb_agent *a) {
    int i, k, shown = 0, want = 0, same = 1, rec = 0;
    for (i = 0; i < a->nunsent;) {
        int done = 0;
        if (a->unsent[i].state == 3 && unsent_here(a, &a->unsent[i]))
            for (k = 0; k < a->nmsgs; k++)
                if (!a->msgs[k].local_pending && !strcmp(a->msgs[k].client_id, a->unsent[i].client_id)) { done = 1; break; }
        if (done) { unsent_remove(a, i); rec = 1; }
        else i++;
    }
    for (k = 0; k < a->nmsgs; k++) if (a->msgs[k].local_pending >= 2) shown++;
    for (i = 0; i < a->nunsent; i++) {
        if (!unsent_here(a, &a->unsent[i])) continue;
        for (k = 0; k < a->nmsgs; k++)
            if (a->msgs[k].local_pending == a->unsent[i].state && !strcmp(a->msgs[k].client_id, a->unsent[i].client_id)) break;
        if (k == a->nmsgs) same = 0;
        want++;
    }
    if (same && shown == want) return rec;
    for (k = a->nmsgs - 1; k >= 0; k--) if (a->msgs[k].local_pending >= 2) msg_remove(a, k);
    for (i = 0; i < a->nunsent; i++) {
        const struct bb_ag_unsent *u = &a->unsent[i];
        bb_ag_message *m;
        bb_ag_block b;
        if (!unsent_here(a, u)) continue;
        if (a->nmsgs == BB_AG_MAX_MSGS) msg_remove(a, 0);   /* the oldest server message: it is still on the server */
        m = &a->msgs[a->nmsgs++];
        memset(m, 0, sizeof *m);
        scpy(m->id, sizeof m->id, u->client_id);
        scpy(m->client_id, sizeof m->client_id, u->client_id);
        scpy(m->conversation_id, sizeof m->conversation_id, u->conv);
        scpy(m->branch_id, sizeof m->branch_id, a->branch);
        m->role = BB_AGR_USER;
        m->status = BB_AGM_FAILED;
        m->local_pending = u->state;
        memset(&b, 0, sizeof b);
        uuid4(b.id);
        b.kind = BB_AGK_MARKDOWN;
        scpy(b.kind_name, sizeof b.kind_name, "markdown");
        b.schema_ok = 1;
        b.state = BB_AGB_COMPLETE;
        b.fallback = (char *)calloc(1, 1);
        bb_ag_block_append(&b, u->text, strlen(u->text));
        block_insert(m, &b);
    }
    return 1;
}
int bb_agent_unsent_count(const bb_agent *a) { return a->nunsent; }
int bb_agent_unsent_resolve(bb_agent *a, const char *client_id) {
    int i;
    for (i = 0; client_id && i < a->nunsent; i++)
        if (unsent_here(a, &a->unsent[i]) && !strcmp(a->unsent[i].client_id, client_id)) {
            unsent_remove(a, i);
            unsent_sync(a);
            return BBF_OK;
        }
    return BBF_E_ARG;
}

/* C-01 (R02: from the pending send's own text and origin, so it also works after navigation cleared the echo): a send
 * that did not become a server message: its echo leaves the transcript and its text goes back to the draft of the
 * conversation it was sent from ("" = new chat) in the current (= origin) scope, ahead of anything typed since (newer
 * edits are kept). When both no longer fit in one draft, the text is retained as "not sent" (C-04: unsent record with
 * its origin, local_pending 2, copyable) and the newer draft is untouched: nothing the user wrote is lost. */
/* Puts t back into the draft of conversation conv (current account + scope) ahead of what is there. Returns 0 when it
 * is in that draft or retained as a "not sent" record, -1 when it could be kept nowhere (no scope and no room, or no
 * memory): the caller then keeps it itself. */
static int restore_text(bb_agent *a, const char *conv, const char *client_id, const char *t) {
    bb_ag_draft *d = NULL;
    size_t tl = strlen(t);
    if (a->ws[0] && a->brand[0]) {
        char keep[BB_AG_ID];
        scpy(keep, sizeof keep, a->sel);
        scpy(a->sel, sizeof a->sel, conv);
        d = draft_for(a, 1);
        scpy(a->sel, sizeof a->sel, keep);
    }
    {
        char *dr = d ? d->text : a->scratch_draft;
        size_t dl = strlen(dr);
        if (dl && !strcmp(dr, t)) return 0;   /* the same text is already back in the composer */
        if (tl + (dl ? 1 + dl : 0) > BB_AG_TEXT_MAX) {
            if (!a->ws[0] || !a->brand[0] || unsent_add(a, conv, client_id, t, 2) != 0) return -1;
            return 0;
        }
        if (dl) { memmove(dr + tl + 1, dr, dl + 1); dr[tl] = '\n'; memcpy(dr, t, tl); }
        else memcpy(dr, t, tl + 1);
    }
    return 0;
}

static void echo_restore(bb_agent *a) {
    bb_ag_message *m = pending_echo(a);
    if (!a->pend_client_id[0]) return;
    if (restore_text(a, a->pend_conv, a->pend_client_id, a->pend_text) != 0) {
        if (m) { m->local_pending = 2; m->status = BB_AGM_FAILED; }   /* no memory / no scope: keep the echo itself */
        a->pend_client_id[0] = 0;
        a->send_posted = 0;
        durable(a, 1);
        return;
    }
    if (m) msg_remove(a, (int)(m - a->msgs));
    a->pend_client_id[0] = 0;
    a->send_posted = 0;
    unsent_sync(a);
    durable(a, 1);   /* PH04-AG-DRAFT-PERSIST: the text is back in its draft */
}

void bb_agent_draft_restore(bb_agent *a, const char *text) {
    char cid[BB_AG_ID];
    if (!text || !text[0]) return;
    uuid4(cid);
    if (restore_text(a, a->sel, cid, text) == 0) unsent_sync(a);
}

/* R02 C-05: the scope (or the sign-in) changes while a send, create or edit is in flight. Called in the old scope,
 * before its requests are dropped. A send already posted may have reached the server: it is retained as "not
 * confirmed" (3) in its conversation, never re-sent, and reconciled when that conversation's messages show it. A create
 * or upload in flight never posted the message: its text goes back to the origin draft (C-01), and the create's
 * identity (conv_keys, per account + workspace + brand) stays for the next create there. */
static void settle_inflight(bb_agent *a) {
    if (!a->inflight_mut) return;
    if (rq_pending(a, RQ_SEND) && a->pend_client_id[0]) {
        bb_ag_message *m = pending_echo(a);
        if (a->ws[0] && a->brand[0] && unsent_add(a, a->pend_conv, a->pend_client_id, a->pend_text, 3) == 0) {
            if (m) msg_remove(a, (int)(m - a->msgs));
        } else {
            echo_restore(a);
        }
        a->pend_client_id[0] = 0;
    } else if (rq_pending(a, RQ_EDIT) && a->pend_edit_text) {
        if (a->ws[0] && a->brand[0]) unsent_add(a, a->pend_edit_conv, a->pend_edit_cid, a->pend_edit_text, 3);
    } else {
        echo_restore(a);
    }
    free(a->pend_edit_text);
    a->pend_edit_text = NULL;
    a->inflight_mut = 0;
    a->send_posted = a->edit_posted = 0;
    durable(a, 1);
}

char *bb_agent_draft(bb_agent *a) {
    bb_ag_draft *d;
    if (!a->ws[0] || !a->brand[0]) return a->scratch_draft;
    d = draft_for(a, 1);
    return d ? d->text : a->scratch_draft;
}

/* ------------------------------------------------------------------ conversations */
int bb_agent_refresh(bb_agent *a) {
    char path[256], q[512];
    avail_eval(a);
    if (!a->has_t || !a->ws[0] || !a->brand[0]) return BBF_E_STATE;
    if (!rq_pending(a, RQ_CAPS)) {
        if (!a->caps.known) a->avail = BB_AGA_LOADING;
        get(a, RQ_CAPS, "", "/agent/capabilities", NULL);
    }
    snprintf(path, sizeof path, "/conversations");
    {
        size_t n = (size_t)snprintf(q, sizeof q, "brand_id=%s&limit=200%s", a->brand, a->show_archived ? "&archived=true" : "&archived=false");
        if (a->search[0]) {   /* percent-encode the search text (UTF-8 bytes) */
            const unsigned char *s = (const unsigned char *)a->search;
            n += (size_t)snprintf(q + n, sizeof q - n, "&q=");
            for (; *s && n + 4 < sizeof q; s++) {
                if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_' || *s == '.' || *s == '~')
                    q[n++] = (char)*s;
                else n += (size_t)snprintf(q + n, sizeof q - n, "%%%02X", *s);
            }
            q[n] = 0;
        }
    }
    a->conv_loading = 1;
    return get(a, RQ_CONVS, "", path, q);
}

int bb_agent_set_search(bb_agent *a, const char *q) {
    scpy(a->search, sizeof a->search, q);
    return bb_agent_refresh(a);
}
int bb_agent_set_show_archived(bb_agent *a, int archived) {
    a->show_archived = archived ? 1 : 0;
    return bb_agent_refresh(a);
}

static int load_messages(bb_agent *a, int kind) {
    char path[256], q[96];
    if (!a->sel[0]) return BBF_E_STATE;
    snprintf(path, sizeof path, "/conversations/%s/messages", a->sel);
    if (a->branch[0]) snprintf(q, sizeof q, "branch_id=%s&limit=200", a->branch);
    else snprintf(q, sizeof q, "limit=200");
    if (kind == RQ_MSGS) a->msgs_loading = 1;
    return get(a, kind, a->sel, path, q);
}

static void known_branch(bb_agent *a, const char *b) {
    int i;
    if (!b || !b[0]) return;
    for (i = 0; i < a->nbranches; i++) if (!strcmp(a->known_branches[i], b)) return;
    if (a->nbranches < MAX_BRANCHES) scpy(a->known_branches[a->nbranches++], BB_AG_ID, b);
}

int bb_agent_select(bb_agent *a, const char *conv_id) {
    int i;
    if (!conv_id) conv_id = "";
    if (!strcmp(conv_id, a->sel) && (a->nmsgs || a->msgs_loading || !conv_id[0])) return BBF_OK;
    stream_stop(a);
    a->cgen++;
    msgs_clear(a);
    a->nbranches = 0;
    a->notice = BB_AGN_NONE;
    a->run_unknown_send = 0;
    scpy(a->sel, sizeof a->sel, conv_id);
    a->branch[0] = 0;
    for (i = 0; i < a->nconvs; i++)
        if (!strcmp(a->convs[i].id, conv_id)) { scpy(a->branch, sizeof a->branch, a->convs[i].active_branch); known_branch(a, a->branch); }
    unsent_sync(a);   /* R02 C-04: this view's retained unsent text (the new chat's at once; a conversation's after its load too) */
    if (!conv_id[0]) return BBF_OK;
    return load_messages(a, RQ_MSGS);
}
int bb_agent_new_chat(bb_agent *a) { return bb_agent_select(a, ""); }

/* ------------------------------------------------------------------ run stream */
static void stream_attach(bb_agent *a, const char *run_id);

static void snapshot_run(bb_agent *a) {
    char path[256];
    if (!a->run.id[0]) return;
    a->phase = BB_AGS_SNAPSHOT_RUN;
    a->stats.snapshots++;
    snprintf(path, sizeof path, "/agent/runs/%s", a->run.id);
    if (get(a, RQ_RUN_SNAP, a->run.id, path, NULL) != BBF_OK) { a->phase = BB_AGS_WAIT; a->wait_action = 1; a->wake_at = a->now + 1.0; }
}

static void subscribe(bb_agent *a, int64_t last_event_id) {
    bbf_api_request r;
    char path[256], lei[24], stream[48];
    memset(&r, 0, sizeof r);
    snprintf(path, sizeof path, "/agent/runs/%s/events", a->run.id);
    snprintf(lei, sizeof lei, "%lld", (long long)last_event_id);
    snprintf(stream, sizeof stream, "run:%s", a->run.id);
    r.method = BBF_API_GET;
    r.mode = BBF_API_MODE_SSE;
    r.path = path;
    r.last_event_id = lei;
    r.sse_stream = stream;
    r.max_bytes = 64u << 20;
    a->last = last_event_id;
    a->phase = BB_AGS_SUBSCRIBING;
    a->stats.subscribes++;
    if (submit(a, RQ_EVENTS, a->run.id, 0, &r, &a->events_rq) != BBF_OK) { a->phase = BB_AGS_WAIT; a->wait_action = 1; a->wake_at = a->now + 1.0; }
}

/* recovery: back to the snapshot, bounded with exponential backoff (1 s .. 60 s); after 5 -> DEGRADED polling */
static void recover(bb_agent *a, const char *why) {
    double backoff;
    (void)why;
    if (a->events_rq && a->has_t) a->t.cancel(a->t.ctx, a->events_rq);
    a->events_rq = 0;
    a->attempts++;
    if (a->attempts > 5) {
        a->phase = BB_AGS_DEGRADED;
        a->wait_action = 1;
        a->wake_at = a->now + 15.0;
        return;
    }
    backoff = a->attempts <= 1 ? 0.0 : (double)(1u << (a->attempts - 2));
    if (backoff > 60.0) backoff = 60.0;
    if (backoff <= 0.0) { snapshot_run(a); return; }
    a->phase = BB_AGS_WAIT;
    a->wait_action = 1;
    a->wake_at = a->now + backoff;
}

static bb_ag_message *msg_by_id(bb_agent *a, const char *id) {
    int i;
    for (i = 0; i < a->nmsgs; i++) if (!strcmp(a->msgs[i].id, id)) return &a->msgs[i];
    return NULL;
}
static bb_ag_block *block_by_id(bb_ag_message *m, const char *id) {
    int i;
    for (i = 0; m && i < m->nblocks; i++) if (!strcmp(m->blocks[i].id, id)) return &m->blocks[i];
    return NULL;
}
static bb_ag_message *msg_ensure(bb_agent *a, const char *id) {
    bb_ag_message *m = msg_by_id(a, id);
    if (m) return m;
    if (a->nmsgs == BB_AG_MAX_MSGS) { bb_ag_message_free(&a->msgs[0]); memmove(&a->msgs[0], &a->msgs[1], (size_t)(BB_AG_MAX_MSGS - 1) * sizeof a->msgs[0]); a->nmsgs--; }
    m = &a->msgs[a->nmsgs++];
    memset(m, 0, sizeof *m);
    scpy(m->id, sizeof m->id, id);
    scpy(m->conversation_id, sizeof m->conversation_id, a->sel);
    scpy(m->branch_id, sizeof m->branch_id, a->branch);
    scpy(m->run_id, sizeof m->run_id, a->run.id);
    m->role = BB_AGR_ASSISTANT;
    m->status = BB_AGM_STREAMING;
    return m;
}
static bb_ag_block *block_insert(bb_ag_message *m, bb_ag_block *b) {   /* takes ownership of b; replaces same id */
    int i;
    for (i = 0; i < m->nblocks; i++)
        if (!strcmp(m->blocks[i].id, b->id)) { bb_ag_block_free(&m->blocks[i]); m->blocks[i] = *b; return &m->blocks[i]; }
    if (m->nblocks >= BB_AG_MAX_BLOCKS) { bb_ag_block_free(b); return NULL; }
    if (m->nblocks == m->cap_blocks) {
        int nc = m->cap_blocks ? m->cap_blocks * 2 : 4;
        bb_ag_block *q = (bb_ag_block *)realloc(m->blocks, (size_t)nc * sizeof *q);
        if (!q) { bb_ag_block_free(b); return NULL; }
        m->blocks = q;
        m->cap_blocks = nc;
    }
    for (i = m->nblocks; i > 0 && m->blocks[i - 1].ordinal > b->ordinal; i--) m->blocks[i] = m->blocks[i - 1];
    m->blocks[i] = *b;
    m->nblocks++;
    return &m->blocks[i];
}

static void replace_message(bb_agent *a, bb_ag_message *in) {   /* takes ownership */
    bb_ag_message *m = msg_by_id(a, in->id);
    if (!m) {   /* pending local message acknowledged under its server id? match client id */
        int i;
        for (i = 0; in->client_id[0] && i < a->nmsgs; i++)
            if (a->msgs[i].local_pending == 1 && !strcmp(a->msgs[i].client_id, in->client_id)) { m = &a->msgs[i]; break; }
    }
    if (!m) {
        if (a->nmsgs == BB_AG_MAX_MSGS) { bb_ag_message_free(&a->msgs[0]); memmove(&a->msgs[0], &a->msgs[1], (size_t)(BB_AG_MAX_MSGS - 1) * sizeof a->msgs[0]); a->nmsgs--; }
        a->msgs[a->nmsgs++] = *in;
        return;
    }
    bb_ag_message_free(m);
    *m = *in;
}

static int terminal_event(const char *type) {
    return !strcmp(type, "run.completed") || !strcmp(type, "run.failed") || !strcmp(type, "run.cancelled");
}

/* apply one validated frame (Envelope JSON). Returns 0 applied/ignored, 1 needs recovery (snapshot) */
static int apply_frame(bb_agent *a, const char *type, int64_t seq, const char *env, size_t len) {
    bbf_error e;
    bj_doc *d = bj_parse(env, len, 64, &e);
    const bj_val *root, *data;
    int rc = 0;
    if (!d) { a->stats.malformed++; return 1; }
    root = bj_root(d);
    data = bj_get(root, "data");
    if (!data || !bj_is(data, BJ_OBJ)) { bj_free(d); a->stats.malformed++; return 1; }
    a->last = seq;
    if (!strcmp(type, "message.delta")) {
        char mid[BB_AG_ID] = "", bid[BB_AG_ID] = "";
        const bj_val *t = bj_get(data, "text");
        int64_t off = -1;
        bb_ag_message *m;
        bb_ag_block *b;
        if (bj_get(data, "message_id")) scpy(mid, sizeof mid, bj_str(bj_get(data, "message_id")));
        if (bj_get(data, "block_id")) scpy(bid, sizeof bid, bj_str(bj_get(data, "block_id")));
        bj_int(bj_get(data, "byte_offset"), &off);
        m = msg_by_id(a, mid);
        b = block_by_id(m, bid);
        if (!t || !bj_is(t, BJ_STR) || off < 0 || !b || b->kind != BB_AGK_MARKDOWN || !bb_ag_utf8_valid(bj_str(t), t->n)) {
            a->stats.offset_mismatch++;
            rc = 1;
        } else if ((size_t)off == b->text_len) {
            if (bb_ag_block_append(b, bj_str(t), t->n) != 0) rc = 1;
            else { b->state = BB_AGB_STREAMING; m->status = BB_AGM_STREAMING; a->stats.applied++; }
        } else if ((size_t)off < b->text_len && (size_t)off + t->n <= b->text_len && bb_ag_utf8_boundary(b->text, b->text_len, (size_t)off) &&
                   !memcmp(b->text + off, bj_str(t), t->n)) {
            a->stats.overlap_skipped++;   /* the snapshot already holds these exact bytes (committed with the event) */
        } else {
            a->stats.offset_mismatch++;
            rc = 1;
        }
    } else if (!strcmp(type, "block.started")) {
        char mid[BB_AG_ID] = "", bid[BB_AG_ID] = "", kind[32] = "";
        int64_t ord = 0;
        bb_ag_message *m;
        scpy(mid, sizeof mid, bj_str(bj_get(data, "message_id")));
        scpy(bid, sizeof bid, bj_str(bj_get(data, "block_id")));
        scpy(kind, sizeof kind, bj_str(bj_get(data, "kind")));
        bj_int(bj_get(data, "ordinal"), &ord);
        m = msg_ensure(a, mid);
        if (!block_by_id(m, bid)) {
            bb_ag_block b;
            memset(&b, 0, sizeof b);
            scpy(b.id, sizeof b.id, bid);
            scpy(b.kind_name, sizeof b.kind_name, kind);
            b.kind = bb_ag_kind_of(kind);
            b.ordinal = (int)ord;
            b.state = BB_AGB_PENDING;
            b.revision = 1;
            b.schema_ok = b.kind == BB_AGK_MARKDOWN;
            b.fallback = (char *)calloc(1, 1);
            if (b.kind == BB_AGK_MARKDOWN) bb_ag_block_append(&b, "", 0), scpy(b.direction, sizeof b.direction, "auto");
            block_insert(m, &b);
        }
        a->stats.applied++;
    } else if (!strcmp(type, "block.snapshot")) {
        char mid[BB_AG_ID] = "";
        const bj_val *bv = bj_get(data, "block");
        bb_ag_block b;
        bb_ag_message *m;
        scpy(mid, sizeof mid, bj_str(bj_get(data, "message_id")));
        if (!bv || bb_ag_parse_block(bv->raw, bv->rawlen, &b) != 0) { a->stats.malformed++; rc = 1; }
        else {
            bb_ag_block *old;
            m = msg_ensure(a, mid);
            old = block_by_id(m, b.id);
            if (old && old->revision > b.revision) bb_ag_block_free(&b);   /* never go back in revision */
            else block_insert(m, &b);
            a->stats.applied++;
        }
    } else if (!strcmp(type, "block.completed")) {
        char mid[BB_AG_ID] = "", bid[BB_AG_ID] = "", sha[BB_AG_SHA] = "", mine[BB_AG_SHA] = "";
        int64_t rev = 1;
        bb_ag_block *b;
        scpy(mid, sizeof mid, bj_str(bj_get(data, "message_id")));
        scpy(bid, sizeof bid, bj_str(bj_get(data, "block_id")));
        scpy(sha, sizeof sha, bj_str(bj_get(data, "sha256")));
        bj_int(bj_get(data, "revision"), &rev);
        b = block_by_id(msg_by_id(a, mid), bid);
        if (!b) { a->stats.offset_mismatch++; rc = 1; }
        else if (b->kind == BB_AGK_MARKDOWN && (bb_ag__md_sha(b, mine) != 0 || strcmp(mine, sha) != 0)) {
            a->stats.hash_mismatch++;   /* local text differs from the canonical revision: re-read the snapshot */
            rc = 1;
        } else {
            b->state = BB_AGB_COMPLETE;
            b->revision = rev;
            scpy(b->sha256, sizeof b->sha256, sha);
            a->stats.applied++;
        }
    } else if (!strcmp(type, "block.failed")) {
        bb_ag_block *b = block_by_id(msg_by_id(a, bj_str(bj_get(data, "message_id")) ? bj_str(bj_get(data, "message_id")) : ""),
                                     bj_str(bj_get(data, "block_id")) ? bj_str(bj_get(data, "block_id")) : "");
        if (b) {
            const bj_val *pv = bj_get(data, "error");
            b->state = BB_AGB_ERROR;
            if (pv) bb_ag_parse_problem(pv->raw, pv->rawlen, &b->problem);
        }
        a->stats.applied++;
    } else if (!strcmp(type, "message.snapshot")) {
        const bj_val *mv = bj_get(data, "message");
        bb_ag_message m;
        if (!mv || bb_ag_parse_message(mv->raw, mv->rawlen, &m) != 0) { a->stats.malformed++; rc = 1; }
        else { replace_message(a, &m); a->stats.applied++; }
    } else if (!strcmp(type, "run.status") || !strcmp(type, "run.started") || terminal_event(type)) {
        const bj_val *rv = bj_get(data, "run");
        bb_ag_run r;
        if (rv && bb_ag_parse_run(rv->raw, rv->rawlen, &r) == 0 && !strcmp(r.id, a->run.id)) {
            int64_t keep = a->run.last_event_seq;
            a->run = r;
            if (a->run.last_event_seq < keep) a->run.last_event_seq = keep;
        } else if (terminal_event(type)) {   /* terminal without a parsable run: take the state from the type */
            a->run.state = !strcmp(type, "run.completed") ? BB_AGRUN_COMPLETED : !strcmp(type, "run.failed") ? BB_AGRUN_FAILED : BB_AGRUN_CANCELLED;
        }
        if (a->run.has_error && (a->run.state == BB_AGRUN_FAILED)) set_notice_problem(a, &a->run.error);
        if (a->run.state == BB_AGRUN_UNKNOWN) { a->notice = BB_AGN_UNKNOWN_OUTCOME; memset(&a->notice_p, 0, sizeof a->notice_p); if (a->run.has_error) a->notice_p = a->run.error; }
        a->stats.applied++;
    } else if (!strcmp(type, "stream.reset")) {
        a->stats.resets++;
        rc = 1;   /* connection-local (QA-K-O3): its seq is never used as a cursor; recovery re-reads GET run */
    } else {
        /* plan.created, step.updated, tool.*, proposal.created, approval.required, artifact.ready, usage.updated,
         * job.updated, sync.changed: progress information only; blocks carry what is shown. Never trigger actions. */
        a->stats.applied++;
    }
    bj_free(d);
    if (!rc) a->run.last_event_seq = seq > a->run.last_event_seq ? seq : a->run.last_event_seq;
    return rc;
}

static void stream_attach(bb_agent *a, const char *run_id) {
    if (a->events_rq && a->has_t) a->t.cancel(a->t.ctx, a->events_rq);
    a->events_rq = 0;
    memset(&a->run, 0, sizeof a->run);
    scpy(a->run.id, sizeof a->run.id, run_id);
    a->run.state = BB_AGRUN_QUEUED;
    a->attempts = 0;
    a->last = 0;
    snapshot_run(a);
}

void bb_agent_test_inject_frame(bb_agent *a, const bbf_api_event *ev) {
    if (ev->kind == BBF_API_EV_SSE && apply_frame(a, ev->type, ev->seq, ev->data, ev->data_len)) recover(a, "inject");
}

/* ------------------------------------------------------------------ responses */
static void on_caps(bb_agent *a, const bbf_api_response *rs) {
    if (rs->status != BBF_OK || !rs->body) {
        if (rs->http_status == 0) a->avail = BB_AGA_OFFLINE;
        else {
            bb_ag_problem p;
            bb_ag_parse_problem(rs->body, rs->body_len, &p);
            a->avail = !strcmp(p.code, "capability_unavailable") ? BB_AGA_DISABLED : BB_AGA_ERROR;
            if (p.code[0]) set_notice_problem(a, &p);
        }
        return;
    }
    if (bb_ag_parse_caps(rs->body, rs->body_len, &a->caps) != 0) { a->avail = BB_AGA_ERROR; return; }
    a->avail = !strcmp(a->caps.state, "enabled") ? BB_AGA_READY : !strcmp(a->caps.state, "disabled") ? BB_AGA_DISABLED
             : !strcmp(a->caps.state, "blocked") ? BB_AGA_BLOCKED : BB_AGA_NOT_IMPLEMENTED;
}

static void on_convs(bb_agent *a, const bbf_api_response *rs) {
    bbf_error e;
    bj_doc *d;
    const bj_val *items, *c;
    a->conv_loading = 0;
    if (rs->status != BBF_OK || !rs->body) { notice_from_done(a, rs); return; }
    d = bj_parse(rs->body, rs->body_len, 64, &e);
    if (!d) return;
    items = bj_get(bj_root(d), "items");
    a->nconvs = 0;
    for (c = items ? items->child : NULL; c && a->nconvs < BB_AG_MAX_CONVS; c = c->next) {
        bb_ag_conv cv;
        if (bb_ag_parse_conv(c->raw, c->rawlen, &cv) != 0) continue;
        if (strcmp(cv.workspace_id, a->ws) || strcmp(cv.brand_id, a->brand) || cv.deleted) continue;   /* scope isolation */
        a->convs[a->nconvs++] = cv;
    }
    bj_free(d);
}

static void attach_latest_run(bb_agent *a) {
    int i;
    /* the newest message of the branch that names a run decides what the stream follows */
    for (i = a->nmsgs - 1; i >= 0; i--) {
        if (!a->msgs[i].run_id[0]) continue;
        if (!strcmp(a->run.id, a->msgs[i].run_id)) return;
        stream_attach(a, a->msgs[i].run_id);
        return;
    }
}

static int parse_messages(bb_agent *a, const bbf_api_response *rs, int replace_all) {
    bbf_error e;
    bj_doc *d = bj_parse(rs->body, rs->body_len, 64, &e);
    const bj_val *items, *c;
    if (!d) return -1;
    items = bj_get(bj_root(d), "items");
    if (!items || !bj_is(items, BJ_ARR)) { bj_free(d); return -1; }
    if (replace_all) msgs_clear(a);
    for (c = items->child; c; c = c->next) {
        bb_ag_message m;
        if (bb_ag_parse_message(c->raw, c->rawlen, &m) != 0) continue;
        if (strcmp(m.conversation_id, a->sel)) { bb_ag_message_free(&m); continue; }
        if (!a->branch[0]) { scpy(a->branch, sizeof a->branch, m.branch_id); known_branch(a, a->branch); }
        replace_message(a, &m);
    }
    bj_free(d);
    return 0;
}

static void on_msgs(bb_agent *a, const bbf_api_response *rs) {
    a->msgs_loading = 0;
    if (rs->status != BBF_OK || !rs->body) { notice_from_done(a, rs); return; }
    if (parse_messages(a, rs, 1) == 0) attach_latest_run(a);
    unsent_sync(a);
}

static void on_run_snap(bb_agent *a, const bbf_api_response *rs) {
    bb_ag_run r;
    if (rs->status != BBF_OK || !rs->body || bb_ag_parse_run(rs->body, rs->body_len, &r) != 0 || strcmp(r.id, a->run.id)) {
        if (rs->http_status == 0) { a->phase = BB_AGS_WAIT; a->wait_action = 1; a->wake_at = a->now + 2.0; a->notice = BB_AGN_OFFLINE; return; }
        notice_from_done(a, rs);
        recover(a, "run snapshot");
        return;
    }
    a->run = r;
    if (r.state == BB_AGRUN_UNKNOWN) { a->notice = BB_AGN_UNKNOWN_OUTCOME; memset(&a->notice_p, 0, sizeof a->notice_p); if (r.has_error) a->notice_p = r.error; }
    else if (r.state == BB_AGRUN_FAILED && r.has_error) set_notice_problem(a, &r.error);
    else if (a->notice == BB_AGN_OFFLINE) a->notice = BB_AGN_NONE;
    /* step 2: the output message content of the branch (committed with its events) */
    a->phase = BB_AGS_SNAPSHOT_MSGS;
    if (strcmp(r.branch_id, a->branch) || strcmp(r.conversation_id, a->sel)) {   /* run of another branch/conversation */
        a->phase = BB_AGS_TERMINAL;
        return;
    }
    if (load_messages(a, RQ_MSG_SNAP) != BBF_OK) recover(a, "messages");
}

static void on_msg_snap(bb_agent *a, const bbf_api_response *rs) {
    if (rs->status != BBF_OK || !rs->body || parse_messages(a, rs, 0) != 0) { recover(a, "messages"); return; }
    if (bb_ag_rstate_terminal(a->run.state)) {   /* nothing more will stream; the snapshot is final */
        a->phase = BB_AGS_TERMINAL;
        a->attempts = 0;
        return;
    }
    subscribe(a, a->run.last_event_seq);    /* step 3: Last-Event-ID = run.last_event_seq of THIS snapshot */
}

static void on_events_done(bb_agent *a, const bbf_api_response *rs) {
    a->events_rq = 0;
    if (a->phase == BB_AGS_TERMINAL || a->phase == BB_AGS_IDLE || a->phase == BB_AGS_SNAPSHOT_RUN || a->phase == BB_AGS_SNAPSHOT_MSGS ||
        a->phase == BB_AGS_DEGRADED || (a->phase == BB_AGS_WAIT && a->wait_action == 1))
        return;   /* already terminal or recovering */
    if (rs->http_status == 409 || !strcmp(rs->problem_code, "snapshot_required")) {
        a->stats.snapshot_required++;
        recover(a, "snapshot_required");
        return;
    }
    if (!strcmp(rs->stop_reason, "unsupported")) {   /* must_understand: degrade, never re-request it */
        a->phase = BB_AGS_DEGRADED;
        a->wait_action = 1;
        a->wake_at = a->now + 15.0;
        return;
    }
    if (!strcmp(rs->stop_reason, "reset") || !strcmp(rs->stop_reason, "gap") || !strcmp(rs->stop_reason, "malformed") ||
        !strcmp(rs->stop_reason, "invalid_utf8") || !strcmp(rs->stop_reason, "oversized")) {
        recover(a, rs->stop_reason);
        return;
    }
    if (rs->http_status == 0 || rs->status != BBF_OK) {   /* transport ended: offline or inactivity */
        if (rs->http_status == 0) a->notice = BB_AGN_OFFLINE;
        else notice_from_done(a, rs);
        recover(a, "transport");
        return;
    }
    /* closed cleanly before a terminal event (server lifetime): replay from the last applied seq */
    a->stats.replays++;
    a->phase = BB_AGS_WAIT;
    a->wait_action = 2;
    a->wake_at = a->now + 0.5;
}

static void on_sse(bb_agent *a, const bbf_api_event *ev) {
    if (a->phase == BB_AGS_SUBSCRIBING) a->phase = BB_AGS_LIVE;
    if (a->phase != BB_AGS_LIVE) return;
    if (ev->seq <= a->last) { a->stats.duplicates_dropped++; return; }   /* the transport already drops these; defence */
    if (apply_frame(a, ev->type, ev->seq, ev->data, ev->data_len)) { recover(a, "frame"); return; }
    if (bb_ag_rstate_terminal(a->run.state)) {
        if (a->events_rq && a->has_t) a->t.cancel(a->t.ctx, a->events_rq);
        a->events_rq = 0;
        a->phase = BB_AGS_TERMINAL;
        a->attempts = 0;
        load_messages(a, RQ_MSG_SNAP);   /* the final message committed with the terminal event */
        a->inflight_mut = 0;
        if (!rq_pending(a, RQ_CONVS)) bb_agent_refresh(a);   /* automatic title / revision */
    } else if (a->stats.applied % 64 == 0) {
        a->attempts = 0;   /* a clean live period resets the recovery budget */
    }
}

static void on_send_accepted(bb_agent *a, const bbf_api_response *rs, int kind) {
    bbf_error e;
    bj_doc *d;
    const bj_val *o;
    char conv[BB_AG_ID] = "", branch[BB_AG_ID] = "", run[BB_AG_ID] = "";
    a->inflight_mut = 0;
    if (kind == RQ_EDIT) { free(a->pend_edit_text); a->pend_edit_text = NULL; a->edit_posted = 0; }
    durable(a, 0);   /* an unknown send keeps pend_client_id: it stays recoverable as "not confirmed" */
    if (rs->status != BBF_OK || !rs->body) {
        if (rs->outcome_unknown) {   /* may have reached the server: read state first, never re-POST blindly */
            a->run_unknown_send = 1;
            a->notice = BB_AGN_UNKNOWN_OUTCOME;
            memset(&a->notice_p, 0, sizeof a->notice_p);
            load_messages(a, RQ_MSGS);
            return;
        }
        notice_from_done(a, rs);
        if (kind == RQ_SEND) echo_restore(a);   /* the local pending message did not reach the server: its text back to the draft */
        return;
    }
    if (kind == RQ_SEND) a->pend_client_id[0] = 0;   /* accepted: its echo becomes the server's message, nothing to restore */
    d = bj_parse(rs->body, rs->body_len, 16, &e);
    if (!d) return;
    o = bj_root(d);
    scpy(conv, sizeof conv, bj_str(bj_get(o, "conversation_id")));
    scpy(branch, sizeof branch, bj_str(bj_get(o, "branch_id")));
    if (bj_get(o, "run_id") && bj_is(bj_get(o, "run_id"), BJ_STR)) scpy(run, sizeof run, bj_str(bj_get(o, "run_id")));
    /* PH04-AB-INT01 (found by the connected UI E2E): POST /agent/runs/{id}/retry answers with the new Run itself
     * (contracts/v1 openapi retryRun -> agent.v1.json#/$defs/Run: "id", not "run_id"). Without this the model kept the
     * failed run attached and showed its failure on the retry's new branch instead of following the new attempt. */
    if (kind == RQ_RETRY && !run[0] && bj_get(o, "id") && bj_is(bj_get(o, "id"), BJ_STR)) scpy(run, sizeof run, bj_str(bj_get(o, "id")));
    bj_free(d);
    if (strcmp(conv, a->sel)) return;   /* the user moved on: the run continues server-side */
    if (kind == RQ_EDIT || kind == RQ_REGEN || kind == RQ_RETRY || strcmp(branch, a->branch)) {
        scpy(a->branch, sizeof a->branch, branch);
        known_branch(a, branch);
        msgs_clear(a);
    }
    a->notice = BB_AGN_NONE;
    a->run_unknown_send = 0;
    bb_agent_refresh(a);   /* the conversation's revision, active branch and title changed with the send */
    if (run[0]) {
        memset(&a->run, 0, sizeof a->run);
        scpy(a->run.id, sizeof a->run.id, run);
        a->run.state = BB_AGRUN_QUEUED;
        a->attempts = 0;
        snapshot_run(a);
    } else {
        load_messages(a, RQ_MSGS);
    }
}

/* R02 C-04: the answer to a send or edit arrives after the user moved to another conversation of the same scope. The
 * composer is free again. Accepted: the message is on the server and shows on return. Refused: the text goes back to
 * its own conversation's draft (or is retained there as not sent). Unknown: retained there as not confirmed and
 * reconciled on return; never re-sent. Nothing is shown in, or written to, the conversation now on screen. */
static int conv_key_find(const bb_agent *a) {
    int i;
    for (i = 0; i < a->nconv_keys; i++)
        if (!strcmp(a->conv_keys[i].ws, a->ws) && !strcmp(a->conv_keys[i].brand, a->brand) && !strcmp(a->conv_keys[i].acc, a->account)) return i;
    return -1;
}
static void conv_key_forget(bb_agent *a) {
    int i = conv_key_find(a);
    if (i < 0) return;
    memmove(&a->conv_keys[i], &a->conv_keys[i + 1], (size_t)(a->nconv_keys - i - 1) * sizeof a->conv_keys[0]);
    a->nconv_keys--;
    durable(a, 0);
}

static void on_send_elsewhere(bb_agent *a, const bbf_api_response *rs, int kind) {
    int ok = rs->status == BBF_OK && rs->body;
    a->inflight_mut = 0;
    if (kind == RQ_SEND && a->pend_client_id[0]) {
        if (ok) a->pend_client_id[0] = 0;
        else if (rs->outcome_unknown) { unsent_add(a, a->pend_conv, a->pend_client_id, a->pend_text, 3); a->pend_client_id[0] = 0; }
        else echo_restore(a);
    } else if (kind == RQ_EDIT && a->pend_edit_text && !ok && rs->outcome_unknown) {
        unsent_add(a, a->pend_edit_conv, a->pend_edit_cid, a->pend_edit_text, 3);
    }
    if (kind == RQ_EDIT) { free(a->pend_edit_text); a->pend_edit_text = NULL; a->edit_posted = 0; }
    if (kind == RQ_SEND) a->send_posted = 0;
    unsent_sync(a);
    durable(a, 1);
}

static int do_send(bb_agent *a);

static void on_conv_create(bb_agent *a, const bbf_api_response *rs) {
    bb_ag_conv c;
    if (rs->status != BBF_OK || !rs->body || bb_ag_parse_conv(rs->body, rs->body_len, &c) != 0) {
        /* C-01: no conversation to send into. A definitive answer (4xx except 408) created nothing: forget the key.
         * Otherwise it may exist: keep the key for the next create in this scope (idempotent replay). Either way the
         * message was never sent: its echo leaves and its text returns to the new-chat draft. */
        int definitive = rs->status != BBF_OK && !rs->outcome_unknown && rs->http_status >= 400 && rs->http_status < 500 && rs->http_status != 408;
        if (definitive) conv_key_forget(a);
        a->inflight_mut = 0;
        notice_from_done(a, rs);
        echo_restore(a);
        return;
    }
    conv_key_forget(a);   /* the create is settled: this conversation is the one the key names */
    if (strcmp(c.workspace_id, a->ws) || strcmp(c.brand_id, a->brand)) { a->inflight_mut = 0; echo_restore(a); return; }
    if (a->nconvs < BB_AG_MAX_CONVS) { memmove(&a->convs[1], &a->convs[0], (size_t)a->nconvs * sizeof c); a->convs[0] = c; a->nconvs++; }
    {   /* the new-chat draft moves to the conversation it created */
        bb_ag_draft *dr = draft_for(a, 0);
        scpy(a->sel, sizeof a->sel, c.id);
        if (dr) scpy(dr->conv_id, sizeof dr->conv_id, c.id);
    }
    a->nbranches = 0;   /* L02-N1: a conversation just created knows only its own branch */
    scpy(a->branch, sizeof a->branch, c.active_branch);
    known_branch(a, a->branch);
    {   /* C-01: only the pending echo of this send belongs to this conversation now */
        bb_ag_message *e = pending_echo(a);
        if (e) { scpy(e->conversation_id, BB_AG_ID, c.id); scpy(e->branch_id, BB_AG_ID, c.active_branch); }
        scpy(a->pend_conv, sizeof a->pend_conv, c.id);   /* R02: the send now belongs to the conversation it created */
    }
    do_send(a);
}

static void on_proposal(bb_agent *a, const bbf_api_response *rs, int decide) {
    a->prop_loading = 0;
    if (rs->status != BBF_OK || !rs->body) {
        bb_ag_problem p;
        memset(&p, 0, sizeof p);
        if (rs->body) bb_ag_parse_problem(rs->body, rs->body_len, &p);
        if (!p.code[0]) scpy(p.code, sizeof p.code, rs->http_status == 0 ? "offline" : rs->problem_code);
        a->prop_problem = p;
        a->prop_has_problem = 1;
        /* 409 revision_conflict -> stale, 410 intent_expired -> expired: re-read the proposal so its state is shown */
        if (decide && a->prop.id[0] && (rs->http_status == 409 || rs->http_status == 410)) {
            char path[256];
            snprintf(path, sizeof path, "/agent/proposals/%s", a->prop.id);
            a->prop_loading = 1;
            a->prop_keep_problem = 1;   /* the decision's Problem stays visible with the re-read state */
            get(a, RQ_PROP_GET, a->prop.id, path, NULL);
        }
        return;
    }
    bb_ag_proposal_free(&a->prop);
    if (bb_ag_parse_proposal(rs->body, rs->body_len, &a->prop) != 0) { a->prop_loaded = 0; return; }
    /* scope isolation: a proposal outside the active scope is never shown */
    if (strcmp(a->prop.workspace_id, a->ws) || (a->prop.brand_id[0] && strcmp(a->prop.brand_id, a->brand))) {
        bb_ag_proposal_free(&a->prop);
        a->prop_loaded = 0;
        a->prop_has_problem = 1;
        memset(&a->prop_problem, 0, sizeof a->prop_problem);
        scpy(a->prop_problem.code, sizeof a->prop_problem.code, "not_found");
        return;
    }
    a->prop_loaded = 1;
    if (!decide && !a->prop_keep_problem) a->prop_has_problem = 0;
    a->prop_keep_problem = 0;
    /* the block's proposal_ref status follows the proposal as read now */
    {
        int i, j;
        for (i = 0; i < a->nmsgs; i++)
            for (j = 0; j < a->msgs[i].nblocks; j++)
                if (a->msgs[i].blocks[j].kind == BB_AGK_PROPOSAL_REF && !strcmp(a->msgs[i].blocks[j].proposal_id, a->prop.id))
                    a->msgs[i].blocks[j].pstate = a->prop.state;
    }
}

/* ------------------------------------------------------------------ downloads */
int bb_ag_verify_publish(const char *staged, const char *dest, uint64_t expected_size, const char *expected_sha256,
                         char got_sha[BB_AG_SHA], uint64_t *got_size, bbf_error *err) {
    char sha[65] = "";
    uint64_t sz = 0;
    int rc = bbf_sha256_file(staged, sha, &sz);
    if (got_sha) scpy(got_sha, BB_AG_SHA, sha);
    if (got_size) *got_size = sz;
    if (rc != BBF_OK) return bbf_err(err, rc, "agent", "staged file unreadable");
    if (sz != expected_size || !expected_sha256 || strcmp(sha, expected_sha256) != 0) {
        remove(staged);
        return bbf_err(err, BBF_E_VERIFY, "agent", "downloaded file does not match the expected size/SHA-256");
    }
#if defined(_WIN32)
    {
        wchar_t ws[1100], wd[1100];
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, staged, -1, ws, 1100) ||
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, dest, -1, wd, 1100))
            return bbf_err(err, BBF_E_ARG, "agent", "path");
        if (!MoveFileExW(ws, wd, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return bbf_err(err, BBF_E_IO, "agent", "publish failed");
    }
#else
    if (rename(staged, dest) != 0) return bbf_err(err, BBF_E_IO, "agent", "publish failed");
#endif
    bbf_err_clear(err);
    return BBF_OK;
}

int bb_agent_download(bb_agent *a, const char *artifact_id, int64_t revision, const char *display_name, uint64_t expected_size,
                      const char *expected_sha256, const char *staging_dir, const char *dest) {
    char path[256], body[128];
    if (a->dl.state == BB_AGD_INTENT || a->dl.state == BB_AGD_TRANSFER || a->dl.state == BB_AGD_VERIFYING) return BBF_E_BUSY;
    if (!artifact_id || !bj_is_uuid(artifact_id) || revision < 1 || !staging_dir || !dest || !dest[0]) return BBF_E_ARG;
    memset(&a->dl, 0, sizeof a->dl);
    scpy(a->dl.artifact_id, sizeof a->dl.artifact_id, artifact_id);
    scpy(a->dl.name, sizeof a->dl.name, display_name);
    scpy(a->dl.dest, sizeof a->dl.dest, dest);
    scpy(a->dl.expect_sha, sizeof a->dl.expect_sha, expected_sha256);
    a->dl.expect_size = expected_size;
    a->dl.revision = revision;
    snprintf(a->dl.staging, sizeof a->dl.staging, "%s/%s-r%lld.part", staging_dir, artifact_id, (long long)revision);
    snprintf(path, sizeof path, "/artifacts/%s/download-intents", artifact_id);
    snprintf(body, sizeof body, "{\"revision\":%lld}", (long long)revision);
    a->dl.state = BB_AGD_INTENT;
    if (post(a, RQ_DL_INTENT, artifact_id, 0, path, body, NULL, 0) != BBF_OK) { a->dl.state = BB_AGD_FAILED; return BBF_E_STATE; }
    return BBF_OK;
}
const bb_ag_download *bb_agent_download_state(const bb_agent *a) { return &a->dl; }
int bb_agent_download_cancel(bb_agent *a) {
    if (a->dl_rq && a->has_t) a->t.cancel(a->t.ctx, a->dl_rq);
    if (a->dl.state == BB_AGD_INTENT || a->dl.state == BB_AGD_TRANSFER) { a->dl.state = BB_AGD_CANCELLED; remove(a->dl.staging); }
    else if (a->dl.state != BB_AGD_VERIFYING) a->dl.state = BB_AGD_NONE;   /* a finished result is forgotten */
    return BBF_OK;
}

static void on_dl_intent(bb_agent *a, const bbf_api_response *rs) {
    bbf_error e;
    bj_doc *d;
    const bj_val *o, *t, *h, *c;
    bbf_api_request r;
    const char *hdr[16];
    char hbuf[16][1100];
    int nh = 0;
    int64_t size = -1;
    char sha[BB_AG_SHA] = "", url[4100] = "";
    if (a->dl.state != BB_AGD_INTENT) return;
    if (rs->status != BBF_OK || !rs->body) {
        if (rs->body) bb_ag_parse_problem(rs->body, rs->body_len, &a->dl.problem);
        a->dl.state = rs->http_status == 410 ? BB_AGD_EXPIRED : BB_AGD_FAILED;
        return;
    }
    d = bj_parse(rs->body, rs->body_len, 16, &e);
    if (!d) { a->dl.state = BB_AGD_FAILED; return; }
    o = bj_root(d);
    if (bj_get(o, "sha256")) scpy(sha, sizeof sha, bj_str(bj_get(o, "sha256")));
    bj_int(bj_get(o, "size"), &size);
    t = bj_get(o, "download");
    if (t && bj_get(t, "url")) scpy(url, sizeof url, bj_str(bj_get(t, "url")));
    h = t ? bj_get(t, "headers") : NULL;
    for (c = h ? h->child : NULL; c && nh < 16; c = c->next) {
        snprintf(hbuf[nh], sizeof hbuf[nh], "%.*s: %s", (int)c->keylen, c->key, bj_str(c) ? bj_str(c) : "");
        hdr[nh] = hbuf[nh];
        nh++;
    }
    bj_free(d);
    /* the intent must describe exactly the file the UI showed (block / artifact metadata) */
    if (size < 0 || (uint64_t)size != a->dl.expect_size || strcmp(sha, a->dl.expect_sha) != 0 || strncmp(url, "https://", 8) != 0) {
        a->dl.state = BB_AGD_MISMATCH;
        scpy(a->dl.got_sha, sizeof a->dl.got_sha, sha);
        a->dl.got_size = size < 0 ? 0 : (uint64_t)size;
        return;
    }
    memset(&r, 0, sizeof r);
    r.method = BBF_API_GET;
    r.mode = BBF_API_MODE_DOWNLOAD;
    r.auth = BBF_API_AUTH_NONE;   /* signed URL: never credentials */
    r.transfer_url = url;
    r.transfer_headers = hdr;
    r.transfer_header_count = nh;
    r.local_path = a->dl.staging;
    r.expected_sha256 = a->dl.expect_sha;
    r.expected_size = a->dl.expect_size;
    r.max_bytes = a->dl.expect_size;
    a->dl.state = BB_AGD_TRANSFER;
    if (submit(a, RQ_DL_XFER, a->dl.artifact_id, 0, &r, &a->dl_rq) != BBF_OK) a->dl.state = BB_AGD_FAILED;
}

static void on_dl_done(bb_agent *a, const bbf_api_response *rs) {
    bbf_error e;
    int rc;
    a->dl_rq = 0;
    if (a->dl.state != BB_AGD_TRANSFER) return;
    if (rs->status == BBF_CANCELLED) { a->dl.state = BB_AGD_CANCELLED; remove(a->dl.staging); return; }
    if (rs->status == BBF_E_VERIFY) { a->dl.state = BB_AGD_MISMATCH; scpy(a->dl.got_sha, sizeof a->dl.got_sha, rs->sha256); remove(a->dl.staging); return; }
    if (rs->status != BBF_OK) { a->dl.state = rs->http_status == 403 || rs->http_status == 410 ? BB_AGD_EXPIRED : BB_AGD_FAILED; remove(a->dl.staging); return; }
    a->dl.state = BB_AGD_VERIFYING;
    /* independent re-check of the staged bytes before anything is presented, then atomic publish */
    rc = bb_ag_verify_publish(a->dl.staging, a->dl.dest, a->dl.expect_size, a->dl.expect_sha, a->dl.got_sha, &a->dl.got_size, &e);
    a->dl.state = rc == BBF_OK ? BB_AGD_DONE : rc == BBF_E_VERIFY ? BB_AGD_MISMATCH : BB_AGD_FAILED;
}

/* ------------------------------------------------------------------ attachments (OV-06) */
static const char *mime_of(const char *name) {
    static const struct { const char *ext, *mime; } m[] = {
        { ".png", "image/png" }, { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" }, { ".webp", "image/webp" }, { ".gif", "image/gif" },
        { ".txt", "text/plain" }, { ".md", "text/markdown" }, { ".csv", "text/csv" }, { ".json", "application/json" },
        { ".pdf", "application/pdf" }, { ".mp3", "audio/mpeg" }, { ".wav", "audio/wav" }, { ".m4a", "audio/mp4" }, { ".ogg", "audio/ogg" },
        { ".mp4", "video/mp4" }, { ".mov", "video/quicktime" }, { ".mkv", "video/x-matroska" }, { ".webm", "video/webm" },
    };
    const char *dot = strrchr(name, '.');
    size_t i;
    if (!dot) return "application/octet-stream";
    for (i = 0; i < sizeof m / sizeof m[0]; i++) {
        const char *x = m[i].ext, *y = dot;
        while (*x && *y && (*y | 0x20) == *x) { x++; y++; }
        if (!*x && !*y) return m[i].mime;
    }
    return "application/octet-stream";
}

int bb_ag_attachment_probe(const char *path, const bb_ag_caps *caps, bb_ag_attachment *o, bbf_error *err) {
    const char *base;
    int i, allowed = 0;
    memset(o, 0, sizeof *o);
    scpy(o->path, sizeof o->path, path);
    base = path;
    for (i = 0; path[i]; i++) if (path[i] == '/' || path[i] == '\\') base = path + i + 1;
    scpy(o->name, sizeof o->name, base);
    scpy(o->mime, sizeof o->mime, mime_of(base));
    if (bbf_sha256_file(path, o->sha256, &o->size) != BBF_OK) { o->cls = BB_AGA_UNREADABLE; return bbf_err(err, BBF_E_IO, "agent", "file unreadable"); }
    if (!strcmp(o->mime, "application/pdf") || !strncmp(o->mime, "audio/", 6) || !strncmp(o->mime, "video/", 6)) {
        o->cls = BB_AGA_REFERENCE_ONLY;   /* Phase 04: reference only, never uploaded */
        bbf_err_clear(err);
        return BBF_OK;
    }
    for (i = 0; caps && i < caps->nmimes; i++) if (!strcmp(caps->mimes[i], o->mime)) allowed = 1;
    o->cls = allowed ? BB_AGA_SENDABLE : BB_AGA_UNSUPPORTED;
    bbf_err_clear(err);
    return BBF_OK;
}

int bb_agent_attach_count(const bb_agent *a) { return a->natt; }
const bb_ag_attachment *bb_agent_attach(const bb_agent *a, int i) { return i >= 0 && i < a->natt ? &a->att[i] : NULL; }
int bb_agent_attach_add(bb_agent *a, const char *path, bbf_error *err) {
    int i;
    if (!path || !*path) return bbf_err(err, BBF_E_ARG, "agent", "attachment path");
    for (i = 0; i < a->natt; i++)   /* the same local file twice is one attachment (one consent row, one upload) */
        if (!strcmp(a->att[i].path, path)) return BBF_OK;
    if (a->natt >= 10) return bbf_err(err, BBF_E_BUSY, "agent", "attachment limit (agent.attachments_per_message)");
    bb_ag_attachment_probe(path, &a->caps, &a->att[a->natt], err);
    a->natt++;
    return BBF_OK;
}
int bb_agent_attach_remove(bb_agent *a, int i) {
    if (i < 0 || i >= a->natt) return BBF_E_ARG;
    memmove(&a->att[i], &a->att[i + 1], (size_t)(a->natt - i - 1) * sizeof a->att[0]);
    a->natt--;
    return BBF_OK;
}
int bb_agent_attach_consent(bb_agent *a) {
    int i;
    for (i = 0; i < a->natt; i++) {
        bb_ag_attachment *t = &a->att[i];
        char sha[65];
        uint64_t sz;
        if (t->cls != BB_AGA_SENDABLE) continue;
        /* re-hash: the consent binds the bytes the user confirmed, read now */
        if (bbf_sha256_file(t->path, sha, &sz) != BBF_OK) { t->cls = BB_AGA_UNREADABLE; continue; }
        scpy(t->sha256, sizeof t->sha256, sha);
        t->size = sz;
        scpy(t->consent_sha, sizeof t->consent_sha, sha);
        t->consented = 1;
    }
    return BBF_OK;
}
int bb_agent_attach_ready(const bb_agent *a) {
    int i;
    for (i = 0; i < a->natt; i++) {
        const bb_ag_attachment *t = &a->att[i];
        char sha[65];
        uint64_t sz;
        if (t->cls != BB_AGA_SENDABLE) continue;
        if (!t->consented) return 0;
        if (bbf_sha256_file(t->path, sha, &sz) != BBF_OK || strcmp(sha, t->consent_sha)) return 0;   /* changed: new consent */
    }
    return 1;
}

/* uploads: intent (consent bound to the exact SHA-256 the user confirmed) -> PUT to the signed URL (bbf_api UPLOAD:
 * identity pinned, hashed while streaming) -> complete -> GET until ready. Only consented, sendable attachments. */
static int send_after_uploads(bb_agent *a);
static void upload_next(bb_agent *a) {
    int i;
    for (i = 0; i < a->natt; i++) {
        bb_ag_attachment *t = &a->att[i];
        char body[2600], key[BB_AG_ID], cid[BB_AG_ID], when[32], *nm;
        if (t->cls != BB_AGA_SENDABLE || t->state != 0) continue;
        nm = jstr(t->name);
        if (!nm) return;
        uuid4(key);
        uuid4(cid);
        utc_now(when);
        snprintf(body, sizeof body,
                 "{\"scope\":{\"workspace_id\":\"%s\",\"brand_id\":\"%s\"},\"purpose\":\"attachment\",\"source\":null,\"display_name\":%s,\"mime\":\"%s\","
                 "\"size\":%llu,\"sha256\":\"%s\",\"consent\":{\"consent_id\":\"%s\",\"granted_at\":\"%s\",\"purpose\":\"attachment\",\"asset_sha256\":\"%s\"}}",
                 a->ws, a->brand, nm, t->mime, (unsigned long long)t->size, t->consent_sha, cid, when, t->consent_sha);
        free(nm);
        t->state = 1;
        if (post(a, RQ_UP_INTENT, "", i, "/objects/upload-intents", body, NULL, 0) != BBF_OK) t->state = 5;
        return;   /* one at a time (bounded) */
    }
    send_after_uploads(a);
}

static void on_upload(bb_agent *a, int kind, int i, const bbf_api_response *rs) {
    bb_ag_attachment *t = i >= 0 && i < a->natt ? &a->att[i] : NULL;
    bbf_error e;
    if (!t) return;
    if (rs->status != BBF_OK || (!rs->body && kind != RQ_UP_PUT)) {
        t->state = 5;
        notice_from_done(a, rs);
        a->inflight_mut = 0;
        return;
    }
    if (kind == RQ_UP_INTENT) {
        bj_doc *d = bj_parse(rs->body, rs->body_len, 16, &e);
        const bj_val *o, *u, *h, *c;
        char url[4100] = "";
        const char *hdr[16];
        char hbuf[16][1100];
        int nh = 0;
        bbf_api_request r;
        if (!d) { t->state = 5; a->inflight_mut = 0; return; }
        o = bj_get(bj_root(d), "object");
        u = bj_get(bj_root(d), "upload");
        if (o && bj_get(o, "id")) scpy(t->object_id, sizeof t->object_id, bj_str(bj_get(o, "id")));
        if (u && bj_get(u, "url")) scpy(url, sizeof url, bj_str(bj_get(u, "url")));
        h = u ? bj_get(u, "headers") : NULL;
        for (c = h ? h->child : NULL; c && nh < 16; c = c->next) {
            snprintf(hbuf[nh], sizeof hbuf[nh], "%.*s: %s", (int)c->keylen, c->key, bj_str(c) ? bj_str(c) : "");
            hdr[nh] = hbuf[nh];
            nh++;
        }
        memset(&r, 0, sizeof r);
        r.method = BBF_API_PUT;
        r.mode = BBF_API_MODE_UPLOAD;
        r.auth = BBF_API_AUTH_NONE;   /* signed URL, never credentials */
        r.transfer_url = url;
        r.transfer_headers = hdr;
        r.transfer_header_count = nh;
        r.local_path = t->path;
        r.expected_sha256 = t->consent_sha;   /* the bytes consented to, or nothing is sent */
        r.expected_size = t->size;
        r.max_bytes = t->size;
        t->state = 2;
        if (!t->object_id[0] || strncmp(url, "https://", 8) || submit(a, RQ_UP_PUT, t->object_id, i, &r, NULL) != BBF_OK) { t->state = 5; a->inflight_mut = 0; }
        bj_free(d);
    } else if (kind == RQ_UP_PUT) {
        char path[256];
        snprintf(path, sizeof path, "/objects/%s/complete", t->object_id);
        t->state = 3;
        if (post(a, RQ_UP_COMPLETE, t->object_id, i, path, "{}", NULL, 0) != BBF_OK) { t->state = 5; a->inflight_mut = 0; }
    } else {   /* complete / object read: verifying -> ready | quarantined | rejected */
        bj_doc *d = bj_parse(rs->body, rs->body_len, 16, &e);
        const char *st = d ? bj_str(bj_get(bj_root(d), "state")) : NULL;
        if (st && !strcmp(st, "ready")) { t->state = 4; upload_next(a); }
        else if (st && !strcmp(st, "verifying")) {
            char path[256];
            snprintf(path, sizeof path, "/objects/%s", t->object_id);
            get(a, RQ_OBJ_GET, t->object_id, path, NULL);
            a->att[i].state = 3;
            {   /* keep the index on the request */
                int k;
                for (k = 0; k < BB_AG_PENDING_RQ; k++) if (a->rqs[k].kind == RQ_OBJ_GET && !strcmp(a->rqs[k].ref, t->object_id)) a->rqs[k].aux = i;
            }
        } else { t->state = 6; a->inflight_mut = 0; }
        bj_free(d);
    }
}

/* ------------------------------------------------------------------ actions */
static int mode_allowed(const bb_agent *a, const char *mode) {
    int i;
    if (!mode || !strcmp(mode, "auto")) return 1;
    for (i = 0; i < a->caps.nmodes; i++) if (!strcmp(a->caps.modes[i], mode)) return 1;
    return 0;
}

static int do_send(bb_agent *a) {
    char path[256], *body, *txt, attach[BB_AG_MAX_ATTACH * 40 + 4];
    size_t cap, n = 0;
    int i, rc;
    txt = jstr(a->pend_text);
    if (!txt) { a->inflight_mut = 0; return BBF_E_INTERNAL; }
    attach[0] = 0;
    for (i = 0; i < a->pend_nattach; i++) n += (size_t)snprintf(attach + n, sizeof attach - n, "%s\"%s\"", i ? "," : "", a->pend_attach[i]);
    {   /* R5.1: the desktop's context (surface, CapabilitySnapshot, originating device) when the owner provides one */
        static char ctxj[8192];
        ctxj[0] = 0;
        if (a->ctx_fn && a->ctx_fn(a->ctx_user, ctxj, sizeof ctxj) != BBF_OK) ctxj[0] = 0;
        cap = strlen(txt) + strlen(attach) + strlen(ctxj) + 288;
        body = (char *)malloc(cap);
        if (!body) { free(txt); a->inflight_mut = 0; return BBF_E_INTERNAL; }
        snprintf(body, cap, "{\"client_message_id\":\"%s\",\"parent_message_id\":null,\"text\":%s,\"attachments\":[%s],\"mode\":\"%s\",\"generate\":true%s%s}",
                 a->pend_client_id, txt, attach, a->pend_mode, ctxj[0] ? ",\"context\":" : "", ctxj);
    }
    snprintf(path, sizeof path, "/conversations/%s/messages", a->sel);
    a->send_posted = 1;   /* PH04-AG-DRAFT-PERSIST: durable as "not confirmed" before it can reach the server */
    if (durable(a, 1) != BBF_OK) {   /* I02 B-2: not durable -> never POSTed; the text goes back to its draft */
        free(txt);
        free(body);
        a->inflight_mut = 0;
        a->send_posted = 0;
        echo_restore(a);
        a->notice = BB_AGN_RECOVERY_UNAVAILABLE;
        return BBF_E_UNAVAILABLE;
    }
    bbf_crash_point("agent.send.after_persist");
    rc = post(a, RQ_SEND, a->sel, 0, path, body, NULL, 0);
    free(txt);
    free(body);
    if (rc != BBF_OK) { a->inflight_mut = 0; a->send_posted = 0; echo_restore(a); }
    return rc;
}

int bb_agent_send(bb_agent *a, const char *text, const bb_ag_send_opts *o) {
    size_t n;
    bb_ag_message *m;
    bb_ag_block b;
    int i;
    if (a->avail != BB_AGA_READY) return BBF_E_STATE;
    if (bb_agent_busy(a)) return BBF_E_STATE;
    if (a->retry_at > a->now) return BBF_E_STATE;   /* Retry-After is respected */
    if (!text) return BBF_E_ARG;
    n = strlen(text);
    if (n == 0 || n > BB_AG_TEXT_MAX || !bb_ag_utf8_valid(text, n)) return BBF_E_ARG;
    if (o && o->mode && !mode_allowed(a, o->mode)) return BBF_E_UNSUPPORTED;
    if (!bb_agent_attach_ready(a)) return BBF_E_STATE;   /* consent missing or the file changed since consent */
    scpy(a->pend_text, sizeof a->pend_text, text);
    scpy(a->pend_mode, sizeof a->pend_mode, o && o->mode ? o->mode : "auto");
    a->pend_nattach = 0;
    for (i = 0; o && i < o->nattach && i < BB_AG_MAX_ATTACH; i++) scpy(a->pend_attach[a->pend_nattach++], BB_AG_ID, o->attach[i]);
    uuid4(a->pend_client_id);
    scpy(a->pend_conv, sizeof a->pend_conv, a->sel);
    a->send_posted = 0;
    /* local echo: an explicit, unsent-until-acknowledged user message */
    m = &a->msgs[a->nmsgs < BB_AG_MAX_MSGS ? a->nmsgs++ : (bb_ag_message_free(&a->msgs[0]), memmove(&a->msgs[0], &a->msgs[1], (size_t)(BB_AG_MAX_MSGS - 1) * sizeof a->msgs[0]), BB_AG_MAX_MSGS - 1)];
    memset(m, 0, sizeof *m);
    scpy(m->id, sizeof m->id, a->pend_client_id);
    scpy(m->client_id, sizeof m->client_id, a->pend_client_id);
    scpy(m->conversation_id, sizeof m->conversation_id, a->sel);
    scpy(m->branch_id, sizeof m->branch_id, a->branch);
    m->role = BB_AGR_USER;
    m->status = BB_AGM_PENDING;
    m->local_pending = 1;
    memset(&b, 0, sizeof b);
    uuid4(b.id);
    b.kind = BB_AGK_MARKDOWN;
    scpy(b.kind_name, sizeof b.kind_name, "markdown");
    b.schema_ok = 1;
    b.state = BB_AGB_COMPLETE;
    b.fallback = (char *)calloc(1, 1);
    bb_ag_block_append(&b, text, n);
    block_insert(m, &b);
    a->inflight_mut = 1;
    a->notice = BB_AGN_NONE;
    {   /* the draft is consumed by the send */
        bb_ag_draft *d = draft_for(a, 0);
        if (d) d->text[0] = 0;
    }
    durable(a, 1);   /* PH04-AG-DRAFT-PERSIST: the text now lives in the pending send (kept as its origin draft until posted) */
    {   /* consented attachments upload first; the message then names their ready object ids */
        int k, need = 0;
        for (k = 0; k < a->natt; k++) if (a->att[k].cls == BB_AGA_SENDABLE && a->att[k].state != 4) need = 1;
        if (need) { upload_next(a); return BBF_OK; }
    }
    return send_after_uploads(a);
}

static int send_after_uploads(bb_agent *a) {
    int k;
    if (!a->inflight_mut) return BBF_E_STATE;
    for (k = 0; k < a->natt; k++)
        if (a->att[k].cls == BB_AGA_SENDABLE && a->att[k].state == 4 && a->pend_nattach < BB_AG_MAX_ATTACH) scpy(a->pend_attach[a->pend_nattach++], BB_AG_ID, a->att[k].object_id);
    a->natt = 0;   /* the composer's chips are consumed by this message */
    if (!a->sel[0]) {   /* new chat: create the conversation in the active scope, then send */
        char body[512], key[BB_AG_ID];
        int ck = conv_key_find(a);
        if (ck >= 0) {
            scpy(key, sizeof key, a->conv_keys[ck].key);   /* C-01: replay the uncertain create, never a second one */
        } else {
            int n = (int)(sizeof a->conv_keys / sizeof a->conv_keys[0]);
            if (a->nconv_keys == n) { memmove(&a->conv_keys[0], &a->conv_keys[1], (size_t)(n - 1) * sizeof a->conv_keys[0]); a->nconv_keys--; }
            uuid4(key);
            ck = a->nconv_keys++;
            scpy(a->conv_keys[ck].key, BB_AG_ID, key);
            scpy(a->conv_keys[ck].ws, BB_AG_ID, a->ws);
            scpy(a->conv_keys[ck].brand, BB_AG_ID, a->brand);
            scpy(a->conv_keys[ck].acc, BB_AG_ID, a->account);   /* R02: never replayed under another account */
        }
        snprintf(body, sizeof body, "{\"client_request_id\":\"%s\",\"scope\":{\"workspace_id\":\"%s\",\"brand_id\":\"%s\"},\"title\":null,\"content_id\":null}",
                 key, a->ws, a->brand);
        {
            bbf_api_request r;
            memset(&r, 0, sizeof r);
            r.method = BBF_API_POST;
            r.mode = BBF_API_MODE_JSON;
            r.path = "/conversations";
            r.body = body;
            r.body_len = strlen(body);
            r.idempotency_key = key;
            r.if_none_match = "*";
            /* PH04-AG-DRAFT-PERSIST: the create identity is durable before the create can take effect. I02 B-2: when it is
             * not, nothing is POSTed; the identity stays in memory for the user's next attempt, the text goes back. */
            if (durable(a, 1) != BBF_OK) {
                a->inflight_mut = 0;
                echo_restore(a);
                a->notice = BB_AGN_RECOVERY_UNAVAILABLE;
                return BBF_E_UNAVAILABLE;
            }
            bbf_crash_point("agent.create.after_persist");
            if (submit(a, RQ_CONV_CREATE, "", 0, &r, NULL) != BBF_OK) { a->inflight_mut = 0; echo_restore(a); return BBF_E_STATE; }
        }
        return BBF_OK;
    }
    return do_send(a);
}

int bb_agent_edit(bb_agent *a, const char *message_id, const char *text) {
    char path[256], *body, *txt, cid[BB_AG_ID];
    size_t cap;
    int rc;
    bb_ag_message *m = message_id ? msg_by_id(a, message_id) : NULL;
    if (a->avail != BB_AGA_READY || bb_agent_busy(a) || a->retry_at > a->now) return BBF_E_STATE;
    if (!m || m->role != BB_AGR_USER || m->local_pending || !text || !text[0] || strlen(text) > BB_AG_TEXT_MAX) return BBF_E_ARG;
    txt = jstr(text);
    if (!txt) return BBF_E_INTERNAL;
    uuid4(cid);
    cap = strlen(txt) + 200;
    body = (char *)malloc(cap);
    if (!body) { free(txt); return BBF_E_INTERNAL; }
    snprintf(body, cap, "{\"client_message_id\":\"%s\",\"text\":%s,\"attachments\":[],\"generate\":true}", cid, txt);
    snprintf(path, sizeof path, "/conversations/%s/messages/%s/edit", a->sel, message_id);
    a->inflight_mut = 1;
    {   /* R02 C-05: kept until the edit is answered, so a scope change can retain it. PH04-AG-DRAFT-PERSIST: recorded
         * (and made durable) before the POST is submitted; forgotten again if the submit is refused locally. */
        free(a->pend_edit_text);
        a->pend_edit_text = (char *)malloc(strlen(text) + 1);
        if (a->pend_edit_text) memcpy(a->pend_edit_text, text, strlen(text) + 1);
        scpy(a->pend_edit_cid, sizeof a->pend_edit_cid, cid);
        scpy(a->pend_edit_conv, sizeof a->pend_edit_conv, a->sel);
        a->edit_posted = 1;
        if (durable(a, 1) != BBF_OK) {   /* I02 B-2: not durable -> never POSTed; the editor keeps the text */
            a->inflight_mut = 0;
            a->edit_posted = 0;
            free(a->pend_edit_text);
            a->pend_edit_text = NULL;
            free(txt);
            free(body);
            a->notice = BB_AGN_RECOVERY_UNAVAILABLE;
            return BBF_E_UNAVAILABLE;
        }
    }
    rc = post(a, RQ_EDIT, a->sel, 0, path, body, NULL, 0);
    if (rc != BBF_OK) {
        a->inflight_mut = 0;
        a->edit_posted = 0;
        free(a->pend_edit_text);
        a->pend_edit_text = NULL;
        durable(a, 1);
    }
    free(txt);
    free(body);
    return rc;
}

int bb_agent_regenerate(bb_agent *a, const char *mid) {
    char path[256], body[256], key[BB_AG_ID];
    bb_ag_message *m = mid ? msg_by_id(a, mid) : NULL;
    int rc;
    if (a->avail != BB_AGA_READY || bb_agent_busy(a) || a->retry_at > a->now) return BBF_E_STATE;
    if (!m || m->role != BB_AGR_ASSISTANT || m->status == BB_AGM_STREAMING || m->status == BB_AGM_PENDING) return BBF_E_ARG;
    uuid4(key);
    snprintf(body, sizeof body, "{\"client_request_id\":\"%s\"}", key);
    snprintf(path, sizeof path, "/conversations/%s/messages/%s/regenerate", a->sel, mid);
    a->inflight_mut = 1;
    rc = post(a, RQ_REGEN, a->sel, 0, path, body, NULL, 0);
    if (rc != BBF_OK) a->inflight_mut = 0;
    return rc;
}

int bb_agent_retry(bb_agent *a) {
    char path[256];
    int rc;
    if (!bb_agent_retry_allowed(a)) return a->run.state == BB_AGRUN_UNKNOWN ? BBF_E_UNSUPPORTED : BBF_E_STATE;
    if (a->retry_at > a->now || a->inflight_mut) return BBF_E_STATE;
    snprintf(path, sizeof path, "/agent/runs/%s/retry", a->run.id);
    a->inflight_mut = 1;
    rc = post(a, RQ_RETRY, a->run.id, 0, path, NULL, NULL, 0);
    if (rc != BBF_OK) a->inflight_mut = 0;
    return rc;
}

int bb_agent_cancel(bb_agent *a) {
    char path[256];
    if (!a->run.id[0] || bb_ag_rstate_terminal(a->run.state) || a->run.state == BB_AGRUN_CANCEL_REQUESTED) return BBF_E_STATE;
    if (rq_pending(a, RQ_CANCEL)) return BBF_OK;
    snprintf(path, sizeof path, "/agent/runs/%s/cancel", a->run.id);
    return post(a, RQ_CANCEL, a->run.id, 0, path, NULL, NULL, 0);
}

static int patch_conv(bb_agent *a, const char *conv_id, const char *body, int aux) {
    char path[256], im[48];
    int i;
    for (i = 0; i < a->nconvs; i++)
        if (!strcmp(a->convs[i].id, conv_id)) {
            snprintf(path, sizeof path, "/conversations/%s", conv_id);
            snprintf(im, sizeof im, "\"rev-%lld\"", (long long)a->convs[i].revision);
            return post(a, aux == 9 ? RQ_DELETE : RQ_PATCH, conv_id, aux, path, body, im, aux == 9 ? BBF_API_DELETE : BBF_API_PATCH);
        }
    return BBF_E_ARG;
}
int bb_agent_rename(bb_agent *a, const char *conv_id, const char *title) {
    char body[1400], *t;
    if (!title || !title[0] || strlen(title) > 200) return BBF_E_ARG;
    t = jstr(title);
    if (!t) return BBF_E_INTERNAL;
    snprintf(body, sizeof body, "{\"title\":%s}", t);
    free(t);
    return patch_conv(a, conv_id, body, 1);
}
int bb_agent_archive(bb_agent *a, const char *conv_id, int archived) {
    return patch_conv(a, conv_id, archived ? "{\"archived\":true}" : "{\"archived\":false}", 2);
}
int bb_agent_delete(bb_agent *a, const char *conv_id) { return patch_conv(a, conv_id, NULL, 9); }
int bb_agent_switch_branch(bb_agent *a, const char *branch_id) {
    char body[256];
    if (!a->sel[0] || !branch_id || !bj_is_uuid(branch_id)) return BBF_E_ARG;
    snprintf(body, sizeof body, "{\"active_branch_id\":\"%s\"}", branch_id);
    stream_stop(a);
    msgs_clear(a);
    scpy(a->branch, sizeof a->branch, branch_id);
    load_messages(a, RQ_MSGS);
    return patch_conv(a, a->sel, body, 3);
}

int bb_agent_versions(const bb_agent *a, int i, int *shown) {
    int k;
    if (shown) *shown = 0;
    if (i < 0 || i >= a->nmsgs || a->nbranches < 2) return 1;
    for (k = 0; k < a->nbranches; k++) if (!strcmp(a->known_branches[k], a->branch)) { if (shown) *shown = k; }
    return a->nbranches;
}

const char *bb_agent_version_branch(const bb_agent *a, int k) {
    if (!a || k < 0 || k >= a->nbranches || a->nbranches < 2) return NULL;
    return a->known_branches[k];
}

int bb_agent_reconnect(bb_agent *a) {
    if (!a->has_t) return BBF_E_STATE;
    if (a->notice == BB_AGN_OFFLINE) a->notice = BB_AGN_NONE;
    if (!a->caps.known || a->avail == BB_AGA_OFFLINE || a->avail == BB_AGA_ERROR) bb_agent_refresh(a);
    if (a->run.id[0] && (a->phase == BB_AGS_DEGRADED || a->phase == BB_AGS_WAIT || a->phase == BB_AGS_IDLE)) {
        a->attempts = 0;
        snapshot_run(a);
    } else if (a->sel[0] && !a->nmsgs) {
        load_messages(a, RQ_MSGS);
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ proposals */
int bb_agent_proposal_open(bb_agent *a, const char *pid, const char *expected_digest) {
    char path[256];
    if (!pid || !bj_is_uuid(pid)) return BBF_E_ARG;
    bb_ag_proposal_free(&a->prop);
    a->prop_loaded = 0;
    a->prop_loading = 1;
    a->prop_has_problem = 0;
    scpy(a->prop_expect, sizeof a->prop_expect, expected_digest);
    snprintf(path, sizeof path, "/agent/proposals/%s", pid);
    if (get(a, RQ_PROP_GET, pid, path, NULL) != BBF_OK) { a->prop_loading = 0; return BBF_E_STATE; }
    return BBF_OK;
}
const bb_ag_proposal *bb_agent_proposal(const bb_agent *a) { return a->prop_loaded ? &a->prop : NULL; }
int bb_agent_proposal_loading(const bb_agent *a) { return a->prop_loading; }
const bb_ag_problem *bb_agent_proposal_problem(const bb_agent *a) { return a->prop_has_problem ? &a->prop_problem : NULL; }
void bb_agent_proposal_close(bb_agent *a) {
    bb_ag_proposal_free(&a->prop);
    a->prop_loaded = a->prop_loading = a->prop_has_problem = 0;
}
int bb_agent_proposal_decide(bb_agent *a, int approve) {
    char path[256], body[512];
    if (!a->prop_loaded || a->prop_loading || rq_pending(a, RQ_DECIDE)) return BBF_E_STATE;
    if (a->prop.state != BB_AGP_PENDING) return BBF_E_STATE;      /* stale / expired / resolved: no decision */
    if (approve && !a->prop.digest_ok) return BBF_E_VERIFY;        /* what is shown is not what the digest binds */
    if (approve && a->prop_expect[0] && strcmp(a->prop_expect, a->prop.digest)) return BBF_E_VERIFY;   /* block vs proposal */
    snprintf(body, sizeof body, "{\"digest\":\"%s\",\"decision\":\"%s\",\"op_indexes\":null}", a->prop.digest, approve ? "approve" : "reject");
    snprintf(path, sizeof path, "/agent/proposals/%s/decision", a->prop.id);
    a->prop_loading = 1;
    a->prop_has_problem = 0;
    if (post(a, RQ_DECIDE, a->prop.id, approve, path, body, NULL, 0) != BBF_OK) { a->prop_loading = 0; return BBF_E_STATE; }
    return BBF_OK;
}

/* ------------------------------------------------------------------ tick */
static void on_done(bb_agent *a, rq *q, const bbf_api_event *ev) {
    const bbf_api_response *rs = &ev->response;
    int kind = q->kind;
    int stale = q->gen != a->gen;
    if (kind == RQ_RAW) {   /* owner's request: answered whatever scope is shown now */
        bb_agent_raw_cb cb = q->cb;
        q->kind = 0;
        q->cb = NULL;
        if (cb) cb(q->cbu, q->tag, rs);
        return;
    }
    q->kind = 0;
    if (stale) return;   /* answer for another scope: never shown */
    switch (kind) {
        case RQ_CAPS: on_caps(a, rs); break;
        case RQ_CONVS: on_convs(a, rs); break;
        case RQ_CONV_CREATE: on_conv_create(a, rs); break;
        case RQ_MSGS: if (!strcmp(q->ref, a->sel)) on_msgs(a, rs); break;
        case RQ_MSG_SNAP: if (!strcmp(q->ref, a->sel)) { if (a->phase == BB_AGS_SNAPSHOT_MSGS) on_msg_snap(a, rs); else if (rs->status == BBF_OK) parse_messages(a, rs, 0); } break;
        case RQ_SEND: case RQ_EDIT: case RQ_REGEN: case RQ_RETRY:
            if (!strcmp(q->ref, a->sel) || kind == RQ_RETRY) on_send_accepted(a, rs, kind);
            else on_send_elsewhere(a, rs, kind);
            break;
        case RQ_RUN_SNAP: if (!strcmp(q->ref, a->run.id) && a->phase == BB_AGS_SNAPSHOT_RUN) on_run_snap(a, rs); break;
        case RQ_POLL_RUN:   /* degraded snapshot polling: state only; never resubscribes on its own */
            if (!strcmp(q->ref, a->run.id) && a->phase == BB_AGS_DEGRADED && rs->status == BBF_OK && rs->body) {
                bb_ag_run r;
                if (bb_ag_parse_run(rs->body, rs->body_len, &r) == 0 && !strcmp(r.id, a->run.id)) {
                    a->run = r;
                    if (bb_ag_rstate_terminal(r.state)) { a->phase = BB_AGS_TERMINAL; a->wake_at = 0; load_messages(a, RQ_MSG_SNAP); }
                    else load_messages(a, RQ_MSG_SNAP);
                }
            }
            break;
        case RQ_EVENTS: if (ev->request_id == a->events_rq) on_events_done(a, rs); break;
        case RQ_CANCEL:
            if (rs->status == BBF_OK && rs->body) {
                bb_ag_run r;
                if (bb_ag_parse_run(rs->body, rs->body_len, &r) == 0 && !strcmp(r.id, a->run.id) && !bb_ag_rstate_terminal(a->run.state)) {
                    int64_t keep = a->run.last_event_seq;
                    a->run.state = r.state;   /* cancel_requested (stopping) or cancelled (queued) */
                    a->run.last_event_seq = keep;
                    if (bb_ag_rstate_terminal(r.state) && a->phase != BB_AGS_LIVE) snapshot_run(a);
                }
            } else if (rs->http_status == 409) {
                if (a->run.id[0]) snapshot_run(a);   /* already terminal: read what really happened */
            } else notice_from_done(a, rs);
            break;
        case RQ_PATCH: case RQ_DELETE:
            if (rs->status == BBF_OK && rs->body) {
                bb_ag_conv c;
                int i;
                if (bb_ag_parse_conv(rs->body, rs->body_len, &c) == 0)
                    for (i = 0; i < a->nconvs; i++)
                        if (!strcmp(a->convs[i].id, c.id)) {
                            if (c.deleted || (c.archived != a->show_archived)) {
                                memmove(&a->convs[i], &a->convs[i + 1], (size_t)(a->nconvs - i - 1) * sizeof c);
                                a->nconvs--;
                                if (!strcmp(a->sel, c.id)) bb_agent_select(a, "");
                            } else a->convs[i] = c;
                            break;
                        }
            } else {
                notice_from_done(a, rs);
                if (rs->http_status == 409 || rs->http_status == 412 || rs->http_status == 428) bb_agent_refresh(a);
            }
            break;
        case RQ_PROP_GET: on_proposal(a, rs, 0); break;
        case RQ_DECIDE: on_proposal(a, rs, 1); break;
        case RQ_DL_INTENT: on_dl_intent(a, rs); break;
        case RQ_DL_XFER: on_dl_done(a, rs); break;
        case RQ_UP_INTENT: case RQ_UP_PUT: case RQ_UP_COMPLETE: case RQ_OBJ_GET: on_upload(a, kind, q->aux, rs); break;
        default: break;
    }
}

int bb_agent_tick(bb_agent *a, double now) {
    bbf_api_event ev[16];
    int n, i, changed = 0;
    a->now = now;
    if (!a->has_t) return 0;
    for (;;) {
        /* F-M1-05: bbf_api's borrowing rule is versioned by the caller's struct header; the product transport (the
         * composition's poll) copies only out[i].size bytes, so the headers must be set before every poll */
        for (i = 0; i < 16; i++) { memset(&ev[i], 0, sizeof ev[i]); ev[i].abi = BBF_API_CLIENT_ABI; ev[i].size = (uint32_t)sizeof ev[i]; }
        if ((n = a->t.poll(a->t.ctx, ev, 16)) <= 0) break;
        changed = 1;
        for (i = 0; i < n; i++) {
            rq *q = rq_find(a, ev[i].request_id);
            if (!q) continue;
            if (ev[i].kind == BBF_API_EV_DONE) on_done(a, q, &ev[i]);
            else if (q->gen != a->gen) continue;
            else if (ev[i].kind == BBF_API_EV_SSE && q->kind == RQ_EVENTS && ev[i].request_id == a->events_rq) on_sse(a, &ev[i]);
            else if (ev[i].kind == BBF_API_EV_SSE_OPEN && q->kind == RQ_EVENTS && a->phase == BB_AGS_SUBSCRIBING) a->phase = BB_AGS_LIVE;
            else if (ev[i].kind == BBF_API_EV_SSE_GAP && q->kind == RQ_EVENTS) {
                if (!strcmp(ev[i].type, "gap")) a->stats.gaps++;
                else if (!strcmp(ev[i].type, "malformed")) a->stats.malformed++;
                else if (!strcmp(ev[i].type, "unsupported")) a->stats.unknown_ignored++;
            } else if (ev[i].kind == BBF_API_EV_PROGRESS && q->kind == RQ_DL_XFER) { a->dl.done = ev[i].done; a->dl.total = ev[i].total; }
        }
        if (n < 16) break;
    }
    if ((a->phase == BB_AGS_WAIT || a->phase == BB_AGS_DEGRADED) && a->wake_at > 0 && now >= a->wake_at) {
        int act = a->wait_action;
        a->wake_at = 0;
        changed = 1;
        if (a->phase == BB_AGS_DEGRADED) {   /* snapshot polling: GET run, stay degraded until terminal or user action */
            char path[256];
            snprintf(path, sizeof path, "/agent/runs/%s", a->run.id);
            get(a, RQ_POLL_RUN, a->run.id, path, NULL);
            a->wake_at = now + 15.0;
        } else if (act == 2) subscribe(a, a->last);
        else snapshot_run(a);
    }
    if (a->retry_at > 0 && now >= a->retry_at) { a->retry_at = 0; changed = 1; }
    if (unsent_sync(a)) changed = 1;   /* R02 C-04: after any transcript reload */
    return changed;
}

void bb_agent_set_context_fn(bb_agent *a, int (*fn)(void *user, char *out, size_t cap), void *user) {
    a->ctx_fn = fn;
    a->ctx_user = user;
}

int bb_agent_raw(bb_agent *a, int method, const char *path, const char *body, const char *idempotency_key,
                 bb_agent_raw_cb cb, void *user, uint64_t tag) {
    bbf_api_request r;
    uint64_t id = 0;
    int rc, i;
    if (!a || !path) return BBF_E_ARG;
    memset(&r, 0, sizeof r);
    r.method = method;
    r.mode = BBF_API_MODE_JSON;
    r.path = path;
    r.body = body;
    r.body_len = body ? strlen(body) : 0;
    r.idempotency_key = idempotency_key && idempotency_key[0] ? idempotency_key : NULL;
    rc = submit(a, RQ_RAW, "", 0, &r, &id);
    if (rc != BBF_OK) return rc;
    for (i = 0; i < BB_AG_PENDING_RQ; i++)
        if (a->rqs[i].kind == RQ_RAW && a->rqs[i].id == id) { a->rqs[i].cb = cb; a->rqs[i].cbu = user; a->rqs[i].tag = tag; break; }
    return BBF_OK;
}

void bb_agent_raw_owner(bb_agent *a, void *user, bb_agent_owner_gone_fn gone) {
    int i, slot = -1;
    if (!a || !user) return;
    for (i = 0; i < BB_AG_RAW_OWNERS; i++) {
        if (a->owners[i].user == user) { a->owners[i].gone = gone; return; }
        if (!a->owners[i].user && slot < 0) slot = i;
    }
    if (slot >= 0) { a->owners[slot].user = user; a->owners[slot].gone = gone; }
}

int bb_agent_raw_release(bb_agent *a, void *user, int notify) {
    int i, n = 0;
    if (!a || !user) return 0;
    for (i = 0; i < BB_AG_RAW_OWNERS; i++)
        if (a->owners[i].user == user) { a->owners[i].user = NULL; a->owners[i].gone = NULL; }
    if (a->ctx_user == user) { a->ctx_fn = NULL; a->ctx_user = NULL; }
    for (i = 0; i < BB_AG_PENDING_RQ; i++) {
        rq *q = &a->rqs[i];
        bb_agent_raw_cb cb;
        uint64_t tag;
        if (q->kind != RQ_RAW || q->cbu != user) continue;
        /* local observation stops; the request itself stays owned by the model (its transport id is still known, so
         * its response is drained and freed here as before) and is NOT cancelled: an ack / outcome already sent may
         * still take effect on the server, which is why the owner treats it as uncertain */
        cb = q->cb;
        tag = q->tag;
        q->cb = NULL;
        q->cbu = NULL;
        n++;
        if (notify && cb) cb(user, tag, NULL);
    }
    return n;
}

int bb_agent_inflight(const bb_agent *a) {
    int i, n = 0;
    for (i = 0; i < BB_AG_PENDING_RQ; i++) if (a->rqs[i].kind) n++;
    return n;
}

double bb_agent_next_wake(const bb_agent *a, double now) {
    double w = -1;
    if (a->wake_at > 0) w = a->wake_at - now;
    if (a->retry_at > now && (w < 0 || a->retry_at - now < w)) w = a->retry_at - now;
    if (w < 0 && a->wake_at > 0) w = 0;
    return w;
}

/* ================================================================== PH04-AG-DRAFT-PERSIST: durable recovery state
 * Export / import of ONE account's recoverable state as JSON (blueberry.agent.recovery.v1). The model does no I/O: the
 * owner (bb_agent_recovery.c through the shell) protects and stores the bytes device-locally. What is exported:
 *   - drafts of that account (scoped: workspace + brand + conversation; scope-less: all three empty), non-empty only;
 *   - retained records (not_sent = R02 state 2, not_confirmed = state 3) with their exact origin;
 *   - uncertain-create identities (conv_keys) per workspace + brand;
 *   - work in flight of the current account, as it would settle if the process ended now: a send or edit whose POST was
 *     submitted (or is about to be) -> not_confirmed (its outcome may become unknown); a send not yet posted (create or
 *     upload in flight) -> its text ahead of its origin draft (as R02 echo_restore would put it back).
 * Nothing is ever re-sent because of an import: records are only shown in their origin and reconciled against the
 * server's messages by client id (R02 unsent_sync); a create identity is only reused by the user's next send in the same
 * scope (C-01), which the server deduplicates per account (CreateConversation.client_request_id). No credential, token
 * or secret is part of this state. */
#define REC_SCHEMA "blueberry.agent.recovery.v1"
#define REC_MAX_DRAFTS 64
#define REC_MAX_RECORDS 512
#define REC_MAX_KEYS 64

typedef struct recbuf { char *p; size_t n, cap; int oom; } recbuf;
static void rb_put(recbuf *b, const char *s, size_t n) {
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 1024;
        char *np;
        while (b->n + n + 1 > nc) nc *= 2;
        np = (char *)realloc(b->p, nc);
        if (!np) { b->oom = 1; return; }
        b->p = np;
        b->cap = nc;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void rb_s(recbuf *b, const char *s) { rb_put(b, s, strlen(s)); }
static void rb_j(recbuf *b, const char *s) {   /* JSON string literal */
    char *j = jstr(s ? s : "");
    if (!j) { b->oom = 1; return; }
    rb_s(b, j);
    free(j);
}
static void rb_member(recbuf *b, int first, const char *k, const char *v) {
    if (!first) rb_s(b, ",");
    rb_j(b, k);
    rb_s(b, ":");
    rb_j(b, v);
}
static int rec_has(const bb_agent *a, const char *acc, const char *ws, const char *brand, const char *cid) {
    int i;
    for (i = 0; i < a->nunsent; i++)
        if (!strcmp(a->unsent[i].acc, acc) && !strcmp(a->unsent[i].ws, ws) && !strcmp(a->unsent[i].brand, brand) &&
            !strcmp(a->unsent[i].client_id, cid)) return 1;
    return 0;
}
static int msg_applied(const bb_agent *a, const char *cid) {   /* the server's own message carries this client id */
    int k;
    for (k = 0; k < a->nmsgs; k++) if (!a->msgs[k].local_pending && !strcmp(a->msgs[k].client_id, cid)) return 1;
    return 0;
}
static void rb_record(recbuf *b, int *first, const char *ws, const char *brand, const char *conv, const char *cid, int state,
                      const char *text) {
    if (!*first) rb_s(b, ",");
    *first = 0;
    rb_s(b, "{");
    rb_member(b, 1, "ws", ws);
    rb_member(b, 0, "brand", brand);
    rb_member(b, 0, "conv", conv);
    rb_member(b, 0, "client_id", cid);
    rb_member(b, 0, "state", state == 2 ? "not_sent" : "not_confirmed");
    rb_member(b, 0, "text", text);
    rb_s(b, "}");
}

char *bb_agent_recovery_export(bb_agent *a, const char *account_id, size_t *out_len) {
    recbuf b;
    int i, first, cur;
    char held_conv[BB_AG_ID] = "";
    const char *held = NULL;   /* text of a send not yet posted: it belongs ahead of its origin draft */
    if (out_len) *out_len = 0;
    if (!a || !account_id) return NULL;
    memset(&b, 0, sizeof b);
    cur = !strcmp(account_id, a->account);
    if (cur && a->inflight_mut && a->pend_client_id[0] && !a->send_posted && a->ws[0] && a->brand[0]) {
        held = a->pend_text;
        scpy(held_conv, sizeof held_conv, a->pend_conv);
    }
    rb_s(&b, "{");
    rb_member(&b, 1, "schema", REC_SCHEMA);
    rb_member(&b, 0, "account_id", account_id);
    rb_s(&b, ",\"drafts\":[");
    first = 1;
    for (i = 0; i < a->ndrafts; i++) {
        const bb_ag_draft *d = &a->drafts[i];
        int with_held = held && !strcmp(d->ws, a->ws) && !strcmp(d->brand, a->brand) && !strcmp(d->conv_id, held_conv);
        if (strcmp(d->acc, account_id) || (!d->text[0] && !with_held)) continue;
        if (!first) rb_s(&b, ",");
        first = 0;
        rb_s(&b, "{");
        rb_member(&b, 1, "ws", d->ws);
        rb_member(&b, 0, "brand", d->brand);
        rb_member(&b, 0, "conv", d->conv_id);
        if (with_held && d->text[0] && strlen(held) + 1 + strlen(d->text) <= BB_AG_TEXT_MAX && strcmp(d->text, held)) {
            size_t hl = strlen(held), dl = strlen(d->text);
            char *t = (char *)malloc(hl + dl + 2);
            if (!t) { b.oom = 1; break; }
            memcpy(t, held, hl); t[hl] = '\n'; memcpy(t + hl + 1, d->text, dl + 1);
            rb_member(&b, 0, "text", t);
            free(t);
            held = NULL;
        } else if (with_held && (!d->text[0] || !strcmp(d->text, held))) {
            rb_member(&b, 0, "text", held);
            held = NULL;
        } else {
            rb_member(&b, 0, "text", d->text);   /* both do not fit: the held text goes to a not_sent record below */
        }
        rb_s(&b, "}");
    }
    if (held && strlen(held) <= BB_AG_TEXT_MAX && !draft_at(a, account_id, a->ws, a->brand, held_conv, 0)) {
        if (!first) rb_s(&b, ",");
        first = 0;
        rb_s(&b, "{");
        rb_member(&b, 1, "ws", a->ws);
        rb_member(&b, 0, "brand", a->brand);
        rb_member(&b, 0, "conv", held_conv);
        rb_member(&b, 0, "text", held);
        rb_s(&b, "}");
        held = NULL;
    }
    if (cur && a->scratch_draft[0]) {   /* the visible scope-less draft of the current account */
        if (!first) rb_s(&b, ",");
        first = 0;
        rb_s(&b, "{\"ws\":\"\",\"brand\":\"\",\"conv\":\"\",");
        rb_s(&b, "\"text\":");
        rb_j(&b, a->scratch_draft);
        rb_s(&b, "}");
    }
    rb_s(&b, "],\"records\":[");
    first = 1;
    for (i = 0; i < a->nunsent; i++) {
        const struct bb_ag_unsent *u = &a->unsent[i];
        if (strcmp(u->acc, account_id)) continue;
        rb_record(&b, &first, u->ws, u->brand, u->conv, u->client_id, u->state, u->text);
    }
    if (held)   /* a held send that fits nowhere else: kept as not sent (C-04), never lost */
        rb_record(&b, &first, a->ws, a->brand, held_conv, a->pend_client_id, 2, held);
    if (cur && a->ws[0] && a->brand[0] && a->pend_client_id[0] && a->send_posted &&
        !rec_has(a, account_id, a->ws, a->brand, a->pend_client_id) && !msg_applied(a, a->pend_client_id))
        rb_record(&b, &first, a->ws, a->brand, a->pend_conv, a->pend_client_id, 3, a->pend_text);
    if (cur && a->ws[0] && a->brand[0] && a->pend_edit_text && a->edit_posted &&
        !rec_has(a, account_id, a->ws, a->brand, a->pend_edit_cid) && !msg_applied(a, a->pend_edit_cid))
        rb_record(&b, &first, a->ws, a->brand, a->pend_edit_conv, a->pend_edit_cid, 3, a->pend_edit_text);
    rb_s(&b, "],\"create_keys\":[");
    first = 1;
    for (i = 0; i < a->nconv_keys; i++) {
        if (strcmp(a->conv_keys[i].acc, account_id)) continue;
        if (!first) rb_s(&b, ",");
        first = 0;
        rb_s(&b, "{");
        rb_member(&b, 1, "ws", a->conv_keys[i].ws);
        rb_member(&b, 0, "brand", a->conv_keys[i].brand);
        rb_member(&b, 0, "key", a->conv_keys[i].key);
        rb_s(&b, "}");
    }
    rb_s(&b, "]}");
    if (b.oom) { free(b.p); return NULL; }
    if (out_len) *out_len = b.n;
    return b.p;
}

/* an identifier as the model keeps it: 1..36 bytes of [A-Za-z0-9._:-] (server UUIDs; test ids such as "acc-A") */
static int rec_id_ok(const char *s, int allow_empty) {
    size_t n, i;
    if (!s) return 0;
    n = strlen(s);
    if (n == 0) return allow_empty;
    if (n > BB_AG_ID - 1) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == ':')) return 0;
    }
    return 1;
}
static const char *rec_str(const bj_val *o, const char *k) {   /* a string member without embedded NUL, else NULL */
    const bj_val *v = bj_get(o, k);
    const char *s = bj_str(v);
    if (!s || !bj_is(v, BJ_STR) || strlen(s) != v->n) return NULL;
    return s;
}
static int rec_text_ok(const char *t) {
    size_t n = t ? strlen(t) : 0;
    return n > 0 && n <= BB_AG_TEXT_MAX && bb_ag_utf8_valid(t, n);
}
static int rec_count(const bj_val *arr) {
    int n = 0;
    const bj_val *v;
    for (v = arr ? arr->child : NULL; v; v = v->next) n++;
    return n;
}

int bb_agent_recovery_import(bb_agent *a, const char *account_id, const char *json, size_t n, bb_ag_recovery_stats *st) {
    bj_doc *d;
    bbf_error e;
    const bj_val *o, *dr, *rc, *ks, *v;
    const char *schema, *acc;
    bb_ag_recovery_stats z;
    if (!st) st = &z;
    memset(st, 0, sizeof *st);
    if (!a || !account_id || !json) return BBF_E_ARG;
    if (strcmp(account_id, a->account)) return BBF_E_FORBIDDEN;   /* only ever into the account now signed in */
    d = bj_parse(json, n, 8, &e);
    if (!d) return BBF_E_FORMAT;
    o = bj_root(d);
    schema = rec_str(o, "schema");
    acc = rec_str(o, "account_id");
    dr = bj_get(o, "drafts");
    rc = bj_get(o, "records");
    ks = bj_get(o, "create_keys");
    if (!bj_is(o, BJ_OBJ) || !schema || strcmp(schema, REC_SCHEMA) || !acc || !bj_is(dr, BJ_ARR) || !bj_is(rc, BJ_ARR) ||
        !bj_is(ks, BJ_ARR) || rec_count(dr) > REC_MAX_DRAFTS || rec_count(rc) > REC_MAX_RECORDS || rec_count(ks) > REC_MAX_KEYS) {
        bj_free(d);
        return BBF_E_FORMAT;
    }
    if (strcmp(acc, account_id)) { bj_free(d); return BBF_E_FORBIDDEN; }   /* another account's state: never restored */
    for (v = dr->child; v; v = v->next) {
        const char *ws = rec_str(v, "ws"), *br = rec_str(v, "brand"), *cv = rec_str(v, "conv"), *tx = rec_str(v, "text");
        bb_ag_draft *t;
        if (!bj_is(v, BJ_OBJ) || !rec_id_ok(ws, 1) || !rec_id_ok(br, 1) || !rec_id_ok(cv, 1) || !rec_text_ok(tx) ||
            (!ws[0]) != (!br[0]) || (!ws[0] && cv[0])) { st->rejected++; continue; }
        if (!ws[0]) {   /* scope-less draft of this account */
            if (a->scratch_draft[0]) { st->kept++; continue; }
            scpy(a->scratch_draft, sizeof a->scratch_draft, tx);
            st->drafts++;
            continue;
        }
        t = draft_at(a, account_id, ws, br, cv, 0);
        if (t && t->text[0]) { st->kept++; continue; }   /* this process already holds newer text for it */
        if (!t) t = draft_at(a, account_id, ws, br, cv, 1);   /* the existing capacity policy (BB_AG_DRAFTS) applies */
        if (!t) { st->rejected++; continue; }
        scpy(t->text, sizeof t->text, tx);
        st->drafts++;
    }
    for (v = rc->child; v; v = v->next) {
        const char *ws = rec_str(v, "ws"), *br = rec_str(v, "brand"), *cv = rec_str(v, "conv"), *cid = rec_str(v, "client_id"),
                   *sts = rec_str(v, "state"), *tx = rec_str(v, "text");
        int state = sts && !strcmp(sts, "not_sent") ? 2 : sts && !strcmp(sts, "not_confirmed") ? 3 : 0;
        if (!bj_is(v, BJ_OBJ) || !rec_id_ok(ws, 0) || !rec_id_ok(br, 0) || !rec_id_ok(cv, 1) || !rec_id_ok(cid, 0) || !state ||
            !rec_text_ok(tx)) { st->rejected++; continue; }
        if (rec_has(a, account_id, ws, br, cid)) { st->kept++; continue; }
        if (unsent_add_at(a, account_id, ws, br, cv, cid, tx, state) != 0) { st->rejected++; continue; }
        st->records++;
    }
    for (v = ks->child; v; v = v->next) {
        const char *ws = rec_str(v, "ws"), *br = rec_str(v, "brand"), *key = rec_str(v, "key");
        int i, have = 0, cap = (int)(sizeof a->conv_keys / sizeof a->conv_keys[0]);
        if (!bj_is(v, BJ_OBJ) || !rec_id_ok(ws, 0) || !rec_id_ok(br, 0) || !rec_id_ok(key, 0)) { st->rejected++; continue; }
        for (i = 0; i < a->nconv_keys; i++)
            if (!strcmp(a->conv_keys[i].ws, ws) && !strcmp(a->conv_keys[i].brand, br) && !strcmp(a->conv_keys[i].acc, account_id)) have = 1;
        if (have) { st->kept++; continue; }   /* one identity per origin: the one this process holds stays */
        if (a->nconv_keys == cap) { memmove(&a->conv_keys[0], &a->conv_keys[1], (size_t)(cap - 1) * sizeof a->conv_keys[0]); a->nconv_keys--; }
        scpy(a->conv_keys[a->nconv_keys].key, BB_AG_ID, key);
        scpy(a->conv_keys[a->nconv_keys].ws, BB_AG_ID, ws);
        scpy(a->conv_keys[a->nconv_keys].brand, BB_AG_ID, br);
        scpy(a->conv_keys[a->nconv_keys].acc, BB_AG_ID, account_id);
        a->nconv_keys++;
        st->create_keys++;
    }
    bj_free(d);
    unsent_sync(a);
    a->rec_gen++;
    return BBF_OK;
}

void bb_agent_set_durable_fn(bb_agent *a, int (*fn)(void *user, int urgent), void *user) {
    if (!a) return;
    a->dur_fn = fn;
    a->dur_user = fn ? user : NULL;
}
unsigned bb_agent_recovery_gen(const bb_agent *a) { return a ? a->rec_gen : 0; }
const char *bb_agent_account(const bb_agent *a) { return a ? a->account : ""; }
