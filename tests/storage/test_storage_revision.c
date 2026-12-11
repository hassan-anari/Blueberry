/* PH03-W02-I01 — C-STORAGE acceptance suite for Content Domain R-01/R-02 (exact historical revision read, truthful
 * revision state, safe manual restore, compare-and-apply undo, restore provenance m0009). Real SQLite, isolated roots
 * with Persian + space paths, no network. Design #78 REVISION_AND_UNDO; owner disposition #79 OD-RU-01/02/03.
 *
 *  RD-*  exact read by (kind,id,rev,sha256): available (data verbatim incl. unknown members), unavailable (wrong digest,
 *        unknown rev, other workspace), purged (retention), tombstone, mismatched (payload no longer hashes: never
 *        returned, never restored); scope: other brand FORBIDDEN, workspace scope ARG; acknowledged true/false/null
 *  VEC-* shared restore vectors (tests/storage/fixtures/revision_restore_vectors.json, also run by the server suite):
 *        JCS digest parity, result document, kept (stage-controlled) fields, no_change, immutable_differs
 *  RS-*  restore: stale base (rev / digest) refused with nothing written and no outbox op; provenance row = actual
 *        refs + actor + kept fields; Phase 02 projection; outbox op when linked; approvals untouched, no equal-digest
 *        rebinding; unsupported kinds; argument checks; tombstoned head
 *  UN-*  undo: exact applied head, target_changed_since_apply (also for a create), previous_mismatch, delete not
 *        undoable, nothing_to_undo when only stage-controlled fields changed, create undone by tombstone
 *  CC-*  concurrency: a second handle commits first -> stale; two processes race on the same base -> exactly one wins
 *  AT-*  atomicity: process killed after the revision row inside the restore transaction -> nothing committed
 *  MG-*  m0009: upgrade 8 -> 9 (steps 1..8 checksums unchanged, step 9 pinned), interrupted step, schema gate,
 *        provenance immutability and reference triggers */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_revision.h"   /* PROPOSED public form (INTERFACE_DELTA.md) */
#include "bb_stg_policy.h"
/* PH03-W02-I02 test migration: stage-changing fixture writes are history of a pre-I02 writer (D-02 refuses them now) */
#define LEGACY(s, x) do { bb_stg_test_legacy_stage_writes((s), 1); x; bb_stg_test_legacy_stage_writes((s), 0); } while (0)
#include <stdlib.h>
#include <string.h>

#ifndef BB_STG_FIXTURES
#define BB_STG_FIXTURES "tests/storage/fixtures"
#endif
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
/* m0009 identity (SHA-256 of the step statements); a change of the released step is refused by the engine */
#define M0009_SUM "c020d3180f84240b74d937689e4c88969f4ddd40de0d6e3d69de38e962d1ef5d"

static const char *g_self;

static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = q1(s, sql, a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static int qs(bbf_store *s, const char *sql, const char *a, const char *want) {
    char *t = q1(s, sql, a);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  got %s want %s\n", t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}
static long long counts(bbf_store *s) {   /* revisions + outbox ops + provenance rows (+ heads moved) fingerprint */
    return stg_sql_int(s, "SELECT (SELECT count(*) FROM entity_revision) * 1000000 + (SELECT count(*) FROM pending_operation) * 1000"
                          " + (SELECT CASE WHEN EXISTS(SELECT 1 FROM sqlite_schema WHERE name='entity_revision_provenance')"
                          " THEN (SELECT count(*) FROM entity_revision_provenance) ELSE 0 END)");
}
static char *canon(const char *text) {
    bb_json *j = bb_json_parse(text, strlen(text), NULL, 0);
    char *c = j ? bb_json_canonical(j) : NULL;
    bb_json_free(j);
    return c;
}
static int json_member_canon_eq(const char *doc, const char *key, const char *want_canon) {
    bb_json *j = bb_json_parse(doc, strlen(doc), NULL, 0);
    const bb_json *m = bb_json_get(j, key);
    char *c = m ? bb_json_canonical(m) : NULL;
    int ok = c && !strcmp(c, want_canon);
    if (!ok) printf("  member %s = %s, want %s\n", key, c ? c : "(absent)", want_canon);
    bbf_free(c);
    bb_json_free(j);
    return ok;
}
static int json_member_str(const char *doc, const char *key, const char *want) {
    bb_json *j = bb_json_parse(doc, strlen(doc), NULL, 0);
    const char *v = bb_json_get_str(j, key);
    int ok = v && !strcmp(v, want);
    if (!ok) printf("  member %s = %s, want %s\n", key, v ? v : "(absent)", want);
    bb_json_free(j);
    return ok;
}

/* ---- in-test remote: claim + exact ACK (as test_storage_m0006) */
static int drain(bbf_store *s, const bbf_scope *sc, int64_t *seq) {
    int total = 0;
    for (;;) {
        bbf_error e;
        char *b = bb_sync_push_begin(s, sc, bbf_unix_ms(), 100, &e);
        bb_json *j = b ? bb_json_parse(b, strlen(b), NULL, 0) : NULL;
        const bb_json *ops = bb_json_get(j, "ops");
        size_t i;
        int n = 0;
        for (i = 0; ops && i < ops->n; i++) {
            int64_t rev = 0;
            bb_json_get_int(ops->v[i], "entity_rev", &rev);
            if (bb_outbox_ack_exact(s, sc, bb_json_get_str(ops->v[i], "op_id"), rev, bb_json_get_str(ops->v[i], "sha256"), ++*seq, &e) == BBF_OK) n++;
            else printf("  ack: %s\n", e.message);
        }
        bb_json_free(j);
        bbf_free(b);
        if (n <= 0) break;
        total += n;
    }
    return total;
}

static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], char b2[37], bbf_scope *s1, bbf_scope *s2) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) { printf("  create: %s\n", e.message); return NULL; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e) || bbf_brand_create(s, "B", "en", b2, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, s1);
    stg_scope(s, b2, s2);
    return s;
}

/* ================================================================ RD: exact read and state */
static void test_read(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], ws2[37], st[16], badsha[65], *j;
    bbf_scope s1, s2, sw, o1;
    bb_rev_ref r1, r2, hd;
    bbf_store *s, *o;
    const char *d1 = "{\"title\":\"اول\",\"stage\":\"draft\",\"x_future\":{\"k\":[1,2,{\"z\":null}]},\"legacy_status\":null}";
    s = fresh(v, "read ws", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    memset(&sw, 0, sizeof sw);
    bbf_strlcpy(sw.workspace_id, ws, sizeof sw.workspace_id);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, d1, cid, &r1, NULL, &e) == BBF_OK);
    LEGACY(s, CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"دوم\",\"stage\":\"review\"}", &r2, NULL, &e) == BBF_OK));
    /* RD-01 available: verbatim data (unknown member kept), not head, not acknowledged (local), no provenance */
    j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, r1.sha256, &e);
    CHECK(j != NULL);
    if (j) {
        char *c1 = canon(d1);
        CHECK(json_member_str(j, "state", "available") && json_member_str(j, "payload", "present") && json_member_str(j, "op", "create"));
        CHECK(json_member_canon_eq(j, "data", c1));
        CHECK(json_member_canon_eq(j, "is_head", "false") && json_member_canon_eq(j, "acknowledged", "false"));
        CHECK(json_member_canon_eq(j, "provenance", "null") && json_member_str(j, "sha256", r1.sha256));
        printf("EVIDENCE RD-01 %s\n", j);
        bbf_free(c1);
    }
    bbf_free(j);
    j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 2, r2.sha256, &e);
    CHECK(j && json_member_canon_eq(j, "is_head", "true") && json_member_str(j, "parent_sha256", r1.sha256));
    bbf_free(j);
    /* RD-02 unavailable: wrong digest for an existing rev number, digest of another rev, unknown rev */
    bbf_strlcpy(badsha, r1.sha256, sizeof badsha);
    badsha[0] = badsha[0] == 'a' ? 'b' : 'a';
    CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, badsha, &e) == NULL && e.code == BBF_E_NOT_FOUND && stg_contains(e.message, "unavailable"));
    CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, r2.sha256, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 9, r1.sha256, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 1, badsha, st, &e) == BBF_OK && !strcmp(st, "unavailable"));
    CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 1, r1.sha256, st, &e) == BBF_OK && !strcmp(st, "available"));
    /* RD-03 scope: other brand FORBIDDEN, workspace scope ARG, unknown entity NOT_FOUND; malformed refs ARG */
    CHECK(bb_entity_revision_get_json(s, &s2, "content_item", cid, 1, r1.sha256, &e) == NULL && e.code == BBF_E_FORBIDDEN);
    CHECK(bb_entity_revision_state(s, &s2, "content_item", cid, 1, r1.sha256, st, &e) == BBF_E_FORBIDDEN && st[0] == 0);
    CHECK(bb_entity_revision_get_json(s, &sw, "content_item", cid, 1, r1.sha256, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bb_entity_revision_get_json(s, &s1, "content_item", b1, 1, r1.sha256, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    {
        char up[65];
        size_t i;
        bbf_strlcpy(up, r1.sha256, sizeof up);
        for (i = 0; up[i]; i++) if (up[i] >= 'a' && up[i] <= 'f') up[i] = (char)(up[i] - 32);
        CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, up, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 0, r1.sha256, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, NULL, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bb_entity_revision_get_json(s, &s1, "no_such_kind", cid, 1, r1.sha256, &e) == NULL && e.code == BBF_E_ARG);
    }
    /* other workspace (another database): never visible */
    CHECK(bbf_store_create_workspace(&v->cfg, "other ws", ws2, &e) == BBF_OK);
    o = bbf_store_open(&v->cfg, ws2, &e);
    if (o) {
        char ob[37];
        CHECK(bbf_brand_create(o, "O", "en", ob, &e) == BBF_OK);
        stg_scope(o, ob, &o1);
        CHECK(bb_entity_revision_get_json(o, &o1, "content_item", cid, 1, r1.sha256, &e) == NULL && e.code == BBF_E_NOT_FOUND);
        CHECK(bb_entity_revision_get_json(o, &s1, "content_item", cid, 1, r1.sha256, &e) == NULL && e.code != BBF_OK);   /* foreign scope refused */
        bbf_store_close(o);
    }
    /* RD-04 head compare primitive */
    CHECK(bb_entity_head_check(s, &s1, "content_item", cid, 2, r2.sha256, &hd, &e) == BBF_OK && hd.rev == 2);
    CHECK(bb_entity_head_check(s, &s1, "content_item", cid, 1, r1.sha256, &hd, &e) == BBF_E_CONFLICT && hd.rev == 2 && !strcmp(hd.sha256, r2.sha256));
    CHECK(bb_entity_head_check(s, &s2, "content_item", cid, 2, r2.sha256, &hd, &e) == BBF_E_FORBIDDEN && hd.rev == 0);
    /* RD-05 mismatched: a stored row whose payload no longer hashes to its digest (simulated corrupt/foreign row) */
    {
        char sql[1024], fake[65];
        bbf_strlcpy(fake, r2.sha256, sizeof fake);
        fake[63] = fake[63] == '0' ? '1' : '0';
        snprintf(sql, sizeof sql, "INSERT INTO entity_revision(kind,id,rev,sha256,parent_rev,parent_sha256,workspace_id,brand_id,op,data,deleted,origin,created_ms)"
                                  " VALUES('content_item','%s',2,'%s',1,'%s','%s','%s','update','{\"title\":\"tampered\",\"stage\":\"draft\"}',0,'remote',1)",
                 cid, fake, r1.sha256, ws, b1);
        CHECK(stg_sql_exec(s, sql) == 0);
        CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 2, fake, st, &e) == BBF_OK && !strcmp(st, "mismatched"));
        CHECK(bb_entity_revision_get_json(s, &s1, "content_item", cid, 2, fake, &e) == NULL && e.code == BBF_E_VERIFY);
        {
            long long before = counts(s);
            bb_rev_ref out;
            char op[37];
            CHECK(bb_entity_restore(s, &s1, "content_item", cid, 2, fake, 2, r2.sha256, "owner", &out, op, &e) == BBF_E_VERIFY && out.rev == 0 && op[0] == 0);
            CHECK(counts(s) == before);
        }
    }
    /* RD-06 tombstone and purged: delete, then the retention purge (a local workspace purges at once) */
    {
        char op[37];
        int n = 0;
        int64_t trev;
        CHECK(bb_entity_delete(s, &s1, "content_item", cid, 2, r2.sha256, op, &e) == BBF_OK);
        trev = qi(s, "SELECT rev FROM entity_head WHERE id=?1", cid);
        CHECK(trev == 3);
        CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 3, BB_JCS_NULL_SHA256, st, &e) == BBF_OK && !strcmp(st, "tombstone"));
        j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 3, BB_JCS_NULL_SHA256, &e);
        CHECK(j && json_member_str(j, "state", "tombstone") && json_member_str(j, "payload", "tombstone") && json_member_canon_eq(j, "data", "null"));
        bbf_free(j);
        CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 1, r1.sha256, st, &e) == BBF_OK && !strcmp(st, "available"));
        CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n >= 2);
        CHECK(bb_entity_revision_state(s, &s1, "content_item", cid, 1, r1.sha256, st, &e) == BBF_OK && !strcmp(st, "purged"));
        j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, r1.sha256, &e);
        CHECK(j && json_member_str(j, "state", "purged") && json_member_str(j, "payload", "purged") && json_member_canon_eq(j, "data", "null")
              && json_member_str(j, "sha256", r1.sha256));
        printf("EVIDENCE RD-06 %s\n", j ? j : "(null)");
        bbf_free(j);
        j = bb_entity_history_ex_json(s, &s1, "content_item", cid, &e);
        CHECK(j && stg_contains(j, "\"payload\":\"purged\"") && stg_contains(j, "\"payload\":\"tombstone\""));
        bbf_free(j);
        /* restore onto a tombstone: refused, nothing written */
        {
            long long before = counts(s);
            bb_rev_ref out;
            CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 3, BB_JCS_NULL_SHA256, "owner", &out, op, &e) == BBF_E_STATE);
            CHECK(counts(s) == before);
        }
    }
    bbf_store_close(s);
}

/* ================================================================ VEC: shared restore vectors */
static void test_vectors(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], path[BB_STG_PATH_MAX], *text = NULL;
    size_t len = 0, i;
    bbf_scope s1, s2;
    bb_json *vec;
    const bb_json *cases;
    const char *content_id;
    bbf_store *s = fresh(v, "vectors", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    bb_stg_join(path, sizeof path, BB_STG_FIXTURES, "revision_restore_vectors.json");
    CHECK(bb_stg_read_file(path, &text, &len, 1 << 20) == BBF_OK);
    vec = text ? bb_json_parse(text, len, NULL, 0) : NULL;
    cases = bb_json_get(vec, "cases");
    content_id = bb_json_get_str(vec, "content_id");
    CHECK(cases && cases->n >= 7 && content_id);
    if (content_id) {
        char cid[37];
        CHECK(bb_entity_create(s, &s1, "content_item", content_id, "{\"title\":\"owner item\",\"stage\":\"draft\"}", cid, NULL, NULL, &e) == BBF_OK);
    }
    for (i = 0; cases && i < cases->n; i++) {
        const bb_json *c = cases->v[i];
        const char *name = bb_json_get_str(c, "name"), *kind = bb_json_get_str(c, "kind"), *outcome = bb_json_get_str(c, "outcome");
        char *src = bb_json_canonical(bb_json_get(c, "source")), *head = bb_json_canonical(bb_json_get(c, "head"));
        char id[37], ssha[65], hsha[65], op[37];
        bb_rev_ref rs, rh, out;
        long long before;
        int rc;
        bb_jcs_sha256(src, ssha);
        bb_jcs_sha256(head, hsha);
        /* JCS parity with the Python generator (UTF-8 Persian text included) */
        CHECK(!strcmp(ssha, bb_json_get_str(c, "source_sha256")) && !strcmp(hsha, bb_json_get_str(c, "head_sha256")));
        if (!strcmp(outcome, "immutable_differs")) {
            /* the writers refuse to change an immutable field, so the differing source is a stored foreign row */
            char sql[2048];
            CHECK(bb_entity_create(s, &s1, kind, NULL, head, id, &rh, NULL, &e) == BBF_OK);
            snprintf(sql, sizeof sql, "INSERT INTO entity_revision(kind,id,rev,sha256,workspace_id,brand_id,op,data,deleted,origin,created_ms)"
                                      " VALUES('%s','%s',1,'%s','%s','%s','create',json('%s'),0,'remote',1)", kind, id, ssha, ws, b1, src);
            CHECK(stg_sql_exec(s, sql) == 0);
            rs.rev = 1;
            bbf_strlcpy(rs.sha256, ssha, sizeof rs.sha256);
        } else {
            CHECK(bb_entity_create(s, &s1, kind, NULL, src, id, &rs, NULL, &e) == BBF_OK);
            LEGACY(s, CHECK(bb_entity_update(s, &s1, kind, id, rs.rev, rs.sha256, head, &rh, NULL, &e) == BBF_OK));
        }
        CHECK(!strcmp(rs.sha256, ssha) && !strcmp(rh.sha256, hsha));
        before = counts(s);
        rc = bb_entity_restore(s, &s1, kind, id, rs.rev, rs.sha256, rh.rev, rh.sha256, "user:vectors", &out, op, &e);
        if (!strcmp(outcome, "restored")) {
            char *got, *want = bb_json_canonical(bb_json_get(c, "result")), *kept = bb_json_canonical(bb_json_get(c, "kept_fields"));
            CHECK(rc == BBF_OK && out.rev == rh.rev + 1 && !strcmp(out.sha256, bb_json_get_str(c, "result_sha256")));
            got = q1(s, "SELECT data FROM entity_head WHERE id=?1", id);
            {
                char *gc = got ? canon(got) : NULL;
                CHECK(gc && want && !strcmp(gc, want));
                bbf_free(gc);
            }
            CHECK(qs(s, "SELECT kept_fields FROM entity_revision_provenance WHERE id=?1", id, kept));
            printf("EVIDENCE VEC %s rc=%d rev=%lld sha=%s kept=%s\n", name, rc, (long long)out.rev, out.sha256, kept);
            bbf_free(got); bbf_free(want); bbf_free(kept);
        } else {
            CHECK(rc == BBF_E_STATE && stg_contains(e.message, outcome) && out.rev == 0 && op[0] == 0);
            CHECK(counts(s) == before);
            printf("EVIDENCE VEC %s rc=%d %s\n", name, rc, e.message);
        }
        bbf_free(src); bbf_free(head);
    }
    bb_json_free(vec);
    bbf_free(text);
    bbf_store_close(s);
}

/* ================================================================ RS: restore rules, provenance, linked outbox, approvals */
static void test_restore(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], op[37], appr[37], *j;
    bbf_scope s1, s2;
    bb_rev_ref r1, r2, r3, out;
    bbf_rev_ref pr;
    int64_t seq = 0;
    long long before;
    bbf_store *s = fresh(v, "restore ws", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"approved cut\",\"stage\":\"draft\",\"tags\":[\"x\"]}", cid, &r1, op, &e) == BBF_OK);
    CHECK(drain(s, &s1, &seq) >= 1);
    /* the displayed head is approved exactly (OD-4) */
    BBF_STRUCT_INIT_HEADER(pr, bbf_rev_ref, 1);
    pr.rev = r1.rev;
    bbf_strlcpy(pr.sha256, r1.sha256, sizeof pr.sha256);
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &pr, "owner", appr, &e) == BBF_E_UNSUPPORTED);   /* R01 B-3: linked */
    bb_stg_test_linked_approval_primitives(s, 1);   /* a pre-R01 linked approval record (test hook) */
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &pr, "owner", appr, &e) == BBF_OK);
    LEGACY(s, CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"later edit\",\"stage\":\"review\",\"tags\":[]}", &r2, op, &e) == BBF_OK));
    CHECK(drain(s, &s1, &seq) >= 1);
    /* RS-01 stale base: rev only, digest only, both -> CONFLICT, nothing written, no outbox op, outs cleared */
    before = counts(s);
    out.rev = 77; op[0] = 'x';
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 1, r1.sha256, "owner", &out, op, &e) == BBF_E_CONFLICT
          && stg_contains(e.message, "stale_base") && out.rev == 0 && op[0] == 0);
    {
        char other[65];
        bbf_strlcpy(other, r2.sha256, sizeof other);
        other[5] = other[5] == 'c' ? 'd' : 'c';
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, other, "owner", &out, op, &e) == BBF_E_CONFLICT);
    }
    CHECK(counts(s) == before);
    /* RS-02 arguments and unsupported kinds */
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "", &out, op, &e) == BBF_E_ARG);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, NULL, &out, op, &e) == BBF_E_ARG);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "a\nb", &out, op, &e) == BBF_E_ARG);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, NULL, 2, r2.sha256, "owner", &out, op, &e) == BBF_E_ARG);
    CHECK(bb_entity_restore(s, &s1, "brand", b1, 1, r1.sha256, 1, r1.sha256, "owner", &out, op, &e) == BBF_E_UNSUPPORTED);
    CHECK(bb_entity_restore(s, &s1, "approval", cid, 1, r1.sha256, 1, r1.sha256, "owner", &out, op, &e) == BBF_E_UNSUPPORTED);
    CHECK(bb_entity_restore(s, &s1, "workspace", ws, 1, r1.sha256, 1, r1.sha256, "owner", &out, op, &e) == BBF_E_UNSUPPORTED);
    CHECK(bb_entity_restore(s, &s2, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "owner", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(counts(s) == before);
    /* RS-03 restore r1 onto head r2: new revision r3 (= r1 except the kept stage), queued, provenance exact */
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "account:" ACC, &r3, op, &e) == BBF_OK);
    CHECK(r3.rev == 3 && strlen(op) == 36);
    CHECK(qs(s, "SELECT json_extract(data,'$.title')||'|'||json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid, "approved cut|review"));
    CHECK(qs(s, "SELECT title||'|'||stage FROM content_item WHERE id=?1", cid, "approved cut|review"));   /* Phase 02 projection */
    CHECK(qs(s, "SELECT op_kind||'|'||base_rev||'|'||entity_rev||'|'||state FROM pending_operation WHERE op_id=?1", op, "update|2|3|pending"));
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE op_id=?1 AND base_sha256=(SELECT parent_sha256 FROM entity_revision WHERE op_id=?1)", op) == 1);
    {
        char want[512];
        snprintf(want, sizeof want, "restore|1|%s|2|%s|account:%s|[\"/stage\"]|%s", r1.sha256, r2.sha256, ACC, op);
        CHECK(qs(s, "SELECT action||'|'||source_rev||'|'||source_sha256||'|'||base_rev||'|'||base_sha256||'|'||actor||'|'||kept_fields||'|'||op_id"
                    " FROM entity_revision_provenance WHERE id=?1", cid, want));
    }
    j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 3, r3.sha256, &e);
    CHECK(j && stg_contains(j, "\"action\":\"restore\"") && stg_contains(j, r1.sha256) && json_member_str(j, "origin", "local"));
    printf("EVIDENCE RS-03 %s\n", j ? j : "(null)");
    bbf_free(j);
    /* R-02 history_ex: payload state per row and provenance of the restored row; bb_entity_history_json unchanged */
    j = bb_entity_history_ex_json(s, &s1, "content_item", cid, &e);
    CHECK(j && stg_contains(j, "\"payload\":\"present\"") && stg_contains(j, "\"action\":\"restore\"") && stg_contains(j, "\"source_rev\":1"));
    bbf_free(j);
    j = bb_entity_history_json(s, &s1, "content_item", cid, &e);
    CHECK(j && !stg_contains(j, "\"payload\"") && !stg_contains(j, "provenance"));   /* 1.5.0 shape untouched */
    bbf_free(j);
    CHECK(bb_entity_history_ex_json(s, &s2, "content_item", cid, &e) == NULL && e.code == BBF_E_FORBIDDEN);
    /* RS-04 approvals untouched; no rebinding (the approval stays bound to r1) */
    CHECK(stg_sql_int(s, "SELECT count(*) FROM approval") == 1);
    {
        int64_t brev = 0;
        char bsha[65] = "";
        CHECK(bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_E_CONFLICT && brev == 1 && !strcmp(bsha, r1.sha256));
    }
    /* RS-05 equal digest restore: restoring onto stage draft would reproduce r1's digest exactly, yet approval stays stale */
    {
        bb_rev_ref r4, r5;
        LEGACY(s, CHECK(bb_entity_update(s, &s1, "content_item", cid, 3, r3.sha256, "{\"title\":\"x\",\"stage\":\"draft\",\"tags\":[]}", &r4, op, &e) == BBF_OK));
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 4, r4.sha256, "owner", &r5, op, &e) == BBF_OK);
        CHECK(r5.rev == 5 && !strcmp(r5.sha256, r1.sha256));   /* same digest, new revision identity */
        {
            int64_t brev = 0;
            char bsha[65] = "";
            CHECK(bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_E_CONFLICT && brev == 1);
        }
        CHECK(qs(s, "SELECT kept_fields FROM entity_revision_provenance WHERE id=?1 AND rev=5", cid, "[]"));
        /* RS-06 no_change: restoring the current document */
        before = counts(s);
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 5, r5.sha256, "owner", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "no_change"));
        CHECK(counts(s) == before);
        /* RS-07 acknowledged chain: after exact ACK every local revision up to r5 is on the acknowledged chain */
        CHECK(drain(s, &s1, &seq) >= 3);
        j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 5, r5.sha256, &e);
        CHECK(j && json_member_canon_eq(j, "acknowledged", "true"));
        bbf_free(j);
        j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 3, r3.sha256, &e);
        CHECK(j && json_member_canon_eq(j, "acknowledged", "true"));
        bbf_free(j);
    }
    /* RS-08 purged source on a live entity (retention marker written directly, as the purge does): refused */
    CHECK(qi(s, "SELECT count(*) FROM entity_revision WHERE id=?1 AND rev=2", cid) == 1);
    {
        char sql[256];
        int64_t hr = qi(s, "SELECT rev FROM entity_head WHERE id=?1", cid);
        char *hs = q1(s, "SELECT sha256 FROM entity_head WHERE id=?1", cid);
        snprintf(sql, sizeof sql, "UPDATE entity_revision SET data=NULL, payload_purged=1 WHERE id='%s' AND rev=2", cid);
        CHECK(stg_sql_exec(s, sql) == 0);
        before = counts(s);
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, 2, r2.sha256, hr, hs, "owner", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "purged"));
        CHECK(counts(s) == before);
        bbf_free(hs);
    }
    bbf_store_close(s);
}

/* ================================================================ UN: compare-and-apply undo */
static void test_undo(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], did[37], op[37];
    bbf_scope s1, s2;
    bb_rev_ref r1, r2, r3, out;
    long long before;
    bbf_store *s = fresh(v, "undo ws", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"before agent\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    /* the "agent" change r1 -> r2 (applied result = r2) */
    LEGACY(s, CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"agent title\",\"stage\":\"scripting\"}", &r2, NULL, &e) == BBF_OK));
    /* UN-01 previous_mismatch / argument checks */
    before = counts(s);
    CHECK(bb_entity_undo(s, &s1, "content_item", cid, 2, r2.sha256, 1, r2.sha256, "agent-undo", &out, op, &e) == BBF_E_CONFLICT && stg_contains(e.message, "previous_mismatch"));
    CHECK(bb_entity_undo(s, &s1, "content_item", cid, 2, r2.sha256, 7, NULL, "agent-undo", &out, op, &e) == BBF_E_CONFLICT);
    CHECK(bb_entity_undo(s, &s2, "content_item", cid, 2, r2.sha256, 1, r1.sha256, "agent-undo", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(counts(s) == before);
    /* UN-02 exact undo: head == applied -> r3 = r1's title, stage held (scripting), provenance undo */
    CHECK(bb_entity_undo(s, &s1, "content_item", cid, 2, r2.sha256, 1, r1.sha256, "agent-undo", &r3, op, &e) == BBF_OK && r3.rev == 3);
    CHECK(qs(s, "SELECT json_extract(data,'$.title')||'|'||json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid, "before agent|scripting"));
    {
        char want[300];
        snprintf(want, sizeof want, "undo|1|%s|2|%s|[\"/stage\"]", r1.sha256, r2.sha256);
        CHECK(qs(s, "SELECT action||'|'||source_rev||'|'||source_sha256||'|'||base_rev||'|'||base_sha256||'|'||kept_fields FROM entity_revision_provenance WHERE id=?1", cid, want));
    }
    /* UN-03 the same undo again: the target moved (r3) -> target_changed_since_apply, nothing written */
    before = counts(s);
    CHECK(bb_entity_undo(s, &s1, "content_item", cid, 2, r2.sha256, 0, NULL, "agent-undo", &out, op, &e) == BBF_E_CONFLICT
          && stg_contains(e.message, "target_changed_since_apply") && out.rev == 0);
    /* UN-04 a later user edit of OTHER fields also blocks undo (OD-RU-02 A: no silent revert of later edits) */
    {
        bb_rev_ref a, u;
        CHECK(bb_entity_update(s, &s1, "content_item", cid, 3, r3.sha256, "{\"title\":\"agent 2\",\"stage\":\"scripting\"}", &a, NULL, &e) == BBF_OK);
        CHECK(bb_entity_update(s, &s1, "content_item", cid, a.rev, a.sha256, "{\"title\":\"agent 2\",\"stage\":\"scripting\",\"tags\":[\"user\"]}", &u, NULL, &e) == BBF_OK);
        before = counts(s);
        CHECK(bb_entity_undo(s, &s1, "content_item", cid, a.rev, a.sha256, 0, NULL, "agent-undo", &out, op, &e) == BBF_E_CONFLICT
              && stg_contains(e.message, "target_changed_since_apply"));
        CHECK(counts(s) == before);
        /* UN-05 only stage-controlled fields changed -> nothing_to_undo */
        {
            bb_rev_ref st;
            LEGACY(s, CHECK(bb_entity_update(s, &s1, "content_item", cid, u.rev, u.sha256, "{\"title\":\"agent 2\",\"stage\":\"editing\",\"tags\":[\"user\"]}", &st, NULL, &e) == BBF_OK));
            CHECK(bb_entity_undo(s, &s1, "content_item", cid, st.rev, st.sha256, u.rev, u.sha256, "agent-undo", &out, op, &e) == BBF_E_STATE
                  && stg_contains(e.message, "nothing_to_undo"));
            CHECK(counts(s) == before + 1000000);   /* only the stage edit itself */
        }
    }
    /* UN-06 undo of a create: tombstone when untouched; refused once edited */
    CHECK(bb_entity_create(s, &s1, "document", NULL, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"doc_kind\":\"note\",\"schema\":\"blueberry.note.v1\",\"body\":{}}",
                           did, &r1, NULL, &e) == BBF_OK);
    CHECK(bb_entity_undo(s, &s1, "document", did, 1, r1.sha256, 1, r1.sha256, "agent-undo", &out, op, &e) == BBF_E_CONFLICT);   /* a create has no previous */
    CHECK(bb_entity_update(s, &s1, "document", did, 1, r1.sha256, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"doc_kind\":\"note\",\"schema\":\"blueberry.note.v1\",\"body\":{\"u\":1}}",
                           &r2, NULL, &e) == BBF_OK);
    before = counts(s);
    CHECK(bb_entity_undo(s, &s1, "document", did, 1, r1.sha256, 0, NULL, "agent-undo", &out, op, &e) == BBF_E_CONFLICT && stg_contains(e.message, "target_changed_since_apply"));
    CHECK(counts(s) == before);
    {
        char d2[37];
        bb_rev_ref c1, t;
        CHECK(bb_entity_create(s, &s1, "document", NULL, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"doc_kind\":\"note\",\"schema\":\"blueberry.note.v1\",\"body\":{}}",
                               d2, &c1, NULL, &e) == BBF_OK);
        CHECK(bb_entity_undo(s, &s1, "document", d2, 1, c1.sha256, 0, NULL, "agent-undo", &t, op, &e) == BBF_OK && t.rev == 2 && !strcmp(t.sha256, BB_JCS_NULL_SHA256));
        CHECK(qs(s, "SELECT action||'|'||COALESCE(source_rev,'null')||'|'||base_rev FROM entity_revision_provenance WHERE id=?1", d2, "undo|null|1"));
        CHECK(qi(s, "SELECT deleted_ms IS NOT NULL FROM entity_head WHERE id=?1", d2) == 1);
        /* UN-07 a delete is never undone (no resurrection) */
        CHECK(bb_entity_undo(s, &s1, "document", d2, 2, BB_JCS_NULL_SHA256, 0, NULL, "agent-undo", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "not_undoable"));
    }
    bbf_store_close(s);
}

/* ================================================================ CC / AT: concurrency and atomicity */
static void write_ctx(stg_env *v, const char *ws, const char *brand, const char *cid, int64_t srev, const char *ssha, int64_t brev, const char *bsha) {
    char p[BB_STG_PATH_MAX], buf[512];
    snprintf(buf, sizeof buf, "%s\n%s\n%s\n%lld\n%s\n%lld\n%s\n", ws, brand, cid, (long long)srev, ssha, (long long)brev, bsha);
    bb_stg_join(p, sizeof p, v->root, "ctx.txt");
    CHECK(stg_write_text(p, buf) == 0);
}

static void test_concurrency(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], op[37];
    bbf_scope s1, s2;
    bb_rev_ref r1, r2, r3, out;
    bbf_store *h2;
    long long before;
    bbf_store *s = fresh(v, "concurrency ws", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "brief", NULL, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"topic\":\"t1\"}", cid, &r1, NULL, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "brief", cid, 1, r1.sha256, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"topic\":\"t2\"}", &r2, NULL, &e) == BBF_OK);
    /* CC-01 a second handle commits between the display and the restore -> stale, nothing written */
    h2 = bbf_store_open(&v->cfg, ws, &e);
    CHECK(h2 != NULL);
    if (h2) {
        CHECK(bb_entity_update(h2, &s1, "brief", cid, 2, r2.sha256, "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"topic\":\"other device\"}", &r3, NULL, &e) == BBF_OK);
        bbf_store_close(h2);
    }
    before = counts(s);
    CHECK(bb_entity_restore(s, &s1, "brief", cid, 1, r1.sha256, 2, r2.sha256, "owner", &out, op, &e) == BBF_E_CONFLICT);
    CHECK(counts(s) == before);
    /* CC-02 two processes race to restore r1 onto the same base r3: exactly one commits, the other is stale */
    write_ctx(v, ws, b1, cid, 1, r1.sha256, 3, r3.sha256);
    bbf_store_close(s);
    {
        intptr_t a = stg_spawn(g_self, "restore", v->root), b = stg_spawn(g_self, "restore", v->root);
        int ra = a == -1 ? -1 : stg_wait(a), rb = b == -1 ? -1 : stg_wait(b);
        printf("EVIDENCE CC-02 race exit codes %d %d (0 = committed, 10 = stale_base)\n", ra, rb);
        CHECK((ra == 0 && rb == 10) || (ra == 10 && rb == 0));
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(qi(s, "SELECT rev FROM entity_head WHERE id=?1", cid) == 4);
    CHECK(qi(s, "SELECT count(*) FROM entity_revision_provenance WHERE id=?1", cid) == 1);
    CHECK(qs(s, "SELECT json_extract(data,'$.topic') FROM entity_head WHERE id=?1", cid, "t1"));
    /* AT-01 killed inside the restore transaction after the revision row: nothing committed */
    {
        char *hs = q1(s, "SELECT sha256 FROM entity_head WHERE id=?1", cid);
        before = counts(s);
        write_ctx(v, ws, b1, cid, 2, r2.sha256, 4, hs ? hs : "");
        bbf_store_close(s);
        CHECK_EQ_INT(stg_child(g_self, "restore", v->root, "storage.restore.after_revision"), 77);
        s = bbf_store_open(&v->cfg, ws, &e);
        CHECK(s && counts(s) == before && qi(s, "SELECT rev FROM entity_head WHERE id=?1", cid) == 4);
        /* and the same restore then succeeds normally (no partial state blocks it) */
        if (s) CHECK(bb_entity_restore(s, &s1, "brief", cid, 2, r2.sha256, 4, hs, "owner", &out, op, &e) == BBF_OK && out.rev == 5);
        bbf_free(hs);
    }
    bbf_store_close(s);
}

/* ================================================================ MG: m0009 */
static void test_migration(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], op[37], *sums8, *sums9;
    bbf_scope s1, s2;
    bb_rev_ref r1, r2, out;
    bbf_store *s;
    /* MG-01 schema gate: a store pinned at 8 reads revisions but refuses restore/undo */
    bb_stg_test_set_target_schema(8);
    s = fresh(v, "m9 upgrade", ws, b1, b2, &s1, &s2);
    if (!s) { bb_stg_test_set_target_schema(0); CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 8);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"v8\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"v8 b\",\"stage\":\"draft\"}", &r2, NULL, &e) == BBF_OK);
    {
        char *j = bb_entity_revision_get_json(s, &s1, "content_item", cid, 1, r1.sha256, &e);
        CHECK(j && json_member_canon_eq(j, "provenance", "null") && json_member_str(j, "state", "available"));
        bbf_free(j);
    }
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "owner", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "schema 9"));
    sums8 = stg_sql_text(s, "SELECT group_concat(version||':'||checksum, ',') FROM (SELECT * FROM schema_migration ORDER BY version)");
    bbf_store_close(s);
    /* MG-02 interrupted step 9 (inside the transaction / before commit): schema 8 unchanged, next open completes */
    bb_stg_test_set_target_schema(0);
    {
        char p[BB_STG_PATH_MAX];
        bb_stg_join(p, sizeof p, v->root, "wsid.txt");
        CHECK(stg_write_text(p, ws) == 0);
    }
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, "storage.migrate.v9.mid"), 77);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, "storage.migrate.v9.before_commit"), 77);
    bb_stg_test_set_target_schema(8);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 8 && stg_sql_int(s, "SELECT count(*) FROM sqlite_schema WHERE name='entity_revision_provenance'") == 0);
    bbf_store_close(s);
    /* MG-03 upgrade 8 -> 9: steps 1..8 identities unchanged, step 9 recorded, data intact, foreign keys clean.
     * PH04-DISC-I01: the suite pins step 9 (target 9) so the 8 -> 9 upgrade, its backup name and user_version are
     * checked exactly as before the candidate research step 10 existed; 9 -> 10 has test_storage_research (RS-R/RS-D) */
    bb_stg_test_set_target_schema(9);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 9 && bb_stg_latest_schema() >= 9 && bb_stg_target_schema() == 9);
    if (!s) { bbf_free(sums8); return; }
    CHECK(stg_contains(bbf_store_open_report(s), "pre-migration backup written (v8 -> v9)"));
    sums9 = stg_sql_text(s, "SELECT group_concat(version||':'||checksum, ',') FROM (SELECT * FROM schema_migration WHERE version <= 8 ORDER BY version)");
    CHECK(sums8 && sums9 && !strcmp(sums8, sums9));
    {
        char *m9 = stg_sql_text(s, "SELECT checksum FROM schema_migration WHERE version=9 AND name='0009_revision_provenance'");
        CHECK(m9 && !strcmp(m9, M0009_SUM));
        printf("EVIDENCE MG-03 m0009 checksum %s; steps 1..8 %s\n", m9 ? m9 : "(null)", sums9 ? sums9 : "(null)");
        bbf_free(m9);
    }
    CHECK(stg_sql_int(s, "PRAGMA user_version") == 9 && stg_sql_int(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, 2, r2.sha256, "owner", &out, op, &e) == BBF_OK && out.rev == 3 && !strcmp(out.sha256, r1.sha256));
    /* MG-04 provenance is append-only and must reference stored revisions of the same entity, base = parent */
    {
        char sql[1024];
        CHECK(stg_sql_exec(s, "UPDATE entity_revision_provenance SET actor='someone else'") != 0);
        CHECK(stg_sql_exec(s, "DELETE FROM entity_revision_provenance") != 0);
        snprintf(sql, sizeof sql, "INSERT INTO entity_revision_provenance(kind,id,rev,sha256,workspace_id,brand_id,action,source_rev,source_sha256,base_rev,base_sha256,actor,kept_fields,created_ms)"
                                  " VALUES('content_item','%s',2,'%s','%s','%s','restore',1,'%s',1,'%s','forger','[]',1)", cid, r2.sha256, ws, b1, r2.sha256, r1.sha256);
        CHECK(stg_sql_exec(s, sql) != 0);   /* source (1, sha of r2) is not a stored revision */
        CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_revision_provenance") == 1);
    }
    bbf_free(sums8); bbf_free(sums9);
    bbf_store_close(s);
}

/* ================================================================ PUB: proposed public form = 1:1 rename + size gates */
static void test_public(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], op[37], st[16], *j;
    bbf_scope s1, s2;
    bbf_rev_ref r1, r2, out, small, hd;
    bbf_store *s = fresh(v, "public ws", ws, b1, b2, &s1, &s2);
    if (!s) { CHECK(0); return; }
    BBF_STRUCT_INIT_HEADER(r1, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(r2, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(hd, bbf_rev_ref, 1);
    CHECK(bbf_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"p1\",\"stage\":\"draft\"}", cid, &r1, op, &e) == BBF_OK);
    CHECK(bbf_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"p2\",\"stage\":\"draft\"}", &r2, op, &e) == BBF_OK);
    /* gates: short size / wrong abi / NULL required ref -> BBF_E_ARG, nothing written, outs cleared */
    small = r1; small.size = 8;
    CHECK(bbf_entity_revision_get_json(s, &s1, "content_item", cid, &small, &e) == NULL && e.code == BBF_E_ARG);
    st[0] = 'x';
    CHECK(bbf_entity_revision_state(s, &s1, "content_item", cid, NULL, st, &e) == BBF_E_ARG && st[0] == 0);
    small = r2; small.abi = 2;
    out.rev = 5; op[0] = 'x';
    CHECK(bbf_entity_restore(s, &s1, "content_item", cid, &r1, &small, "owner", &out, op, &e) == BBF_E_ARG && out.rev == 0 && op[0] == 0);
    small = out; small.size = 4; small.rev = 77;
    CHECK(bbf_entity_restore(s, &s1, "content_item", cid, &r1, &r2, "owner", &small, op, &e) == BBF_E_ARG && small.rev == 77);
    CHECK(bbf_entity_undo(s, &s1, "content_item", cid, NULL, NULL, "owner", &out, op, &e) == BBF_E_ARG);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_revision WHERE kind='content_item'") == 2);
    /* 1:1 behaviour */
    CHECK(bbf_entity_revision_state(s, &s1, "content_item", cid, &r1, st, &e) == BBF_OK && !strcmp(st, "available"));
    j = bbf_entity_revision_get_json(s, &s1, "content_item", cid, &r1, &e);
    CHECK(j && json_member_str(j, "state", "available"));
    bbf_free(j);
    CHECK(bbf_entity_head_check(s, &s1, "content_item", cid, &r1, &hd, &e) == BBF_E_CONFLICT && hd.rev == 2 && !strcmp(hd.sha256, r2.sha256));
    CHECK(bbf_entity_restore(s, &s1, "content_item", cid, &r1, &r2, "owner", &out, op, &e) == BBF_OK && out.rev == 3 && !strcmp(out.sha256, r1.sha256));
    CHECK(bbf_entity_undo(s, &s1, "content_item", cid, &out, &r2, "owner", &hd, op, &e) == BBF_OK && hd.rev == 4 && !strcmp(hd.sha256, r2.sha256));
    CHECK(bbf_entity_undo(s, &s2, "content_item", cid, &hd, NULL, "owner", &out, op, &e) == BBF_E_FORBIDDEN && out.rev == 0);
    j = bbf_entity_history_ex_json(s, &s1, "content_item", cid, &e);
    CHECK(j && stg_contains(j, "\"action\":\"undo\"") && stg_contains(j, "\"action\":\"restore\""));
    bbf_free(j);
    bbf_store_close(s);
}

/* ================================================================ children */
static int child(int argc, char **argv) {
    stg_env v;
    char p[BB_STG_PATH_MAX], *ctx = NULL, *f[8], *c;
    size_t n;
    int k = 0, rc;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_rev_ref out;
    char op[37];
    stg_env_reuse(&v, stg_arg(argc, argv, 2));
    if (!strcmp(argv[1], "open")) {
        char *ws = NULL;
        bb_stg_join(p, sizeof p, v.root, "wsid.txt");
        if (bb_stg_read_file(p, &ws, &n, 64)) return 2;
        s = bbf_store_open(&v.cfg, ws, &e);
        bbf_free(ws);
        bbf_store_close(s);
        return s ? 0 : 3;
    }
    bb_stg_join(p, sizeof p, v.root, "ctx.txt");
    if (bb_stg_read_file(p, &ctx, &n, 4096)) return 2;
    for (c = ctx; k < 7 && c && *c; k++) { f[k] = c; c = strchr(c, '\n'); if (c) *c++ = 0; }
    if (k < 7) { bbf_free(ctx); return 2; }
    s = bbf_store_open(&v.cfg, f[0], &e);
    if (!s) { bbf_free(ctx); return 3; }
    stg_scope(s, f[1], &sc);
    rc = bb_entity_restore(s, &sc, "brief", f[2], atoll(f[3]), f[4], atoll(f[5]), f[6], "child", &out, op, &e);
    bbf_store_close(s);
    bbf_free(ctx);
    return rc == BBF_OK ? 0 : rc == BBF_E_CONFLICT ? 10 : 11;
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bb_stg_test_set_target_schema(0);
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "revision");
    test_read(&v);
    test_vectors(&v);
    test_restore(&v);
    test_undo(&v);
    test_concurrency(&v);
    test_migration(&v);
    test_public(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_revision");
}
