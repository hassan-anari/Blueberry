/* Revision-aware reconciliation boundary (SPEC §4.6, sync.v1.json ReconcileResult). Owner: A-CORE. PH03-CR-001.
 * Decides the outbox transition for one `unknown` op from ONE server answer, never by guessing: an answer that does not
 * exactly match the query (key, op id, ACK revision and digest, required members, state-dependent constraints) is
 * unprocessable and maps to CONFLICT (never resent, the user resolves). Storage (C) performs the transition. */
#include "bbf/bbf_api.h"
#include "bbf_json.h"
#include <string.h>

static int sha_ok(const char *s) {
    int i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

static int decide(const bbf_api_reconcile_query *q, const bj_val *r, bbf_api_reconcile_decision *o) {
    const bj_val *head = bj_get(r, "server_head"), *ar = bj_get(r, "acked_rev"), *as = bj_get(r, "acked_sha256"),
                 *ss = bj_get(r, "server_seq"), *se = bj_get(r, "same_effect"), *ev = bj_get(r, "evidence");
    const char *state = bj_str(bj_get(r, "state")), *evidence = bj_str(ev), *key = bj_str(bj_get(r, "idempotency_key")),
               *op = bj_str(bj_get(r, "op_id"));
    int64_t v;
    /* required members (reader profile keeps `required`) */
    if (!state || !evidence || !key || !op || !ar || !as || !ss || !head || !se) return 0;
    if (strcmp(key, q->idempotency_key) || strcmp(op, q->op_id)) return 0;
    bbf_strlcpy(o->reason, state, sizeof o->reason);
    if (bj_is(head, BJ_OBJ)) {
        const bj_val *hd = bj_get(head, "deleted");
        const char *hs = bj_str(bj_get(head, "sha256"));
        if (!bj_int(bj_get(head, "rev"), &v) || v < 1 || !hs || !sha_ok(hs) || !(bj_is(hd, BJ_TRUE) || bj_is(hd, BJ_FALSE))) return 0;
        o->head_rev = v;
        bbf_strlcpy(o->head_sha256, hs, sizeof o->head_sha256);
        o->head_deleted = bj_is(hd, BJ_TRUE);
    } else if (!bj_is(head, BJ_NULL)) {
        return 0;
    }
    if (!strcmp(state, "applied")) {
        int64_t seq;
        if (strcmp(evidence, "idempotency_record") && strcmp(evidence, "revision_history")) return 0;
        if (!bj_int(ar, &v) || v != q->entity_rev || !bj_int(ss, &seq) || seq < 1) return 0;
        if (q->is_delete) { if (!bj_is(as, BJ_NULL)) return 0; }           /* a delete is identified by its op, never a digest */
        else if (!bj_str(as) || !q->sha256 || strcmp(bj_str(as), q->sha256)) return 0;
        o->outcome = BBF_API_RECONCILE_SUCCEEDED;
        o->acked_rev = v;
        bbf_strlcpy(o->acked_sha256, q->is_delete ? "" : q->sha256, sizeof o->acked_sha256);
        return 1;
    }
    if (!bj_is(ar, BJ_NULL) || !bj_is(as, BJ_NULL)) return 0;               /* else-branch of the schema's allOf */
    if (!strcmp(state, "not_applied")) {
        if (strcmp(evidence, "revision_history")) return 0;                 /* missing/expired evidence is never not_applied */
        if (o->head_rev >= q->entity_rev) return 0;                         /* inconsistent: the rev may exist */
        o->outcome = BBF_API_RECONCILE_PENDING;
        return 1;
    }
    if (!strcmp(state, "in_progress")) { o->outcome = BBF_API_RECONCILE_STAY_UNKNOWN; return 1; }
    if (!strcmp(state, "superseded")) {
        if (o->head_rev < 1) return 0;
        o->outcome = bj_is(se, BJ_TRUE) ? BBF_API_RECONCILE_CONFLICT_SAME_EFFECT : BBF_API_RECONCILE_CONFLICT;
        return 1;
    }
    /* indeterminate, and any state this reader does not know (read as indeterminate, SPEC §4.6) */
    o->outcome = BBF_API_RECONCILE_CONFLICT;
    return 1;
}

int bbf_api_reconcile_decide(const bbf_api_reconcile_query *q, const char *json, size_t len, bbf_api_reconcile_decision *o) {
    bj_doc *d;
    int ok;
    if (!o || o->abi != 1 || o->size < (uint32_t)sizeof *o) return BBF_E_INCOMPATIBLE;
    if (!q || q->abi != 1 || q->size < (uint32_t)sizeof *q) return BBF_E_INCOMPATIBLE;
    if (!q->idempotency_key || !q->op_id || !q->entity || !q->entity_id || q->entity_rev < 1) return BBF_E_ARG;
    if (q->is_delete ? q->sha256 != NULL : !sha_ok(q->sha256)) return BBF_E_ARG;   /* sha256 null exactly for a delete */
    { uint32_t a = o->abi, s = o->size; memset(o, 0, sizeof *o); o->abi = a; o->size = s; }
    o->head_rev = -1;
    o->outcome = BBF_API_RECONCILE_CONFLICT;
    bbf_strlcpy(o->reason, "unprocessable", sizeof o->reason);
    if (!json || !(d = bj_parse(json, len, 16, NULL))) return BBF_OK;       /* unprocessable answer: conflict, never resent */
    ok = bj_is(bj_root(d), BJ_OBJ) && decide(q, bj_root(d), o);
    bj_free(d);
    if (!ok) {
        o->outcome = BBF_API_RECONCILE_CONFLICT;
        o->acked_rev = 0;
        o->acked_sha256[0] = 0;
        bbf_strlcpy(o->reason, "unprocessable", sizeof o->reason);
    }
    return BBF_OK;
}
