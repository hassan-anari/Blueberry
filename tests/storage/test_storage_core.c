/* TB-006 / C3: fresh DB, reopen persistence, workspace + brand identity, scope isolation (same-workspace cross-brand and
 * cross-workspace refusal on reads AND mutations), revisions, approvals bound to exact revisions, typed references,
 * foreign-key failure, immutable history, Unicode/space paths. Every check inspects durable state after reopen. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include <string.h>

static void test_fresh_and_reopen(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], cid[37], *j;
    int64_t rev = 0, nrev = 0;
    bbf_store *s;
    bbf_scope sc;

    CHECK(bbf_store_create_workspace(&v->cfg, "Studio \xd8\xb3\xd8\xa8\xd8\xb2", ws, &e) == BBF_OK);   /* Persian name */
    CHECK(bb_stg_valid_id(ws));
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) { printf("open: %s\n", e.message); return; }
    CHECK_EQ_INT(bbf_store_schema_version(s), bb_stg_latest_schema());
    CHECK(stg_sql_int(s, "PRAGMA foreign_keys") == 1);
    {
        char *m = stg_sql_text(s, "PRAGMA journal_mode");
        CHECK(m && !strcmp(m, "wal"));
        bbf_free(m);
    }
    CHECK(bbf_brand_create(s, "\xd8\xa8\xd8\xb1\xd9\x86\xd8\xaf", "fa", brand, &e) == BBF_OK);
    CHECK(bbf_brand_create(s, "x", "de", brand + 0, &e) == BBF_E_ARG);                 /* only fa/en */
    CHECK(bbf_brand_create(s, "Brand", "fa", brand, &e) == BBF_OK);
    stg_scope(s, brand, &sc);
    CHECK(bbf_content_create(s, &sc, "\xd9\x88\xdb\x8c\xd8\xaf\xd8\xa6\xd9\x88 one", cid, &rev, &e) == BBF_OK && rev == 1);
    CHECK(bbf_content_update(s, &sc, cid, 1, "{\"title\":\"two\",\"status\":\"in_progress\"}", &nrev, &e) == BBF_OK && nrev == 2);
    CHECK(bbf_content_update(s, &sc, cid, 1, "{\"title\":\"stale\"}", &nrev, &e) == BBF_E_CONFLICT);        /* stale base */
    CHECK(bbf_content_update(s, &sc, cid, 2, "{\"owner\":\"x\"}", &nrev, &e) == BBF_E_ARG);                 /* unknown key */
    CHECK(bbf_content_update(s, &sc, cid, 2, "not json", &nrev, &e) == BBF_E_FORMAT);
    CHECK(bbf_content_update(s, &sc, cid, 2, "{\"title\":7}", &nrev, &e) == BBF_E_ARG);                     /* typed */
    bbf_store_close(s);

    /* reopen: everything above is durable */
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, brand, &sc);
    j = bbf_content_get_json(s, &sc, cid, &e);
    CHECK(stg_contains(j, "\"title\":\"two\"") && stg_contains(j, "\"rev\":2") && stg_contains(j, "\"status\":\"in_progress\""));
    bbf_free(j);
    j = bbf_content_revisions_json(s, &sc, cid, &e);
    CHECK(stg_contains(j, "\"rev\":1,\"parent_rev\":null,\"op\":\"create\"") && stg_contains(j, "\"rev\":2,\"parent_rev\":1,\"op\":\"update\""));
    bbf_free(j);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_revision") == 2);
    /* tombstone: still readable, history kept, further updates refused */
    CHECK(bbf_content_delete(s, &sc, cid, 2, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc, cid, 3, "{\"title\":\"zombie\"}", &nrev, &e) == BBF_E_STATE);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE deleted_ms IS NOT NULL") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_revision WHERE op='delete' AND rev=3 AND parent_rev=2") == 1);
    j = bbf_content_list_json(s, &sc, 0, &e);
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);
    j = bbf_content_list_json(s, &sc, 1, &e);
    CHECK(stg_contains(j, cid));
    bbf_free(j);
    bbf_store_close(s);

    j = bbf_store_list_workspaces_json(&v->cfg, &e);
    CHECK(stg_contains(j, ws) && stg_contains(j, "\"state\":\"ok\""));
    bbf_free(j);
}

static void test_scope_isolation(stg_env *v) {
    bbf_error e;
    char ws1[37], ws2[37], a[37], b[37], other[37], ca[37], cb[37], op[37], *j;
    int64_t rev, nrev;
    bbf_store *s1, *s2;
    bbf_scope sa, sb, sforeign;

    CHECK(bbf_store_create_workspace(&v->cfg, "one", ws1, &e) == BBF_OK);
    CHECK(bbf_store_create_workspace(&v->cfg, "two", ws2, &e) == BBF_OK);
    s1 = bbf_store_open(&v->cfg, ws1, &e);
    s2 = bbf_store_open(&v->cfg, ws2, &e);
    CHECK(s1 && s2);
    if (!s1 || !s2) return;
    CHECK(bbf_brand_create(s1, "A", "fa", a, &e) == BBF_OK);
    CHECK(bbf_brand_create(s1, "B", "en", b, &e) == BBF_OK);
    CHECK(bbf_brand_create(s2, "Other", "fa", other, &e) == BBF_OK);
    stg_scope(s1, a, &sa);
    stg_scope(s1, b, &sb);
    CHECK(bbf_content_create(s1, &sa, "a-item", ca, &rev, &e) == BBF_OK);
    CHECK(bbf_content_create(s1, &sb, "b-item", cb, &rev, &e) == BBF_OK);

    /* same workspace, other brand: read and every mutation refused, data unchanged */
    CHECK(bbf_content_get_json(s1, &sb, ca, &e) == NULL && e.code == BBF_E_FORBIDDEN);
    CHECK(bbf_content_update(s1, &sb, ca, 1, "{\"title\":\"hijack\"}", &nrev, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_content_delete(s1, &sb, ca, 1, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_content_update_synced(s1, &sb, ca, 1, "{\"title\":\"x\"}", "metadata.update", &nrev, op, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_outbox_enqueue(s1, &sb, "content_item", ca, 1, "metadata.update", "{}", op, &e) == BBF_OK);   /* own-brand row only */
    CHECK(stg_sql_int(s1, "SELECT count(*) FROM pending_operation WHERE brand_id IN (SELECT id FROM brand WHERE name='B')") == 1);
    j = bbf_outbox_list_json(s1, &sa, &e);
    CHECK(j && !strcmp(j, "[]"));                         /* brand A sees none of brand B's operations */
    bbf_free(j);
    j = bbf_content_list_json(s1, &sb, 1, &e);
    CHECK(stg_contains(j, cb) && !stg_contains(j, ca));
    bbf_free(j);
    {
        char ap[37];
        CHECK(bbf_approval_grant(s1, &sb, ca, 1, "me", ap, &e) == BBF_E_FORBIDDEN);
    }
    CHECK(stg_sql_int(s1, "SELECT rev FROM content_item WHERE title='a-item'") == 1);

    /* cross-workspace: a scope from workspace 2 or a forged one is refused by workspace 1 */
    stg_scope(s2, other, &sforeign);
    CHECK(bbf_content_get_json(s1, &sforeign, ca, &e) == NULL && e.code == BBF_E_FORBIDDEN);
    CHECK(bbf_content_create(s1, &sforeign, "x", op, &rev, &e) == BBF_E_FORBIDDEN);
    memcpy(sforeign.workspace_id, ws1, 37);              /* right workspace, brand of another workspace */
    CHECK(bbf_content_create(s1, &sforeign, "x", op, &rev, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_scope_for(s1, other, &sforeign, &e) == BBF_E_NOT_FOUND);
    {
        bbf_scope bad;
        memset(&bad, 0, sizeof bad);
        bbf_strlcpy(bad.workspace_id, "not-a-uuid", 37);
        CHECK(bbf_content_create(s1, &bad, "x", op, &rev, &e) == BBF_E_ARG);
        CHECK(bbf_content_create(s1, NULL, "x", op, &rev, &e) == BBF_E_ARG);
    }
    CHECK(stg_sql_int(s1, "SELECT count(*) FROM content_item") == 2);
    bbf_store_close(s1);
    bbf_store_close(s2);
}

static void test_integrity_rules(stg_env *v) {
    bbf_error e;
    char ws[37], a[37], b[37], ca[37], ap[37], ref[37];
    int64_t rev, nrev;
    bbf_store *s;
    bbf_scope sa;
    char sql[600];

    CHECK(bbf_store_create_workspace(&v->cfg, "rules", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "A", "fa", a, &e) == BBF_OK);
    CHECK(bbf_brand_create(s, "B", "fa", b, &e) == BBF_OK);
    stg_scope(s, a, &sa);
    CHECK(bbf_content_create(s, &sa, "item", ca, &rev, &e) == BBF_OK);

    /* foreign keys: a row pointing at another brand's content or a missing brand is rejected by the database itself */
    snprintf(sql, sizeof sql, "INSERT INTO content_revision VALUES('%s',2,1,'%s','%s','update','{}',0)", ca, ws, b);
    CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    snprintf(sql, sizeof sql, "INSERT INTO content_item(id,workspace_id,brand_id,title,rev,created_ms,updated_ms)"
                              " VALUES('00000000-0000-4000-8000-000000000001','%s','00000000-0000-4000-8000-0000000000ff','t',1,0,0)", ws);
    CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    /* immutable history and permanent scope */
    CHECK((stg_sql_exec(s, "UPDATE content_revision SET snapshot='{}'") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "DELETE FROM content_revision") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "DELETE FROM content_item") & 0xff) == SQLITE_CONSTRAINT);
    snprintf(sql, sizeof sql, "UPDATE content_item SET brand_id='%s'", b);
    CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "UPDATE content_item SET rev=1") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "DELETE FROM brand") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "UPDATE content_item SET created_ms='yesterday'") & 0xff) == SQLITE_CONSTRAINT);   /* STRICT: no text dates */
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_revision") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE brand_id IS NOT NULL") == 1);

    /* approvals bind an exact revision; a later edit makes them stale; revocation is one-way */
    CHECK(bbf_approval_grant(s, &sa, ca, 1, "owner", ap, &e) == BBF_OK);
    CHECK(bbf_approval_check(s, &sa, ap, &e) == BBF_OK);
    CHECK(bbf_approval_grant(s, &sa, ca, 9, "owner", ref, &e) == BBF_E_NOT_FOUND);   /* rev 9 never existed */
    CHECK(bbf_content_update(s, &sa, ca, 1, "{\"title\":\"edited\"}", &nrev, &e) == BBF_OK);
    CHECK(bbf_approval_check(s, &sa, ap, &e) == BBF_E_CONFLICT);
    CHECK(bbf_approval_revoke(s, &sa, ap, &e) == BBF_OK);
    CHECK(bbf_approval_revoke(s, &sa, ap, &e) == BBF_E_STATE);
    CHECK(bbf_approval_check(s, &sa, ap, &e) == BBF_E_STATE);
    CHECK((stg_sql_exec(s, "UPDATE approval SET revoked_ms=NULL") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "DELETE FROM approval") & 0xff) == SQLITE_CONSTRAINT);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM approval WHERE revoked_ms IS NOT NULL AND content_rev=1") == 1);

    /* typed references to exact revisions (extension point for transcript/template/export/publication) */
    CHECK(bbf_content_ref_add(s, &sa, ca, 2, "transcript", "tr-1", 1, ref, &e) == BBF_OK);
    CHECK(bbf_content_ref_add(s, &sa, ca, 7, "transcript", "tr-1", 1, ref, &e) == BBF_E_FORBIDDEN);   /* missing revision */
    CHECK(bbf_content_ref_add(s, &sa, ca, 2, "invoice", "x", 1, ref, &e) == BBF_E_ARG);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_ref") == 1);

    /* workspace-scope settings */
    CHECK(bbf_ws_setting_set(s, "calendar.tz", "Asia/Tehran", &e) == BBF_OK);
    {
        char *t = bbf_ws_setting_get(s, "calendar.tz", "UTC"), *d = bbf_ws_setting_get(s, "nope", "dflt");
        CHECK(t && !strcmp(t, "Asia/Tehran") && d && !strcmp(d, "dflt"));
        bbf_free(t); bbf_free(d);
    }
    {
        char ic[64];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    bbf_store_close(s);
}

static void test_api_guards(stg_env *v) {
    bbf_error e;
    bbf_store_config bad;
    char id[37];
    CHECK(bbf_store_open(NULL, "x", &e) == NULL && e.code == BBF_E_ARG);
    BBF_STRUCT_INIT_HEADER(bad, bbf_store_config, 1);
    CHECK(bbf_store_open(&bad, "00000000-0000-4000-8000-000000000000", &e) == NULL && e.code == BBF_E_ARG);   /* no root */
    CHECK(bbf_store_list_workspaces_json(&bad, &e) == NULL && e.code == BBF_E_ARG);                         /* no side effects */
    bad = v->cfg;
    bad.abi = 2;
    CHECK(bbf_store_create_workspace(&bad, "w", id, &e) == BBF_E_INCOMPATIBLE);
    CHECK(bbf_store_open(&v->cfg, "00000000-0000-4000-8000-000000000000", &e) == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bbf_store_open(&v->cfg, "../../etc", &e) == NULL && e.code == BBF_E_ARG);                         /* ids validated */
    CHECK(bbf_brand_create(NULL, "x", "fa", id, &e) == BBF_E_ARG);
    CHECK(bbf_tx_begin(NULL, &e) == BBF_E_ARG && bbf_tx_rollback(NULL) == BBF_E_ARG);
    CHECK(bbf_store_schema_version(NULL) == BBF_E_ARG);
    bbf_store_close(NULL);
}

static void test_explicit_transactions(stg_env *v) {
    bbf_error e;
    char ws[37], a[37], c1[37], c2[37];
    int64_t rev;
    bbf_store *s;
    bbf_scope sa;
    CHECK(bbf_store_create_workspace(&v->cfg, "tx", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "A", "fa", a, &e) == BBF_OK);
    stg_scope(s, a, &sa);
    /* rollback discards everything inside the explicit transaction */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sa, "one", c1, &rev, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sa, "two", c2, &rev, &e) == BBF_OK);
    CHECK(bbf_tx_rollback(s) == BBF_OK);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item") == 0 && stg_sql_int(s, "SELECT count(*) FROM content_revision") == 0);
    /* a failing inner call rolls back only its savepoint; the outer commit keeps the good work */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sa, "kept", c1, &rev, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sa, c1, 5, "{\"title\":\"stale\"}", &rev, &e) == BBF_E_CONFLICT);
    CHECK(bbf_store_tx_depth(s) == 1);
    CHECK(bbf_tx_commit(s, &e) == BBF_OK);
    CHECK(bbf_tx_commit(s, &e) == BBF_E_STATE);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='kept' AND rev=1") == 1);
    /* close with an open transaction never commits it implicitly */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &sa, "uncommitted", c2, &rev, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='uncommitted'") == 0);
    bbf_store_close(s);
}

/* long paths (> 260 chars, Windows MAX_PATH): asset files must work (\\?\ prefix inside storage); the database under a
 * long root must either work or fail cleanly with nothing half-created. The outcome is printed as evidence. */
static void test_long_paths(stg_env *v) {
    bbf_error e;
    char deep[BB_STG_PATH_MAX], f[BB_STG_PATH_MAX], sha[65], ws[37];
    stg_env lv;
    int i, rc;
    bbf_strlcpy(deep, v->root, sizeof deep);
    for (i = 0; i < 6; i++) {
        char tmp[BB_STG_PATH_MAX];
        bbf_strlcpy(tmp, deep, sizeof tmp);
        bb_stg_join(deep, sizeof deep, tmp, "a long directory name with spaces \xd9\x85\xd8\xb3\xdb\x8c\xd8\xb1");
    }
    CHECK(strlen(deep) > 260);
    CHECK(bb_stg_mkdirs(deep) == BBF_OK);
    bb_stg_join(f, sizeof f, deep, "clip.bin");
    CHECK(stg_write_text(f, "long path bytes") == BBF_OK);
    CHECK(bb_stg_sha256_file(f, sha, NULL) == BBF_OK);
    memset(&lv, 0, sizeof lv);
    bbf_strlcpy(lv.root, deep, sizeof lv.root);
    lv.cfg = v->cfg;
    lv.cfg.user_root = deep;
    rc = bbf_store_create_workspace(&lv.cfg, "deep", ws, &e);
    printf("EVIDENCE long_path_len=%u db_create=%s%s%s\n", (unsigned)strlen(deep), bbf_status_name(rc), rc ? " " : "", rc ? e.message : "");
    if (rc == BBF_OK) {
        bbf_store *s = bbf_store_open(&lv.cfg, ws, &e);
        CHECK(s != NULL);
        bbf_store_close(s);
    } else {
        char *j = bbf_store_list_workspaces_json(&lv.cfg, &e);
        CHECK(j && !strcmp(j, "[]"));                     /* nothing half-created is listed */
        bbf_free(j);
    }
}

int main(void) {
    stg_env v;
    stg_env_init(&v, "core");
    test_fresh_and_reopen(&v);
    test_scope_isolation(&v);
    test_integrity_rules(&v);
    test_api_guards(&v);
    test_explicit_transactions(&v);
    test_long_paths(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_core");
}
