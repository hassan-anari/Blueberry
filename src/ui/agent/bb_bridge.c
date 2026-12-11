/* Agent Capability Bridge, desktop side — see bb_bridge.h. Owner: PH04-AB-M1. Portable C99. */
#include "bb_bridge.h"
#include "bb_agent.h"
#include "bbf_json.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ capability catalogue */
static const bb_br_op_decl k_ops[] = {
    { "ui.navigate", 1, "", 0 },                         /* M1: the only executable local op */
    /* declared so the Agent can explain them truthfully; never ready while the engine gate is closed */
    { "director.render_preview", 1, "director", 1 },
    { "asr.transcribe", 1, "asr", 1 },
    { "subtitle.draft_from_media", 1, "subtitle", 1 },
    { "render.export", 1, "render", 1 },
};

int bb_br_op_decl_count(void) { return (int)(sizeof k_ops / sizeof k_ops[0]); }
const bb_br_op_decl *bb_br_op_decl_get(int i) { return (i >= 0 && i < bb_br_op_decl_count()) ? &k_ops[i] : NULL; }

static void st_set(bb_br_op_state *s, const char *state, const char *reason) {
    bbf_strlcpy(s->state, state, sizeof s->state);
    bbf_strlcpy(s->reason, reason ? reason : "", sizeof s->reason);
}

static void cap_state_map(int cs, bb_br_op_state *s) {
    switch (cs) {
    case BBF_CAP_NOT_IMPLEMENTED: st_set(s, "not_implemented", "not_in_this_version"); break;
    case BBF_CAP_NOT_INSTALLED: st_set(s, "not_installed", "module_not_installed"); break;
    case BBF_CAP_INCOMPATIBLE: st_set(s, "incompatible", "module_incompatible"); break;
    case BBF_CAP_FAILED: st_set(s, "failed", "module_failed"); break;
    case BBF_CAP_BLOCKED: st_set(s, "blocked", "blocked_policy"); break;
    case BBF_CAP_BUSY: st_set(s, "busy", ""); break;
    case BBF_CAP_READY: case BBF_CAP_INSTALLED: case BBF_CAP_LOADING: st_set(s, "ready", ""); break;
    default: st_set(s, "unavailable", "capability_unknown"); break;
    }
}

int bb_br_catalogue_build(const bb_br_catalogue_in *in, bb_br_catalogue *out) {
    int i;
    char js[4096];
    memset(out, 0, sizeof *out);
    for (i = 0; i < bb_br_op_decl_count() && i < BB_BR_MAX_OPS; i++) {
        const bb_br_op_decl *d = &k_ops[i];
        bb_br_op_state *s = &out->ops[out->nops++];
        bbf_strlcpy(s->op, d->op, sizeof s->op);
        s->op_version = d->op_version;
        if (!d->cap_id[0]) {
            if (in && in->navigation_ready) st_set(s, "ready", "");
            else st_set(s, "unavailable", "navigation_unavailable");
            continue;
        }
        {
            int cs = (in && in->cap_state) ? in->cap_state(in->user, d->cap_id) : -1;
            if (cs == BBF_CAP_NOT_INSTALLED || cs < 0) { cap_state_map(cs < 0 ? -1 : cs, s); if (cs < 0) st_set(s, "not_installed", "module_not_installed"); continue; }
            if (d->engine && !(in && in->engine_gate_open)) { st_set(s, "blocked", "engine_activation_gate"); continue; }
            cap_state_map(cs, s);
        }
    }
    /* digest over the canonical {catalogue_version, policy_version, ops} */
    {
        size_t n = 0;
        n += (size_t)snprintf(js + n, sizeof js - n, "{\"catalogue_version\":\"%s\",\"policy_version\":\"%s\",\"ops\":[",
                              BB_BR_CATALOGUE_VERSION, BB_BR_POLICY_VERSION);
        for (i = 0; i < out->nops && n < sizeof js; i++) {
            const bb_br_op_state *s = &out->ops[i];
            if (s->reason[0])
                n += (size_t)snprintf(js + n, sizeof js - n, "%s{\"op\":\"%s\",\"op_version\":%d,\"state\":\"%s\",\"reason\":\"%s\"}",
                                      i ? "," : "", s->op, s->op_version, s->state, s->reason);
            else
                n += (size_t)snprintf(js + n, sizeof js - n, "%s{\"op\":\"%s\",\"op_version\":%d,\"state\":\"%s\",\"reason\":null}",
                                      i ? "," : "", s->op, s->op_version, s->state);
        }
        if (n >= sizeof js - 3) return BBF_E_ARG;
        snprintf(js + n, sizeof js - n, "]}");
        if (bb_ag_jcs_sha256(js, strlen(js), out->digest) != 0) return BBF_E_INTERNAL;
    }
    return BBF_OK;
}

const bb_br_op_state *bb_br_catalogue_find(const bb_br_catalogue *c, const char *op) {
    int i;
    for (i = 0; c && i < c->nops; i++) if (!strcmp(c->ops[i].op, op)) return &c->ops[i];
    return NULL;
}

int bb_br_catalogue_json(const bb_br_catalogue *c, char *out, size_t cap) {
    size_t n = 0;
    int i, w;
    w = snprintf(out, cap, "{\"catalogue_version\":\"%s\",\"policy_version\":\"%s\",\"ops\":[", BB_BR_CATALOGUE_VERSION,
                 BB_BR_POLICY_VERSION);
    if (w < 0 || (size_t)w >= cap) return BBF_E_ARG;
    n = (size_t)w;
    for (i = 0; i < c->nops; i++) {
        const bb_br_op_state *s = &c->ops[i];
        if (s->reason[0])
            w = snprintf(out + n, cap - n, "%s{\"op\":\"%s\",\"op_version\":%d,\"state\":\"%s\",\"reason\":\"%s\"}", i ? "," : "",
                         s->op, s->op_version, s->state, s->reason);
        else
            w = snprintf(out + n, cap - n, "%s{\"op\":\"%s\",\"op_version\":%d,\"state\":\"%s\",\"reason\":null}", i ? "," : "",
                         s->op, s->op_version, s->state);
        if (w < 0 || (size_t)w >= cap - n) return BBF_E_ARG;
        n += (size_t)w;
    }
    w = snprintf(out + n, cap - n, "],\"digest\":\"%s\"}", c->digest);
    return (w < 0 || (size_t)w >= cap - n) ? BBF_E_ARG : BBF_OK;
}

static int route_id_ok(const char *r) {
    size_t i, n = strlen(r), dash = 0;
    if (n < 5 || n > 9) return 0;
    for (i = 0; i < n; i++) if (r[i] == '-') dash = i;
    if (dash < 2 || dash > 6 || n - dash - 1 != 2) return 0;
    for (i = 0; i < dash; i++) if (r[i] < 'A' || r[i] > 'Z') return 0;
    return r[dash + 1] >= '0' && r[dash + 1] <= '9' && r[dash + 2] >= '0' && r[dash + 2] <= '9';
}

int bb_br_send_context_json(const char *route_id, const bb_br_catalogue *c, const char *device_id, char *out, size_t cap) {
    char snap[3072];
    int w;
    if (bb_br_catalogue_json(c, snap, sizeof snap) != BBF_OK) return BBF_E_ARG;
    if (!device_id || !bj_is_uuid(device_id)) return BBF_E_ARG;
    if (route_id && route_id_ok(route_id))
        w = snprintf(out, cap, "{\"content\":null,\"planning_period\":null,\"surface\":{\"route_id\":\"%s\",\"selection\":[]},"
                               "\"capabilities\":%s,\"device\":{\"device_id\":\"%s\"}}", route_id, snap, device_id);
    else
        w = snprintf(out, cap, "{\"content\":null,\"planning_period\":null,\"surface\":null,\"capabilities\":%s,"
                               "\"device\":{\"device_id\":\"%s\"}}", snap, device_id);
    return (w < 0 || (size_t)w >= cap) ? BBF_E_ARG : BBF_OK;
}

/* ================================================================ local actions */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    int64_t era;
    unsigned yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

/* RFC 3339 UTC "YYYY-MM-DDTHH:MM:SS[.fff]Z" -> unix ms; -1 when malformed */
static int64_t rfc3339_ms(const char *s) {
    int Y, M, D, h, mi, se, n = 0;
    int64_t ms = 0;
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &Y, &M, &D, &h, &mi, &se, &n) != 6 || n != 19) return -1;
    s += 19;
    if (*s == '.') {
        int digits = 0;
        s++;
        while (*s >= '0' && *s <= '9') { if (digits < 3) { ms = ms * 10 + (*s - '0'); digits++; } s++; }
        while (digits < 3) { ms *= 10; digits++; }
    }
    if (strcmp(s, "Z") != 0 || M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || mi > 59 || se > 60) return -1;
    return ((days_from_civil(Y, (unsigned)M, (unsigned)D) * 86400) + h * 3600 + mi * 60 + se) * 1000 + ms;
}

static int cpy(char *dst, size_t cap, const bj_val *v, int need_uuid) {
    const char *s = bj_str(v);
    if (!s || strlen(s) >= cap) return 0;
    if (need_uuid && !bj_is_uuid(s)) return 0;
    bbf_strlcpy(dst, s, cap);
    return 1;
}

static int append_raw(char *buf, size_t cap, size_t *n, const char *key, const bj_val *v, int first) {
    int w;
    if (!v) return 0;
    w = snprintf(buf + *n, cap - *n, "%s\"%s\":%.*s", first ? "" : ",", key, (int)v->rawlen, v->raw);
    if (w < 0 || (size_t)w >= cap - *n) return 0;
    *n += (size_t)w;
    return 1;
}

int bb_br_request_parse(const char *json, size_t n, bb_br_request *out, bbf_error *err) {
    bj_doc *d;
    const bj_val *r, *scope, *args, *params, *v;
    char ident[8192], got[65];
    size_t k = 0;
    int64_t i64;
    memset(out, 0, sizeof *out);
    if (!json || n == 0 || n > 65536) return bbf_err(err, BBF_E_FORMAT, "bridge", "local action request missing or too large");
    d = bj_parse(json, n, 16, err);
    if (!d) return BBF_E_FORMAT;
    r = bj_root(d);
    scope = bj_get(r, "scope");
    args = bj_get(r, "args");
    if (!bj_is(r, BJ_OBJ) || !bj_is(scope, BJ_OBJ) || !bj_is(args, BJ_OBJ) ||
        !cpy(out->action_id, sizeof out->action_id, bj_get(r, "action_id"), 1) ||
        !cpy(out->run_id, sizeof out->run_id, bj_get(r, "run_id"), 1) ||
        !cpy(out->conversation_id, sizeof out->conversation_id, bj_get(r, "conversation_id"), 1) ||
        !cpy(out->workspace_id, sizeof out->workspace_id, bj_get(scope, "workspace_id"), 1) ||
        !cpy(out->brand_id, sizeof out->brand_id, bj_get(scope, "brand_id"), 1) ||
        !cpy(out->account_id, sizeof out->account_id, bj_get(r, "account_id"), 1) ||
        !cpy(out->device_id, sizeof out->device_id, bj_get(r, "device_id"), 1) ||
        !cpy(out->op, sizeof out->op, bj_get(r, "op"), 0) ||
        !bj_int(bj_get(r, "op_version"), &i64) || i64 < 1 || i64 > 999 ||
        !cpy(out->confirmation, sizeof out->confirmation, bj_get(r, "requires_confirmation"), 0) ||
        !cpy(out->expires_at, sizeof out->expires_at, bj_get(r, "expires_at"), 0) ||
        !cpy(out->catalogue_digest, sizeof out->catalogue_digest, bj_get(r, "catalogue_digest"), 0) ||
        !cpy(out->policy_version, sizeof out->policy_version, bj_get(r, "policy_version"), 0) ||
        !cpy(out->digest, sizeof out->digest, bj_get(r, "digest"), 0) || !bj_is(bj_get(r, "inputs"), BJ_ARR)) {
        bj_free(d);
        return bbf_err(err, BBF_E_FORMAT, "bridge", "malformed local action request");
    }
    out->op_version = (int)i64;
    out->expires_unix_ms = rfc3339_ms(out->expires_at);
    if (out->expires_unix_ms < 0 || (strcmp(out->confirmation, "none") && strcmp(out->confirmation, "confirm") &&
                                     strcmp(out->confirmation, "approval"))) {
        bj_free(d);
        return bbf_err(err, BBF_E_FORMAT, "bridge", "malformed expiry or confirmation (closed enum: refuse)");
    }
    /* ui.navigate arguments (other ops keep their raw args; this build executes ui.navigate only) */
    v = bj_get(args, "route_id");
    if (v) cpy(out->route_id, sizeof out->route_id, v, 0);
    params = bj_get(args, "params");
    if (bj_is(params, BJ_OBJ)) {
        if ((v = bj_get(params, "id")) != NULL) cpy(out->param_id, sizeof out->param_id, v, 1);
        if ((v = bj_get(params, "rev")) != NULL && bj_int(v, &i64)) out->param_rev = i64;
        if ((v = bj_get(params, "panel")) != NULL) cpy(out->param_panel, sizeof out->param_panel, v, 0);
    }
    if ((v = bj_get(args, "focus_anchor")) != NULL && bj_str(v)) cpy(out->focus_anchor, sizeof out->focus_anchor, v, 0);
    /* digest over the complete identity (EXECUTION_PROTOCOL §12.4), members as received */
    ident[k++] = '{';
    if (!append_raw(ident, sizeof ident, &k, "action_id", bj_get(r, "action_id"), 1) ||
        !append_raw(ident, sizeof ident, &k, "run_id", bj_get(r, "run_id"), 0) ||
        !append_raw(ident, sizeof ident, &k, "scope", scope, 0) ||
        !append_raw(ident, sizeof ident, &k, "account_id", bj_get(r, "account_id"), 0) ||
        !append_raw(ident, sizeof ident, &k, "device_id", bj_get(r, "device_id"), 0) ||
        !append_raw(ident, sizeof ident, &k, "op", bj_get(r, "op"), 0) ||
        !append_raw(ident, sizeof ident, &k, "op_version", bj_get(r, "op_version"), 0) ||
        !append_raw(ident, sizeof ident, &k, "args", args, 0) ||
        !append_raw(ident, sizeof ident, &k, "inputs", bj_get(r, "inputs"), 0) ||
        !append_raw(ident, sizeof ident, &k, "catalogue_digest", bj_get(r, "catalogue_digest"), 0) ||
        !append_raw(ident, sizeof ident, &k, "policy_version", bj_get(r, "policy_version"), 0) ||
        !append_raw(ident, sizeof ident, &k, "expires_at", bj_get(r, "expires_at"), 0) || k + 2 > sizeof ident) {
        bj_free(d);
        return bbf_err(err, BBF_E_FORMAT, "bridge", "identity too large");
    }
    ident[k++] = '}';
    ident[k] = 0;
    bj_free(d);
    {   /* the Agent number domain (R3): an unsafe integer anywhere in the identity is refused, never canonicalised */
        int jr = bb_ag_jcs_sha256_agent(ident, k, got);
        if (jr == -2) return bbf_err(err, BBF_E_FORMAT, "bridge", "unsafe_number");
        if (jr != 0) return bbf_err(err, BBF_E_FORMAT, "bridge", "identity not canonicalisable");
    }
    if (strcmp(got, out->digest) != 0) return bbf_err(err, BBF_E_VERIFY, "bridge", "local action digest mismatch");
    out->json = (char *)malloc(n + 1);
    if (!out->json) return bbf_err(err, BBF_E_INTERNAL, "bridge", "out of memory");
    memcpy(out->json, json, n);
    out->json[n] = 0;
    return BBF_OK;
}

void bb_br_request_free(bb_br_request *r) {
    if (!r) return;
    free(r->json);
    r->json = NULL;
}

const char *bb_br_gate(const bb_br_request *r, const bb_br_local_ctx *c) {
    const bb_br_op_state *s;
    if (!r || !c) return "invalid_args";
    if (strcmp(r->account_id, c->account_id) != 0) return "account_mismatch";
    if (strcmp(r->device_id, c->device_id) != 0) return "device_mismatch";
    if (strcmp(r->workspace_id, c->workspace_id) != 0 || strcmp(r->brand_id, c->brand_id) != 0) return "scope_changed";
    if (c->now_unix_ms >= r->expires_unix_ms) return "expired";
    if (strcmp(r->policy_version, BB_BR_POLICY_VERSION) != 0) return "policy_changed";
    /* §12.4: compared with the digest the desktop advertised. NULL: the caller keeps no advertised state (fixtures /
     * unit tests of other rules only); "": a caller that keeps it but cannot establish it now (rebind with no durable
     * value, QA-M1-F05) refuses rather than skipping the comparison */
    if (c->advertised_digest && !c->advertised_digest[0]) return "catalogue_unverified";
    if (c->advertised_digest && strcmp(r->catalogue_digest, c->advertised_digest) != 0) return "catalogue_changed";
    s = bb_br_catalogue_find(c->catalogue, r->op);
    if (!s || s->op_version != r->op_version) return "op_unknown";
    if (strcmp(s->state, "ready") != 0 && strcmp(s->state, "busy") != 0) return "op_not_ready";
    if (!strcmp(r->op, "ui.navigate")) {
        if (!route_id_ok(r->route_id)) return "invalid_args";
        int ra = c->route_available ? c->route_available(c->user, r->route_id) : 0;
        if (!ra) return "route_not_available";
        /* PH04-AB-INT02 (IP-4): 2 = the screen exists but its route needs an identity (PLAN-04 work/content/:id).
         * M1 navigation carries no parameters to the router and the guide admits no such screen yet (PLAN-04 guide
         * admission, owner-gated): without an id the request is a parameter error, with one it stays not available. */
        if (ra == 2) return r->param_id[0] ? "route_not_available" : "invalid_args";
    } else {
        return "op_not_ready";      /* only ui.navigate executes in this build */
    }
    return "";
}

/* ---------------------------------------------------------------- ledger */
static const char *const k_lnames[] = { "none", "received", "pending", "dispatching", "succeeded", "failed",
                                        "cancelled", "refused", "timed_out", "effect_unknown" };
const char *bb_br_lstate_name(bb_br_lstate s) { return (s >= 0 && s <= BB_BRL_EFFECT_UNKNOWN) ? k_lnames[s] : "none"; }
int bb_br_lstate_terminal(bb_br_lstate s) {
    return s == BB_BRL_SUCCEEDED || s == BB_BRL_FAILED || s == BB_BRL_CANCELLED || s == BB_BRL_REFUSED || s == BB_BRL_TIMED_OUT;
}
static bb_br_lstate lstate_parse(const char *n) {
    int i;
    for (i = 0; n && i <= BB_BRL_EFFECT_UNKNOWN; i++) if (!strcmp(n, k_lnames[i])) return (bb_br_lstate)i;
    return BB_BRL_NONE;
}

static void rec_key(char *k, size_t cap, const char *id) { snprintf(k, cap, "agent.la/%s", id); }

static int rec_write(const bb_br_store *s, const bb_br_record *r) {
    char key[64], v[900];
    int w = snprintf(v, sizeof v, "{\"v\":2,\"action_id\":\"%s\",\"account_id\":\"%s\",\"workspace_id\":\"%s\",\"brand_id\":\"%s\","
                     "\"device_id\":\"%s\",\"digest\":\"%s\",\"op\":\"%s\",\"state\":\"%s\",\"error\":\"%s\",\"route_id\":\"%s\","
                     "\"attempt\":%d,\"ack_reported\":%d,\"reported\":%d,\"updated_ms\":%lld,\"base_rev\":%lld,\"committed_rev\":%lld}",
                     r->action_id, r->account_id, r->workspace_id, r->brand_id, r->device_id, r->digest, r->op,
                     bb_br_lstate_name(r->state), r->error, r->route_id, r->attempt, r->ack_reported, r->reported,
                     (long long)r->updated_ms, (long long)r->base_rev, (long long)r->committed_rev);
    if (w < 0 || (size_t)w >= sizeof v) return BBF_E_ARG;
    rec_key(key, sizeof key, r->action_id);
    return s->set(s->user, key, v);
}

int bb_br_ledger_get(const bb_br_store *s, const char *action_id, bb_br_record *out) {
    char key[64], *v;
    bj_doc *d;
    const bj_val *r;
    int64_t i;
    memset(out, 0, sizeof *out);
    if (!s || !action_id || !bj_is_uuid(action_id)) return BBF_E_ARG;
    rec_key(key, sizeof key, action_id);
    v = s->get(s->user, key);
    if (!v) return BBF_E_NOT_FOUND;
    /* the parsed values keep spans into v (numbers are read from their raw text): v is released only after the last
     * read below (PH04-AB-M1-R01: use-after-free found by ASan / full page heap in run 48523881301) */
    d = bj_parse(v, strlen(v), 4, NULL);
    if (!d) { free(v); return BBF_E_FORMAT; }
    r = bj_root(d);
    cpy(out->action_id, sizeof out->action_id, bj_get(r, "action_id"), 1);
    cpy(out->account_id, sizeof out->account_id, bj_get(r, "account_id"), 0);
    cpy(out->workspace_id, sizeof out->workspace_id, bj_get(r, "workspace_id"), 0);
    cpy(out->brand_id, sizeof out->brand_id, bj_get(r, "brand_id"), 0);
    cpy(out->device_id, sizeof out->device_id, bj_get(r, "device_id"), 0);
    cpy(out->digest, sizeof out->digest, bj_get(r, "digest"), 0);
    cpy(out->op, sizeof out->op, bj_get(r, "op"), 0);
    cpy(out->error, sizeof out->error, bj_get(r, "error"), 0);
    cpy(out->route_id, sizeof out->route_id, bj_get(r, "route_id"), 0);
    out->state = lstate_parse(bj_str(bj_get(r, "state")));
    if (bj_int(bj_get(r, "attempt"), &i)) out->attempt = (int)i;
    if (bj_int(bj_get(r, "ack_reported"), &i)) out->ack_reported = (int)i;
    if (bj_int(bj_get(r, "reported"), &i)) out->reported = (int)i;
    if (bj_int(bj_get(r, "updated_ms"), &i)) out->updated_ms = i;
    if (bj_int(bj_get(r, "base_rev"), &i)) out->base_rev = i;
    if (bj_int(bj_get(r, "committed_rev"), &i)) out->committed_rev = i;
    bj_free(d);
    free(v);
    return out->state == BB_BRL_NONE ? BBF_E_FORMAT : BBF_OK;
}

#define IDX_MAX BB_BR_LEDGER_MAX
int bb_br_ledger_ids(const bb_br_store *s, char ids[][37], int cap) {
    char *v = s ? s->get(s->user, "agent.la.index") : NULL;
    int n = 0;
    const char *p;
    if (!v) return 0;
    for (p = v; *p && n < cap;) {
        const char *q = strchr(p, '"');
        if (!q) break;
        if (strlen(q + 1) >= 37 && q[37] == '"') {
            memcpy(ids[n], q + 1, 36);
            ids[n][36] = 0;
            if (bj_is_uuid(ids[n])) n++;
            p = q + 38;
        } else {
            p = q + 1;
        }
    }
    free(v);
    return n;
}

/* transaction helpers: every ledger mutation is one store transaction (a savepoint inside the caller's) */
static int l_begin(const bb_br_store *s) { return s->begin ? s->begin(s->user) : BBF_OK; }
static int l_end(const bb_br_store *s, int rc) {
    if (rc == BBF_OK) return s->commit ? s->commit(s->user) : BBF_OK;
    if (s->rollback) s->rollback(s->user);
    return rc;
}

static int index_add(const bb_br_store *s, const char *id) {
    char ids[IDX_MAX + 1][37], v[(IDX_MAX + 1) * 40 + 8];
    int n = bb_br_ledger_ids(s, ids, IDX_MAX), i, k2 = 0;
    size_t k = 0;
    for (i = 0; i < n; i++) if (!strcmp(ids[i], id)) return BBF_OK;
    if (n >= IDX_MAX) {
        /* bounded: evict only the oldest record that is terminal AND reported (its row stays as history); a pending,
         * dispatching, effect_unknown or unreported record is never evicted, so a full ledger refuses new actions.
         * PH04-AB-INT01 (QA-M1-D01): fail closed. Only a row that is really absent (BBF_E_NOT_FOUND) may leave the
         * index without proof; an unreadable / corrupt row (BBF_E_FORMAT or any other error) may hide a DISPATCHING or
         * unreported action, so it is never evictable. */
        int victim = -1;
        for (i = 0; i < n && victim < 0; i++) {
            bb_br_record rec;
            int g = bb_br_ledger_get(s, ids[i], &rec);
            if (g == BBF_E_NOT_FOUND || (g == BBF_OK && bb_br_lstate_terminal(rec.state) && rec.reported)) victim = i;
        }
        if (victim < 0) return BBF_E_BUSY;
        for (i = victim; i + 1 < n; i++) memcpy(ids[i], ids[i + 1], 37);
        n--;
    }
    bbf_strlcpy(ids[n++], id, 37);
    v[k++] = '[';
    for (i = 0; i < n; i++, k2++) k += (size_t)snprintf(v + k, sizeof v - k, "%s\"%s\"", k2 ? "," : "", ids[i]);
    snprintf(v + k, sizeof v - k, "]");
    return s->set(s->user, "agent.la.index", v);
}

int bb_br_ledger_receive(const bb_br_store *s, const bb_br_request *r, int *existing, bbf_error *err) {
    bb_br_record rec;
    int rc;
    if (existing) *existing = 0;
    if (!s || !r) return bbf_err(err, BBF_E_ARG, "bridge", "ledger arguments");
    if (l_begin(s) != BBF_OK) return bbf_err(err, BBF_E_IO, "bridge", "ledger transaction");
    /* check-and-insert inside one write transaction (BEGIN IMMEDIATE): two receivers cannot both insert */
    rc = bb_br_ledger_get(s, r->action_id, &rec);
    if (rc != BBF_OK && rc != BBF_E_NOT_FOUND) {
        /* PH04-AB-INT01 (QA-M1-D01): an unreadable / corrupt row is NOT an absent row. Writing a fresh RECEIVED row over
         * it could let a DISPATCHING (or effect_unknown) action be confirmed and dispatched again. Fail closed: refuse,
         * leave the row and the index exactly as they are, report nothing. */
        l_end(s, BBF_E_FORMAT);
        return bbf_err(err, BBF_E_FORMAT, "bridge", "local action ledger row unreadable (refused, not re-received)");
    }
    if (rc == BBF_OK) {
        l_end(s, BBF_E_STATE);
        if (strcmp(rec.account_id, r->account_id) != 0)
            return bbf_err(err, BBF_E_NOT_FOUND, "bridge", "unknown action");   /* another account: no disclosure */
        if (strcmp(rec.digest, r->digest) != 0) return bbf_err(err, BBF_E_VERIFY, "bridge", "action id reused with another digest");
        if (existing) *existing = 1;
        return BBF_OK;
    }
    memset(&rec, 0, sizeof rec);
    bbf_strlcpy(rec.action_id, r->action_id, sizeof rec.action_id);
    bbf_strlcpy(rec.account_id, r->account_id, sizeof rec.account_id);
    bbf_strlcpy(rec.workspace_id, r->workspace_id, sizeof rec.workspace_id);
    bbf_strlcpy(rec.brand_id, r->brand_id, sizeof rec.brand_id);
    bbf_strlcpy(rec.device_id, r->device_id, sizeof rec.device_id);
    bbf_strlcpy(rec.digest, r->digest, sizeof rec.digest);
    bbf_strlcpy(rec.op, r->op, sizeof rec.op);
    bbf_strlcpy(rec.route_id, r->route_id, sizeof rec.route_id);
    rec.base_rev = r->param_rev;
    rec.state = BB_BRL_RECEIVED;
    rec.updated_ms = bbf_unix_ms();
    rc = rec_write(s, &rec);
    if (rc == BBF_OK) rc = index_add(s, r->action_id);
    rc = l_end(s, rc);
    if (rc == BBF_E_BUSY) return bbf_err(err, BBF_E_BUSY, "bridge", "local action ledger full (unreported actions)");
    if (rc != BBF_OK) return bbf_err(err, BBF_E_IO, "bridge", "ledger write failed");
    bbf_crash_point("bridge.B0");
    return BBF_OK;
}

/* allowed transitions; terminal states are final (same-state rewrites are idempotent no-ops) */
static int transition_ok(bb_br_lstate from, bb_br_lstate to) {
    if (from == to) return 1;
    if (bb_br_lstate_terminal(from)) return 0;
    switch (to) {
    case BB_BRL_PENDING: return from == BB_BRL_RECEIVED;
    case BB_BRL_DISPATCHING: return from == BB_BRL_PENDING;
    case BB_BRL_CANCELLED: return from == BB_BRL_RECEIVED || from == BB_BRL_PENDING || from == BB_BRL_DISPATCHING;
    case BB_BRL_REFUSED: case BB_BRL_TIMED_OUT: return from == BB_BRL_RECEIVED || from == BB_BRL_PENDING;
    case BB_BRL_SUCCEEDED: case BB_BRL_FAILED: return from == BB_BRL_DISPATCHING || from == BB_BRL_EFFECT_UNKNOWN;
    case BB_BRL_EFFECT_UNKNOWN: return from == BB_BRL_DISPATCHING;
    default: return 0;
    }
}

static int set_in_tx(const bb_br_store *s, bb_br_record *rec, bb_br_lstate st, const char *error, int64_t committed_rev) {
    if (!transition_ok(rec->state, st)) return BBF_E_STATE;
    if (rec->state == st && st != BB_BRL_DISPATCHING) return BBF_OK;
    if (st == BB_BRL_DISPATCHING) rec->attempt++;
    rec->state = st;
    bbf_strlcpy(rec->error, error ? error : "", sizeof rec->error);
    if (committed_rev > 0) rec->committed_rev = committed_rev;
    rec->updated_ms = bbf_unix_ms();
    return rec_write(s, rec);
}

int bb_br_ledger_set(const bb_br_store *s, const char *action_id, bb_br_lstate st, const char *error, bbf_error *err) {
    bb_br_record rec;
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "bridge", "ledger arguments");
    if (l_begin(s) != BBF_OK) return bbf_err(err, BBF_E_IO, "bridge", "ledger transaction");
    if (bb_br_ledger_get(s, action_id, &rec) != BBF_OK) { l_end(s, BBF_E_NOT_FOUND); return bbf_err(err, BBF_E_NOT_FOUND, "bridge", "unknown action"); }
    rc = l_end(s, set_in_tx(s, &rec, st, error, 0));
    if (rc == BBF_E_STATE) return bbf_err(err, BBF_E_STATE, "bridge", "transition not allowed (terminal states are final)");
    return rc == BBF_OK ? BBF_OK : bbf_err(err, BBF_E_IO, "bridge", "ledger write failed");
}

int bb_br_ledger_mark(const bb_br_store *s, const char *action_id, int ack_reported, int reported) {
    bb_br_record rec;
    int rc;
    if (!s || l_begin(s) != BBF_OK) return BBF_E_IO;
    if (bb_br_ledger_get(s, action_id, &rec) != BBF_OK) { l_end(s, BBF_E_NOT_FOUND); return BBF_E_NOT_FOUND; }
    if (ack_reported >= 0) rec.ack_reported = ack_reported;
    if (reported >= 0) rec.reported = reported;
    rc = l_end(s, rec_write(s, &rec));
    if (rc == BBF_OK && reported > 0) bbf_crash_point("bridge.B5");
    return rc;
}

int bb_br_ledger_reconcile(const bb_br_store *s, int (*probe)(void *user, const bb_br_record *r), void *user) {
    char ids[IDX_MAX][37];
    int n = bb_br_ledger_ids(s, ids, IDX_MAX), i, changed = 0;
    for (i = 0; i < n; i++) {
        bb_br_record rec;
        int p;
        if (bb_br_ledger_get(s, ids[i], &rec) != BBF_OK || rec.state != BB_BRL_DISPATCHING) continue;
        p = probe ? probe(user, &rec) : -1;
        if (bb_br_ledger_set(s, rec.action_id, p == 1 ? BB_BRL_SUCCEEDED : p == 0 ? BB_BRL_FAILED : BB_BRL_EFFECT_UNKNOWN,
                             p == 1 ? "" : p == 0 ? "not_committed" : "interrupted", NULL) == BBF_OK)
            changed++;
    }
    return changed;
}

/* ---------------------------------------------------------------- decisions and execution */
int bb_br_confirm(const bb_br_store *s, const bb_br_request *r, const bb_br_local_ctx *c, bbf_error *err) {
    const char *why = bb_br_gate(r, c);
    if (why[0]) {
        int rc = bb_br_ledger_set(s, r->action_id, !strcmp(why, "expired") ? BB_BRL_TIMED_OUT : BB_BRL_REFUSED, why, err);
        return rc == BBF_OK ? bbf_err(err, BBF_E_FORBIDDEN, "bridge", "%s", why) : rc;
    }
    return bb_br_ledger_set(s, r->action_id, BB_BRL_PENDING, "", err);
}

int bb_br_cancel(const bb_br_store *s, const char *action_id, bbf_error *err) {
    bb_br_record rec;
    int rc = bb_br_ledger_get(s, action_id, &rec);
    if (rc != BBF_OK) return bbf_err(err, rc, "bridge", "unknown action");
    if (rec.state == BB_BRL_DISPATCHING) return BBF_OK;   /* the executor observes the cancel flag before B3 */
    return bb_br_ledger_set(s, action_id, BB_BRL_CANCELLED, "user_cancelled", err);
}

int bb_br_execute(const bb_br_store *s, const bb_br_request *r, const bb_br_local_ctx *c, const bb_br_effect *fx,
                  volatile int *cancel, bb_br_lstate *final, bbf_error *err) {
    bb_br_record rec;
    const char *why;
    int rc;
    int64_t new_rev = 0;
    if (final) *final = BB_BRL_NONE;
    if (!s || !r || !fx || !fx->commit) return bbf_err(err, BBF_E_ARG, "bridge", "execute arguments");
    if (bb_br_ledger_get(s, r->action_id, &rec) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "bridge", "unknown action");
    if (rec.state != BB_BRL_PENDING) { if (final) *final = rec.state; return bbf_err(err, BBF_E_STATE, "bridge", "not pending (never executed twice)"); }
    if (strcmp(rec.digest, r->digest) != 0) return bbf_err(err, BBF_E_VERIFY, "bridge", "request does not match the ledger");
    why = c ? bb_br_gate(r, c) : "";
    if (why[0]) {
        bb_br_lstate st = !strcmp(why, "expired") ? BB_BRL_TIMED_OUT : BB_BRL_REFUSED;
        rc = bb_br_ledger_set(s, r->action_id, st, why, err);
        if (final) *final = st;
        return rc;
    }
    if ((rc = bb_br_ledger_set(s, r->action_id, BB_BRL_DISPATCHING, "", err)) != BBF_OK) return rc;
    /* B1, B2: outputs outside the database; nothing is committed yet, so a cancel or failure discards them */
    rc = fx->prepare ? fx->prepare(fx->user, r, cancel, err) : BBF_OK;
    if (rc == BBF_OK) bbf_crash_point("bridge.B1");
    if (rc == BBF_OK && cancel && *cancel) rc = BBF_CANCELLED;
    if (rc == BBF_OK && fx->finalize) rc = fx->finalize(fx->user, r, err);
    if (rc == BBF_OK) bbf_crash_point("bridge.B2");
    if (rc == BBF_OK && cancel && *cancel) rc = BBF_CANCELLED;
    if (rc != BBF_OK) {
        bb_br_lstate st = rc == BBF_CANCELLED ? BB_BRL_CANCELLED : BB_BRL_FAILED;
        if (fx->discard) fx->discard(fx->user, r);
        if (bb_br_ledger_get(s, r->action_id, &rec) == BBF_OK && l_begin(s) == BBF_OK)
            l_end(s, set_in_tx(s, &rec, st, rc == BBF_CANCELLED ? "user_cancelled" : "effect_failed", 0));
        if (final) *final = st;
        return rc == BBF_CANCELLED ? BBF_OK : rc;
    }
    /* B3 + B4: the revision commit and the ledger's terminal state in ONE store transaction */
    if (l_begin(s) != BBF_OK) {
        if (fx->discard) fx->discard(fx->user, r);
        return bbf_err(err, BBF_E_IO, "bridge", "ledger transaction");
    }
    rc = fx->commit(fx->user, r, &new_rev, err);
    if (rc == BBF_OK) bbf_crash_point("bridge.B3");
    if (rc == BBF_OK && bb_br_ledger_get(s, r->action_id, &rec) == BBF_OK) rc = set_in_tx(s, &rec, BB_BRL_SUCCEEDED, "", new_rev);
    rc = l_end(s, rc);
    if (rc != BBF_OK) {
        bb_br_lstate st = BB_BRL_FAILED;
        if (fx->discard) fx->discard(fx->user, r);
        /* the transaction rolled back: nothing was committed, so the effect is definitely absent */
        if (bb_br_ledger_get(s, r->action_id, &rec) == BBF_OK && l_begin(s) == BBF_OK)
            l_end(s, set_in_tx(s, &rec, st, rc == BBF_E_CONFLICT ? "revision_conflict" : "effect_failed", 0));
        if (final) *final = st;
        return rc;
    }
    bbf_crash_point("bridge.B4");
    if (final) *final = BB_BRL_SUCCEEDED;
    return BBF_OK;
}

int bb_br_record_outcome_body(const bb_br_record *rec, char *out, size_t cap) {
    const char *st;
    char summary[96];
    if (!rec) return BBF_E_ARG;
    switch (rec->state) {
    case BB_BRL_SUCCEEDED: st = "succeeded"; break;
    case BB_BRL_FAILED: st = "failed"; break;
    case BB_BRL_CANCELLED: st = "cancelled"; break;
    case BB_BRL_REFUSED: st = "refused"; break;
    case BB_BRL_TIMED_OUT: st = "timed_out"; break;
    case BB_BRL_EFFECT_UNKNOWN: st = "effect_unknown"; break;
    default: return BBF_E_STATE;
    }
    if (!strcmp(rec->op, "ui.navigate") && rec->route_id[0])
        snprintf(summary, sizeof summary, "{\"route_id\":\"%s\",\"navigated\":%s}", rec->route_id,
                 rec->state == BB_BRL_SUCCEEDED ? "true" : "false");
    else
        bbf_strlcpy(summary, "{}", sizeof summary);
    return bb_br_outcome_body(rec->digest, rec->device_id, rec->attempt, st, summary,
                              rec->state == BB_BRL_SUCCEEDED ? "" : rec->error, out, cap);
}

int bb_br_ack_body(const bb_br_request *r, char *out, size_t cap) {
    int w = snprintf(out, cap, "{\"digest\":\"%s\",\"device_id\":\"%s\"}", r->digest, r->device_id);
    return (w < 0 || (size_t)w >= cap) ? BBF_E_ARG : BBF_OK;
}

int bb_br_outcome_body(const char *digest, const char *device_id, int attempt, const char *state, const char *summary_json,
                       const char *error_code, char *out, size_t cap) {
    char ec[80];
    int w;
    if (error_code && error_code[0]) { if (!bj_escape(ec, sizeof ec, error_code)) return BBF_E_ARG; }
    else bbf_strlcpy(ec, "null", sizeof ec);
    w = snprintf(out, cap, "{\"digest\":\"%s\",\"device_id\":\"%s\",\"attempt_no\":%d,\"state\":\"%s\",\"outputs\":[],"
                           "\"summary\":%s,\"error_code\":%s}", digest, device_id, attempt < 1 ? 1 : attempt, state,
                 summary_json && summary_json[0] ? summary_json : "{}", ec);
    return (w < 0 || (size_t)w >= cap) ? BBF_E_ARG : BBF_OK;
}

/* ================================================================ guidance */
#define G_MAX 256
typedef struct g_rec {
    char id[64], kind[16];
    const bj_val *v;
    char *norm;                /* normalised searchable text (both locales) */
    char *norm_title;
} g_rec;
struct bb_guide {
    bj_doc *doc;
    char *buf;
    char version[64];
    int n;
    g_rec r[G_MAX];
};

/* decode one UTF-8 code point; returns length (0 on error) */
static int u8dec(const unsigned char *s, unsigned *cp) {
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) { *cp = ((s[0] & 0x1Fu) << 6) | (s[1] & 0x3Fu); return 2; }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu); return 3;
    }
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x07u) << 18) | ((s[1] & 0x3Fu) << 12) | ((s[2] & 0x3Fu) << 6) | (s[3] & 0x3Fu); return 4;
    }
    return 0;
}
static size_t u8enc(unsigned cp, char *o) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F)); return 3; }
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); o[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

void bb_guide_normalize(const char *in, char *out, size_t cap) {
    const unsigned char *s = (const unsigned char *)(in ? in : "");
    size_t k = 0;
    int space = 1;
    if (!cap) return;
    while (*s && k + 5 < cap) {
        unsigned cp;
        int l = u8dec(s, &cp);
        if (!l) { s++; continue; }
        s += l;
        if (cp == 0x064A || cp == 0x0649) cp = 0x06CC;                   /* Arabic yeh / alef maksura -> Persian yeh */
        else if (cp == 0x0643) cp = 0x06A9;                              /* Arabic kaf -> Persian keheh */
        else if (cp >= 0x06F0 && cp <= 0x06F9) cp = '0' + (cp - 0x06F0); /* Persian digits */
        else if (cp >= 0x0660 && cp <= 0x0669) cp = '0' + (cp - 0x0660); /* Arabic-Indic digits */
        else if (cp >= 'A' && cp <= 'Z') cp = cp - 'A' + 'a';
        if (cp == 0x200C || cp == 0x200D || cp == 0x0640 || (cp >= 0x064B && cp <= 0x0652) || cp == 0x0670) continue;
        if (cp < 0x80 && !((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == '-' || cp == '.')) {
            if (!space) { out[k++] = ' '; space = 1; }
            continue;
        }
        k += u8enc(cp, out + k);
        space = 0;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}

static char *norm_dup(const char *a, const char *b, const char *c, const char *d) {
    size_t n = strlen(a) + strlen(b) + strlen(c) + strlen(d) + 8, cap = n * 2 + 16;
    char *tmp = (char *)malloc(n), *o = (char *)malloc(cap + 2);
    if (!tmp || !o) { free(tmp); free(o); return NULL; }
    snprintf(tmp, n, "%s %s %s %s", a, b, c, d);
    o[0] = ' ';
    bb_guide_normalize(tmp, o + 1, cap);
    strcat(o, " ");
    free(tmp);
    return o;
}

static const char *loc_text(const bj_val *rec, const char *field, const char *locale) {
    const bj_val *f = bj_get(rec, field);
    const char *s;
    if (!f) return "";
    if (bj_is(f, BJ_STR)) return bj_str(f);
    s = bj_str(bj_get(f, locale));
    return s ? s : "";
}

bb_guide *bb_guide_load_mem(const char *json, size_t n, bbf_error *err) {
    bb_guide *g = (bb_guide *)calloc(1, sizeof *g);
    const bj_val *root, *recs, *it;
    if (!g) { bbf_err(err, BBF_E_INTERNAL, "guide", "out of memory"); return NULL; }
    g->buf = (char *)malloc(n + 1);
    if (!g->buf) { free(g); bbf_err(err, BBF_E_INTERNAL, "guide", "out of memory"); return NULL; }
    memcpy(g->buf, json, n);
    g->buf[n] = 0;
    g->doc = bj_parse(g->buf, n, 12, err);
    if (!g->doc) { bb_guide_free(g); return NULL; }
    root = bj_root(g->doc);
    if (!bj_str(bj_get(root, "schema")) || strcmp(bj_str(bj_get(root, "schema")), "blueberry.help.v1") != 0 ||
        !bj_str(bj_get(root, "index_version")) || !bj_is((recs = bj_get(root, "records")), BJ_ARR)) {
        bbf_err(err, BBF_E_FORMAT, "guide", "not a blueberry.help.v1 index");
        bb_guide_free(g);
        return NULL;
    }
    bbf_strlcpy(g->version, bj_str(bj_get(root, "index_version")), sizeof g->version);
    for (it = recs->child; it && g->n < G_MAX; it = it->next) {
        g_rec *r = &g->r[g->n];
        const char *id = bj_str(bj_get(it, "help_id")), *kind = bj_str(bj_get(it, "kind"));
        char kw[1024];
        const bj_val *k2;
        size_t kl = 0;
        if (!id || !kind || strlen(id) >= sizeof r->id) continue;
        bbf_strlcpy(r->id, id, sizeof r->id);
        bbf_strlcpy(r->kind, kind, sizeof r->kind);
        r->v = it;
        kw[0] = 0;
        k2 = bj_get(it, "keywords");
        if (k2) {
            const char *a = loc_text(it, "keywords", "en"), *b = loc_text(it, "keywords", "fa");
            kl = (size_t)snprintf(kw, sizeof kw, "%s %s", a, b);
            (void)kl;
        }
        r->norm_title = norm_dup(loc_text(it, "title", "en"), loc_text(it, "title", "fa"), id, "");
        r->norm = norm_dup(loc_text(it, "summary", "en"), loc_text(it, "summary", "fa"), kw, "");
        if (!r->norm || !r->norm_title) { bbf_err(err, BBF_E_INTERNAL, "guide", "out of memory"); bb_guide_free(g); return NULL; }
        g->n++;
    }
    return g;
}

bb_guide *bb_guide_load_file(const char *path, bbf_error *err) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    char *b;
    long n;
    bb_guide *g;
    if (!f) { bbf_err(err, BBF_E_NOT_FOUND, "guide", "help index not found"); return NULL; }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || n > 4 * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        bbf_err(err, BBF_E_FORMAT, "guide", "help index size");
        return NULL;
    }
    b = (char *)malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); bbf_err(err, BBF_E_IO, "guide", "read"); return NULL; }
    fclose(f);
    g = bb_guide_load_mem(b, (size_t)n, err);
    free(b);
    return g;
}

void bb_guide_free(bb_guide *g) {
    int i;
    if (!g) return;
    for (i = 0; i < g->n; i++) { free(g->r[i].norm); free(g->r[i].norm_title); }
    bj_free(g->doc);
    free(g->buf);
    free(g);
}

const char *bb_guide_version(const bb_guide *g) { return g ? g->version : ""; }
int bb_guide_count(const bb_guide *g) { return g ? g->n : 0; }

static const g_rec *find(const bb_guide *g, const char *id) {
    int i;
    for (i = 0; g && id && i < g->n; i++) if (!strcmp(g->r[i].id, id)) return &g->r[i];
    return NULL;
}

int bb_guide_search(const bb_guide *g, const char *query, bb_guide_hit *out, int cap) {
    char q[512], tok[128];
    int i, n = 0, j, k;
    if (!g || !query || cap <= 0) return 0;
    bb_guide_normalize(query, q, sizeof q);
    if (!q[0]) return 0;
    for (i = 0; i < g->n; i++) {
        const g_rec *r = &g->r[i];
        int score = 0;
        const char *p = q;
        if (!strcmp(r->id, query)) score += 1000;
        while (*p) {
            size_t l = strcspn(p, " ");
            char pat[132];
            if (l && l < sizeof tok) {
                memcpy(tok, p, l);
                tok[l] = 0;
                snprintf(pat, sizeof pat, " %s", tok);
                if (strstr(r->norm_title, pat)) score += 10;
                else if (strstr(r->norm_title, tok)) score += 6;
                if (strstr(r->norm, pat)) score += 3;
                else if (strstr(r->norm, tok)) score += 1;
            }
            p += l;
            while (*p == ' ') p++;
        }
        if (!score) continue;
        /* insertion by score desc, stable on record order */
        for (j = 0; j < n && out[j].score >= score; j++) {}
        if (j >= cap) continue;
        for (k = (n < cap ? n : cap - 1); k > j; k--) out[k] = out[k - 1];
        bbf_strlcpy(out[j].help_id, r->id, sizeof out[j].help_id);
        bbf_strlcpy(out[j].kind, r->kind, sizeof out[j].kind);
        out[j].score = score;
        if (n < cap) n++;
    }
    return n;
}

const char *bb_guide_text(const bb_guide *g, const char *help_id, const char *field, const char *locale) {
    const g_rec *r = find(g, help_id);
    const char *s;
    if (!r) return "";
    s = loc_text(r->v, field, locale && !strcmp(locale, "fa") ? "fa" : "en");
    return s ? s : "";
}

const char *bb_guide_screen(const bb_guide *g, const char *route_id) {
    int i;
    for (i = 0; g && route_id && i < g->n; i++) {
        const char *rt = bj_str(bj_get(g->r[i].v, "screen"));
        if (!strcmp(g->r[i].kind, "screen") && rt && !strcmp(rt, route_id)) return g->r[i].id;
    }
    return "";
}

const char *bb_guide_reason(const bb_guide *g, const char *reason_code) {
    int i;
    for (i = 0; g && reason_code && i < g->n; i++) {
        const char *rc = bj_str(bj_get(g->r[i].v, "reason_code"));
        if (!strcmp(g->r[i].kind, "troubleshoot") && rc && !strcmp(rc, reason_code)) return g->r[i].id;
    }
    return "";
}

int bb_guide_routes(const bb_guide *g, const char *help_id, char out[][16], int cap) {
    const g_rec *r = find(g, help_id);
    const bj_val *a, *it;
    int n = 0;
    if (!r || !bj_is((a = bj_get(r->v, "routes")), BJ_ARR)) return 0;
    for (it = a->child; it && n < cap; it = it->next) {
        const char *s = bj_str(it);
        if (s && strlen(s) < 16) bbf_strlcpy(out[n++], s, 16);
    }
    return n;
}
