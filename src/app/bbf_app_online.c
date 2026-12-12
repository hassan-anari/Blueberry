/* PH03-INT01 INT3: composition online services (see bbf_app_online.h). Owner: A-CORE. Main thread only. */
#include "bbf_app_online.h"
#include "bbf/bbf_api.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_ui.h"
#include "../net/bbf_json.h"
#include "../storage/bb_stg_policy.h"   /* PH03-W02-I02 P-01: the composition root sets the store authority */
#include "../storage/bb_stg_emit.h"     /* BB-SYNC-I01: capability evidence of the canonical emission boundary */
#include "../ui/agent/bb_agent_host.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JSON_MAX (4u * 1024u * 1024u)
#define PUSH_BATCH 50
#define MAX_SCOPES 34
#define MAX_REQ 16
#define EXPORT_MAX_BYTES ((uint64_t)2 * 1024 * 1024 * 1024)

enum tag {
    T_NONE = 0, T_CAPS, T_LOGIN, T_ME, T_REGISTER, T_RECOVER, T_LOGOUT, T_LINK, T_PUSH, T_RECON, T_PULL, T_SNAP, T_HEAD,
    T_SSE, T_EXPORT, T_JOB, T_INTENT, T_DOWNLOAD, T_VERIFY,
    T_RCAPS, T_LCAPS, T_WCAPS   /* BB-SYNC-I01: capabilities re-read at the start of a sync round, before a link, on open */
};
enum sr_phase { SR_IDLE = 0, SR_CAPS, SR_PUSH, SR_RECON, SR_PULL, SR_SNAP, SR_HEADS, SR_DONE };
enum ex_state { EX_IDLE = 0, EX_REQUESTED, EX_RUNNING, EX_DOWNLOADING, EX_VERIFIED, EX_FAILED, EX_CANCELLED };

typedef struct req { uint64_t id; int tag; char ops[PUSH_BATCH][37]; int nops; bbf_scope sc; } req;

#define AG_MAX_IDS 32
#define AG_QMAX 4096
typedef struct ag_ev { bbf_api_event ev; char *data; char *body; } ag_ev;

/* a Job Center entry backed by the engine: the job's worker sleeps until the engine finishes it; cancelling the job
 * (Job Center) sets cancel_req, which the engine honours at its next pump. */
typedef struct tracker {
    bbf_mutex *mu;
    bbf_cond *cv;
    int done, result, cancel_req, refs;
    double frac;
    char stage[96];
} tracker;

struct bb_online {
    bb_online_host h;
    bbf_api *api;           /* main client (holds its grant) */
    bbf_api *caps;          /* short-lived capabilities client */
    req reqs[MAX_REQ];
    /* account */
    int acct;               /* bbf_account_state */
    char origin[256], device_id[37], account_id[37], tenant_id[37], email[256], display_name[128];
    struct { char tenant_id[37], role[16]; } mem[8];   /* PH03-W02-I02: /me memberships (tenant -> role) */
    int nmem;
    char storage[8][256];
    int nstorage;
    char domain_ver[24];    /* PH03-W06-I03: the server's advertised blueberry.domain (GET /capabilities "schemas"), "" unknown */
    int caps_read;          /* BB-SYNC-I01: domain_ver comes from a successful capabilities read of `origin` in this session */
    int caps_refreshes, caps_failures;   /* diagnostics (sync json) */
    char *pending_login;    /* login body kept only until the main client exists (wiped) */
    int pending_kind;       /* T_LOGIN / T_REGISTER / T_RECOVER waiting for capabilities */
    char last_error[160];
    int verify_state;       /* OD-10: 0 none, 1 sent, 2 accepted (204), 3 refused */
    int public_state;       /* last register/recover answer: 0 none, 1 sent, 2 accepted, 3 refused */
    /* sync round */
    int sr, sr_err, sr_cancel;
    bbf_scope scopes[MAX_SCOPES];
    int nscopes, si;
    int64_t snap_watermark;
    char snap_cursor[600];
    tracker *sr_job;
    bbf_job *sr_jh;
    char last_sync[40];
    int rounds, pushed, acked, reconciled, pulled, snapshots;
    /* stream */
    bbf_api_recovery *rec;
    uint64_t sse_id;
    int stream_on, stream_resets, stream_applied, stream_snapshots;
    double stream_wake_at;
    char stream_reason[48];
    int stream_pull_due;
    /* export */
    int ex;
    char ex_job[37], ex_sha[65], ex_part[1100], ex_path[1100], ex_err[96], ex_name[128];
    uint64_t ex_size;
    double ex_poll_at;
    tracker *ex_tr;
    bbf_job *ex_jh;
    /* PH04-AB-M1 R4: Agent channel over the main client (IR-L-01/02). Request ids the Agent submitted; their events are
     * routed here by request id (never to the sync/stream/export handlers) and deep-copied: the queue OWNS each event's
     * data/body; a poll lends them to the Agent until its next poll (the same borrowing rule as bbf_api_poll). */
    uint64_t ag_ids[AG_MAX_IDS];
    ag_ev *agq;                 /* ring, capacity agq_cap (grows to AG_QMAX) */
    int agq_cap, agq_head, agq_n;
    ag_ev *ag_lent;             /* events handed out by the last bb_online agent poll (freed on the next one) */
    int ag_lent_n;
    uint64_t ag_overflows;
    void (*wake_fn)(void *u);   /* UI wake (IR-L-02): any thread, posts only */
    void *wake_user;
    bb_agent_transport ag_tr;
};

/* BB-SYNC-I01 capability evidence helpers (defined with the capabilities answers) */
static void cap_invalidate(bb_online *o, bbf_store *ws, const char *why);
static bbf_store *cur_ws(bb_online *o);

/* ------------------------------------------------------------------ small helpers */
static void seterr(bb_online *o, const char *fmt, ...) BBF_PRINTF(2, 3);
static void seterr(bb_online *o, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(o->last_error, sizeof o->last_error, fmt, ap);
    va_end(ap);
}
static void wipe(char *p) {
    if (p) { volatile char *v = p; while (*v) *v++ = 0; }
}
static int esc(char *out, size_t cap, const char *s) { return bj_escape(out, cap, s ? s : ""); }
static void now_utc(char out[40]) {   /* RFC 3339 UTC from the Unix clock (civil-from-days, no libc time zones) */
    int64_t ms = bbf_unix_ms(), s = ms / 1000, days = s / 86400, sod = s % 86400, z, era, doe, yoe, y, doy, mp, d, m;
    z = days + 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    snprintf(out, 40, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", (int)y, (int)m, (int)d, (int)(sod / 3600), (int)(sod / 60 % 60), (int)(sod % 60),
             (int)(ms % 1000));
}
static req *req_add(bb_online *o, uint64_t id, int tag) {
    int i;
    for (i = 0; i < MAX_REQ; i++)
        if (!o->reqs[i].id) { memset(&o->reqs[i], 0, sizeof o->reqs[i]); o->reqs[i].id = id; o->reqs[i].tag = tag; return &o->reqs[i]; }
    return NULL;
}
static req *req_find(bb_online *o, uint64_t id) {
    int i;
    for (i = 0; i < MAX_REQ; i++) if (o->reqs[i].id == id) return &o->reqs[i];
    return NULL;
}
static int req_busy(bb_online *o, int tag) {
    int i;
    for (i = 0; i < MAX_REQ; i++) if (o->reqs[i].id && (tag == T_NONE || o->reqs[i].tag == tag)) return 1;
    return 0;
}
static int new_key(char out[48], const char *prefix) {
    char u[37];
    if (bbf_uuid_v4(u) != BBF_OK) return BBF_E_INTERNAL;
    snprintf(out, 48, "%s%s", prefix, u);
    return BBF_OK;
}

/* submits one JSON request on client c; *out_req receives the tracking slot */
static int submit(bb_online *o, bbf_api *c, int tag, int method, int auth, const char *path, const char *query, const char *body,
                  const char *ikey, req **out_req, bbf_error *err) {
    bbf_api_request rq;
    uint64_t id = 0;
    int rc;
    req *r;
    if (out_req) *out_req = NULL;
    if (!c) return bbf_err(err, BBF_E_STATE, "app", "not connected (sign in first)");
    BBF_STRUCT_INIT_HEADER(rq, bbf_api_request, BBF_API_CLIENT_ABI);
    rq.method = method;
    rq.mode = BBF_API_MODE_JSON;
    rq.auth = auth;
    rq.path = path;
    rq.query = query;
    rq.body = body;
    rq.body_len = body ? strlen(body) : 0;
    rq.idempotency_key = ikey;
    rq.max_bytes = JSON_MAX;
    rc = bbf_api_submit(c, &rq, &id, err);
    if (rc != BBF_OK) return rc;
    r = req_add(o, id, tag);
    if (!r) { bbf_api_cancel(c, id); return bbf_err(err, BBF_E_BUSY, "app", "too many requests in flight"); }
    if (out_req) *out_req = r;
    return BBF_OK;
}

/* ------------------------------------------------------------------ Job Center trackers */
static int tracker_fn(bbf_job *j, void *arg) {
    tracker *t = (tracker *)arg;
    int r;
    bbf_mutex_lock(t->mu);
    while (!t->done) {
        if (bbf_job_cancelled(j)) t->cancel_req = 1;
        bbf_job_progress(j, t->frac, t->stage);
        bbf_cond_wait(t->cv, t->mu, 100);
    }
    bbf_job_progress(j, t->frac, t->stage);
    r = t->result;
    bbf_mutex_unlock(t->mu);
    return r;
}
static void tracker_release(tracker *t) {
    int last;
    if (!t) return;
    bbf_mutex_lock(t->mu);
    last = --t->refs == 0;
    bbf_mutex_unlock(t->mu);
    if (last) { bbf_cond_free(t->cv); bbf_mutex_free(t->mu); bbf_free(t); }
}
static tracker *tracker_start(bb_online *o, const char *title, bbf_job **jh) {
    tracker *t;
    *jh = NULL;
    if (!o->h.jobs) return NULL;
    t = (tracker *)bbf_alloc(sizeof *t);
    if (!t) return NULL;
    memset(t, 0, sizeof *t);
    t->mu = bbf_mutex_new();
    t->cv = bbf_cond_new();
    t->refs = 1;
    snprintf(t->stage, sizeof t->stage, "starting");
    *jh = bbf_job_submit(o->h.jobs, "online", title, tracker_fn, t, NULL);
    if (!*jh) { tracker_release(t); return NULL; }
    return t;
}
static void tracker_stage(tracker *t, double frac, const char *stage) {
    if (!t) return;
    bbf_mutex_lock(t->mu);
    t->frac = frac;
    snprintf(t->stage, sizeof t->stage, "%s", stage);
    bbf_mutex_unlock(t->mu);
}
static int tracker_cancelled(tracker *t) {
    int c;
    if (!t) return 0;
    bbf_mutex_lock(t->mu);
    c = t->cancel_req;
    bbf_mutex_unlock(t->mu);
    return c;
}
/* the job's result is the engine's real outcome; the stage text says what happened (never "done" for a failure) */
static void tracker_finish(tracker **pt, bbf_job **jh, int result, const char *stage) {
    tracker *t = *pt;
    if (!t) return;
    bbf_mutex_lock(t->mu);
    t->done = 1;
    t->result = result;
    if (result == BBF_OK) t->frac = 1.0;
    snprintf(t->stage, sizeof t->stage, "%s", stage);
    bbf_cond_broadcast(t->cv);
    bbf_mutex_unlock(t->mu);
    if (*jh) { bbf_job_wait(*jh, 2000); bbf_job_release(*jh); }
    *jh = NULL;
    tracker_release(t);
    *pt = NULL;
}

/* ------------------------------------------------------------------ lifecycle */
bb_online *bb_online_new(const bb_online_host *h) {
    bb_online *o = (bb_online *)bbf_alloc(sizeof *o);
    if (!o) return NULL;
    memset(o, 0, sizeof *o);
    o->h = *h;
    o->acct = BBF_ACCT_SIGNED_OUT;   /* offline startup: never signed in automatically */
    return o;
}

static void sr_abort(bb_online *o, int rc, const char *why);
static void ex_finish(bb_online *o, int state, int rc, const char *why);

/* ------------------------------------------------------------------ Agent channel (PH04-AB-M1 R4) */
static int ag_owned(const bb_online *o, uint64_t id) {
    int i;
    for (i = 0; id && i < AG_MAX_IDS; i++) if (o->ag_ids[i] == id) return 1;
    return 0;
}
static void ag_forget(bb_online *o, uint64_t id) {
    int i;
    for (i = 0; i < AG_MAX_IDS; i++) if (o->ag_ids[i] == id) o->ag_ids[i] = 0;
}
static char *dupn(const char *p, size_t n) {
    char *d;
    if (!p) return NULL;
    d = (char *)bbf_alloc(n + 1);
    if (!d) return NULL;
    memcpy(d, p, n);
    d[n] = 0;
    return d;
}
/* deep copy of one event into the queue; 0 on overflow (the caller then cancels the request) */
static int ag_push(bb_online *o, const bbf_api_event *ev) {
    ag_ev *e;
    if (o->agq_n == o->agq_cap) {
        int ncap = o->agq_cap ? o->agq_cap * 2 : 64, i;
        ag_ev *nq;
        if (ncap > AG_QMAX) return 0;
        nq = (ag_ev *)bbf_alloc(sizeof *nq * (size_t)ncap);
        if (!nq) return 0;
        for (i = 0; i < o->agq_n; i++) nq[i] = o->agq[(o->agq_head + i) % o->agq_cap];
        bbf_free(o->agq);
        o->agq = nq;
        o->agq_cap = ncap;
        o->agq_head = 0;
    }
    e = &o->agq[(o->agq_head + o->agq_n) % o->agq_cap];
    e->ev = *ev;
    e->data = dupn(ev->data, ev->data_len);
    e->body = dupn(ev->response.body, ev->response.body_len);
    if ((ev->data && !e->data) || (ev->response.body && !e->body)) { bbf_free(e->data); bbf_free(e->body); return 0; }
    e->ev.data = e->data;
    e->ev.response.body = e->body;
    o->agq_n++;
    if (ev->kind == BBF_API_EV_DONE) ag_forget(o, ev->request_id);
    return 1;
}
/* a synthetic DONE for every outstanding Agent request (client freed): never a silent hang, never a fake success */
static void ag_fail_all(bb_online *o, const char *why) {
    int i, queued = 0;
    for (i = 0; i < AG_MAX_IDS; i++) {
        bbf_api_event ev;
        if (!o->ag_ids[i]) continue;
        memset(&ev, 0, sizeof ev);
        BBF_STRUCT_INIT_HEADER(ev, bbf_api_event, BBF_API_CLIENT_ABI);
        ev.request_id = o->ag_ids[i];
        ev.kind = BBF_API_EV_DONE;
        ev.response.status = BBF_E_OFFLINE;
        ev.response.event_seq = ev.response.sync_seq = -1;
        snprintf(ev.response.problem_code, sizeof ev.response.problem_code, "%s", why);
        snprintf(ev.response.stop_reason, sizeof ev.response.stop_reason, "%s", why);
        if (!ag_push(o, &ev)) o->ag_overflows++;
        else queued++;
        o->ag_ids[i] = 0;
    }
    /* wake only for something to deliver: at shutdown the UI it would wake may already be gone (the root clears the
     * wake before freeing; this is the second guard) */
    if (queued && o->wake_fn) o->wake_fn(o->wake_user);
}
/* the Agent model keeps a COPY of the transport (ctx included) and may call it after the composition freed bb_online
 * (shutdown order: online, then UI). ctx is therefore this link, never bb_online itself: freeing bb_online clears it
 * and every later call is refused safely. One composition per process (bbf_ui singleton, R-11). */
typedef struct ag_link { bb_online *o; } ag_link;
static ag_link g_ag_link;

static int ag_submit(void *ctx, const bbf_api_request *rq, uint64_t *out_id, bbf_error *err) {
    bb_online *o = ctx ? ((ag_link *)ctx)->o : NULL;
    int i, slot = -1, rc;
    if (out_id) *out_id = 0;
    if (!o) return bbf_err(err, BBF_E_OFFLINE, "agent", "not_signed_in");
    if (!rq) return bbf_err(err, BBF_E_ARG, "agent", "no request");
    if (o->acct != BBF_ACCT_SIGNED_IN || !o->api) return bbf_err(err, BBF_E_OFFLINE, "agent", "not_signed_in");
    /* the Agent never signs in or out through this channel: only public or bearer calls */
    if (rq->auth != BBF_API_AUTH_NONE && rq->auth != BBF_API_AUTH_BEARER) return bbf_err(err, BBF_E_FORBIDDEN, "agent", "auth mode");
    for (i = 0; i < AG_MAX_IDS && slot < 0; i++) if (!o->ag_ids[i]) slot = i;
    if (slot < 0) return bbf_err(err, BBF_E_BUSY, "agent", "too many Agent requests in flight");
    if ((rc = bbf_api_submit(o->api, rq, &o->ag_ids[slot], err)) != BBF_OK) { o->ag_ids[slot] = 0; return rc; }
    if (out_id) *out_id = o->ag_ids[slot];
    return BBF_OK;
}
static int ag_cancel(void *ctx, uint64_t id) {
    bb_online *o = ctx ? ((ag_link *)ctx)->o : NULL;
    if (!o || !o->api || !ag_owned(o, id)) return BBF_E_NOT_FOUND;   /* never cancels a composition request */
    return bbf_api_cancel(o->api, id);
}
static int ag_poll(void *ctx, bbf_api_event *out, int cap) {
    bb_online *o = ctx ? ((ag_link *)ctx)->o : NULL;
    int i, n = 0;
    if (!o || !out || cap <= 0) return 0;
    /* what the previous poll lent is released now (borrowed until the next poll) */
    for (i = 0; i < o->ag_lent_n; i++) { bbf_free(o->ag_lent[i].data); bbf_free(o->ag_lent[i].body); }
    o->ag_lent_n = 0;
    if (!o->agq_n) return 0;
    if (!o->ag_lent) { o->ag_lent = (ag_ev *)bbf_alloc(sizeof *o->ag_lent * AG_QMAX); if (!o->ag_lent) return 0; }
    while (n < cap && o->agq_n) {
        ag_ev *e = &o->agq[o->agq_head];
        uint32_t sz = out[n].size;
        o->ag_lent[o->ag_lent_n++] = *e;
        if (sz < sizeof out[n]) { memcpy(&out[n], &e->ev, sz); out[n].size = sz; } else out[n] = e->ev;
        o->agq_head = (o->agq_head + 1) % o->agq_cap;
        o->agq_n--;
        n++;
    }
    return n;
}
/* routes one event of a request the composition does not own; returns 1 when it belonged to the Agent */
static int ag_route(bb_online *o, const bbf_api_event *ev) {
    if (!ag_owned(o, ev->request_id)) return 0;
    if (!ag_push(o, ev)) {
        /* bounded: a reader that does not keep up loses its stream, explicitly (the Agent recovers from a snapshot) */
        o->ag_overflows++;
        if (o->api) bbf_api_cancel(o->api, ev->request_id);
    }
    return 1;
}

const bb_agent_transport *bb_online_agent_transport(bb_online *o) {
    if (!o) return NULL;
    g_ag_link.o = o;
    o->ag_tr.ctx = &g_ag_link;
    o->ag_tr.fixture = NULL;
    o->ag_tr.submit = ag_submit;
    o->ag_tr.cancel = ag_cancel;
    o->ag_tr.poll = ag_poll;
    return &o->ag_tr;
}
int bb_online_device(bb_online *o, char account_id[37], char device_id[37]) {
    if (account_id) account_id[0] = 0;
    if (device_id) device_id[0] = 0;
    if (!o || o->acct != BBF_ACCT_SIGNED_IN || !o->device_id[0]) return 0;
    if (account_id) snprintf(account_id, 37, "%s", o->account_id);
    if (device_id) snprintf(device_id, 37, "%s", o->device_id);
    return 1;
}
int bb_online_set_wakeup(bb_online *o, void (*fn)(void *u), void *u) {
    if (!o) return BBF_E_ARG;
    o->wake_fn = fn;
    o->wake_user = u;
    if (o->api) bbf_api_set_wakeup(o->api, fn, u);
    if (o->caps) bbf_api_set_wakeup(o->caps, fn, u);
    return BBF_OK;
}
int bb_online_agent_pending(bb_online *o) { return o ? o->agq_n : 0; }

static void drop_clients(bb_online *o) {
    int i;
    bb_online_stream_stop(o);
    if (o->sr) sr_abort(o, BBF_CANCELLED, "signed out");
    if (o->ex && o->ex < EX_VERIFIED) ex_finish(o, EX_CANCELLED, BBF_CANCELLED, "signed out");
    /* bbf_api_free cancels every request and releases the client's grant (N-11): nothing keeps network access */
    bbf_api_free(o->caps);
    o->caps = NULL;
    bbf_api_free(o->api);
    o->api = NULL;
    ag_fail_all(o, "signed_out");   /* the Agent sees a definite end for every request the freed client held */
    for (i = 0; i < MAX_REQ; i++) o->reqs[i].id = 0;
    if (o->pending_login) { wipe(o->pending_login); bbf_free(o->pending_login); o->pending_login = NULL; }
}

void bb_online_free(bb_online *o) {
    int i;
    if (!o) return;
    o->wake_fn = NULL;           /* nothing may wake a UI that is being torn down */
    o->wake_user = NULL;
    drop_clients(o);
    if (g_ag_link.o == o) g_ag_link.o = NULL;   /* later calls through a kept transport copy are refused */
    for (i = 0; i < o->agq_n; i++) { ag_ev *e = &o->agq[(o->agq_head + i) % o->agq_cap]; bbf_free(e->data); bbf_free(e->body); }
    for (i = 0; i < o->ag_lent_n; i++) { bbf_free(o->ag_lent[i].data); bbf_free(o->ag_lent[i].body); }
    bbf_free(o->agq);
    bbf_free(o->ag_lent);
    bbf_free(o);
}

int bb_online_state(bb_online *o) {
    if (!o) return BBF_ACCT_UNAVAILABLE;
    bb_online_pump(o);
    return o->acct;
}
const char *bb_online_last_error(bb_online *o) { return o ? o->last_error : ""; }
int bb_online_account(bb_online *o, char account_id[37], char tenant_id[37]) {
    if (account_id) account_id[0] = 0;
    if (tenant_id) tenant_id[0] = 0;
    if (!o || o->acct != BBF_ACCT_SIGNED_IN) return 0;
    if (account_id) snprintf(account_id, 37, "%s", o->account_id);
    if (tenant_id) snprintf(tenant_id, 37, "%s", o->tenant_id);
    return 1;
}

char *bb_online_current_json(bb_online *o, bbf_error *err) {
    char e1[300], e2[160], e3[300], *out;
    size_t n;
    if (!o) { bbf_err(err, BBF_E_ARG, "app", "no online service"); return NULL; }
    if (o->acct != BBF_ACCT_SIGNED_IN && o->acct != BBF_ACCT_EXPIRED) { bbf_err(err, BBF_E_STATE, "app", "signed out"); return NULL; }
    esc(e1, sizeof e1, o->email); esc(e2, sizeof e2, o->display_name); esc(e3, sizeof e3, o->origin);
    n = strlen(e1) + strlen(e2) + strlen(e3) + 200;
    out = (char *)bbf_alloc(n);
    if (!out) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    snprintf(out, n, "{\"account_id\":\"%s\",\"tenant_id\":\"%s\",\"email\":%s,\"display_name\":%s,\"server\":%s}", o->account_id,
             o->tenant_id, e1, e2, e3);
    return out;
}

/* ------------------------------------------------------------------ connect (capabilities, then the main client) */
#ifndef BB_API_ORIGIN_DEFAULT
#define BB_API_ORIGIN_DEFAULT ""
#endif
/* PH03-INT02 R2 (F-INT-02): the server origin is the user's setting api.origin (AUTH-01 Server), else the build-time
 * default BB_API_ORIGIN_DEFAULT (empty in every stock build). Reading it touches no network; only the user's action
 * that called us acquires a grant (new_client). source: 1 setting, 2 build default, 0 none. */
static int origin_source(bb_online *o, char *out, size_t cap) {
    char *v = o->h.settings ? bbf_settings_get(o->h.settings, "api.origin", "") : NULL;
    int src = 0;
    out[0] = 0;
    if (v && *v) { snprintf(out, cap, "%s", v); src = 1; }
    else if (BB_API_ORIGIN_DEFAULT[0]) { snprintf(out, cap, "%s", BB_API_ORIGIN_DEFAULT); src = 2; }
    bbf_free(v);
    return src;
}
static int settings_origin(bb_online *o, bbf_error *err) {
    char *v;
    o->origin[0] = 0;
    if (!o->h.settings) return bbf_err(err, BBF_E_UNAVAILABLE, "app", "settings unavailable");
    origin_source(o, o->origin, sizeof o->origin);
    if (!o->origin[0]) return bbf_err(err, BBF_E_UNAVAILABLE, "app", "no Blueberry server is configured (setting api.origin)");
    v = bbf_settings_get(o->h.settings, "api.device_id", "");
    if (v && bbf_uuid_is_canonical(v)) snprintf(o->device_id, sizeof o->device_id, "%s", v);
    bbf_free(v);
    if (!o->device_id[0]) {
        if (bbf_uuid_v4(o->device_id) != BBF_OK) return bbf_err(err, BBF_E_INTERNAL, "app", "no randomness for the device id");
        if (bbf_settings_set(o->h.settings, "api.device_id", o->device_id, err) != BBF_OK) return err ? err->code : BBF_E_IO;
    }
    return BBF_OK;
}

static int new_client(bb_online *o, int with_storage, bbf_api **out, bbf_error *err) {
    bbf_api_config cfg;
    const char *st[8];
    uint64_t grant = 0;
    int i, rc;
    *out = NULL;
    BBF_STRUCT_INIT_HEADER(cfg, bbf_api_config, BBF_API_CLIENT_ABI);
    cfg.api_origin = o->origin;
    cfg.api_base_path = "/api/v1";
    for (i = 0; i < o->nstorage && i < 8; i++) st[i] = o->storage[i];
    cfg.storage_origins = with_storage && o->nstorage ? st : NULL;
    cfg.storage_origin_count = with_storage ? o->nstorage : 0;
    cfg.device_id = o->device_id;
    cfg.user_agent = "Blueberry (desktop)";
    if ((rc = bbf_api_new(&cfg, out, err)) != BBF_OK) return rc;
    /* the network grant comes from the user's action that called us (sign in / register / recover) */
    if ((rc = bbf_net_grant_acquire("account: user action", &grant)) != BBF_OK) {
        bbf_api_free(*out);
        *out = NULL;
        return bbf_err(err, rc, "app", "network permission not granted");
    }
    bbf_api_set_grant(*out, grant);
    if (o->wake_fn) bbf_api_set_wakeup(*out, o->wake_fn, o->wake_user);   /* IR-L-02: event-driven UI wake */
    return BBF_OK;
}

static int start_caps(bb_online *o, int kind, char *body, bbf_error *err) {
    int rc;
    if (o->caps || o->pending_login) {
        if (body) { wipe(body); bbf_free(body); }
        return bbf_err(err, BBF_E_BUSY, "app", "an account operation is already running");
    }
    if ((rc = settings_origin(o, err)) != BBF_OK || (rc = new_client(o, 0, &o->caps, err)) != BBF_OK) {
        if (body) { wipe(body); bbf_free(body); }
        return rc;
    }
    o->pending_login = body;
    o->pending_kind = kind;
    rc = submit(o, o->caps, T_CAPS, BBF_API_GET, BBF_API_AUTH_NONE, "/capabilities", NULL, NULL, NULL, NULL, err);
    if (rc != BBF_OK) {
        bbf_api_free(o->caps);
        o->caps = NULL;
        if (o->pending_login) { wipe(o->pending_login); bbf_free(o->pending_login); o->pending_login = NULL; }
    }
    return rc;
}

static char *device_body_prefix(bb_online *o) {   /* the DeviceInfo object */
    char *b = (char *)bbf_alloc(256);
    if (b) snprintf(b, 256, "{\"device_id\":\"%s\",\"name\":\"Blueberry desktop\",\"platform\":\"windows\",\"app_version\":\"%s\"}", o->device_id,
                    bbf_build()->core_version);
    return b;
}

int bb_online_sign_in(bb_online *o, const char *email, const char *password, bbf_error *err) {
    char e1[600], *body, *dev;
    size_t n;
    int rc;
    if (!o || !email || !*email || !password || !*password) return bbf_err(err, BBF_E_ARG, "app", "email and password are required");
    if (o->acct == BBF_ACCT_SIGNED_IN || o->acct == BBF_ACCT_SIGNING_IN)
        return bbf_err(err, BBF_E_STATE, "app", "sign out first (one account at a time)");
    if ((rc = settings_origin(o, err)) != BBF_OK) return rc;
    dev = device_body_prefix(o);
    n = strlen(email) * 6 + strlen(password) * 6 + 400;
    body = (char *)bbf_alloc(n);
    if (!body || !dev || !esc(e1, sizeof e1, email)) { bbf_free(body); bbf_free(dev); return bbf_err(err, BBF_E_ARG, "app", "invalid email"); }
    {
        size_t pl = strlen(password) * 6 + 3;
        char *pe = (char *)bbf_alloc(pl);
        if (!pe || !esc(pe, pl, password)) { bbf_free(pe); bbf_free(body); bbf_free(dev); return bbf_err(err, BBF_E_ARG, "app", "invalid password"); }
        snprintf(body, n, "{\"email\":%s,\"password\":%s,\"device\":%s}", e1, pe, dev);
        wipe(pe);
        bbf_free(pe);
    }
    bbf_free(dev);
    snprintf(o->email, sizeof o->email, "%s", email);
    o->last_error[0] = 0;
    rc = start_caps(o, T_LOGIN, body, err);
    if (rc == BBF_OK) o->acct = BBF_ACCT_SIGNING_IN;
    return rc;
}

int bb_online_register(bb_online *o, const char *email, const char *password, const char *invite, bbf_error *err) {
    char e1[600], e3[300], *body, *pe;
    size_t n, pl;
    if (!o || !email || !*email || !password || !invite || !*invite) return bbf_err(err, BBF_E_ARG, "app", "email, password and invitation are required");
    if (o->acct == BBF_ACCT_SIGNED_IN || o->acct == BBF_ACCT_SIGNING_IN) return bbf_err(err, BBF_E_STATE, "app", "sign out first");
    if (!esc(e1, sizeof e1, email) || !esc(e3, sizeof e3, invite)) return bbf_err(err, BBF_E_ARG, "app", "invalid input");
    pl = strlen(password) * 6 + 3;
    pe = (char *)bbf_alloc(pl);
    n = pl + strlen(e1) * 2 + strlen(e3) + 200;
    body = (char *)bbf_alloc(n);
    if (!pe || !body || !esc(pe, pl, password)) { bbf_free(pe); bbf_free(body); return bbf_err(err, BBF_E_ARG, "app", "invalid password"); }
    snprintf(body, n, "{\"invite_code\":%s,\"email\":%s,\"password\":%s,\"display_name\":%s,\"locale\":\"fa\"}", e3, e1, pe, e1);
    wipe(pe);
    bbf_free(pe);
    o->last_error[0] = 0;
    o->public_state = 1;
    o->verify_state = 0;
    return start_caps(o, T_REGISTER, body, err);
}

/* PH03-INT02 R2 / OD-10: redeems the email-verification token the user received (POST /auth/verify-email). Async like
 * register/recover: the public client holds network access only while it runs; the answer is in status_json. */
int bb_online_verify_email(bb_online *o, const char *token, bbf_error *err) {
    char e1[600], *body;
    if (!o || !token || !*token || strlen(token) > 512 || !esc(e1, sizeof e1, token)) return bbf_err(err, BBF_E_ARG, "app", "the verification code is required");
    body = (char *)bbf_alloc(strlen(e1) + 32);
    if (!body) return bbf_err(err, BBF_E_INTERNAL, "app", "out of memory");
    snprintf(body, strlen(e1) + 32, "{\"token\":%s}", e1);
    o->last_error[0] = 0;
    o->verify_state = 1;
    return start_caps(o, T_VERIFY, body, err);
}

int bb_online_recover(bb_online *o, const char *email, bbf_error *err) {
    char e1[600], *body;
    if (!o || !email || !*email || !esc(e1, sizeof e1, email)) return bbf_err(err, BBF_E_ARG, "app", "email is required");
    body = (char *)bbf_alloc(strlen(e1) + 32);
    if (!body) return bbf_err(err, BBF_E_INTERNAL, "app", "out of memory");
    snprintf(body, strlen(e1) + 32, "{\"email\":%s}", e1);
    o->last_error[0] = 0;
    o->public_state = 1;
    return start_caps(o, T_RECOVER, body, err);
}

int bb_online_sign_out(bb_online *o, int keep_local_data, bbf_error *err) {
    bbf_scope sc;
    bbf_store *ws;
    (void)keep_local_data;   /* local data is always kept (SPEC §4.7); purge is bbf_sync_logout's server-cache purge */
    if (!o) return bbf_err(err, BBF_E_ARG, "app", "no online service");
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    bb_online_stream_stop(o);
    if (o->sr) sr_abort(o, BBF_CANCELLED, "signed out");
    cap_invalidate(o, ws, "signed_out");   /* BB-SYNC-I01: no evidence outlives the session that read it */
    o->caps_read = 0;
    o->domain_ver[0] = 0;
    if (ws && o->account_id[0] && bbf_sync_account_check(ws, o->account_id, NULL) == BBF_OK) {
        char *st = bbf_sync_state_json(ws, NULL);
        int linked = st && strstr(st, "\"link_state\":\"local\"") == NULL;
        bbf_free(st);
        if (linked) {
            /* this account's online workspace: purge server-only cache, pause, keep local data + outbox; then close */
            bbf_sync_logout(ws, NULL);
            if (o->h.close_workspace) o->h.close_workspace(o->h.app, NULL);
        }
    }
    if (o->api && o->acct == BBF_ACCT_SIGNED_IN) {
        /* best effort: server-side session end; tokens are erased locally on any completion */
        char key[48];
        if (new_key(key, "logout:") == BBF_OK)
            submit(o, o->api, T_LOGOUT, BBF_API_POST, BBF_API_AUTH_LOGOUT, "/auth/logout", NULL, "{}", key, NULL, NULL);
        bb_online_wait_idle(o, 3000);
    }
    drop_clients(o);   /* releases every grant: nothing of this account keeps network access */
    o->acct = BBF_ACCT_SIGNED_OUT;
    o->account_id[0] = o->tenant_id[0] = o->display_name[0] = 0;
    return BBF_OK;
}

/* ------------------------------------------------------------------ sync state (never synthetic) */
static int count_state(const char *json, const char *state) {
    char pat[40];
    const char *p;
    snprintf(pat, sizeof pat, "\"%s\":", state);
    if (!json || !(p = strstr(json, "\"outbox\":{")) || !(p = strstr(p, pat))) return 0;
    return atoi(p + strlen(pat));
}
char *bb_online_sync_json(bb_online *o, bbf_error *err) {
    bbf_scope sc;
    bbf_store *ws;
    char *st, *out, ls[48], cap[24] = "";
    const char *mode, *state;
    int pending, conflicts, paused, local, other, held = 0;
    if (!o) { bbf_err(err, BBF_E_ARG, "app", "no online service"); return NULL; }
    bb_online_pump(o);
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) { bbf_err(err, BBF_E_STATE, "app", "no workspace is open"); return NULL; }
    st = bbf_sync_state_json(ws, err);
    if (!st) return NULL;
    local = strstr(st, "\"link_state\":\"local\"") != NULL;
    paused = strstr(st, "\"link_state\":\"paused\"") != NULL;
    pending = count_state(st, "pending") + count_state(st, "in_flight") + count_state(st, "retry_wait") + count_state(st, "unknown") +
              count_state(st, "blocked");
    conflicts = count_state(st, "conflict");
    other = !local && (o->acct != BBF_ACCT_SIGNED_IN || bbf_sync_account_check(ws, o->account_id, NULL) != BBF_OK);
    bbf_free(st);
    {   /* BB-SYNC-I01: ops the canonical emission boundary holds (never sent, never dropped) and the capability state */
        char *sum = local ? NULL : bb_stg_emit_summary_json(ws, NULL);
        const char *p = sum ? strstr(sum, "\"held\":") : NULL, *q = sum ? strstr(sum, "\"capability\":") : NULL;
        held = p ? atoi(p + 7) : 0;
        cap[0] = 0;
        if (q && (q = strstr(q, "\"state\":\"")) != NULL) { q += 9; snprintf(cap, sizeof cap, "%.*s", (int)strcspn(q, "\""), q); }
        bbf_free(sum);
    }
    mode = local ? "local" : "online";
    if (local) state = "local_only";
    else if (o->sr) state = "syncing";
    else if (conflicts) state = "conflict";
    else if (paused || other) state = "paused";
    else if (o->sr_err) state = "error";
    else if (pending) state = "pending";
    else if (o->last_sync[0]) state = "idle";
    else state = "pending";   /* linked but never synchronised in this session: not "idle", never "synced" */
    if (o->last_sync[0]) snprintf(ls, sizeof ls, "\"%s\"", o->last_sync); else snprintf(ls, sizeof ls, "null");
    out = (char *)bbf_alloc(600);
    if (!out) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    snprintf(out, 600, "{\"mode\":\"%s\",\"state\":\"%s\",\"pending_ops\":%d,\"conflicts\":%d,\"last_sync\":%s,\"reason\":\"%s\","
             "\"held_ops\":%d,\"capability\":\"%s\"}", mode, state, pending, conflicts, ls,
             other ? "another_account" : (o->sr_err ? bbf_status_name(o->sr_err) : ""), held, local ? "local" : (cap[0] ? cap : "unknown"));
    return out;
}

/* ------------------------------------------------------------------ link */
/* PH03-INT03 (shared lifetime defect, reported by M1 remediation at PR #67 bbf_app_online.c:687): bj_val raw spans
 * point INTO the parsed input. The entity list buffer must therefore outlive every use of dv->raw; the earlier code
 * freed it right after bj_parse and then copied dv->raw into the link body (heap use-after-free). The body is now built
 * while the parse and its input are both alive; the input is scrubbed (it holds workspace entity data) and freed only
 * after bj_free, on every path. */
int bb_online__link_body(char *ents, const char *tenant_id, char **body, bbf_error *err) {
    bj_doc *d;
    const bj_val *it, *dv = NULL;
    char sha[65];
    size_t n;
    int rc = BBF_OK;
    *body = NULL;
    if (!ents) return bbf_err(err, BBF_E_ARG, "app", "no entity list");
    d = bj_parse(ents, strlen(ents), 32, err);
    if (!d) { rc = BBF_E_FORMAT; goto out; }
    it = bj_root(d)->child;
    if (!it || !bj_str(bj_get(it, "sha256")) || !(dv = bj_get(it, "data"))) { rc = bbf_err(err, BBF_E_STATE, "app", "workspace entity missing"); goto out; }
    snprintf(sha, sizeof sha, "%s", bj_str(bj_get(it, "sha256")));
    n = dv->rawlen + strlen(tenant_id ? tenant_id : "") + 200;
    *body = (char *)bbf_alloc(n);
    if (!*body) { rc = bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); goto out; }
    snprintf(*body, n, "{\"tenant_id\":\"%s\",\"data\":%.*s,\"sha256\":\"%s\"}", tenant_id ? tenant_id : "", (int)dv->rawlen, dv->raw, sha);
out:
    if (d) bj_free(d);
    memset(ents, 0, strlen(ents));   /* scrub, then free: never before the last raw-span use above */
    bbf_free(ents);
    return rc;
}

/* BB-SYNC-I01 (A-D2): a link first re-reads the server's capabilities (T_LCAPS); its answer records the evidence and
 * only then sends the PUT (link_put). A failed read links nothing. */
int bb_online_link(bb_online *o, bbf_error *err) {
    bbf_scope sc;
    bbf_store *ws;
    int rc;
    if (!o || o->acct != BBF_ACCT_SIGNED_IN) return bbf_err(err, BBF_E_STATE, "app", "sign in first");
    if (req_busy(o, T_LINK) || req_busy(o, T_LCAPS)) return bbf_err(err, BBF_E_BUSY, "app", "already linking");
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) return bbf_err(err, BBF_E_STATE, "app", "no workspace is open");
    if ((rc = bbf_sync_account_check(ws, o->account_id, err)) != BBF_OK) return rc;   /* linked to another account */
    return submit(o, o->api, T_LCAPS, BBF_API_GET, BBF_API_AUTH_NONE, "/capabilities", NULL, NULL, NULL, NULL, err);
}
static int link_put(bb_online *o, bbf_error *err) {
    bbf_scope sc;
    bbf_store *ws;
    char path[128], key[48], *ents, *body;
    int rc;
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) return bbf_err(err, BBF_E_STATE, "app", "no workspace is open");
    if ((rc = bbf_sync_account_check(ws, o->account_id, err)) != BBF_OK) return rc;
    /* the workspace entity (data + digest) is the link body */
    ents = bbf_entity_list_json(ws, &sc, "workspace", 0, err);   /* brand scope serves the workspace entity too */
    if (!ents) return err ? err->code : BBF_E_INTERNAL;
    if ((rc = bb_online__link_body(ents, o->tenant_id, &body, err)) != BBF_OK) return rc;   /* consumes ents */
    snprintf(path, sizeof path, "/workspaces/%s/link", sc.workspace_id);
    new_key(key, "link:");
    rc = submit(o, o->api, T_LINK, BBF_API_PUT, BBF_API_AUTH_BEARER, path, NULL, body, key, NULL, err);
    bbf_free(body);
    return rc;
}

/* ------------------------------------------------------------------ sync round */
static void sr_set_stage(bb_online *o, const char *s) {
    static const double frac[] = { 0, 0.05, 0.15, 0.4, 0.6, 0.75, 0.9, 1 };
    tracker_stage(o->sr_job, frac[o->sr], s);
}
static void sr_abort(bb_online *o, int rc, const char *why) {
    int i, j;
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    for (i = 0; i < MAX_REQ; i++) {
        req *r = &o->reqs[i];
        if (!r->id || !(r->tag == T_PUSH || r->tag == T_RECON || r->tag == T_PULL || r->tag == T_SNAP || r->tag == T_HEAD)) continue;
        if (o->api) bbf_api_cancel(o->api, r->id);
        /* a cancelled push may already have reached the server: its ops become unknown (reconciled), never resent */
        if (r->tag == T_PUSH && ws)
            for (j = 0; j < r->nops; j++) bbf_outbox_fail(ws, &r->sc, r->ops[j], BBF_OUTBOX_UNKNOWN, "cancelled while in flight", 0, NULL);
        r->id = 0;   /* its DONE is ignored */
    }
    o->sr = SR_IDLE;
    o->sr_err = rc;
    tracker_finish(&o->sr_job, &o->sr_jh, rc, why);
}

static int scopes_of(bb_online *o, bbf_store *ws, const bbf_scope *sc) {
    char *bl = bbf_brand_list_json(ws, NULL);
    bj_doc *d;
    const bj_val *it;
    o->nscopes = 0;
    memset(&o->scopes[0], 0, sizeof o->scopes[0]);
    snprintf(o->scopes[0].workspace_id, 37, "%s", sc->workspace_id);   /* workspace scope (brand "") first */
    o->nscopes = 1;
    if (!bl) return 0;
    d = bj_parse(bl, strlen(bl), 32, NULL);
    bbf_free(bl);
    if (!d) return 0;
    for (it = bj_root(d)->child; it && o->nscopes < MAX_SCOPES; it = it->next) {
        const char *id = bj_str(bj_get(it, "id"));
        if (!id || !bj_is_uuid(id)) continue;
        memset(&o->scopes[o->nscopes], 0, sizeof o->scopes[0]);
        snprintf(o->scopes[o->nscopes].workspace_id, 37, "%s", sc->workspace_id);
        snprintf(o->scopes[o->nscopes].brand_id, 37, "%s", id);
        o->nscopes++;
    }
    bj_free(d);
    return o->nscopes;
}

static void sr_step(bb_online *o);

int bb_online_sync_now(bb_online *o, bbf_error *err) {
    bbf_scope sc;
    bbf_store *ws;
    char *st;
    int rc, local;
    if (!o || o->acct != BBF_ACCT_SIGNED_IN) return bbf_err(err, BBF_E_STATE, "app", "sign in first");
    if (o->sr) return bbf_err(err, BBF_E_BUSY, "app", "a sync round is already running");
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) return bbf_err(err, BBF_E_STATE, "app", "no workspace is open");
    if ((rc = bbf_sync_account_check(ws, o->account_id, err)) != BBF_OK) return rc;
    st = bbf_sync_state_json(ws, err);
    if (!st) return err ? err->code : BBF_E_INTERNAL;
    local = strstr(st, "\"link_state\":\"local\"") != NULL;
    if (!local && strstr(st, "\"link_state\":\"paused\"")) bbf_sync_resume(ws, o->account_id, NULL);   /* explicit user action */
    bbf_free(st);
    if (local) return bbf_err(err, BBF_E_STATE, "app", "this workspace is local-only (link it first)");
    scopes_of(o, ws, &sc);
    o->si = 0;
    o->sr_err = BBF_OK;
    o->sr = SR_CAPS;   /* BB-SYNC-I01 A-D2: every round re-reads the server's capabilities before anything is pushed */
    o->rounds++;
    o->sr_job = tracker_start(o, "Sync workspace", &o->sr_jh);
    sr_set_stage(o, "checking the server");
    sr_step(o);
    return BBF_OK;
}

/* collects the op ids of a claimed PushRequest body (to mark them unknown/retry when the request fails) */
static void claimed_ops(const char *body, req *r) {
    bj_doc *d = bj_parse(body, strlen(body), 64, NULL);
    const bj_val *ops, *it;
    r->nops = 0;
    if (!d) return;
    ops = bj_get(bj_root(d), "ops");
    for (it = ops ? ops->child : NULL; it && r->nops < PUSH_BATCH; it = it->next) {
        const char *id = bj_str(bj_get(it, "op_id"));
        if (id && strlen(id) == 36) snprintf(r->ops[r->nops++], 37, "%s", id);
    }
    bj_free(d);
}

static int reconcile_body(const char *raw, char **out) {   /* strips storage's "legacy_op_ids" (not wire) */
    bj_doc *d = bj_parse(raw, strlen(raw), 64, NULL);
    const bj_val *w, *dv, *ops;
    size_t n;
    *out = NULL;
    if (!d) return 0;
    w = bj_get(bj_root(d), "workspace_id"); dv = bj_get(bj_root(d), "device_id"); ops = bj_get(bj_root(d), "ops");
    if (!w || !dv || !ops || !ops->child) { bj_free(d); return 0; }
    n = ops->rawlen + 200;
    *out = (char *)bbf_alloc(n);
    if (*out) snprintf(*out, n, "{\"workspace_id\":%.*s,\"device_id\":%.*s,\"ops\":%.*s}", (int)w->rawlen, w->raw, (int)dv->rawlen, dv->raw,
                       (int)ops->rawlen, ops->raw);
    bj_free(d);
    return *out != NULL;
}

static void sr_step(bb_online *o) {
    bbf_scope sc;
    bbf_store *ws;
    bbf_error e;
    req *r;
    memset(&e, 0, sizeof e);
    if (!o->sr || req_busy(o, T_RCAPS) || req_busy(o, T_PUSH) || req_busy(o, T_RECON) || req_busy(o, T_PULL) || req_busy(o, T_SNAP) ||
        req_busy(o, T_HEAD)) return;
    if (tracker_cancelled(o->sr_job)) { sr_abort(o, BBF_CANCELLED, "cancelled (unsent changes stay queued)"); return; }
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) { sr_abort(o, BBF_E_STATE, "workspace closed"); return; }
    if (o->sr == SR_CAPS) {
        /* BB-SYNC-I01 A-D2: the round's capability evidence comes from THIS connection now; the answer (on_refresh_caps)
         * records it bound to origin, account and tenant, or invalidates it (version-gated ops then stay held) */
        if (submit(o, o->api, T_RCAPS, BBF_API_GET, BBF_API_AUTH_NONE, "/capabilities", NULL, NULL, NULL, NULL, &e) != BBF_OK) {
            cap_invalidate(o, ws, "capabilities_unavailable");
            o->sr = SR_PUSH;
            sr_set_stage(o, "uploading changes");
        } else return;
    }
    while (o->sr == SR_PUSH) {
        char *body, key[48];
        if (o->si >= o->nscopes) { o->sr = SR_RECON; o->si = 0; sr_set_stage(o, "checking uncertain changes"); break; }
        body = bbf_sync_push_begin(ws, &o->scopes[o->si], bbf_unix_ms(), PUSH_BATCH, &e);
        if (!body) {
            if (e.code == BBF_E_NOT_FOUND || e.code == BBF_E_ARG || e.code == BBF_E_FORBIDDEN) { o->si++; continue; }
            sr_abort(o, e.code, "outbox unavailable");
            return;
        }
        new_key(key, "push:");
        if (submit(o, o->api, T_PUSH, BBF_API_POST, BBF_API_AUTH_BEARER, "/sync/push", NULL, body, key, &r, &e) != BBF_OK) {
            /* never sent: the claimed ops go back to retry (no remote effect possible) */
            req tmp;
            int i;
            memset(&tmp, 0, sizeof tmp);
            claimed_ops(body, &tmp);
            for (i = 0; i < tmp.nops; i++) bbf_outbox_fail(ws, &o->scopes[o->si], tmp.ops[i], BBF_OUTBOX_RETRY, "not sent", bbf_unix_ms(), NULL);
            bbf_free(body);
            sr_abort(o, e.code, "could not send");
            return;
        }
        claimed_ops(body, r);
        r->sc = o->scopes[o->si];
        o->pushed += r->nops;
        bbf_free(body);
        return;   /* one batch at a time; the DONE handler calls sr_step again */
    }
    while (o->sr == SR_RECON) {
        char *raw, *body = NULL, key[48];
        if (o->si >= o->nscopes) { o->sr = SR_PULL; o->snap_cursor[0] = 0; sr_set_stage(o, "downloading changes"); break; }
        raw = bbf_sync_reconcile_request(ws, &o->scopes[o->si], &e);
        if (!raw || !reconcile_body(raw, &body)) { bbf_free(raw); o->si++; continue; }
        bbf_free(raw);
        new_key(key, "reconcile:");
        if (submit(o, o->api, T_RECON, BBF_API_POST, BBF_API_AUTH_BEARER, "/sync/reconcile", NULL, body, key, &r, &e) != BBF_OK) {
            bbf_free(body);
            sr_abort(o, e.code, "could not reconcile");
            return;
        }
        r->sc = o->scopes[o->si];
        bbf_free(body);
        o->si++;
        return;
    }
    if (o->sr == SR_PULL) {
        char q[800], *st = bbf_sync_state_json(ws, NULL), cur[600];
        const char *p;
        cur[0] = 0;
        if (st && (p = strstr(st, "\"cursor\":\"")) != NULL) {
            const char *q2 = strchr(p + 10, '"');
            if (q2 && (size_t)(q2 - p - 10) < sizeof cur) { memcpy(cur, p + 10, (size_t)(q2 - p - 10)); cur[q2 - p - 10] = 0; }
        }
        bbf_free(st);
        if (cur[0]) snprintf(q, sizeof q, "workspace_id=%s&cursor=%s&limit=200", sc.workspace_id, cur);
        else snprintf(q, sizeof q, "workspace_id=%s&limit=200", sc.workspace_id);
        if (submit(o, o->api, T_PULL, BBF_API_GET, BBF_API_AUTH_BEARER, "/sync/changes", q, NULL, NULL, NULL, &e) != BBF_OK)
            sr_abort(o, e.code, "could not pull");
        return;
    }
    if (o->sr == SR_SNAP) {
        char q[800], path[128];
        snprintf(path, sizeof path, "/workspaces/%s/entities", sc.workspace_id);
        if (o->snap_cursor[0]) snprintf(q, sizeof q, "include_deleted=true&limit=200&cursor=%s", o->snap_cursor);
        else snprintf(q, sizeof q, "include_deleted=true&limit=200");
        if (submit(o, o->api, T_SNAP, BBF_API_GET, BBF_API_AUTH_BEARER, path, q, NULL, NULL, NULL, &e) != BBF_OK)
            sr_abort(o, e.code, "could not fetch the snapshot");
        return;
    }
    if (o->sr == SR_HEADS) {
        /* conflicts without a cached server head: GET the entity (reconcile answers carry only a HeadRef) */
        for (; o->si < o->nscopes; o->si++) {
            char *cl;
            bj_doc *d;
            const bj_val *it;
            int sent = 0;
            if (!o->scopes[o->si].brand_id[0] && 0) continue;
            cl = bbf_conflict_list_json(ws, &o->scopes[o->si], 0, NULL);
            if (!cl) continue;
            d = bj_parse(cl, strlen(cl), 32, NULL);
            bbf_free(cl);
            for (it = d ? bj_root(d)->child : NULL; it && !sent; it = it->next) {
                const bj_val *rr = bj_get(it, "remote_rev");
                const char *kind = bj_str(bj_get(it, "entity")), *id = bj_str(bj_get(it, "entity_id"));
                char path[160];
                if (!rr || !bj_is(rr, BJ_NULL) || !kind || !id) continue;
                snprintf(path, sizeof path, "/entities/%s/%s", kind, id);
                if (submit(o, o->api, T_HEAD, BBF_API_GET, BBF_API_AUTH_BEARER, path, NULL, NULL, NULL, &r, NULL) == BBF_OK) {
                    r->sc = o->scopes[o->si];
                    sent = 1;
                }
            }
            bj_free(d);
            if (sent) return;   /* the next call re-lists: a cached head drops the conflict from this filter */
        }
        o->sr = SR_DONE;
    }
    if (o->sr == SR_DONE) {
        now_utc(o->last_sync);
        o->sr = SR_IDLE;
        o->sr_err = BBF_OK;
        tracker_finish(&o->sr_job, &o->sr_jh, BBF_OK, "synchronised");
    }
}

static void on_push(bb_online *o, req *r, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    int i;
    if (!ws) return;
    if (rs->status == BBF_OK && rs->http_status == 200) {
        bj_doc *d = bj_parse(rs->body, rs->body_len, 64, NULL);
        const bj_val *res = d ? bj_get(bj_root(d), "results") : NULL, *it;
        int handled = 0;
        for (it = res ? res->child : NULL; it; it = it->next) {
            const char *op = bj_str(bj_get(it, "op_id"));
            char item[1] = "", state[16];
            (void)item;
            if (!op) continue;
            {
                char *one = (char *)bbf_alloc(it->rawlen + 1);
                if (!one) continue;
                memcpy(one, it->raw, it->rawlen);
                one[it->rawlen] = 0;
                if (bbf_sync_push_result(ws, &r->sc, op, one, bbf_unix_ms(), 0, state, NULL) == BBF_OK) {
                    handled++;
                    if (!strcmp(state, "succeeded")) o->acked++;
                }
                bbf_free(one);
            }
        }
        bj_free(d);
        /* any claimed op without a processable result is unknown (reconciled, never resent blindly) */
        if (handled < r->nops)
            for (i = 0; i < r->nops; i++) bbf_outbox_fail(ws, &r->sc, r->ops[i], BBF_OUTBOX_UNKNOWN, "no result for op", 0, NULL);
        sr_step(o);
        return;
    }
    /* the batch failed: unknown when it may have reached the server, else retry; never a blind resend */
    for (i = 0; i < r->nops; i++) {
        if (rs->outcome_unknown || rs->status == BBF_CANCELLED)
            bbf_outbox_fail(ws, &r->sc, r->ops[i], BBF_OUTBOX_UNKNOWN, rs->outcome_unknown ? "outcome unknown" : "cancelled after send", 0, NULL);
        else
            bbf_outbox_fail(ws, &r->sc, r->ops[i], BBF_OUTBOX_RETRY, rs->problem_code[0] ? rs->problem_code : "transport",
                            bbf_unix_ms() + (rs->retry_after_s > 0 ? rs->retry_after_s * 1000 : 2000), NULL);
    }
    if (rs->http_status == 401) o->acct = BBF_ACCT_EXPIRED;
    seterr(o, "push: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
    if (o->sr) sr_abort(o, rs->status ? rs->status : BBF_E_IO, rs->outcome_unknown ? "interrupted: outcome unknown, reconciling next round" : "upload failed");
}

static void on_recon(bb_online *o, req *r, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (!ws) return;
    if (rs->status == BBF_OK && rs->http_status == 200) {
        bj_doc *d = bj_parse(rs->body, rs->body_len, 64, NULL);
        const bj_val *res = d ? bj_get(bj_root(d), "results") : NULL, *it;
        for (it = res ? res->child : NULL; it; it = it->next) {
            const char *op = bj_str(bj_get(it, "op_id"));
            char state[16], *one;
            if (!op) continue;
            one = (char *)bbf_alloc(it->rawlen + 1);
            if (!one) continue;
            memcpy(one, it->raw, it->rawlen);
            one[it->rawlen] = 0;
            if (bbf_sync_reconcile_result(ws, &r->sc, op, one, state, NULL) == BBF_OK) o->reconciled++;
            bbf_free(one);
        }
        bj_free(d);
        sr_step(o);
        return;
    }
    seterr(o, "reconcile: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
    if (o->sr) sr_abort(o, rs->status ? rs->status : BBF_E_IO, "reconcile failed (ops stay unknown)");
}

static void on_pull(bb_online *o, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    bbf_pull_stats ps;
    bbf_error e;
    if (!ws) return;
    memset(&e, 0, sizeof e);
    BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);
    if (rs->http_status == 409 && !strcmp(rs->problem_code, "snapshot_required")) {
        if (bbf_sync_snapshot_begin(ws, &e) != BBF_OK) { sr_abort(o, e.code, "snapshot could not start"); return; }
        o->sr = SR_SNAP;
        o->snap_cursor[0] = 0;
        o->snap_watermark = -1;
        o->snapshots++;
        sr_set_stage(o, "full resynchronisation (snapshot)");
        sr_step(o);
        return;
    }
    if (rs->status != BBF_OK || rs->http_status != 200) {
        seterr(o, "pull: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
        if (o->sr) sr_abort(o, rs->status ? rs->status : BBF_E_IO, "download failed");
        return;
    }
    {
        char *page = (char *)bbf_alloc(rs->body_len + 1);
        int more;
        if (!page) { sr_abort(o, BBF_E_INTERNAL, "out of memory"); return; }
        memcpy(page, rs->body, rs->body_len);
        page[rs->body_len] = 0;
        more = strstr(page, "\"has_more\":true") != NULL;
        if (bbf_sync_apply_changes(ws, page, &ps, &e) != BBF_OK) { bbf_free(page); sr_abort(o, e.code, "changes could not be applied"); return; }
        bbf_free(page);
        o->pulled += ps.applied;
        if (!more) { o->sr = SR_HEADS; o->si = 0; sr_set_stage(o, "conflict heads"); }
    }
    sr_step(o);
}

static void on_snap(bb_online *o, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    bbf_pull_stats ps;
    bbf_error e;
    char *page;
    bj_doc *d;
    const bj_val *pg;
    int more = 0;
    if (!ws) return;
    memset(&e, 0, sizeof e);
    BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);
    if (rs->status != BBF_OK || rs->http_status != 200) {
        seterr(o, "snapshot: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
        sr_abort(o, rs->status ? rs->status : BBF_E_IO, "snapshot interrupted (resumes next round)");
        return;
    }
    if (o->snap_watermark < 0) o->snap_watermark = rs->sync_seq;   /* Blueberry-Sync-Seq of the first page */
    page = (char *)bbf_alloc(rs->body_len + 1);
    if (!page) { sr_abort(o, BBF_E_INTERNAL, "out of memory"); return; }
    memcpy(page, rs->body, rs->body_len);
    page[rs->body_len] = 0;
    if (bbf_sync_apply_snapshot_page(ws, page, &ps, &e) != BBF_OK) { bbf_free(page); sr_abort(o, e.code, "snapshot page rejected"); return; }
    o->pulled += ps.applied;
    d = bj_parse(page, strlen(page), 64, NULL);
    pg = d ? bj_get(bj_root(d), "page") : NULL;
    o->snap_cursor[0] = 0;
    if (pg) {
        const char *nc = bj_str(bj_get(pg, "next_cursor"));
        const bj_val *hm = bj_get(pg, "has_more");
        more = hm && bj_is(hm, BJ_TRUE) && nc && strlen(nc) < sizeof o->snap_cursor;
        if (more) snprintf(o->snap_cursor, sizeof o->snap_cursor, "%s", nc);
    }
    bj_free(d);
    bbf_free(page);
    if (!more) {
        /* resume /sync/changes without a cursor after the snapshot (cursors are opaque server tokens; a fresh pull starts
         * from the retained heads, applied idempotently) */
        if (bbf_sync_snapshot_finish(ws, o->snap_watermark > 0 ? o->snap_watermark : 0, NULL, &e) != BBF_OK) {
            sr_abort(o, e.code, "snapshot could not finish");
            return;
        }
        o->sr = SR_PULL;
    }
    sr_step(o);
}

static void on_head(bb_online *o, req *r, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    (void)r;
    if (!ws) return;
    if (rs->status == BBF_OK && rs->http_status == 200) {
        char *ent = (char *)bbf_alloc(rs->body_len + 1);
        if (ent) {
            memcpy(ent, rs->body, rs->body_len);
            ent[rs->body_len] = 0;
            if (bbf_sync_cache_entity(ws, ent, NULL) != BBF_OK) o->si++;   /* not cacheable: do not ask again this round */
            bbf_free(ent);
        }
    } else {
        o->si++;
    }
    sr_step(o);
}

/* ------------------------------------------------------------------ scope stream (R-6) */
int bb_online_stream_start(bb_online *o, bbf_error *err) {
    bbf_scope sc;
    bbf_api_recovery_config rc;
    char stream[80];
    if (!o || o->acct != BBF_ACCT_SIGNED_IN) return bbf_err(err, BBF_E_STATE, "app", "sign in first");
    if (!o->h.workspace || !o->h.workspace(o->h.app, &sc)) return bbf_err(err, BBF_E_STATE, "app", "no workspace is open");
    bb_online_stream_stop(o);
    snprintf(stream, sizeof stream, "scope:%s", sc.workspace_id);
    BBF_STRUCT_INIT_HEADER(rc, bbf_api_recovery_config, 1);
    rc.stream = stream;
    rc.reconnect_initial_ms = 200;
    rc.reconnect_max_ms = 2000;
    if (bbf_api_recovery_new(&rc, &o->rec) != BBF_OK) return bbf_err(err, BBF_E_INTERNAL, "app", "recovery driver");
    o->stream_on = 1;
    o->stream_wake_at = bbf_now();
    o->stream_reason[0] = 0;
    return BBF_OK;
}

void bb_online_stream_stop(bb_online *o) {
    if (!o) return;
    if (o->sse_id && o->api) bbf_api_cancel(o->api, o->sse_id);
    o->sse_id = 0;
    o->stream_on = 0;
    bbf_api_recovery_free(o->rec);
    o->rec = NULL;
}

static void stream_subscribe(bb_online *o, int replay) {
    bbf_scope sc;
    bbf_api_request rq;
    char q[80], stream[80], lei[24];
    uint64_t id = 0;
    req *r;
    if (!o->h.workspace(o->h.app, &sc)) return;
    snprintf(q, sizeof q, "workspace_id=%s", sc.workspace_id);
    snprintf(stream, sizeof stream, "scope:%s", sc.workspace_id);
    BBF_STRUCT_INIT_HEADER(rq, bbf_api_request, BBF_API_CLIENT_ABI);
    rq.method = BBF_API_GET;
    rq.mode = BBF_API_MODE_SSE;
    rq.auth = BBF_API_AUTH_BEARER;
    rq.path = "/events";
    rq.query = q;
    rq.sse_stream = stream;
    rq.max_bytes = JSON_MAX;
    if (replay && bbf_api_recovery_last(o->rec) >= 0) {
        snprintf(lei, sizeof lei, "%lld", (long long)bbf_api_recovery_last(o->rec));
        rq.last_event_id = lei;
    }
    if (bbf_api_submit(o->api, &rq, &id, NULL) == BBF_OK && (r = req_add(o, id, T_SSE)) != NULL) o->sse_id = id;
}

static void stream_act(bb_online *o, int act, uint32_t backoff) {
    if (getenv("BB_ONLINE_TRACE")) fprintf(stderr, "[online] stream act %d backoff %u due %d sr %d\n", act, (unsigned)backoff, o->stream_pull_due, o->sr);
    switch (act) {
    case BBF_API_RECOVER_SUBSCRIBE_FRESH:
    case BBF_API_RECOVER_SUBSCRIBE_REPLAY:
        if (o->sse_id && o->api) bbf_api_cancel(o->api, o->sse_id);   /* its DONE is ignored (sse_id cleared) */
        o->sse_id = 0;
        o->stream_wake_at = bbf_now() + backoff / 1000.0;
        o->stream_resets += act == BBF_API_RECOVER_SUBSCRIBE_FRESH;
        break;
    case BBF_API_RECOVER_SNAPSHOT:
        o->stream_pull_due = 2;   /* snapshot: a full round (pull/snapshot), then snapshot_done */
        break;
    case BBF_API_RECOVER_APPLY:
        o->stream_applied++;
        o->stream_pull_due = o->stream_pull_due ? o->stream_pull_due : 1;   /* sync.changed: pull */
        break;
    case BBF_API_RECOVER_DEGRADED:
        if (o->sse_id && o->api) bbf_api_cancel(o->api, o->sse_id);
        o->sse_id = 0;
        snprintf(o->stream_reason, sizeof o->stream_reason, "degraded");
        break;
    default:
        break;
    }
}

static void stream_tick(bb_online *o) {
    uint32_t backoff = 0;
    if (getenv("BB_ONLINE_TRACE") && o->stream_pull_due) fprintf(stderr, "[online] tick due %d sr %d acct %d\n", o->stream_pull_due, o->sr, o->acct);
    if (!o->stream_on || !o->rec || !o->api || o->acct != BBF_ACCT_SIGNED_IN) return;
    if (!o->sse_id && bbf_api_recovery_mode(o->rec) != BBF_API_RMODE_DEGRADED && bbf_now() >= o->stream_wake_at && !o->stream_pull_due) {
        int act = bbf_api_recovery_connect(o->rec, &backoff);
        if (act == BBF_API_RECOVER_DEGRADED) { stream_act(o, act, 0); return; }
        if (backoff && bbf_now() < o->stream_wake_at + backoff / 1000.0) { o->stream_wake_at = bbf_now() + backoff / 1000.0; }
        stream_subscribe(o, act == BBF_API_RECOVER_SUBSCRIBE_REPLAY);
    }
    if ((o->stream_pull_due == 1 || o->stream_pull_due == 2) && !o->sr) {
        int snapshot = o->stream_pull_due == 2;
        o->stream_pull_due = 0;
        bbf_error se;
        memset(&se, 0, sizeof se);
        if (bb_online_sync_now(o, &se) == BBF_OK) o->stream_pull_due = snapshot ? 3 : 0;   /* 3: snapshot_done when idle */
        else if (getenv("BB_ONLINE_TRACE")) fprintf(stderr, "[online] stream sync failed: %s\n", se.message);
    }
    if (o->stream_pull_due == 3 && !o->sr) {
        const char *data;
        size_t len;
        int act;
        o->stream_pull_due = 0;
        o->stream_snapshots++;
        if (getenv("BB_ONLINE_TRACE")) fprintf(stderr, "[online] snapshot_done mode %d\n", bbf_api_recovery_mode(o->rec));
        bbf_api_recovery_snapshot_done(o->rec);
        while ((act = bbf_api_recovery_next_buffered(o->rec, &data, &len, &backoff)) != BBF_API_RECOVER_NONE) {
            stream_act(o, act, backoff);
            if (act != BBF_API_RECOVER_APPLY) break;
        }
    }
}

char *bb_online_stream_json(bb_online *o, bbf_error *err) {
    char *out;
    static const char *const modes[] = { "disconnected", "recovering", "live", "degraded" };
    int m;
    if (!o) { bbf_err(err, BBF_E_ARG, "app", "no online service"); return NULL; }
    m = o->rec ? bbf_api_recovery_mode(o->rec) : 0;
    out = (char *)bbf_alloc(300);
    if (!out) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    snprintf(out, 300, "{\"mode\":\"%s\",\"on\":%s,\"last_seq\":%lld,\"resets\":%d,\"snapshots\":%d,\"applied\":%d,\"reason\":\"%s\"}",
             modes[m >= 0 && m <= 3 ? m : 0], o->stream_on ? "true" : "false", (long long)(o->rec ? bbf_api_recovery_last(o->rec) : -1),
             o->stream_resets, o->stream_snapshots, o->stream_applied, o->stream_reason);
    return out;
}

static void on_sse_event(bb_online *o, const bbf_api_event *ev) {
    uint32_t backoff = 0;
    int act;
    if (!o->rec || ev->request_id != o->sse_id) return;
    if (ev->kind == BBF_API_EV_SSE_OPEN) {
        act = bbf_api_recovery_opened(o->rec, ev->seq);
        stream_act(o, act, 0);
    } else if (ev->kind == BBF_API_EV_SSE) {
        char id[24];
        snprintf(id, sizeof id, "%lld", (long long)ev->seq);
        if (!strcmp(ev->type, "stream.reset")) snprintf(o->stream_reason, sizeof o->stream_reason, "stream.reset");
        act = bbf_api_recovery_frame(o->rec, id, ev->type, ev->data, ev->data_len, &backoff);
        stream_act(o, act, backoff);
    } else if (ev->kind == BBF_API_EV_SSE_GAP) {
        snprintf(o->stream_reason, sizeof o->stream_reason, "%s", ev->type);
    }
}

static void on_sse_done(bb_online *o, const bbf_api_response *rs) {
    uint32_t backoff = 0;
    int act, snap;
    o->sse_id = 0;
    if (!o->rec || !o->stream_on) return;
    if (rs->http_status == 401 || rs->http_status == 403) {   /* lapsed authority: no resubscribe loop */
        snprintf(o->stream_reason, sizeof o->stream_reason, "%s", rs->problem_code[0] ? rs->problem_code : "forbidden");
        if (rs->http_status == 401) o->acct = BBF_ACCT_EXPIRED;
        o->stream_on = 0;
        return;
    }
    snap = rs->http_status == 409 && !strcmp(rs->problem_code, "snapshot_required");
    if (!strcmp(rs->stop_reason, "reset") || !strcmp(rs->stop_reason, "gap") || !strcmp(rs->stop_reason, "malformed")) snap = 1;
    act = bbf_api_recovery_closed(o->rec, snap, &backoff);
    stream_act(o, act, backoff);
    if (act != BBF_API_RECOVER_DEGRADED) o->stream_wake_at = bbf_now() + backoff / 1000.0;
}

/* ------------------------------------------------------------------ account export (R-7) */
static void ex_finish(bb_online *o, int state, int rc, const char *why) {
    o->ex = state;
    if (rc != BBF_OK) snprintf(o->ex_err, sizeof o->ex_err, "%s", why);
    tracker_finish(&o->ex_tr, &o->ex_jh, rc, why);
}
int bb_online_export_start(bb_online *o, bbf_error *err) {
    char key[48];
    int rc;
    if (!o || o->acct != BBF_ACCT_SIGNED_IN) return bbf_err(err, BBF_E_STATE, "app", "sign in first");
    if (o->ex && o->ex < EX_VERIFIED) return bbf_err(err, BBF_E_BUSY, "app", "an export is already running");
    o->ex = EX_REQUESTED;
    o->ex_job[0] = o->ex_sha[0] = o->ex_path[0] = o->ex_err[0] = 0;
    o->ex_size = 0;
    new_key(key, "export:");
    rc = submit(o, o->api, T_EXPORT, BBF_API_POST, BBF_API_AUTH_BEARER, "/account/export", NULL, NULL, key, NULL, err);
    if (rc != BBF_OK) { o->ex = EX_FAILED; snprintf(o->ex_err, sizeof o->ex_err, "%s", bbf_status_name(rc)); return rc; }
    o->ex_tr = tracker_start(o, "Account export", &o->ex_jh);
    tracker_stage(o->ex_tr, 0.05, "requested");
    return BBF_OK;
}
char *bb_online_export_json(bb_online *o, bbf_error *err) {
    static const char *const st[] = { "idle", "requested", "running", "downloading", "verified", "failed", "cancelled" };
    char *out, p[2300];
    if (!o) { bbf_err(err, BBF_E_ARG, "app", "no online service"); return NULL; }
    bb_online_pump(o);
    esc(p, sizeof p, o->ex_path);
    out = (char *)bbf_alloc(2600);
    if (!out) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    snprintf(out, 2600, "{\"state\":\"%s\",\"job_id\":\"%s\",\"path\":%s,\"sha256\":\"%s\",\"size\":%llu,\"error\":\"%s\"}", st[o->ex], o->ex_job, p,
             o->ex_sha, (unsigned long long)o->ex_size, o->ex_err);
    return out;
}
static void ex_poll_job(bb_online *o) {
    char path[80];
    snprintf(path, sizeof path, "/jobs/%s", o->ex_job);
    if (submit(o, o->api, T_JOB, BBF_API_GET, BBF_API_AUTH_BEARER, path, NULL, NULL, NULL, NULL, NULL) != BBF_OK) o->ex_poll_at = bbf_now() + 1;
}
static void on_export(bb_online *o, int tag, const bbf_api_response *rs) {
    bj_doc *d;
    const bj_val *root;
    if (o->ex == EX_CANCELLED || o->ex == EX_FAILED) return;
    if (rs->status != BBF_OK && !(tag == T_INTENT && rs->http_status == 409)) {
        if (tag == T_DOWNLOAD && o->ex_part[0]) bbf_remove(o->ex_part);   /* nothing unverified is kept */
        ex_finish(o, EX_FAILED, rs->status, rs->status == BBF_E_VERIFY ? "download failed verification (discarded)"
                                                                       : (rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status)));
        return;
    }
    if (tag == T_DOWNLOAD) {
        if (rs->transferred != o->ex_size || strcmp(rs->sha256, o->ex_sha) != 0) {
            bbf_remove(o->ex_part);
            ex_finish(o, EX_FAILED, BBF_E_VERIFY, "size or digest mismatch (discarded)");
            return;
        }
        bbf_mkdirs(o->h.exports_dir);
        /* the name is unique per export job; an existing file is never replaced */
        if (bbf_path_join(o->ex_path, sizeof o->ex_path, o->h.exports_dir, o->ex_name) != BBF_OK ||
            bbf_rename_noreplace(o->ex_part, o->ex_path) != BBF_OK) {
            bbf_remove(o->ex_part);
            o->ex_path[0] = 0;
            ex_finish(o, EX_FAILED, BBF_E_IO, "could not place the verified export");
            return;
        }
        ex_finish(o, EX_VERIFIED, BBF_OK, "export downloaded and verified");
        return;
    }
    d = bj_parse(rs->body, rs->body_len, 32, NULL);
    root = d ? bj_root(d) : NULL;
    if (tag == T_EXPORT || tag == T_JOB) {
        const char *id = root ? bj_str(bj_get(root, "id")) : NULL, *state = root ? bj_str(bj_get(root, "state")) : NULL;
        if (!id || !state) { bj_free(d); ex_finish(o, EX_FAILED, BBF_E_FORMAT, "unexpected job document"); return; }
        snprintf(o->ex_job, sizeof o->ex_job, "%s", id);
        if (!strcmp(state, "succeeded")) {
            char path[120], key[48];
            snprintf(path, sizeof path, "/account/export/%s/download-intents", o->ex_job);
            new_key(key, "intent:");
            o->ex = EX_DOWNLOADING;   /* no further job polls: exactly one intent and one download per export */
            if (submit(o, o->api, T_INTENT, BBF_API_POST, BBF_API_AUTH_BEARER, path, NULL, NULL, key, NULL, NULL) != BBF_OK)
                ex_finish(o, EX_FAILED, BBF_E_IO, "could not request the download");
        } else if (!strcmp(state, "failed") || !strcmp(state, "cancelled")) {
            ex_finish(o, !strcmp(state, "failed") ? EX_FAILED : EX_CANCELLED, BBF_E_STATE, state);
        } else {
            o->ex = EX_RUNNING;
            tracker_stage(o->ex_tr, 0.3, "server is preparing the export");
            o->ex_poll_at = bbf_now() + (rs->retry_after_s > 0 ? (double)rs->retry_after_s : 0.5);
        }
        bj_free(d);
        return;
    }
    if (tag == T_INTENT) {
        const bj_val *dl = root ? bj_get(root, "download") : NULL;
        const char *sha = root ? bj_str(bj_get(root, "sha256")) : NULL, *url = dl ? bj_str(bj_get(dl, "url")) : NULL;
        const char *name = root ? bj_str(bj_get(root, "display_name")) : NULL;
        int64_t size = -1;
        if (rs->http_status == 409) {   /* object_not_ready: honour Retry-After, then poll the job again */
            o->ex = EX_RUNNING;
            o->ex_poll_at = bbf_now() + (rs->retry_after_s > 0 ? (double)rs->retry_after_s : 1.0);
            bj_free(d);
            return;
        }
        if (!sha || !url || !root || !bj_int(bj_get(root, "size"), &size) || size < 0) {
            bj_free(d);
            ex_finish(o, EX_FAILED, BBF_E_FORMAT, "unexpected download intent");
            return;
        }
        snprintf(o->ex_sha, sizeof o->ex_sha, "%s", sha);
        o->ex_size = (uint64_t)size;
        snprintf(o->ex_name, sizeof o->ex_name, "blueberry-account-export-%.8s.json", o->ex_job);
        (void)name;   /* the server's display name is informative; the local name is ours (no path from the wire) */
        {
            const char *hdrs[32];
            char hb[16][1200];
            int nh = 0;
            const bj_val *hv = dl ? bj_get(dl, "headers") : NULL, *h;
            bbf_api_request rq;
            uint64_t id = 0;
            char fname[80];
            for (h = hv ? hv->child : NULL; h && nh < 16; h = h->next) {
                if (!bj_str(h)) continue;
                snprintf(hb[nh], sizeof hb[nh], "%s: %s", h->key, bj_str(h));
                hdrs[nh] = hb[nh];
                nh++;
            }
            bbf_mkdirs(o->h.staging_dir);
            snprintf(fname, sizeof fname, "export-%s.part", o->ex_job);
            bbf_path_join(o->ex_part, sizeof o->ex_part, o->h.staging_dir, fname);
            bbf_remove(o->ex_part);
            BBF_STRUCT_INIT_HEADER(rq, bbf_api_request, BBF_API_CLIENT_ABI);
            rq.method = BBF_API_GET;
            rq.mode = BBF_API_MODE_DOWNLOAD;
            rq.auth = BBF_API_AUTH_NONE;
            rq.transfer_url = url;
            rq.transfer_headers = nh ? hdrs : NULL;
            rq.transfer_header_count = nh;
            rq.local_path = o->ex_part;
            rq.expected_sha256 = o->ex_sha;
            rq.expected_size = o->ex_size;
            rq.max_bytes = EXPORT_MAX_BYTES;
            if (bbf_api_submit(o->api, &rq, &id, NULL) != BBF_OK || !req_add(o, id, T_DOWNLOAD)) {
                bj_free(d);
                ex_finish(o, EX_FAILED, BBF_E_FORBIDDEN, "download refused by the transfer policy");
                return;
            }
            o->ex = EX_DOWNLOADING;
            tracker_stage(o->ex_tr, 0.7, "downloading and verifying");
        }
        bj_free(d);
    }
}

/* ------------------------------------------------------------------ account responses */
/* PH03-W06-I03 (QA02 AC-2): the open workspace records the advertised blueberry.domain version of its server on every
 * capabilities answer (connect and every reconnect) and before linking. PLAN-03 (bb_plan_emit_check) and storage's link
 * gate read it: plan settings (domain.v1 x-since 1.2.0) are emitted only to a server that advertises >= 1.2.0. The key
 * equals BB_PLAN_DOMAIN_VERSION_KEY (src/ui/bb_plan.h) and BB_STG_DOMAIN_VERSION_KEY (src/storage/bb_stg_batch.h). */
/* BB-SYNC-I01 (ADMISSION04 A-D2): the I03 setting is replaced by the canonical boundary's capability evidence. Every real
 * capabilities answer of `origin` is recorded for the open workspace, bound to the session's account and tenant once
 * known (sign-in: /me binds it), and every failed read, sign-out, workspace close and workspace switch invalidates it.
 * Storage trusts it only for the handle that recorded it in this session (a restart, a re-open or another workspace
 * starts unknown: version-gated ops stay held until the next real read). */
static void cap_record(bb_online *o, bbf_store *ws) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!ws || !o->caps_read || !o->origin[0]) return;
    if (bb_sync_capability_record(ws, o->origin, o->domain_ver, o->acct == BBF_ACCT_SIGNED_IN ? o->account_id : NULL,
                                  o->acct == BBF_ACCT_SIGNED_IN ? o->tenant_id : NULL, &e) != BBF_OK)
        bbf_log(BBF_LOG_WARN, "online", "capability evidence not recorded: %s", e.message);
}
static void cap_invalidate(bb_online *o, bbf_store *ws, const char *why) {
    (void)o;
    if (ws) (void)bb_sync_capability_invalidate(ws, why, NULL);
}
static bbf_store *cur_ws(bb_online *o) {
    bbf_scope sc;
    return o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
}
static void record_domain_version(bb_online *o) { cap_record(o, cur_ws(o)); }

static void parse_version(bb_online *o, const bbf_api_response *rs) {
    bj_doc *d = bj_parse(rs->body, rs->body_len, 32, NULL);
    const bj_val *sch = d ? bj_get(bj_root(d), "schemas") : NULL;
    const char *dv = sch ? bj_str(bj_get(sch, "blueberry.domain")) : NULL;
    o->domain_ver[0] = 0;   /* absent or unusable: unknown (the boundary fails closed) */
    if (dv && strlen(dv) < sizeof o->domain_ver) snprintf(o->domain_ver, sizeof o->domain_ver, "%s", dv);
    o->caps_read = d != NULL;
    bj_free(d);
}

/* T_RCAPS (sync round), T_LCAPS (before the link PUT), T_WCAPS (workspace opened): the same answer handling */
static int link_put(bb_online *o, bbf_error *err);
static void on_refresh_caps(bb_online *o, int tag, const bbf_api_response *rs) {
    bbf_store *ws = cur_ws(o);
    int ok = rs->status == BBF_OK && rs->http_status == 200;
    o->caps_refreshes++;
    if (ok) parse_version(o, rs);
    if (ok && o->caps_read) cap_record(o, ws);
    else {
        o->caps_failures++;
        o->caps_read = 0;
        o->domain_ver[0] = 0;
        cap_invalidate(o, ws, "capabilities_failed");
    }
    if (tag == T_RCAPS && o->sr == SR_CAPS) { o->sr = SR_PUSH; sr_set_stage(o, "uploading changes"); }
    if (tag == T_LCAPS) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (!ok || !o->caps_read) seterr(o, "link: capabilities_unavailable (the workspace stays local)");
        else if (link_put(o, &e) != BBF_OK) seterr(o, "link: %s", e.message);
    }
}

static void parse_caps(bb_online *o, const bbf_api_response *rs) {
    bj_doc *d = bj_parse(rs->body, rs->body_len, 32, NULL);
    const bj_val *so = d ? bj_get(bj_root(d), "storage_origins") : NULL, *it;
    const bj_val *sch = d ? bj_get(bj_root(d), "schemas") : NULL;
    const char *dv = sch ? bj_str(bj_get(sch, "blueberry.domain")) : NULL;
    o->nstorage = 0;
    for (it = so ? so->child : NULL; it && o->nstorage < 8; it = it->next)
        if (bj_str(it) && strlen(bj_str(it)) < sizeof o->storage[0]) snprintf(o->storage[o->nstorage++], sizeof o->storage[0], "%s", bj_str(it));
    o->domain_ver[0] = 0;   /* absent or unusable: unknown (the plan gates fail closed) */
    if (dv && strlen(dv) < sizeof o->domain_ver) snprintf(o->domain_ver, sizeof o->domain_ver, "%s", dv);
    o->caps_read = d != NULL;
    bj_free(d);
    record_domain_version(o);   /* unbound until /me confirms the account and tenant of this origin */
}

static void on_caps(bb_online *o, const bbf_api_response *rs) {
    bbf_error e;
    char *body = o->pending_login;
    int kind = o->pending_kind, rc;
    o->pending_login = NULL;
    memset(&e, 0, sizeof e);
    if (rs->status != BBF_OK || rs->http_status != 200) {
        seterr(o, "%s", rs->http_status ? (rs->problem_code[0] ? rs->problem_code : "server_error") : "offline");
        o->caps_read = 0;
        o->domain_ver[0] = 0;
        cap_invalidate(o, cur_ws(o), "capabilities_failed");   /* BB-SYNC-I01: never keep an earlier answer */
        if (kind == T_LOGIN) o->acct = BBF_ACCT_ERROR;
        if (body) { wipe(body); bbf_free(body); }
        return;
    }
    parse_caps(o, rs);
    if (!o->api && (rc = new_client(o, 1, &o->api, &e)) != BBF_OK) {
        seterr(o, "%s", bbf_status_name(rc));
        if (kind == T_LOGIN) o->acct = BBF_ACCT_ERROR;
        if (body) { wipe(body); bbf_free(body); }
        return;
    }
    if (kind == T_LOGIN)
        rc = submit(o, o->api, T_LOGIN, BBF_API_POST, BBF_API_AUTH_LOGIN, "/auth/login", NULL, body, NULL, NULL, &e);
    else {
        char key[48];
        if (kind == T_VERIFY)   /* OD-10: /auth/verify-email (single-use token; no Idempotency-Key in the contract) */
            rc = submit(o, o->api, T_VERIFY, BBF_API_POST, BBF_API_AUTH_NONE, "/auth/verify-email", NULL, body, NULL, NULL, &e);
        else {
            new_key(key, kind == T_REGISTER ? "register:" : "recovery:");
            rc = submit(o, o->api, kind, BBF_API_POST, BBF_API_AUTH_NONE, kind == T_REGISTER ? "/auth/register" : "/auth/recovery/start", NULL,
                        body, key, NULL, &e);
        }
    }
    if (body) { wipe(body); bbf_free(body); }   /* the password never outlives the submit (bbf_api copied the body) */
    if (rc != BBF_OK) { seterr(o, "%s", bbf_status_name(rc)); if (kind == T_LOGIN) o->acct = BBF_ACCT_ERROR; }
}

/* PH03-W02-I02 P-01: the open linked workspace's authority = the /me membership role of ITS tenant, bound to this
 * account (storage refuses another account); no membership for that tenant clears it (fail closed). */
static void refresh_authority(bb_online *o) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    bbf_error e;
    char *st;
    bj_doc *d;
    const char *ten, *link;
    int i;
    if (!ws || !o->account_id[0]) return;
    memset(&e, 0, sizeof e);
    st = bbf_sync_state_json(ws, &e);
    d = st ? bj_parse(st, strlen(st), 8, NULL) : NULL;
    ten = d ? bj_str(bj_get(bj_root(d), "tenant_id")) : NULL;
    link = d ? bj_str(bj_get(bj_root(d), "link_state")) : NULL;
    if (ten && link && (!strcmp(link, "linked") || !strcmp(link, "paused"))) {
        const char *role = NULL;
        for (i = 0; i < o->nmem; i++) if (!strcmp(o->mem[i].tenant_id, ten)) role = o->mem[i].role;
        (void)bb_store_set_authority(ws, role, 1, o->account_id, 0, &e);   /* refused for another account: stays unknown */
    }
    bj_free(d);
    bbf_free(st);
}

static void on_me(bb_online *o, const bbf_api_response *rs) {
    bj_doc *d;
    const bj_val *acc, *ten, *mem, *it;
    if (rs->status != BBF_OK || rs->http_status != 200) {
        seterr(o, "me: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
        o->acct = rs->http_status == 401 ? BBF_ACCT_EXPIRED : BBF_ACCT_ERROR;
        return;
    }
    d = bj_parse(rs->body, rs->body_len, 32, NULL);
    acc = d ? bj_get(bj_root(d), "account") : NULL;
    ten = d ? bj_get(bj_root(d), "tenants") : NULL;
    mem = d ? bj_get(bj_root(d), "memberships") : NULL;
    if (!acc || !bj_str(bj_get(acc, "id"))) { bj_free(d); o->acct = BBF_ACCT_ERROR; seterr(o, "me: unexpected document"); return; }
    snprintf(o->account_id, sizeof o->account_id, "%s", bj_str(bj_get(acc, "id")));
    if (bj_str(bj_get(acc, "email"))) snprintf(o->email, sizeof o->email, "%s", bj_str(bj_get(acc, "email")));
    if (bj_str(bj_get(acc, "display_name"))) snprintf(o->display_name, sizeof o->display_name, "%s", bj_str(bj_get(acc, "display_name")));
    o->tenant_id[0] = 0;
    /* the tenant this device links to: the account's own (owner membership), else the first */
    for (it = mem ? mem->child : NULL; it && !o->tenant_id[0]; it = it->next)
        if (bj_str(bj_get(it, "role")) && !strcmp(bj_str(bj_get(it, "role")), "owner") && bj_str(bj_get(it, "tenant_id")))
            snprintf(o->tenant_id, sizeof o->tenant_id, "%s", bj_str(bj_get(it, "tenant_id")));
    if (!o->tenant_id[0] && ten && ten->child && bj_str(bj_get(ten->child, "id")))
        snprintf(o->tenant_id, sizeof o->tenant_id, "%s", bj_str(bj_get(ten->child, "id")));
    o->nmem = 0;
    for (it = mem ? mem->child : NULL; it && o->nmem < 8; it = it->next)
        if (bj_str(bj_get(it, "role")) && bj_str(bj_get(it, "tenant_id"))) {
            snprintf(o->mem[o->nmem].tenant_id, sizeof o->mem[0].tenant_id, "%s", bj_str(bj_get(it, "tenant_id")));
            snprintf(o->mem[o->nmem].role, sizeof o->mem[0].role, "%s", bj_str(bj_get(it, "role")));
            o->nmem++;
        }
    bj_free(d);
    o->acct = BBF_ACCT_SIGNED_IN;
    refresh_authority(o);
    record_domain_version(o);   /* BB-SYNC-I01: the evidence of this origin is now bound to the authenticated identity */
}

static void on_link(bb_online *o, const bbf_api_response *rs) {
    bbf_scope sc;
    bbf_store *ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!ws) return;
    if (rs->status != BBF_OK || (rs->http_status != 200 && rs->http_status != 201)) {
        seterr(o, "link: %s", rs->problem_code[0] ? rs->problem_code : bbf_status_name(rs->status));
        return;
    }
    /* BB-SYNC-I01: the evidence was re-read just before the PUT (T_LCAPS) and is bound to this account/tenant; storage's
     * link check decides on it (version-gated members refuse the link when it is not compatible) */
    if (bbf_sync_link(ws, o->account_id, o->tenant_id, o->device_id, &e) != BBF_OK) { seterr(o, "link: %s", e.message); return; }
    refresh_authority(o);   /* PH03-W02-I02 P-01: the exact membership role replaces the link-derived one */
    if (o->h.settings) {
        char key[64];
        snprintf(key, sizeof key, "sync.ws.%s", sc.workspace_id);
        bbf_settings_set(o->h.settings, key, o->account_id, NULL);   /* index for the workspace list (kind online) */
    }
}

/* ------------------------------------------------------------------ pump */
int bb_online_pump(bb_online *o) {
    bbf_api_event ev[16];
    int n, i, total = 0, round;
    if (!o) return 0;
    /* a Job Center cancel is honoured BEFORE queued results are applied: an in-flight batch then has an unknown outcome
     * (it may have reached the server) and is settled only by /sync/reconcile in a later round */
    if (o->sr && tracker_cancelled(o->sr_job)) sr_abort(o, BBF_CANCELLED, "cancelled (unsent changes stay queued)");
    for (round = 0; round < 2; round++) {
        bbf_api *clients[2];
        int c;
        clients[0] = o->caps;
        clients[1] = o->api;
        for (c = 0; c < 2; c++) {
            if (!clients[c]) continue;
            for (i = 0; i < 16; i++) BBF_STRUCT_INIT_HEADER(ev[i], bbf_api_event, BBF_API_CLIENT_ABI);
            n = bbf_api_poll(clients[c], ev, 16);
            for (i = 0; i < n; i++) {
                req *r = req_find(o, ev[i].request_id);
                int tag;
                req copy;
                total++;
                if (!r) { ag_route(o, &ev[i]); continue; }   /* request-id routing: Agent events never reach sync */
                if (ev[i].kind == BBF_API_EV_SSE || ev[i].kind == BBF_API_EV_SSE_OPEN || ev[i].kind == BBF_API_EV_SSE_GAP) {
                    on_sse_event(o, &ev[i]);
                    continue;
                }
                if (ev[i].kind != BBF_API_EV_DONE) continue;
                tag = r->tag;
                copy = *r;
                r->id = 0;
                switch (tag) {
                case T_CAPS:
                    on_caps(o, &ev[i].response);
                    break;
                case T_LOGIN:
                    if (ev[i].response.status == BBF_OK && ev[i].response.http_status == 200) {
                        if (submit(o, o->api, T_ME, BBF_API_GET, BBF_API_AUTH_BEARER, "/me", NULL, NULL, NULL, NULL, NULL) != BBF_OK)
                            o->acct = BBF_ACCT_ERROR;
                    } else {
                        seterr(o, "%s", ev[i].response.problem_code[0] ? ev[i].response.problem_code : (ev[i].response.http_status ? "server_error" : "offline"));
                        o->acct = BBF_ACCT_ERROR;
                    }
                    break;
                case T_ME: on_me(o, &ev[i].response); break;
                case T_REGISTER:
                case T_RECOVER:
                case T_VERIFY:
                    if (ev[i].response.status != BBF_OK) seterr(o, "%s", ev[i].response.problem_code[0] ? ev[i].response.problem_code : bbf_status_name(ev[i].response.status));
                    else o->last_error[0] = 0;
                    {   /* PH03-INT02 R2: the answer is recorded truthfully (2xx accepted, anything else refused) */
                        int ok = ev[i].response.status == BBF_OK && ev[i].response.http_status >= 200 && ev[i].response.http_status < 300;
                        if (!ok && !o->last_error[0]) seterr(o, "http_%d", ev[i].response.http_status);
                        if (copy.tag == T_VERIFY) o->verify_state = ok ? 2 : 3;
                        else o->public_state = ok ? 2 : 3;
                    }
                    if (o->acct != BBF_ACCT_SIGNED_IN && o->acct != BBF_ACCT_SIGNING_IN && !req_busy(o, T_NONE)) {
                        bbf_api_free(o->api);   /* a public call held network access only while it ran */
                        o->api = NULL;
                        ag_fail_all(o, "signed_out");
                    }
                    break;
                case T_LOGOUT: break;
                case T_LINK: on_link(o, &ev[i].response); break;
                case T_RCAPS: case T_LCAPS: case T_WCAPS: on_refresh_caps(o, tag, &ev[i].response); break;
                case T_PUSH: on_push(o, &copy, &ev[i].response); break;
                case T_RECON: on_recon(o, &copy, &ev[i].response); break;
                case T_PULL: on_pull(o, &ev[i].response); break;
                case T_SNAP: on_snap(o, &ev[i].response); break;
                case T_HEAD: on_head(o, &copy, &ev[i].response); break;
                case T_SSE: if (ev[i].request_id == o->sse_id) on_sse_done(o, &ev[i].response); break;
                case T_EXPORT: case T_JOB: case T_INTENT: case T_DOWNLOAD: on_export(o, tag, &ev[i].response); break;
                default: break;
                }
            }
        }
        /* the capabilities client is done once its request finished */
        if (o->caps && !req_busy(o, T_CAPS)) { bbf_api_free(o->caps); o->caps = NULL; }
    }
    if (o->sr) {
        if (tracker_cancelled(o->sr_job)) sr_abort(o, BBF_CANCELLED, "cancelled (unsent changes stay queued)");
        else sr_step(o);
    }
    if (o->ex == EX_RUNNING && !req_busy(o, T_JOB) && bbf_now() >= o->ex_poll_at) ex_poll_job(o);
    if (o->ex && o->ex < EX_VERIFIED && tracker_cancelled(o->ex_tr)) {
        int i2;
        for (i2 = 0; i2 < MAX_REQ; i2++)
            if (o->reqs[i2].id && o->reqs[i2].tag >= T_EXPORT && o->api) { bbf_api_cancel(o->api, o->reqs[i2].id); o->reqs[i2].id = 0; }
        if (o->ex_part[0]) bbf_remove(o->ex_part);
        ex_finish(o, EX_CANCELLED, BBF_CANCELLED, "cancelled");
    }
    stream_tick(o);
    return total;
}

int bb_online_wait_idle(bb_online *o, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    for (;;) {
        int busy, i;
        bb_online_pump(o);
        busy = o->sr != SR_IDLE || o->caps != NULL || (o->ex && o->ex < EX_VERIFIED);
        for (i = 0; i < MAX_REQ && !busy; i++) if (o->reqs[i].id && o->reqs[i].tag != T_SSE) busy = 1;
        if (o->stream_pull_due) busy = 1;
        if (!busy) return 1;
        if (bbf_now() > until) return 0;
        bbf_sleep_ms(10);
    }
}

void bb_online_workspace_closing(bb_online *o) {
    if (!o) return;
    bb_online_stream_stop(o);
    if (o->sr) sr_abort(o, BBF_CANCELLED, "workspace closed (unsent changes stay queued)");
    cap_invalidate(o, cur_ws(o), "workspace_closed");   /* BB-SYNC-I01: a switch never carries evidence across workspaces */
    o->last_sync[0] = 0;
    o->sr_err = BBF_OK;
}

/* BB-SYNC-I01: a newly opened (switched-to) workspace has no evidence of its own; when signed in, re-read the server's
 * capabilities for it now (the answer binds it to this origin and the signed-in account/tenant) */
void bb_online_workspace_opened(bb_online *o) {
    if (!o || o->acct != BBF_ACCT_SIGNED_IN || !o->api || req_busy(o, T_WCAPS)) return;
    (void)submit(o, o->api, T_WCAPS, BBF_API_GET, BBF_API_AUTH_NONE, "/capabilities", NULL, NULL, NULL, NULL, NULL);
}

/* ------------------------------------------------------------------ PH03-INT02 R2 / OD-10: truthful online status */
char *bb_online_status_json(bb_online *o, bbf_error *err) {
    static const char *const acct[] = { "unavailable", "signed_out", "signing_in", "signed_in", "expired", "error" };
    static const char *const pub[] = { "none", "sent", "accepted", "refused" };
    char org[256], eo[600], le[400], *st = NULL, *ex = NULL, *sy = NULL, *out;
    int src, a, linked = 0, open = 0, other = 0;
    size_t n;
    bbf_scope sc;
    bbf_store *ws;
    if (!o) { bbf_err(err, BBF_E_ARG, "app", "no online service"); return NULL; }
    bb_online_pump(o);
    src = origin_source(o, org, sizeof org);
    esc(eo, sizeof eo, org);
    esc(le, sizeof le, o->last_error);
    a = o->acct >= 0 && o->acct <= 5 ? o->acct : 0;
    ws = o->h.workspace ? o->h.workspace(o->h.app, &sc) : NULL;
    if (ws) {
        char *ss = bbf_sync_state_json(ws, NULL);
        open = 1;
        linked = ss && strstr(ss, "\"link_state\":\"local\"") == NULL;
        other = linked && (!o->account_id[0] || bbf_sync_account_check(ws, o->account_id, NULL) != BBF_OK);
        bbf_free(ss);
    }
    st = bb_online_stream_json(o, NULL);
    ex = bb_online_export_json(o, NULL);
    sy = ws ? bb_online_sync_json(o, NULL) : NULL;
    n = strlen(eo) + strlen(le) + (st ? strlen(st) : 4) + (ex ? strlen(ex) : 4) + (sy ? strlen(sy) : 4) + 600;
    out = (char *)bbf_alloc(n);
    if (!out) { bbf_free(st); bbf_free(ex); bbf_free(sy); bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    snprintf(out, n, "{\"server\":{\"origin\":%s,\"source\":\"%s\",\"configured\":%s},\"account\":{\"state\":\"%s\",\"last_error\":%s,"
                     "\"request\":\"%s\",\"verify\":\"%s\",\"network\":%s},\"workspace\":{\"open\":%s,\"linked\":%s,\"other_account\":%s,"
                     "\"linking\":%s,\"sync\":%s},\"live\":%s,\"export\":%s}",
             eo, src == 1 ? "setting" : src == 2 ? "build" : "none", org[0] ? "true" : "false", acct[a], le, pub[o->public_state & 3],
             pub[o->verify_state & 3], (o->api || o->caps) ? "true" : "false", open ? "true" : "false", linked ? "true" : "false",
             other ? "true" : "false", req_busy(o, T_LINK) ? "true" : "false", sy ? sy : "null", st ? st : "null", ex ? ex : "null");
    bbf_free(st); bbf_free(ex); bbf_free(sy);
    return out;
}
