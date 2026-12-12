/* BB-SYNC-I01 — canonical storage emission boundary (see bb_stg_emit.h). Storage-private; no public header, contract,
 * migration or outbox state changes: classification and holds are computed from stored state on every use, so they
 * survive restart, re-open, logout/login and every store handle without anything to keep in sync. */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_emit.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef BB_STG_TEST_HOOKS
#define TEST_SLOTS 4
static const bb_emit_class *g_test_class[TEST_SLOTS];
void bb_stg_test_emit_class(const bb_emit_class *extra) {
    size_t i;
    for (i = 0; i < TEST_SLOTS; i++) g_test_class[i] = i ? NULL : extra;
}
void bb_stg_test_emit_classes(const bb_emit_class *const *extra, size_t n) {
    size_t i;
    for (i = 0; i < TEST_SLOTS; i++) g_test_class[i] = extra && i < n ? extra[i] : NULL;
}
void bb_stg_test_emit_forget_session(bbf_store *s) {
    if (!s) return;
    s->emit_session = 0;
    s->emit_origin[0] = s->emit_version[0] = 0;
    s->emit_read_ms = 0;
}
#define TEST_CLASS(k) g_test_class[k]
#else
#define TEST_SLOTS 1
#define TEST_CLASS(k) ((void)(k), (const bb_emit_class *)0)
#endif

/* every registered class, then the test classes (tests only) */
static const bb_emit_class *class_at(size_t i) {
    if (i < BB_STG_EMIT_NCLASSES) return &BB_STG_EMIT_CLASSES[i];
    if (i < BB_STG_EMIT_NCLASSES + TEST_SLOTS) return TEST_CLASS(i - BB_STG_EMIT_NCLASSES);
    return NULL;
}
#define NCLASS_SLOTS (BB_STG_EMIT_NCLASSES + TEST_SLOTS)

/* ------------------------------------------------------------------ versions */
static int parse3(const char *v, long p[3]) {
    int k;
    if (!v) return 0;
    for (k = 0; k < 3; k++) {
        int d = 0;
        p[k] = 0;
        while (*v >= '0' && *v <= '9') { p[k] = p[k] * 10 + (*v - '0'); v++; if (++d > 6) return 0; }
        if (!d) return 0;
        if (k < 2) { if (*v != '.') return 0; v++; }
    }
    return *v == 0;
}
int bb_stg_emit_version_ge(const char *v, const char *since) {
    long a[3], b[3];
    int k;
    if (!parse3(v, a) || !parse3(since, b)) return 0;
    for (k = 0; k < 3; k++) if (a[k] != b[k]) return a[k] > b[k];
    return 1;
}

/* ------------------------------------------------------------------ capability evidence */
typedef struct cap_rec {
    int found;
    char state[16], origin[256], version[24], account[37], tenant[37], reason[64];
    int64_t read_ms;
} cap_rec;

static void cap_load(bbf_store *s, cap_rec *c) {
    sqlite3_stmt *st;
    memset(c, 0, sizeof *c);
    if (!s || s->schema < 2) return;
    st = bb_stg_prep(s->db, "SELECT json_extract(v,'$.state'), json_extract(v,'$.origin'), json_extract(v,'$.domain_version'),"
                            " json_extract(v,'$.account_id'), json_extract(v,'$.tenant_id'), json_extract(v,'$.read_ms'), json_extract(v,'$.reason')"
                            " FROM workspace_setting WHERE k=? AND json_valid(v)", "s", BB_STG_EMIT_CAP_KEY);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        c->found = 1;
        bbf_strlcpy(c->state, bb_stg_col(st, 0), sizeof c->state);
        bbf_strlcpy(c->origin, bb_stg_col(st, 1), sizeof c->origin);
        bbf_strlcpy(c->version, bb_stg_col(st, 2), sizeof c->version);
        bbf_strlcpy(c->account, bb_stg_col(st, 3), sizeof c->account);
        bbf_strlcpy(c->tenant, bb_stg_col(st, 4), sizeof c->tenant);
        c->read_ms = sqlite3_column_int64(st, 5);
        bbf_strlcpy(c->reason, bb_stg_col(st, 6), sizeof c->reason);
    }
    sqlite3_finalize(st);
}

static int cap_put(bbf_store *s, const char *state, const char *origin, const char *version, const char *account, const char *tenant,
                   int64_t read_ms, const char *reason, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO workspace_setting VALUES(?1, json_object('format','" BB_STG_EMIT_FORMAT "','state',?2,'origin',?3,'domain_version',?4,"
        "'account_id',?5,'tenant_id',?6,'read_ms',?7,'reason',?8), ?9) ON CONFLICT(k) DO UPDATE SET v=excluded.v, updated_ms=excluded.updated_ms",
        "ssssssIsI", BB_STG_EMIT_CAP_KEY, state, origin ? origin : "", version ? version : "", account ? account : "", tenant ? tenant : "",
        read_ms, reason ? reason : "", bbf_unix_ms()));
    return rc ? bb_stg_map(s->db, rc, err, "capability evidence") : BBF_OK;
}

static int id_ok(const char *v) { return !v || !v[0] || bb_stg_valid_id(v); }

int bb_sync_capability_record(bbf_store *s, const char *origin, const char *domain_version, const char *account_id, const char *tenant_id,
                              bbf_error *err) {
    int rc;
    int64_t now = bbf_unix_ms();
    const char *v = domain_version && domain_version[0] ? domain_version : "";
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (!origin || !origin[0] || strlen(origin) >= sizeof s->emit_origin) return bbf_err(err, BBF_E_ARG, "storage", "capability evidence needs the server origin");
    if (strlen(v) >= sizeof s->emit_version || !id_ok(account_id) || !id_ok(tenant_id))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid capability evidence");
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "capability evidence requires schema 2");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    {
        cap_rec c;
        cap_load(s, &c);
        if (c.found && c.read_ms >= now) now = c.read_ms + 1;   /* strictly newer than any earlier record: supersedes it */
    }
    rc = cap_put(s, (account_id && account_id[0] && tenant_id && tenant_id[0]) ? "bound" : "unbound", origin, v, account_id, tenant_id, now, NULL, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) { s->emit_session = 0; return rc; }
    s->emit_session = 1;
    bbf_strlcpy(s->emit_origin, origin, sizeof s->emit_origin);
    bbf_strlcpy(s->emit_version, v, sizeof s->emit_version);
    s->emit_read_ms = now;
    return BBF_OK;
}

int bb_sync_capability_invalidate(bbf_store *s, const char *reason, bbf_error *err) {
    cap_rec c;
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    s->emit_session = 0;   /* first: whatever happens below, this handle no longer trusts it */
    s->emit_origin[0] = s->emit_version[0] = 0;
    s->emit_read_ms = 0;
    if (s->schema < 2) return BBF_OK;
    if (reason && strlen(reason) > 63) return bbf_err(err, BBF_E_ARG, "storage", "reason too long");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    cap_load(s, &c);
    rc = c.found ? cap_put(s, "invalidated", c.origin, c.version, c.account, c.tenant, c.read_ms, reason ? reason : "invalidated", err)
                 : cap_put(s, "invalidated", "", "", "", "", 0, reason ? reason : "invalidated", err);
    return bb_stg_wend(s, rc, err);
}

static int sync_identity(bbf_store *s, char link[16], char account[37], char tenant[37]) {
    sqlite3_stmt *st;
    int found = 0;
    link[0] = account[0] = tenant[0] = 0;
    if (s->schema < BB_STG_SCHEMA_SYNC) return 0;
    st = bb_stg_prep(s->db, "SELECT link_state, account_id, tenant_id FROM sync_state WHERE workspace_id=?", "s", s->id);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        bbf_strlcpy(link, bb_stg_col(st, 0), 16);
        bbf_strlcpy(account, bb_stg_col(st, 1), 37);
        bbf_strlcpy(tenant, bb_stg_col(st, 2), 37);
    }
    sqlite3_finalize(st);
    return found;
}

int bb_sync_capability_check(bbf_store *s, const char *since, const char *account_id, const char *tenant_id, char *why, char *version) {
    cap_rec c;
    char link[16], acc[37], ten[37];
    const char *r = NULL;
    int out = BB_EMIT_CAP_UNKNOWN;
    if (why) why[0] = 0;
    if (version) version[0] = 0;
    if (!s) { if (why) bbf_strlcpy(why, "no_workspace", 96); return BB_EMIT_CAP_UNKNOWN; }
    cap_load(s, &c);
    if (version && c.found) bbf_strlcpy(version, c.version, 24);
    if (!s->emit_session) r = c.found && !strcmp(c.state, "invalidated") ? "invalidated" : "not_read_in_this_session";
    else if (!c.found) r = "no_record";
    else if (!strcmp(c.state, "invalidated")) r = "invalidated";
    else if (strcmp(c.origin, s->emit_origin) || c.read_ms != s->emit_read_ms || strcmp(c.version, s->emit_version)) r = "superseded";
    else if (strcmp(c.state, "bound") || !c.account[0] || !c.tenant[0]) r = "unbound";
    else {
        const char *ea = account_id, *et = tenant_id;
        if (!ea || !et) {
            if (sync_identity(s, link, acc, ten) && strcmp(link, "local")) { ea = acc; et = ten; }
        }
        if (ea && ea[0] && strcmp(ea, c.account)) r = "account_mismatch";
        else if (et && et[0] && strcmp(et, c.tenant)) r = "tenant_mismatch";
        else if (!c.version[0]) r = "version_unknown";
        else if (!bb_stg_emit_version_ge(c.version, "0.0.0")) r = "version_unparsable";
        else out = bb_stg_emit_version_ge(c.version, since) ? BB_EMIT_CAP_COMPATIBLE : BB_EMIT_CAP_INCOMPATIBLE;
        if (out == BB_EMIT_CAP_INCOMPATIBLE) r = "version_older";
    }
    if (why && r) bbf_strlcpy(why, r, 96);
    return out;
}

static const char *cap_name(int c) { return c == BB_EMIT_CAP_COMPATIBLE ? "compatible" : c == BB_EMIT_CAP_INCOMPATIBLE ? "incompatible" : "unknown"; }

char *bb_sync_capability_json(bbf_store *s, bbf_error *err) {
    cap_rec c;
    bb_stg_buf b;
    char why[96], ver[24];
    size_t i;
    int worst = BB_EMIT_CAP_COMPATIBLE;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    cap_load(s, &c);
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"format\":\"" BB_STG_EMIT_FORMAT "\",\"gates\":[");
    for (i = 0; i < BB_STG_EMIT_NGATES; i++) {
        int g = bb_sync_capability_check(s, BB_STG_EMIT_GATES[i].since, NULL, NULL, why, ver);
        if (i) bb_stg_buf_add(&b, ",");
        bb_stg_buf_add(&b, "{\"name\":"); bb_stg_buf_json_str(&b, BB_STG_EMIT_GATES[i].name);
        bb_stg_buf_add(&b, ",\"since\":"); bb_stg_buf_json_str(&b, BB_STG_EMIT_GATES[i].since);
        bb_stg_buf_add(&b, ",\"state\":"); bb_stg_buf_json_str(&b, cap_name(g));
        bb_stg_buf_add(&b, ",\"reason\":"); bb_stg_buf_json_str(&b, why);
        bb_stg_buf_add(&b, "}");
        if (g != BB_EMIT_CAP_COMPATIBLE && (worst == BB_EMIT_CAP_COMPATIBLE || g == BB_EMIT_CAP_UNKNOWN)) worst = g;
    }
    (void)bb_sync_capability_check(s, "0.0.0", NULL, NULL, why, ver);   /* the evidence itself (any version) */
    bb_stg_buf_add(&b, "],\"state\":"); bb_stg_buf_json_str(&b, cap_name(why[0] ? BB_EMIT_CAP_UNKNOWN : worst));
    bb_stg_buf_add(&b, ",\"reason\":"); bb_stg_buf_json_str(&b, why[0] ? why : c.reason);
    bb_stg_buf_add(&b, ",\"record\":"); bb_stg_buf_json_str(&b, c.found ? c.state : "none");
    bb_stg_buf_add(&b, ",\"record_reason\":"); bb_stg_buf_json_str(&b, c.reason);
    bb_stg_buf_add(&b, ",\"origin\":"); bb_stg_buf_json_str(&b, c.origin);
    bb_stg_buf_add(&b, ",\"domain_version\":"); bb_stg_buf_json_str(&b, c.version);
    bb_stg_buf_add(&b, ",\"account_id\":"); bb_stg_buf_json_str(&b, c.account);
    bb_stg_buf_add(&b, ",\"tenant_id\":"); bb_stg_buf_json_str(&b, c.tenant);
    {
        char n[32];
        snprintf(n, sizeof n, "%lld", (long long)c.read_ms);
        bb_stg_buf_add(&b, ",\"read_ms\":"); bb_stg_buf_add(&b, n);
    }
    bb_stg_buf_add(&b, ",\"session\":"); bb_stg_buf_add(&b, s->emit_session ? "true" : "false");
    bb_stg_buf_add(&b, "}");
    {
        char *out = bb_stg_buf_take(&b);
        if (!out) bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
        return out;
    }
}

/* ------------------------------------------------------------------ classification */
static int q1(bbf_store *s, const char *sql, const char *fmt, const char *a, const char *b, const char *c) {
    sqlite3_stmt *st = bb_stg_prep(s->db, sql, fmt, a, b, c);
    int rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    int yes = rc == SQLITE_ROW ? sqlite3_column_int(st, 0) : (rc == SQLITE_DONE ? 0 : -1);
    sqlite3_finalize(st);
    return yes;
}

int bb_stg_emit_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json, const bb_emit_class **cls) {
    size_t i;
    if (cls) *cls = NULL;
    if (!s || !kind || s->schema < BB_STG_SCHEMA_SYNC) return 0;
    for (i = 0; i < NCLASS_SLOTS; i++) {
        const bb_emit_class *k = class_at(i);
        int hit = 0;
        if (!k || !k->kind || strcmp(k->kind, kind)) continue;
        if (k->schema_id) {
            if (data_json) hit = q1(s, "SELECT json_valid(?1) AND json_extract(?1,'$.schema')=?2", "ss", data_json, k->schema_id, NULL) != 0;
            if (!hit && id)
                hit = q1(s, "SELECT EXISTS (SELECT 1 FROM entity_revision WHERE kind=?1 AND id=?2 AND data IS NOT NULL AND json_valid(data)"
                            " AND json_extract(data,'$.schema')=?3)", "sss", kind, id, k->schema_id) != 0;
        } else if (k->marker_prefix && id) {
            hit = q1(s, "SELECT EXISTS (SELECT 1 FROM workspace_setting WHERE k=?1||?2)", "ss", k->marker_prefix, id, NULL) != 0;
        }
        if (hit) { if (cls) *cls = k; return 1; }   /* -1 (query failed) also counts: fail closed */
    }
    return 0;
}

/* SQL "(json_type(D,'$.m1') IS NOT NULL OR ...)" of a gate's members over D */
static void gate_cond(char *out, size_t cap, const bb_emit_gate *g, const char *d) {
    size_t n = 0;
    int k;
    n += (size_t)snprintf(out + n, cap - n, "(");
    for (k = 0; g->members[k] && n < cap; k++)
        n += (size_t)snprintf(out + n, cap - n, "%sjson_type(%s,'$.%s') IS NOT NULL", k ? " OR " : "", d, g->members[k]);
    if (n < cap) snprintf(out + n, cap - n, ")");
}

int bb_stg_emit_gated(bbf_store *s, const char *kind, const char *data_json, const bb_emit_gate **gate) {
    size_t i;
    if (gate) *gate = NULL;
    if (!s || !kind || !data_json) return 0;
    for (i = 0; i < BB_STG_EMIT_NGATES; i++) {
        const bb_emit_gate *g = &BB_STG_EMIT_GATES[i];
        char sql[1024], cond[768];
        if (strcmp(g->kind, kind)) continue;
        gate_cond(cond, sizeof cond, g, "?1");
        snprintf(sql, sizeof sql, "SELECT json_valid(?1) AND %s", cond);
        if (q1(s, sql, "s", data_json, NULL, NULL) != 0) { if (gate) *gate = g; return 1; }
    }
    return 0;
}

/* ------------------------------------------------------------------ materialised sets (TEMP, this connection only) */
static int x(bbf_store *s, const char *sql) { return bb_stg_exec(s->db, sql); }

static int fill_local_only(bbf_store *s) {
    size_t i;
    int rc = x(s, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_lo(kind TEXT NOT NULL, id TEXT NOT NULL, cls TEXT NOT NULL, PRIMARY KEY(kind, id))");
    if (!rc) rc = x(s, "DELETE FROM temp.bb_emit_lo");
    if (!rc) rc = x(s, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_pend(kind TEXT NOT NULL, id TEXT NOT NULL, cls TEXT NOT NULL, PRIMARY KEY(kind, id))");
    if (!rc) rc = x(s, "DELETE FROM temp.bb_emit_pend");
    if (rc || s->schema < BB_STG_SCHEMA_SYNC) return rc;
    for (i = 0; i < NCLASS_SLOTS && !rc; i++) {
        const bb_emit_class *k = class_at(i);
        if (!k || !k->kind) continue;
        if (k->schema_id)
            rc = bb_stg_step_done(bb_stg_prep(s->db,
                "INSERT OR IGNORE INTO temp.bb_emit_lo SELECT h.kind, h.id, ?1 FROM entity_head h WHERE h.workspace_id=?2 AND h.kind=?3"
                " AND EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind=h.kind AND r.id=h.id AND r.data IS NOT NULL AND json_valid(r.data)"
                " AND json_extract(r.data,'$.schema')=?4)", "ssss", k->name, s->id, k->kind, k->schema_id));
        else if (k->marker_prefix)
            rc = bb_stg_step_done(bb_stg_prep(s->db,
                "INSERT OR IGNORE INTO temp.bb_emit_lo SELECT h.kind, h.id, ?1 FROM entity_head h WHERE h.workspace_id=?2 AND h.kind=?3"
                " AND EXISTS (SELECT 1 FROM workspace_setting m WHERE m.k=?4||h.id)", "ssss", k->name, s->id, k->kind, k->marker_prefix));
    }
    /* held-pending classes, after every local-only class: explicit local ownership wins over unresolved */
    for (i = 0; i < NCLASS_SLOTS && !rc; i++) {
        const bb_emit_class *k = class_at(i);
        char sql[4096];
        if (!k || !k->kind || !k->hold_cond) continue;
        if ((size_t)snprintf(sql, sizeof sql, "INSERT OR IGNORE INTO temp.bb_emit_pend SELECT h.kind, h.id, ?1 FROM entity_head h WHERE h.workspace_id=?2"
                             " AND h.kind=?3 AND NOT EXISTS (SELECT 1 FROM temp.bb_emit_lo l WHERE l.kind=h.kind AND l.id=h.id) AND (%s)", k->hold_cond) >= sizeof sql)
            return SQLITE_TOOBIG;
        rc = bb_stg_step_done(bb_stg_prep(s->db, sql, "sss", k->name, s->id, k->kind));
    }
    return rc;
}

/* the revision body of an op o, r joined: COALESCE(revision data, legacy JSON payload) */
#define OP_DATA "COALESCE(r.data, CASE WHEN o.op_kind IS NULL AND json_valid(o.payload) THEN o.payload END)"
#define OP_REV_JOIN " LEFT JOIN entity_revision r ON r.kind=o.entity AND r.id=o.entity_id AND r.rev=o.entity_rev AND r.sha256=o.sha256" \
                    " AND r.data IS NOT NULL AND json_valid(r.data)"
#define OPEN_UNSENT "o.state IN ('pending','retry_wait')"

int bb_stg_emit_prepare(bbf_store *s, bbf_error *err) {
    int rc;
    size_t i;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    rc = fill_local_only(s);
    if (!rc) rc = x(s, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_held(op_id TEXT PRIMARY KEY, reason TEXT NOT NULL, root TEXT NOT NULL)");
    if (!rc) rc = x(s, "CREATE TEMP TABLE IF NOT EXISTS bb_emit_refs(op_id TEXT NOT NULL, atom TEXT NOT NULL)");
    if (!rc) rc = x(s, "DELETE FROM temp.bb_emit_held");
    if (!rc) rc = x(s, "DELETE FROM temp.bb_emit_refs");
    if (rc || s->schema < 2) goto out;
    if (s->schema >= BB_STG_SCHEMA_SYNC) {
        /* structural references of every unsent op's body (never its own id) */
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT INTO temp.bb_emit_refs SELECT DISTINCT o.op_id, rt.atom FROM pending_operation o" OP_REV_JOIN ","
            BB_STG_EMIT_REF_TREE(OP_DATA, "rt") " WHERE o.workspace_id=?1 AND " OPEN_UNSENT " AND " OP_DATA " IS NOT NULL AND "
            BB_STG_EMIT_REF_COND(OP_DATA, "rt") " AND rt.atom<>o.entity_id", "s", s->id));
        /* seed 1: ops of local-only entities */
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_LOCAL_ONLY "', l.cls FROM pending_operation o"
            " JOIN temp.bb_emit_lo l ON l.kind=o.entity AND l.id=o.entity_id WHERE o.workspace_id=?1 AND " OPEN_UNSENT, "s", s->id));
        /* seed 1b: ops of entities held pending the user's ownership decision (never local-only, never refused) */
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_UNRESOLVED "', p.cls FROM pending_operation o"
            " JOIN temp.bb_emit_pend p ON p.kind=o.entity AND p.id=o.entity_id WHERE o.workspace_id=?1 AND " OPEN_UNSENT, "s", s->id));
        /* seed 2: ops whose body carries version-gated members the evidence does not establish */
        for (i = 0; i < BB_STG_EMIT_NGATES && !rc; i++) {
            const bb_emit_gate *g = &BB_STG_EMIT_GATES[i];
            char sql[2048], cond[768];
            if (bb_sync_capability_check(s, g->since, NULL, NULL, NULL, NULL) == BB_EMIT_CAP_COMPATIBLE) continue;
            gate_cond(cond, sizeof cond, g, OP_DATA);
            snprintf(sql, sizeof sql, "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_VERSION_GATED "', ?2 FROM pending_operation o"
                     OP_REV_JOIN " WHERE o.workspace_id=?1 AND " OPEN_UNSENT " AND o.entity=?3 AND " OP_DATA " IS NOT NULL AND %s", cond);
            rc = bb_stg_step_done(bb_stg_prep(s->db, sql, "sss", s->id, g->name, g->kind));
        }
        /* seed 3: ops that structurally reference a local-only entity */
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT f.op_id, '" BB_EMIT_DEPENDENCY "', min(l.id) FROM temp.bb_emit_refs f"
            " JOIN temp.bb_emit_lo l ON l.id=f.atom GROUP BY f.op_id", NULL));
        /* seed 3b (QA01-C1): ops that structurally reference a never-acknowledged entity held pending the user's ownership
         * decision, also when that entity has no open op of its own to propagate from */
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT OR IGNORE INTO temp.bb_emit_held SELECT f.op_id, '" BB_EMIT_DEPENDENCY "', min(p.id) FROM temp.bb_emit_refs f"
            " JOIN temp.bb_emit_pend p ON p.id=f.atom JOIN entity_head e ON e.kind=p.kind AND e.id=p.id AND e.synced_rev IS NULL"
            " GROUP BY f.op_id", NULL));
        /* propagation to a fixed point: a later op of a held entity, and an op referencing an entity whose held op is
         * earlier in the queue or that the server never acknowledged at all */
        while (!rc) {
            rc = bb_stg_step_done(bb_stg_prep(s->db,
                "INSERT OR IGNORE INTO temp.bb_emit_held SELECT o.op_id, '" BB_EMIT_DEPENDENCY "', min(h.root) FROM temp.bb_emit_held h"
                " JOIN pending_operation hp ON hp.op_id=h.op_id"
                " JOIN pending_operation o ON o.workspace_id=hp.workspace_id AND o.op_id<>hp.op_id AND " OPEN_UNSENT
                " WHERE o.op_id NOT IN (SELECT op_id FROM temp.bb_emit_held) AND ("
                "   (o.entity=hp.entity AND o.entity_id=hp.entity_id AND o.seq>hp.seq)"
                "   OR (EXISTS (SELECT 1 FROM temp.bb_emit_refs f WHERE f.op_id=o.op_id AND f.atom=hp.entity_id)"
                "       AND (o.seq>hp.seq OR EXISTS (SELECT 1 FROM entity_head e WHERE e.kind=hp.entity AND e.id=hp.entity_id AND e.synced_rev IS NULL))))"
                " GROUP BY o.op_id", NULL));
            if (rc || sqlite3_changes(s->db) == 0) break;
        }
    } else {
        /* Phase 02 schemas (no revision history): only the same-entity order exists; no class or gate can apply */
    }
out:
    if (rc) return bbf_err(err, BBF_E_DB, "storage", "emission boundary could not be computed (nothing is sent): %s", sqlite3_errmsg(s->db));
    return BBF_OK;
}

/* ------------------------------------------------------------------ application points */
int bb_stg_emit_enqueue_check(bbf_store *s, const char *kind, const char *id, const char *data_json, bbf_error *err) {
    const bb_emit_class *c = NULL;
#ifdef BB_STG_TEST_HOOKS
    /* test fixtures only: the history an OLDER build wrote (ops queued before a class existed), exactly as the policy's
     * "legacy_fixture" bypass (bb_stg_policy_write); the claim/push boundary must then hold those ops */
    if (s && s->stage_via && !strcmp(s->stage_via, "legacy_fixture")) return BBF_OK;
#endif
    if (!bb_stg_emit_local_only(s, kind, id, data_json, &c)) return BBF_OK;
    return bbf_err(err, BBF_E_UNSUPPORTED, "storage", BB_EMIT_LOCAL_ONLY ": %s %s is local-only (%s, %s) and never enters the outbox",
                   kind, id ? id : "", c ? c->name : "class", c ? c->owner : "storage");
}

int bb_stg_emit_link_check(bbf_store *s, const char *account_id, const char *tenant_id, bbf_error *err) {
    sqlite3_stmt *st;
    size_t i;
    int rc;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    if ((rc = fill_local_only(s))) return bbf_err(err, BBF_E_DB, "storage", "link: local-only classification could not run (nothing linked)");
    /* a never-acknowledged synchronisable entity must not reference a local-only one (it would dangle elsewhere) */
    st = bb_stg_prep(s->db,
        "SELECT x.kind||' '||x.id||' references '||lo.kind||' '||lo.id, lo.cls FROM entity_head x"
        " JOIN entity_revision xr ON xr.kind=x.kind AND xr.id=x.id AND xr.data IS NOT NULL AND json_valid(xr.data)"
        " JOIN" BB_STG_EMIT_REF_TREE("xr.data", "rt") " JOIN temp.bb_emit_lo lo ON lo.id=rt.atom AND lo.id<>x.id"
        " WHERE x.workspace_id=?1 AND x.synced_rev IS NULL AND x.deleted_ms IS NULL AND " BB_STG_EMIT_REF_COND("xr.data", "rt")
        " AND NOT EXISTS (SELECT 1 FROM temp.bb_emit_lo l2 WHERE l2.kind=x.kind AND l2.id=x.id) LIMIT 1", "s", s->id);
    rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    if (rc == SQLITE_ROW) {
        char hit[200], cls[64];
        const char *tok = "local_dependency";
        size_t k;
        bbf_strlcpy(hit, bb_stg_col(st, 0), sizeof hit);
        bbf_strlcpy(cls, bb_stg_col(st, 1), sizeof cls);
        sqlite3_finalize(st);
        for (k = 0; k < NCLASS_SLOTS; k++) {
            const bb_emit_class *c = class_at(k);
            if (c && c->name && !strcmp(c->name, cls) && c->dependency_refusal) tok = c->dependency_refusal;
        }
        return bbf_err(err, BBF_E_STATE, "storage", "%s: %s (local_dependency, class %s); the workspace stays local and nothing was queued", tok, hit, cls);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return bbf_err(err, BBF_E_DB, "storage", "link: the dependency check could not run (nothing linked)");
    /* a live never-acknowledged entity held pending the user's decision: link would queue it */
    st = bb_stg_prep(s->db, "SELECT p.kind||' '||p.id, p.cls FROM temp.bb_emit_pend p JOIN entity_head h ON h.kind=p.kind AND h.id=p.id"
                            " WHERE h.workspace_id=?1 AND h.synced_rev IS NULL AND h.deleted_ms IS NULL ORDER BY p.id LIMIT 1", "s", s->id);
    rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    if (rc == SQLITE_ROW) {
        char hit[120], cls[64];
        const char *tok = BB_EMIT_UNRESOLVED;
        size_t k;
        bbf_strlcpy(hit, bb_stg_col(st, 0), sizeof hit);
        bbf_strlcpy(cls, bb_stg_col(st, 1), sizeof cls);
        sqlite3_finalize(st);
        for (k = 0; k < NCLASS_SLOTS; k++) {
            const bb_emit_class *c = class_at(k);
            if (c && c->name && !strcmp(c->name, cls) && c->dependency_refusal) tok = c->dependency_refusal;
        }
        return bbf_err(err, BBF_E_STATE, "storage", "%s: %s (" BB_EMIT_UNRESOLVED ", class %s); the workspace stays local and nothing was queued", tok, hit, cls);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) return bbf_err(err, BBF_E_DB, "storage", "link: the ownership check could not run (nothing linked)");
    /* version-gated members of a never-acknowledged live entity: link queues its whole history */
    for (i = 0; i < BB_STG_EMIT_NGATES; i++) {
        const bb_emit_gate *g = &BB_STG_EMIT_GATES[i];
        char sql[1600], cond[768], why[96], ver[24], first[37] = "";
        long long n = 0;
        int cap;
        gate_cond(cond, sizeof cond, g, "r.data");
        snprintf(sql, sizeof sql, "SELECT count(*), min(h.id) FROM entity_head h WHERE h.workspace_id=?1 AND h.kind=?2 AND h.synced_rev IS NULL"
                 " AND h.deleted_ms IS NULL AND NOT EXISTS (SELECT 1 FROM temp.bb_emit_lo l WHERE l.kind=h.kind AND l.id=h.id)"
                 " AND EXISTS (SELECT 1 FROM entity_revision r WHERE r.kind=h.kind AND r.id=h.id AND r.data IS NOT NULL AND json_valid(r.data) AND %s)", cond);
        st = bb_stg_prep(s->db, sql, "ss", s->id, g->kind);
        rc = st ? sqlite3_step(st) : SQLITE_ERROR;
        if (rc == SQLITE_ROW) { n = sqlite3_column_int64(st, 0); bbf_strlcpy(first, bb_stg_col(st, 1), sizeof first); }
        sqlite3_finalize(st);
        if (rc != SQLITE_ROW) return bbf_err(err, BBF_E_DB, "storage", "link: %s compatibility check failed (nothing linked)", g->kind);
        if (!n) continue;
        cap = bb_sync_capability_check(s, g->since, account_id, tenant_id, why, ver);
        if (cap == BB_EMIT_CAP_COMPATIBLE) continue;
        return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "%s: %lld local %s(s) (first %s) carry members of domain.v1 %s and the server's"
                       " blueberry.domain is %s (%s, " BB_EMIT_VERSION_GATED "); the workspace stays local and nothing was queued",
                       g->refusal, n, g->kind, first, g->since, ver[0] ? ver : "(unknown)", why[0] ? why : cap_name(cap));
    }
    return BBF_OK;
}

char *bb_stg_emit_held_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (bb_stg_emit_prepare(s, err)) return NULL;
    out = bb_stg_query_json(s->db,
        "SELECT COALESCE(json_group_array(json_object('op_id',o.op_id,'seq',o.seq,'entity',o.entity,'entity_id',o.entity_id,'rev',o.entity_rev,"
        "'op',o.op_kind,'reason',h.reason,'blocker',h.root)),'[]') FROM (SELECT * FROM pending_operation WHERE workspace_id=?1"
        " AND (brand_id=?2 OR (?2 IS NULL AND brand_id IS NULL)) ORDER BY seq) o JOIN temp.bb_emit_held h ON h.op_id=o.op_id",
        "ss", sc->workspace_id, BB_STG_SCOPE_BRAND(sc));
    if (!out) bbf_err(err, BBF_E_DB, "storage", "held list failed");
    return out;
}

char *bb_stg_emit_summary_json(bbf_store *s, bbf_error *err) {
    char *counts, *cap, *out;
    size_t n;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_emit_prepare(s, err)) return NULL;
    counts = bb_stg_query_json(s->db,
        "SELECT json_object('held',(SELECT count(*) FROM temp.bb_emit_held),"
        "'" BB_EMIT_LOCAL_ONLY "',(SELECT count(*) FROM temp.bb_emit_held WHERE reason='" BB_EMIT_LOCAL_ONLY "'),"
        "'" BB_EMIT_VERSION_GATED "',(SELECT count(*) FROM temp.bb_emit_held WHERE reason='" BB_EMIT_VERSION_GATED "'),"
        "'" BB_EMIT_DEPENDENCY "',(SELECT count(*) FROM temp.bb_emit_held WHERE reason='" BB_EMIT_DEPENDENCY "'),"
        "'" BB_EMIT_UNRESOLVED "',(SELECT count(*) FROM temp.bb_emit_held WHERE reason='" BB_EMIT_UNRESOLVED "'),"
        "'local_only_entities',(SELECT count(*) FROM temp.bb_emit_lo),"
        "'ownership_unresolved_entities',(SELECT count(*) FROM temp.bb_emit_pend))", NULL);
    cap = bb_sync_capability_json(s, err);
    if (!counts || !cap) { bbf_free(counts); bbf_free(cap); if (!err || !err->code) bbf_err(err, BBF_E_DB, "storage", "emission summary"); return NULL; }
    n = strlen(counts) + strlen(cap) + 64;
    out = (char *)bbf_alloc(n);
    if (out) snprintf(out, n, "{\"format\":\"" BB_STG_EMIT_FORMAT "\",%.*s,\"capability\":%s}", (int)(strlen(counts) - 2), counts + 1, cap);
    else bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    bbf_free(counts);
    bbf_free(cap);
    return out;
}
