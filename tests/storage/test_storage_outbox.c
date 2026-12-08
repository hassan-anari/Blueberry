/* TB-006 / C2-C3 transactional outbox. The remote side is a DETERMINISTIC FAKE ADAPTER defined in this file (in-memory,
 * no network). It proves the local contract only; live sync isolation/conflict/reconciliation is TB-009 (Phase 03).
 * Covered: atomic local change + outbox record (incl. process killed between them), duplicate idempotency, exact ack,
 * typed failures, explicit conflict without overwriting local data, per-entity ordering across retries, interrupted
 * outbox (killed while in flight) -> unknown -> reconcile without a second remote effect, brand-scoped op access. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>

static const char *g_self;

/* ---------------------------------------------------------------- fake remote adapter (tests only) */
typedef enum { F_NONE, F_DROP_REQUEST, F_DROP_RESPONSE, F_DUPLICATE, F_503 } fault;
typedef struct fake_remote {
    char keys[64][192]; int nkeys;                   /* applied idempotency keys (dedupe) */
    char ents[16][37]; int64_t revs[16]; int nents;  /* remote entity revisions */
    int effects;                                     /* number of distinct effects applied */
    fault next;
} fake_remote;
static int64_t *remote_rev(fake_remote *r, const char *id) {
    int i;
    for (i = 0; i < r->nents; i++) if (!strcmp(r->ents[i], id)) return &r->revs[i];
    bbf_strlcpy(r->ents[r->nents], id, 37);
    r->revs[r->nents] = -1;
    return &r->revs[r->nents++];
}
static int applied(fake_remote *r, const char *key) {
    int i;
    for (i = 0; i < r->nkeys; i++) if (!strcmp(r->keys[i], key)) return 1;
    return 0;
}
/* HTTP-like: 201 applied, 208 duplicate, 409 conflict; 0 = no response after the effect; -1 = never reached; 503 */
static int remote_handle(fake_remote *r, const bbf_outbox_op *op) {
    int64_t *rr;
    if (applied(r, op->idempotency_key)) return 208;
    rr = remote_rev(r, op->entity_id);
    if (*rr >= 0 && *rr != op->entity_rev - 1) return 409;
    *rr = op->entity_rev;
    bbf_strlcpy(r->keys[r->nkeys++], op->idempotency_key, 192);
    r->effects++;
    return 201;
}
static int remote_send(fake_remote *r, const bbf_outbox_op *op) {
    fault f = r->next;
    int code;
    r->next = F_NONE;
    if (f == F_DROP_REQUEST) return -1;
    if (f == F_503) return 503;
    code = remote_handle(r, op);
    if (f == F_DUPLICATE) remote_handle(r, op);
    if (f == F_DROP_RESPONSE) return 0;
    return code;
}
/* one sync pass: maps transport outcomes onto the storage outbox primitives; returns ops attempted */
static int sync_once(bbf_store *s, const bbf_scope *sc, fake_remote *r, int64_t now) {
    bbf_outbox_op op;
    bbf_error e;
    int n = 0;
    for (;;) {
        int code;
        char cid[37];
        BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
        if (bbf_outbox_claim(s, sc, now, &op, &e) != BBF_OK) break;
        n++;
        code = remote_send(r, &op);
        if (code == 201 || code == 208) CHECK(bbf_outbox_ack(s, sc, op.op_id, op.entity_rev, "remote-ref", &e) == BBF_OK);
        else if (code == -1 || code == 503) CHECK(bbf_outbox_fail(s, sc, op.op_id, BBF_OUTBOX_RETRY, "transient", now + 1000, &e) == BBF_OK);
        else if (code == 0) CHECK(bbf_outbox_fail(s, sc, op.op_id, BBF_OUTBOX_UNKNOWN, "no response after send", 0, &e) == BBF_OK);
        else if (code == 409) CHECK(bbf_outbox_conflict(s, sc, op.op_id, *remote_rev(r, op.entity_id), "remote diverged", cid, &e) == BBF_OK);
        if (n > 50) break;
    }
    return n;
}

/* ---------------------------------------------------------------- helpers */
typedef struct fx { char ws[37], a[37], b[37], ca[37]; } fx;
static bbf_store *setup(stg_env *v, fx *f, bbf_scope *sa, bbf_scope *sb) {
    bbf_error e;
    int64_t rev;
    bbf_store *s;
    char p[BB_STG_PATH_MAX];
    CHECK(bbf_store_create_workspace(&v->cfg, "outbox", f->ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, f->ws, &e);
    if (!s) return NULL;
    CHECK(bbf_brand_create(s, "A", "fa", f->a, &e) == BBF_OK);
    CHECK(bbf_brand_create(s, "B", "fa", f->b, &e) == BBF_OK);
    stg_scope(s, f->a, sa);
    stg_scope(s, f->b, sb);
    CHECK(bbf_content_create(s, sa, "local title", f->ca, &rev, &e) == BBF_OK);
    bb_stg_join(p, sizeof p, v->root, "fx.txt");
    {
        char line[200];
        snprintf(line, sizeof line, "%s %s %s", f->ws, f->a, f->ca);
        stg_write_text(p, line);
    }
    return s;
}
static long long q(bbf_store *s, const char *sql) { return stg_sql_int(s, sql); }

static void test_atomic(stg_env *v) {
    fx f;
    bbf_scope sa, sb;
    bbf_error e;
    char op[37];
    int64_t nr = 0;
    bbf_store *s = setup(v, &f, &sa, &sb);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 1, "{\"title\":\"synced\"}", "metadata.update", &nr, op, &e) == BBF_OK && nr == 2);
    CHECK(q(s, "SELECT count(*) FROM pending_operation WHERE entity_rev=2 AND state='pending' AND payload='{\"title\":\"synced\"}'") == 1);
    /* stale base: neither the change nor an operation */
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 1, "{\"title\":\"stale\"}", "metadata.update", &nr, op, &e) == BBF_E_CONFLICT && op[0] == 0);
    CHECK(q(s, "SELECT count(*) FROM pending_operation") == 1 && q(s, "SELECT rev FROM content_item") == 2);
    bbf_store_close(s);
    /* killed between the local change and the enqueue / before COMMIT: after restart neither exists */
    {
        static const char *points[] = { "storage.atomic.after_change", "storage.atomic.after_enqueue", "storage.tx.before_commit" };
        int i;
        for (i = 0; i < 3; i++) {
            fx g;
            bbf_store *t;
            bbf_scope ta, tb;
            stg_env w;
            char nm[32];
            snprintf(nm, sizeof nm, "outbox crash %d", i);
            stg_env_init(&w, nm);
            t = setup(&w, &g, &ta, &tb);
            bbf_store_close(t);
            CHECK_EQ_INT(stg_child(g_self, "synced", w.root, points[i]), 77);
            t = bbf_store_open(&w.cfg, g.ws, &e);
            CHECK(t != NULL);
            if (!t) continue;
            CHECK_EQ_INT(q(t, "SELECT rev FROM content_item"), 1);
            CHECK_EQ_INT(q(t, "SELECT count(*) FROM content_revision"), 1);
            CHECK_EQ_INT(q(t, "SELECT count(*) FROM pending_operation"), 0);
            bbf_store_close(t);
            /* and without a crash the same child commits both */
            CHECK_EQ_INT(stg_child(g_self, "synced", w.root, NULL), 0);
            t = bbf_store_open(&w.cfg, g.ws, &e);
            CHECK(t && q(t, "SELECT rev FROM content_item") == 2 && q(t, "SELECT count(*) FROM pending_operation WHERE entity_rev=2") == 1);
            bbf_store_close(t);
            stg_rmtree(w.root);
        }
    }
}

static void test_idempotency_and_ack(stg_env *v) {
    fx f;
    bbf_scope sa, sb;
    bbf_error e;
    char op1[37], op2[37];
    bbf_outbox_op op;
    bbf_store *s = setup(v, &f, &sa, &sb);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", f.ca, 1, "metadata.update", "{\"a\":1}", op1, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", f.ca, 1, "metadata.update", "{ \"a\" : 1 }", op2, &e) == BBF_OK);
    CHECK(!strcmp(op1, op2));                                          /* same effect -> same operation */
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", f.ca, 1, "metadata.update", "{\"a\":2}", op2, &e) == BBF_E_CONFLICT);
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", f.ca, 1, "bad kind!", "{}", op2, &e) == BBF_E_ARG);
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", f.ca, 1, "x.y", "{broken", op2, &e) == BBF_E_FORMAT);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation"), 1);
    /* claim is durable before return; ack must name the exact revision */
    BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
    CHECK(bbf_outbox_claim(s, &sa, 0, &op, &e) == BBF_OK && !strcmp(op.op_id, op1) && op.entity_rev == 1 && op.attempts == 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='in_flight' AND attempts=1"), 1);
    CHECK(bbf_outbox_claim(s, &sa, 0, &op, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_outbox_ack(s, &sb, op1, 1, "r", &e) == BBF_E_NOT_FOUND);                 /* other brand: invisible */
    CHECK(bbf_outbox_get_json(s, &sb, op1, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bbf_outbox_ack(s, &sa, op1, 2, "r", &e) == BBF_E_CONFLICT);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='in_flight' AND acked_rev IS NULL"), 1);
    CHECK(bbf_outbox_ack(s, &sa, op1, 1, "remote-1", &e) == BBF_OK);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='succeeded' AND acked_rev=1 AND remote_ref='remote-1'"), 1);
    CHECK(bbf_outbox_ack(s, &sa, op1, 1, "again", &e) == BBF_E_STATE);
    CHECK((stg_sql_exec(s, "UPDATE pending_operation SET state='pending'") & 0xff) == SQLITE_CONSTRAINT);   /* final */
    CHECK((stg_sql_exec(s, "UPDATE pending_operation SET payload='{}'") & 0xff) == SQLITE_CONSTRAINT);     /* immutable */
    CHECK(bbf_outbox_fail(s, &sa, op1, 99, "x", 0, &e) == BBF_E_ARG);
    bbf_store_close(s);
}

static void test_ordering_and_faults(stg_env *v) {
    fx f;
    bbf_scope sa, sb;
    bbf_error e;
    char op[37], cy[37];
    int64_t r = 1, rev;
    int i;
    bbf_outbox_op o;
    fake_remote rem;
    bbf_store *s = setup(v, &f, &sa, &sb);
    if (!s) { CHECK(0); return; }
    memset(&rem, 0, sizeof rem);
    for (i = 0; i < 3; i++) CHECK(bbf_content_update_synced(s, &sa, f.ca, r, "{\"status\":\"in_progress\"}", "metadata.update", &r, op, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sa, "second entity", cy, &rev, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", cy, 1, "entity.create", "{}", op, &e) == BBF_OK);
    /* X@2 fails transiently -> X@3/X@4 must wait behind it; Y may go */
    BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
    CHECK(bbf_outbox_claim(s, &sa, 1000, &o, &e) == BBF_OK && o.entity_rev == 2 && !strcmp(o.entity_id, f.ca));
    CHECK(bbf_outbox_fail(s, &sa, o.op_id, BBF_OUTBOX_RETRY, "503", 5000, &e) == BBF_OK);
    CHECK(bbf_outbox_claim(s, &sa, 1000, &o, &e) == BBF_OK && !strcmp(o.entity_id, cy));
    CHECK(bbf_outbox_ack(s, &sa, o.op_id, 1, "ry", &e) == BBF_OK);
    CHECK(bbf_outbox_claim(s, &sa, 1000, &o, &e) == BBF_E_NOT_FOUND);                      /* X@2 not due yet */
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, f.ws, &e);                                                 /* order survives restart */
    if (!s) { CHECK(0); return; }
    CHECK(bbf_outbox_claim(s, &sa, 6000, &o, &e) == BBF_OK && o.entity_rev == 2 && o.attempts == 2);
    rem.next = F_DUPLICATE;                                                                /* delivered twice */
    CHECK(remote_send(&rem, &o) == 201);
    CHECK(bbf_outbox_ack(s, &sa, o.op_id, 2, "rx2", &e) == BBF_OK);
    CHECK_EQ_INT(rem.effects, 1);
    rem.next = F_503;
    CHECK(sync_once(s, &sa, &rem, 6000) == 1);                                             /* X@3 -> retry_wait */
    CHECK(sync_once(s, &sa, &rem, 8000) == 2);                                             /* X@3, X@4 */
    {
        char *t = stg_sql_text(s, "SELECT group_concat(entity_rev||':'||state, ',') FROM (SELECT * FROM pending_operation ORDER BY seq)");
        CHECK(t && !strcmp(t, "2:succeeded,3:succeeded,4:succeeded,1:succeeded"));
        bbf_free(t);
    }
    CHECK_EQ_INT(rem.effects, 3);
    /* remote diverged: typed conflict, local data untouched, later ops of that entity held */
    *remote_rev(&rem, f.ca) = 9;
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 4, "{\"title\":\"mine\"}", "metadata.update", &r, op, &e) == BBF_OK);
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 5, "{\"title\":\"mine2\"}", "metadata.update", &r, op, &e) == BBF_OK);
    CHECK(sync_once(s, &sa, &rem, 9000) == 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='conflict' AND entity_rev=5"), 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM conflict WHERE local_rev=5 AND remote_rev=9 AND resolved_ms IS NULL"), 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity_rev=6"), 1);
    {
        char *t = stg_sql_text(s, "SELECT title FROM content_item WHERE rev=6");
        CHECK(t && !strcmp(t, "mine2"));                                                   /* never overwritten */
        bbf_free(t);
    }
    bbf_store_close(s);
}

static void test_interrupted_replay(stg_env *v) {
    fx f;
    bbf_scope sa, sb;
    bbf_error e;
    char op[37];
    int64_t r;
    bbf_outbox_op o;
    fake_remote rem;
    bbf_store *s = setup(v, &f, &sa, &sb);
    if (!s) { CHECK(0); return; }
    memset(&rem, 0, sizeof rem);
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 1, "{\"title\":\"t2\"}", "metadata.update", &r, op, &e) == BBF_OK);
    bbf_store_close(s);
    /* child claims the op (durable in_flight) and dies before any answer */
    CHECK_EQ_INT(stg_child(g_self, "claim", v->root, "test.after_claim"), 77);
    s = bbf_store_open(&v->cfg, f.ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(stg_contains(bbf_store_open_report(s), "marked unknown"));
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='unknown' AND attempts=1"), 1);
    BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_E_NOT_FOUND);                         /* never blind-retried */
    /* the remote had in fact applied it (lost response): reconcile -> succeeded, still one effect */
    {
        bbf_outbox_op same;
        memset(&same, 0, sizeof same);
        {
            char *k = stg_sql_text(s, "SELECT idempotency_key FROM pending_operation");
            char *id = stg_sql_text(s, "SELECT entity_id FROM pending_operation");
            bbf_strlcpy(same.idempotency_key, k ? k : "", sizeof same.idempotency_key);
            bbf_strlcpy(same.entity_id, id ? id : "", sizeof same.entity_id);
            same.entity_rev = 2;
            bbf_free(k); bbf_free(id);
        }
        CHECK(remote_handle(&rem, &same) == 201);
        CHECK(applied(&rem, same.idempotency_key));
    }
    {
        char *opid = stg_sql_text(s, "SELECT op_id FROM pending_operation");
        CHECK(bbf_outbox_reconcile(s, &sb, opid, 1, "r", &e) == BBF_E_NOT_FOUND);            /* scoped */
        CHECK(bbf_outbox_reconcile(s, &sa, opid, 1, "remote-recon", &e) == BBF_OK);
        CHECK(bbf_outbox_reconcile(s, &sa, opid, 1, "remote-recon", &e) == BBF_E_STATE);
        bbf_free(opid);
    }
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='succeeded' AND acked_rev=2"), 1);
    CHECK_EQ_INT(rem.effects, 1);
    /* second case: remote never saw it -> back to pending -> sent exactly once */
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 2, "{\"title\":\"t3\"}", "metadata.update", &r, op, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_OK);
    rem.next = F_DROP_REQUEST;
    CHECK(remote_send(&rem, &o) == -1);
    CHECK(bbf_outbox_fail(s, &sa, o.op_id, BBF_OUTBOX_UNKNOWN, "timeout", 0, &e) == BBF_OK);
    CHECK(bbf_outbox_reconcile(s, &sa, o.op_id, applied(&rem, o.idempotency_key), NULL, &e) == BBF_OK);
    CHECK(sync_once(s, &sa, &rem, 0) == 1);
    CHECK_EQ_INT(rem.effects, 2);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='succeeded'"), 2);
    /* lost response on a live run: unknown, then reconcile proves it applied -> no second effect */
    CHECK(bbf_content_update_synced(s, &sa, f.ca, 3, "{\"title\":\"t4\"}", "metadata.update", &r, op, &e) == BBF_OK);
    rem.next = F_DROP_RESPONSE;
    CHECK(sync_once(s, &sa, &rem, 0) == 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='unknown'"), 1);
    CHECK(bbf_outbox_reconcile(s, &sa, op, 1, "r4", &e) == BBF_OK);
    CHECK(sync_once(s, &sa, &rem, 0) == 0);
    CHECK_EQ_INT(rem.effects, 3);
    bbf_store_close(s);
}

static int child(const char *mode, const char *root) {
    stg_env w;
    char p[BB_STG_PATH_MAX], *txt = NULL, ws[37], a[37], ca[37], op[37];
    size_t n;
    bbf_error e;
    bbf_store *s;
    bbf_scope sa;
    int64_t r;
    if (!root) return 9;                                   /* command line not readable as UTF-16 */
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "fx.txt");
    if (bb_stg_read_file(p, &txt, &n, 400) || sscanf(txt, "%36s %36s %36s", ws, a, ca) != 3) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);
    if (!s) return 3;
    if (bbf_scope_for(s, a, &sa, &e)) return 4;
    if (!strcmp(mode, "synced")) {
        if (bbf_content_update_synced(s, &sa, ca, 1, "{\"title\":\"child\"}", "metadata.update", &r, op, &e)) return 5;
    } else {
        bbf_outbox_op o;
        BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
        if (bbf_outbox_claim(s, &sa, 0, &o, &e)) return 6;
        bbf_crash_point("test.after_claim");               /* request "sent", process dies before any answer */
    }
    bbf_store_close(s);
    return 0;
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(argv[1], stg_arg(argc, argv, 2));
    printf("NOTE remote side = deterministic in-memory fake adapter (no network); live sync is TB-009, Phase 03\n");
    stg_env_init(&v, "outbox a"); test_atomic(&v); stg_rmtree(v.root);
    stg_env_init(&v, "outbox b"); test_idempotency_and_ack(&v); stg_rmtree(v.root);
    stg_env_init(&v, "outbox c"); test_ordering_and_faults(&v); stg_rmtree(v.root);
    stg_env_init(&v, "outbox d"); test_interrupted_replay(&v); stg_rmtree(v.root);
    return CHECK_DONE("test_storage_outbox");
}
