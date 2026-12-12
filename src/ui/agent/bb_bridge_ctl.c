/* Agent Capability Bridge — operational controller (see bb_bridge_ctl.h). Owner: PH04-AB-M1 R5. Portable C99. */
#include "bb_bridge_ctl.h"
#include "bbf_json.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BRC_MAX 48
enum { K_ACK = 1, K_OUTCOME = 2, K_GET = 3 };

typedef struct brc_entry {
    int used;
    char id[37];
    bb_br_request req;
    int have_req;
    int local_ui;              /* not recorded: BB_BRC_REFUSED / BB_BRC_WAITING (0: recorded in the ledger) */
    char local_reason[48];
    int inflight;              /* K_* in flight */
    int uncertain;             /* an outcome report's delivery is uncertain: read the server record before resending */
    int conflict, gone;        /* 409 contradicting record / 404: reporting stops */
    double next_at, backoff;
} brc_entry;

struct bb_brc {
    bb_brc_env env;
    unsigned gen;
    int bound;                 /* identity + store present */
    char acc[37], dev[37], ws[37], brand[37];
    struct bbf_store *st;
    bb_br_store ls;
    bb_br_catalogue cat;
    /* PH04-AB-M1-R01 R4 (QA-M1-F05): the catalogue digest this desktop advertised (EXECUTION_PROTOCOL §12.4) and the
     * account / device it was advertised under. Kept across rebinds of the same account + device, persisted in the open
     * workspace (agent.la.adv/<account>/<device>) and restored from it after a restart / reopen. Unknown (""): the gate
     * refuses with catalogue_unverified until a send establishes it again — never skipped. */
    char advertised[65], adv_acc[37], adv_dev[37];
    brc_entry e[BRC_MAX];
    bb_brc_stats stats;
    /* PH04-AB-M1-R01 (QA-M1-F02): the model whose raw requests / context provider reference this controller. Set when
     * the controller first uses a model, cleared by the model itself when it is freed (model_gone), released by
     * bb_brc_free / a switch to another model. Never dangling in either teardown order. */
    bb_agent *m;
};

/* ------------------------------------------------------------------ helpers */
static double mono(bb_brc *c) { return c->env.mono ? c->env.mono(c->env.user) : bbf_now(); }
static int64_t now_ms(bb_brc *c) { return c->env.now_ms ? c->env.now_ms(c->env.user) : bbf_unix_ms(); }

static void entry_clear(brc_entry *x) {
    if (x->have_req) bb_br_request_free(&x->req);
    memset(x, 0, sizeof *x);
}
static brc_entry *find(bb_brc *c, const char *id) {
    int i;
    for (i = 0; i < BRC_MAX; i++) if (c->e[i].used && !strcmp(c->e[i].id, id)) return &c->e[i];
    return NULL;
}
static brc_entry *alloc_entry(bb_brc *c, const char *id) {
    int i, victim = -1;
    for (i = 0; i < BRC_MAX; i++) if (!c->e[i].used) { victim = i; break; }
    if (victim < 0) {   /* drop the oldest entry with nothing in flight (its ledger row, if any, stays durable) */
        for (i = 0; i < BRC_MAX; i++) if (!c->e[i].inflight) { victim = i; break; }
        if (victim < 0) return NULL;
        entry_clear(&c->e[victim]);
    }
    c->e[victim].used = 1;
    bbf_strlcpy(c->e[victim].id, id, sizeof c->e[victim].id);
    return &c->e[victim];
}

static int navigation_route_ok(void *u, const char *route) {
    bb_brc *c = (bb_brc *)u;
    return c->env.route_available ? c->env.route_available(c->env.user, route) : 0;
}

static void build_catalogue(bb_brc *c) {
    bb_br_catalogue_in in;
    memset(&in, 0, sizeof in);
    in.user = c->env.user;
    in.navigation_ready = c->env.navigate != NULL && c->env.route_available != NULL;
    in.cap_state = c->env.cap_state;
    in.engine_gate_open = 0;   /* M1: CR-002 / N-12 not accepted — no engine op is ever offered */
    bb_br_catalogue_build(&in, &c->cat);
}

static void local_ctx(bb_brc *c, bb_br_local_ctx *x) {
    memset(x, 0, sizeof *x);
    bbf_strlcpy(x->account_id, c->acc, sizeof x->account_id);
    bbf_strlcpy(x->device_id, c->dev, sizeof x->device_id);
    bbf_strlcpy(x->workspace_id, c->ws, sizeof x->workspace_id);
    bbf_strlcpy(x->brand_id, c->brand, sizeof x->brand_id);
    build_catalogue(c);
    x->catalogue = &c->cat;
    x->advertised_digest = c->advertised;
    x->now_unix_ms = now_ms(c);
    x->user = c;
    x->route_available = navigation_route_ok;
}

/* ------------------------------------------------------------------ model ownership (QA-M1-F02) */
static void model_gone(void *u, bb_agent *a) {
    bb_brc *c = (bb_brc *)u;
    if (c->m == a) c->m = NULL;
}
/* the controller now works with m; a request still observed on a previous model (still alive: a freed model has
 * already told us) ends for us as "outcome unknown" (read back before any resend), never cancelled remotely */
static void attach(bb_brc *c, bb_agent *m) {
    if (!m || c->m == m) return;
    if (c->m) bb_agent_raw_release(c->m, c, 1);
    c->m = m;
    bb_agent_raw_owner(m, c, model_gone);
}

/* ------------------------------------------------------------------ advertised catalogue identity (R4) */
static int hex64(const char *v) {
    int i;
    if (!v || strlen(v) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((v[i] >= '0' && v[i] <= '9') || (v[i] >= 'a' && v[i] <= 'f'))) return 0;
    return 1;
}
static void adv_key(const bb_brc *c, char *k, size_t cap) { snprintf(k, cap, "agent.la.adv/%s/%s", c->acc, c->dev); }
/* durable copy in the open workspace for the bound account + device (best effort: a failed write leaves the memory
 * value, and a later restart without it refuses truthfully rather than skipping the comparison) */
static void adv_persist(bb_brc *c) {
    char k[128];
    if (!c->bound || !c->advertised[0] || strcmp(c->adv_acc, c->acc) || strcmp(c->adv_dev, c->dev) || !c->ls.set) return;
    adv_key(c, k, sizeof k);
    c->ls.set(c->ls.user, k, c->advertised);
}
static void adv_restore(bb_brc *c) {
    char k[128], *v;
    if (!c->bound || c->advertised[0] || !c->ls.get) return;
    adv_key(c, k, sizeof k);
    v = c->ls.get(c->ls.user, k);
    if (v && hex64(v)) {
        bbf_strlcpy(c->advertised, v, sizeof c->advertised);
        bbf_strlcpy(c->adv_acc, c->acc, sizeof c->adv_acc);
        bbf_strlcpy(c->adv_dev, c->dev, sizeof c->adv_dev);
    }
    free(v);
}

/* ------------------------------------------------------------------ lifecycle */
bb_brc *bb_brc_new(const bb_brc_env *env) {
    bb_brc *c = (bb_brc *)calloc(1, sizeof *c);
    if (!c) return NULL;
    if (env) c->env = *env;
    build_catalogue(c);
    return c;
}

void bb_brc_free(bb_brc *c) {
    int i;
    if (!c) return;
    /* no callback of the model may reach this memory again: release (no notification) every raw request we still
     * observe and the context provider bound to us. The requests themselves stay with the model, which drains and
     * frees their responses; nothing is cancelled on the server (an outcome may still arrive there; the ledger row
     * stays unreported and is read back / re-sent by the next controller). */
    if (c->m) { bb_agent_raw_release(c->m, c, 0); c->m = NULL; }
    for (i = 0; i < BRC_MAX; i++) entry_clear(&c->e[i]);
    free(c);
}

const bb_brc_stats *bb_brc_stats_get(const bb_brc *c) { return &c->stats; }
const bb_br_catalogue *bb_brc_catalogue(bb_brc *c) { build_catalogue(c); return &c->cat; }

void bb_brc_attach(bb_brc *c, bb_agent *m) {
    if (!c || !m) return;
    attach(c, m);
    bb_agent_set_context_fn(m, bb_brc_context_json, c);
}

int bb_brc_context_json(void *ctl, char *out, size_t cap) {
    bb_brc *c = (bb_brc *)ctl;
    char acc[37] = "", dev[37] = "";
    const char *surface = c->env.surface ? c->env.surface(c->env.user) : "";
    if (!c->env.identity || !c->env.identity(c->env.user, acc, dev) || !dev[0]) return BBF_E_STATE;
    build_catalogue(c);
    if (bb_br_send_context_json(surface && surface[0] ? surface : NULL, &c->cat, dev, out, cap) != BBF_OK) return BBF_E_ARG;
    bbf_strlcpy(c->advertised, c->cat.digest, sizeof c->advertised);
    bbf_strlcpy(c->adv_acc, acc, sizeof c->adv_acc);
    bbf_strlcpy(c->adv_dev, dev, sizeof c->adv_dev);
    adv_persist(c);
    return BBF_OK;
}

/* ------------------------------------------------------------------ recovery on (re)binding */
static int probe_navigation(void *u, const bb_br_record *r) {
    (void)u;
    (void)r;
    return -1;   /* a router transition leaves no durable trace: an interrupted dispatch is effect_unknown (§12.2) */
}

static void rebind(bb_brc *c, int signed_in, const char *acc, const char *dev, struct bbf_store *st, const char *ws, const char *brand) {
    int i, n;
    char ids[BB_BR_LEDGER_MAX][37];
    for (i = 0; i < BRC_MAX; i++) entry_clear(&c->e[i]);
    c->gen++;
    bbf_strlcpy(c->acc, signed_in ? acc : "", sizeof c->acc);
    bbf_strlcpy(c->dev, signed_in ? dev : "", sizeof c->dev);
    bbf_strlcpy(c->ws, st ? ws : "", sizeof c->ws);
    bbf_strlcpy(c->brand, st ? brand : "", sizeof c->brand);
    c->st = st;
    /* R4: what was advertised stays known only for the same account + device (another identity never inherits it) */
    if (!signed_in || strcmp(c->adv_acc, c->acc) || strcmp(c->adv_dev, c->dev)) c->advertised[0] = c->adv_acc[0] = c->adv_dev[0] = 0;
    c->bound = signed_in && st && ws[0] && brand[0] && dev[0];
    if (!c->bound) return;
    bb_br_store_workspace(&c->ls, st);
    if (c->advertised[0]) adv_persist(c);   /* advertised before this workspace was bound: it binds requests for it too */
    else adv_restore(c);                    /* restart / reopen: the durable admitted value, else unknown (refused) */
    /* start-up / workspace-open recovery: decide interrupted dispatches without re-executing, then pick up every row
     * this account still owes the server an acknowledgement or an outcome for (reports for other accounts stay queued
     * in their rows and are never sent under this account: §12.5) */
    bb_br_ledger_reconcile(&c->ls, probe_navigation, c);
    n = bb_br_ledger_ids(&c->ls, ids, BB_BR_LEDGER_MAX);
    for (i = 0; i < n; i++) {   /* confirmed but never dispatched (B1 not reached): nothing ran; never resumed by itself */
        bb_br_record rec;
        if (bb_br_ledger_get(&c->ls, ids[i], &rec) == BBF_OK && rec.state == BB_BRL_PENDING && !strcmp(rec.account_id, c->acc))
            bb_br_ledger_set(&c->ls, ids[i], BB_BRL_CANCELLED, "interrupted_before_dispatch", NULL);
    }
    for (i = 0; i < n; i++) {
        bb_br_record rec;
        brc_entry *x;
        int owes;
        if (bb_br_ledger_get(&c->ls, ids[i], &rec) != BBF_OK) continue;
        if (strcmp(rec.account_id, c->acc) != 0 || strcmp(rec.device_id, c->dev) != 0) continue;
        owes = !rec.ack_reported || ((bb_br_lstate_terminal(rec.state) || rec.state == BB_BRL_EFFECT_UNKNOWN) && !rec.reported);
        if (!owes) continue;
        x = alloc_entry(c, rec.action_id);
        if (!x) break;
        c->stats.recovered++;
    }
}

/* ------------------------------------------------------------------ server requests */
static uint64_t mk_tag(bb_brc *c, int idx, int kind) { return ((uint64_t)c->gen << 16) | ((uint64_t)idx << 4) | (uint64_t)kind; }

static void backoff(brc_entry *x, double now) {
    x->backoff = x->backoff <= 0 ? 2.0 : x->backoff * 2.0;
    if (x->backoff > 60.0) x->backoff = 60.0;
    x->next_at = now + x->backoff;
}

static const char *json_state(const char *body, size_t n, char *out, size_t cap) {
    bj_doc *d;
    out[0] = 0;
    if (!body) return out;
    d = bj_parse(body, n, 16, NULL);
    if (d) {
        const char *s = bj_str(bj_get(bj_root(d), "state"));
        if (s) bbf_strlcpy(out, s, cap);
        bj_free(d);
    }
    return out;
}

static const char *report_state(bb_br_lstate s) {
    switch (s) {
        case BB_BRL_SUCCEEDED: return "succeeded";
        case BB_BRL_FAILED: return "failed";
        case BB_BRL_CANCELLED: return "cancelled";
        case BB_BRL_REFUSED: return "refused";
        case BB_BRL_TIMED_OUT: return "timed_out";
        case BB_BRL_EFFECT_UNKNOWN: return "effect_unknown";
        default: return "";
    }
}

static void on_reply(void *user, uint64_t tag, const bbf_api_response *rs) {
    bb_brc *c = (bb_brc *)user;
    unsigned gen = (unsigned)(tag >> 16);
    int idx = (int)((tag >> 4) & 0xFFF), kind = (int)(tag & 0xF);
    brc_entry *x;
    bb_br_record rec;
    double now = mono(c);
    char st[32];
    if (gen != c->gen || idx < 0 || idx >= BRC_MAX) return;   /* another account / workspace: its rows resend later */
    x = &c->e[idx];
    if (!x->used) return;
    x->inflight = 0;
    if (!c->bound || bb_br_ledger_get(&c->ls, x->id, &rec) != BBF_OK) return;
    if (!rs) {   /* dropped with the transport: unknown to us; an outcome is read back before any resend */
        if (kind == K_OUTCOME) { x->uncertain = 1; c->stats.uncertain++; }
        x->next_at = 0;
        return;
    }
    if (rs->status != BBF_OK && rs->http_status == 0) {   /* no HTTP answer (offline, timeout, reset) */
        if (kind == K_OUTCOME && !x->uncertain) {   /* read the record back first (a read, never a resend) */
            x->uncertain = 1;
            c->stats.uncertain++;
            x->next_at = 0;
            return;
        }
        backoff(x, now);
        return;
    }
    if (rs->http_status == 404) { x->gone = 1; return; }   /* not this account's action (no disclosure) */
    if (rs->http_status == 409 && kind != K_GET) { x->conflict = 1; c->stats.conflicts++; return; }
    if (rs->http_status < 200 || rs->http_status >= 300) { backoff(x, now); return; }
    x->backoff = 0;
    x->next_at = 0;
    json_state(rs->body, rs->body_len, st, sizeof st);
    if (kind == K_ACK) {
        c->stats.acks_accepted++;
        bb_br_ledger_mark(&c->ls, x->id, 1, rec.reported);
    } else if (kind == K_OUTCOME) {
        /* B5: the server accepted this outcome (its record now says so) — only then is the row marked reported */
        if (!strcmp(st, report_state(rec.state))) {
            c->stats.outcomes_accepted++;
            x->uncertain = 0;
            bb_br_ledger_mark(&c->ls, x->id, 1, 1);
        } else {
            x->conflict = 1;
            c->stats.conflicts++;
        }
    } else if (kind == K_GET) {
        c->stats.record_reads++;
        x->uncertain = 0;
        if (!strcmp(st, report_state(rec.state))) { bb_br_ledger_mark(&c->ls, x->id, 1, 1); return; }   /* it did arrive */
        if (!strcmp(st, "succeeded") || !strcmp(st, "failed") || !strcmp(st, "cancelled") || !strcmp(st, "timed_out") ||
                 !strcmp(st, "refused") || !strcmp(st, "expired_unexecuted")) { x->conflict = 1; c->stats.conflicts++; }
        /* otherwise (requested / acknowledged / delivery_uncertain / effect_unknown): it did not arrive; resend */
        if (strcmp(st, "requested") && strcmp(st, "delivery_uncertain") && !rec.ack_reported) bb_br_ledger_mark(&c->ls, x->id, 1, 0);
    }
}

static void send_due(bb_brc *c, bb_agent *m) {
    int i;
    double now = mono(c);
    if (!c->bound || !m || !bb_agent_transport_get(m)) return;
    attach(c, m);
    for (i = 0; i < BRC_MAX; i++) {
        brc_entry *x = &c->e[i];
        bb_br_record rec;
        char path[128], body[1024], key[96];
        int rc;
        if (!x->used || x->local_ui || x->inflight || x->conflict || x->gone || now < x->next_at) continue;
        if (bb_br_ledger_get(&c->ls, x->id, &rec) != BBF_OK) continue;
        if (x->uncertain) {
            snprintf(path, sizeof path, "/agent/local-actions/%s", x->id);
            rc = bb_agent_raw(m, BBF_API_GET, path, NULL, NULL, on_reply, c, mk_tag(c, i, K_GET));
            if (rc == BBF_OK) x->inflight = K_GET; else backoff(x, now);
            continue;
        }
        if ((bb_br_lstate_terminal(rec.state) || rec.state == BB_BRL_EFFECT_UNKNOWN) && !rec.reported) {
            if (bb_br_record_outcome_body(&rec, body, sizeof body) != BBF_OK) continue;
            snprintf(path, sizeof path, "/agent/local-actions/%s/outcome", x->id);
            snprintf(key, sizeof key, "la.%s.%d.%s", x->id, rec.attempt < 1 ? 1 : rec.attempt, report_state(rec.state));
            rc = bb_agent_raw(m, BBF_API_POST, path, body, key, on_reply, c, mk_tag(c, i, K_OUTCOME));
            if (rc == BBF_OK) { x->inflight = K_OUTCOME; c->stats.outcomes_sent++; } else backoff(x, now);
        } else if (!rec.ack_reported) {
            snprintf(body, sizeof body, "{\"digest\":\"%s\",\"device_id\":\"%s\"}", rec.digest, rec.device_id);
            snprintf(path, sizeof path, "/agent/local-actions/%s/ack", x->id);
            snprintf(key, sizeof key, "la.%s.ack", x->id);
            rc = bb_agent_raw(m, BBF_API_POST, path, body, key, on_reply, c, mk_tag(c, i, K_ACK));
            if (rc == BBF_OK) { x->inflight = K_ACK; c->stats.acks_sent++; } else backoff(x, now);
        }
    }
}

/* ------------------------------------------------------------------ blocks */
int bb_brc_take_block(bb_brc *c, const bb_ag_block *b) {
    brc_entry *x;
    bb_br_request r;
    bbf_error e;
    int existing = 0, rc;
    if (!c || !b || b->kind != BB_AGK_LOCAL_ACTION || !b->la_action_id[0]) return BBF_E_ARG;
    memset(&e, 0, sizeof e);
    x = find(c, b->la_action_id);
    if (x && (x->have_req || x->local_ui)) return BBF_OK;   /* already handled this session */
    if (!x) { c->stats.seen++; x = alloc_entry(c, b->la_action_id); if (!x) return BBF_E_BUSY; }
    memset(&r, 0, sizeof r);
    /* complete identity: the digest is recomputed from the request as received; any difference refuses it */
    rc = b->la_request ? bb_br_request_parse(b->la_request, b->la_request_len, &r, &e) : BBF_E_FORMAT;
    if (rc != BBF_OK) {
        x->local_ui = BB_BRC_REFUSED;
        bbf_strlcpy(x->local_reason, rc == BBF_E_VERIFY ? "digest_mismatch" : !strcmp(e.message, "unsafe_number") ? "unsafe_number" : "invalid_request",
                    sizeof x->local_reason);
        c->stats.refused_local++;
        return BBF_OK;
    }
    x->req = r;
    x->have_req = 1;
    if (!c->bound) { x->local_ui = BB_BRC_WAITING; bbf_strlcpy(x->local_reason, c->acc[0] ? "no_workspace" : "not_signed_in", sizeof x->local_reason); return BBF_OK; }
    /* binding: never recorded in another account's / device's / workspace's ledger */
    {
        const char *why = strcmp(r.account_id, c->acc) ? "account_mismatch" : strcmp(r.device_id, c->dev) ? "device_mismatch"
                          : (strcmp(r.workspace_id, c->ws) || strcmp(r.brand_id, c->brand)) ? "scope_changed" : "";
        if (why[0]) {
            x->local_ui = BB_BRC_REFUSED;
            bbf_strlcpy(x->local_reason, why, sizeof x->local_reason);
            c->stats.refused_local++;
            return BBF_OK;
        }
    }
    rc = bb_br_ledger_receive(&c->ls, &r, &existing, &e);   /* B0 */
    if (rc != BBF_OK) {
        x->local_ui = BB_BRC_REFUSED;
        bbf_strlcpy(x->local_reason, rc == BBF_E_BUSY ? "ledger_full" : rc == BBF_E_VERIFY ? "digest_mismatch" :
                    rc == BBF_E_FORMAT ? "ledger_unreadable" /* QA-M1-D01: fail closed, never re-received */ : "not_recorded", sizeof x->local_reason);
        c->stats.refused_local++;
        return BBF_OK;
    }
    if (existing) { c->stats.duplicates++; return BBF_OK; }   /* re-delivery: its recorded state is shown, never re-gated */
    c->stats.recorded++;
    {   /* gate now: a refusal or an expiry is recorded and reported at once (never shown as awaiting) */
        bb_br_local_ctx lc;
        const char *why;
        local_ctx(c, &lc);
        why = bb_br_gate(&r, &lc);
        if (why[0]) bb_br_ledger_set(&c->ls, r.action_id, !strcmp(why, "expired") ? BB_BRL_TIMED_OUT : BB_BRL_REFUSED, why, &e);
    }
    return BBF_OK;
}

static void scan_blocks(bb_brc *c, bb_agent *m) {
    int i, j;
    if (!m) return;
    for (i = 0; i < bb_agent_msg_count(m); i++) {
        const bb_ag_message *msg = bb_agent_msg(m, i);
        for (j = 0; j < msg->nblocks; j++) {
            const bb_ag_block *b = &msg->blocks[j];
            if (b->kind == BB_AGK_LOCAL_ACTION && b->la_action_id[0] && b->state == BB_AGB_COMPLETE) bb_brc_take_block(c, b);
        }
    }
}

/* awaiting rows whose request has expired: TIMED_OUT, reported */
static void expire(bb_brc *c) {
    int i;
    int64_t now = now_ms(c);
    for (i = 0; i < BRC_MAX; i++) {
        brc_entry *x = &c->e[i];
        bb_br_record rec;
        if (!x->used || x->local_ui || !x->have_req || now < x->req.expires_unix_ms) continue;
        if (bb_br_ledger_get(&c->ls, x->id, &rec) == BBF_OK && rec.state == BB_BRL_RECEIVED)
            bb_br_ledger_set(&c->ls, x->id, BB_BRL_TIMED_OUT, "expired", NULL);
    }
}

int bb_brc_tick(bb_brc *c, bb_agent *m) {
    char acc[37] = "", dev[37] = "", ws[37] = "", brand[37] = "";
    int signed_in;
    struct bbf_store *st;
    unsigned before = c->stats.acks_accepted + c->stats.outcomes_accepted + c->stats.recorded + c->stats.refused_local +
                      c->stats.conflicts + c->stats.duplicates;
    signed_in = c->env.identity && c->env.identity(c->env.user, acc, dev);
    st = c->env.store ? c->env.store(c->env.user, ws, brand) : NULL;
    if (!st) ws[0] = brand[0] = 0;
    if (!signed_in) acc[0] = dev[0] = 0;
    if (strcmp(acc, c->acc) || strcmp(dev, c->dev) || st != c->st || strcmp(ws, c->ws) || strcmp(brand, c->brand))
        rebind(c, signed_in, acc, dev, st, ws, brand);
    scan_blocks(c, m);
    if (c->bound) {
        expire(c);
        send_due(c, m);
    }
    return before != c->stats.acks_accepted + c->stats.outcomes_accepted + c->stats.recorded + c->stats.refused_local +
                     c->stats.conflicts + c->stats.duplicates;
}

int bb_brc_pending(const bb_brc *c) {
    int i, n = 0;
    for (i = 0; i < BRC_MAX; i++) {
        const brc_entry *x = &c->e[i];
        bb_br_record rec;
        if (!x->used || x->local_ui || x->conflict || x->gone) continue;
        if (x->inflight) { n++; continue; }
        if (c->bound && bb_br_ledger_get(&c->ls, x->id, &rec) == BBF_OK &&
            (!rec.ack_reported || ((bb_br_lstate_terminal(rec.state) || rec.state == BB_BRL_EFFECT_UNKNOWN) && !rec.reported)))
            n++;
        else if (c->bound && x->have_req && bb_br_ledger_get(&c->ls, x->id, &rec) == BBF_OK && rec.state == BB_BRL_RECEIVED) n++;   /* expiry */
    }
    return n;
}

double bb_brc_next_wake(const bb_brc *c) {
    int i;
    double w = -1, now = c->env.mono ? c->env.mono(c->env.user) : bbf_now();
    for (i = 0; i < BRC_MAX; i++) {
        const brc_entry *x = &c->e[i];
        double d;
        if (!x->used || x->local_ui || x->inflight || x->next_at <= 0) continue;
        d = x->next_at - now;
        if (d < 0) d = 0;
        if (w < 0 || d < w) w = d;
    }
    return w;
}

/* ------------------------------------------------------------------ cards */
int bb_brc_card_get(const bb_brc *c, const char *action_id, bb_brc_card *out) {
    const brc_entry *x = NULL;
    bb_br_record rec;
    int i;
    memset(out, 0, sizeof *out);
    for (i = 0; i < BRC_MAX; i++) if (c->e[i].used && !strcmp(c->e[i].id, action_id ? action_id : "")) { x = &c->e[i]; break; }
    if (!x) return BBF_E_NOT_FOUND;
    bbf_strlcpy(out->action_id, x->id, sizeof out->action_id);
    if (x->have_req) {
        bbf_strlcpy(out->route_id, x->req.route_id, sizeof out->route_id);
        bbf_strlcpy(out->digest, x->req.digest, sizeof out->digest);
        bbf_strlcpy(out->expires_at, x->req.expires_at, sizeof out->expires_at);
    }
    if (x->local_ui) {
        out->ui = (bb_brc_ui)x->local_ui;
        bbf_strlcpy(out->reason, x->local_reason, sizeof out->reason);
        return BBF_OK;
    }
    if (!c->bound || bb_br_ledger_get(&c->ls, x->id, &rec) != BBF_OK) { out->ui = BB_BRC_WAITING; return BBF_OK; }
    out->recorded = 1;
    out->ack_reported = rec.ack_reported;
    out->reported = rec.reported;
    out->reporting = x->inflight != 0 || x->uncertain;
    out->conflict = x->conflict;
    if (!out->route_id[0]) bbf_strlcpy(out->route_id, rec.route_id, sizeof out->route_id);
    if (!out->digest[0]) bbf_strlcpy(out->digest, rec.digest, sizeof out->digest);
    bbf_strlcpy(out->ledger_state, bb_br_lstate_name(rec.state), sizeof out->ledger_state);
    bbf_strlcpy(out->reason, rec.error, sizeof out->reason);
    switch (rec.state) {
        case BB_BRL_RECEIVED: out->ui = BB_BRC_AWAITING; break;
        case BB_BRL_PENDING: case BB_BRL_DISPATCHING: out->ui = BB_BRC_EXECUTING; break;
        case BB_BRL_SUCCEEDED: out->ui = BB_BRC_SUCCEEDED; break;
        case BB_BRL_FAILED: out->ui = BB_BRC_FAILED; break;
        case BB_BRL_CANCELLED: out->ui = BB_BRC_CANCELLED; break;
        case BB_BRL_TIMED_OUT: out->ui = BB_BRC_EXPIRED; break;
        case BB_BRL_EFFECT_UNKNOWN: out->ui = BB_BRC_EFFECT_UNKNOWN; break;
        case BB_BRL_REFUSED:
            out->ui = (!strcmp(rec.error, "route_not_available") || !strcmp(rec.error, "op_not_ready") || !strcmp(rec.error, "op_unknown"))
                          ? BB_BRC_UNAVAILABLE : BB_BRC_REFUSED;
            break;
        default: out->ui = BB_BRC_WAITING; break;
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ decisions */
typedef struct nav_fx { bb_brc *c; } nav_fx;
static int nav_commit(void *u, const bb_br_request *r, int64_t *new_rev, bbf_error *err) {
    nav_fx *f = (nav_fx *)u;
    int rc;
    *new_rev = 0;   /* a navigation writes no revision */
    rc = f->c->env.navigate(f->c->env.user, r->route_id, err);
    if (rc == BBF_OK) f->c->stats.navigations++;
    return rc;
}

int bb_brc_confirm(bb_brc *c, bb_agent *m, const char *action_id, bbf_error *err) {
    brc_entry *x = action_id ? find(c, action_id) : NULL;
    bb_br_local_ctx lc;
    bb_br_effect fx;
    nav_fx f;
    bb_br_lstate fin = BB_BRL_NONE;
    int rc;
    if (!x || x->local_ui || !x->have_req || !c->bound) return bbf_err(err, BBF_E_STATE, "bridge", "action not awaiting confirmation");
    if (!c->env.navigate) return bbf_err(err, BBF_E_UNSUPPORTED, "bridge", "no router bound");
    local_ctx(c, &lc);
    /* the user's confirmation of exactly the action shown (same digest): the gate runs again now */
    rc = bb_br_confirm(&c->ls, &x->req, &lc, err);
    if (rc != BBF_OK) { send_due(c, m); return rc; }   /* refused / expired now: recorded, reported */
    memset(&fx, 0, sizeof fx);
    f.c = c;
    fx.user = &f;
    fx.commit = nav_commit;
    rc = bb_br_execute(&c->ls, &x->req, &lc, &fx, NULL, &fin, err);
    send_due(c, m);   /* report the durable outcome now; marked reported only when the server accepts it */
    return rc;
}

int bb_brc_cancel(bb_brc *c, bb_agent *m, const char *action_id, bbf_error *err) {
    brc_entry *x = action_id ? find(c, action_id) : NULL;
    int rc;
    if (!x || x->local_ui || !c->bound) return bbf_err(err, BBF_E_STATE, "bridge", "action not cancellable");
    rc = bb_br_cancel(&c->ls, action_id, err);
    send_due(c, m);
    return rc;
}

/* ------------------------------------------------------------------ embedded help index (R5.3 guidance) */
extern const unsigned char bb_help_core_v1[];
extern const size_t bb_help_core_v1_len;
bb_guide *bb_guide_load_embedded(bbf_error *err) { return bb_guide_load_mem((const char *)bb_help_core_v1, bb_help_core_v1_len, err); }
