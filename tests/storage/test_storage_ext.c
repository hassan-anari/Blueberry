/* C-STORAGE contract v1.1.0 adoption (include/bbf/bbf_storage_ext.h, CR-001 r4):
 *  - every *_json result has exactly the published key set (F-18.1), optional values present as null;
 *  - asset path policy (F-18.2): bbf_path_is_local before register / quick check / deep check / relink, refusals record
 *    nothing and change nothing, including a recorded path that is no longer local;
 *  - pin identity (F-13/F-18.4): canonical SemVer without build metadata, byte-exact, no precedence equality;
 *  - cross-process exclusion (F-18.3): shared lock per handle, restore/downgrade BBF_E_BUSY with nothing changed while a
 *    handle is open here or in another process, the OS releases a killed holder's lock, an open during an exclusive
 *    lock is BBF_E_BUSY; a restore killed after staging leaves the old database and is swept on the next open;
 *  - handle configuration functions. Children: "hold <root>" (opens and waits for <root>/release), "restore <root>". */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <string.h>

static const char *g_self;

/* 1 when `json` (object, or every element of an array at `path`) has exactly the keys in `keys` (comma separated) */
static int keys_exact(const char *json, const char *path, const char *keys) {
    sqlite3 *m = NULL;
    sqlite3_stmt *st = NULL;
    int ok = 0;
    if (!json || sqlite3_open_v2(":memory:", &m, SQLITE_OPEN_READWRITE | SQLITE_OPEN_MEMORY, NULL) != SQLITE_OK) { sqlite3_close(m); return 0; }
    /* each object: sorted key list joined by ',' must equal sorted expected list */
    if (sqlite3_prepare_v2(m,
            "WITH objs(o) AS (SELECT CASE WHEN json_type(?1, ?2) = 'array' THEN value ELSE json_extract(?1, ?2) END"
            "   FROM (SELECT value FROM json_each(?1, ?2) WHERE json_type(?1, ?2) = 'array'"
            "         UNION ALL SELECT NULL WHERE json_type(?1, ?2) = 'object')),"
            " exp(k) AS (SELECT value FROM json_each('[\"' || replace(?3, ',', '\",\"') || '\"]')),"
            " expl(l) AS (SELECT group_concat(k, ',') FROM (SELECT k FROM exp ORDER BY k))"
            " SELECT count(*) > 0 AND sum((SELECT group_concat(key, ',') FROM (SELECT key FROM json_each(o) ORDER BY key))"
            "   = (SELECT l FROM expl)) = count(*) FROM objs", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, json, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, path, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, keys, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW) ok = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    sqlite3_close(m);
    if (!ok) printf("keys mismatch at %s (want %s): %.300s\n", path, keys, json);
    return ok;
}

static int child_hold(const char *root) {
    stg_env v;
    bbf_error e;
    char ws[64] = "", p[BB_STG_PATH_MAX], rel[BB_STG_PATH_MAX], *id = NULL;
    size_t n;
    bbf_store *s;
    if (!root) return 9;
    stg_env_reuse(&v, root);
    bb_stg_join(p, sizeof p, v.root, "wsid.txt");
    if (bb_stg_read_file(p, &id, &n, 64)) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
    bbf_strlcpy(ws, id, sizeof ws);
    bbf_free(id);
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) return 3;
    bb_stg_join(p, sizeof p, v.root, "held");
    stg_write_text(p, "1");
    bb_stg_join(rel, sizeof rel, v.root, "release");
    stg_wait_file(rel, 60000);
    bbf_store_close(s);
    return 0;
}

static int child_restore(const char *root) {
    stg_env v;
    bbf_error e;
    char ws[64] = "", p[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX], *id = NULL;
    size_t n;
    if (!root) return 9;
    stg_env_reuse(&v, root);
    bb_stg_join(p, sizeof p, v.root, "wsid.txt");
    if (bb_stg_read_file(p, &id, &n, 64)) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
    bbf_strlcpy(ws, id, sizeof ws);
    bbf_free(id);
    bb_stg_join(bk, sizeof bk, v.backups, "ext-backup.db");
    return bbf_store_restore(&v.cfg, ws, bk, &e) == BBF_OK ? 0 : 4;   /* crash point storage.restore.staged -> 77 */
}

static void json_shapes(bbf_store *s, const bbf_scope *sc, const char *cid, const char *root) {
    bbf_error e;
    char op[37], aid[37], pin[37], apr[37], ref[37], path[BB_STG_PATH_MAX], *j;
    int64_t rev = 0;
    j = bbf_content_list_json(s, sc, 1, &e);
    CHECK(keys_exact(j, "$", "id,title,status,rev,created_ms,updated_ms,deleted_ms"));
    CHECK(stg_contains(j, "\"deleted_ms\":null"));
    bbf_free(j);
    CHECK(bbf_content_update(s, sc, cid, 1, "{\"title\":\"\\u062f\\u0648\\u0645\"}", &rev, &e) == BBF_OK && rev == 2);
    j = bbf_content_revisions_json(s, sc, cid, &e);
    CHECK(keys_exact(j, "$", "rev,parent_rev,op,snapshot,created_ms"));
    CHECK(keys_exact(j, "$[0].snapshot", "id,title,status,rev,created_ms,updated_ms,deleted_ms"));
    CHECK(stg_contains(j, "\"parent_rev\":null"));
    bbf_free(j);
    CHECK(bbf_outbox_enqueue(s, sc, "content", cid, 2, "content.update", "{\"a\":1}", op, &e) == BBF_OK);
    j = bbf_outbox_list_json(s, sc, &e);
    CHECK(keys_exact(j, "$", "op,seq,entity,entity_id,rev,kind,key,state,attempts,last_error,remote_ref,acked_rev"));
    bbf_free(j);
    j = bbf_outbox_get_json(s, sc, op, &e);
    CHECK(keys_exact(j, "$", "op,seq,entity,entity_id,rev,kind,key,payload,state,attempts,last_error,remote_ref,acked_rev,next_attempt_ms"));
    CHECK(stg_contains(j, "\"payload\":{\"a\":1}") && stg_contains(j, "\"last_error\":null"));
    bbf_free(j);
    bb_stg_join(path, sizeof path, root, "\xd9\x81\xdb\x8c\xd9\x84\xd9\x85 clip.bin");   /* "فیلم clip.bin" */
    CHECK(stg_write_text(path, "asset-bytes") == BBF_OK);
    CHECK(bbf_asset_register(s, sc, cid, "video", path, aid, &e) == BBF_OK);
    j = bbf_asset_get_json(s, sc, aid, &e);
    CHECK(keys_exact(j, "$", "id,content_id,kind,path,size,mtime_ms,sha256,status,rev,verified_ms,history"));
    CHECK(keys_exact(j, "$.history", "event,old_path,new_path,old_sha256,new_sha256,status,at_ms"));
    bbf_free(j);
    CHECK(bbf_pin_add(s, sc, "brand", sc->brand_id, "runtime.ffmpeg-min", "1.2.3", pin, &e) == BBF_OK);
    j = bbf_pin_list_json(s, sc, &e);
    CHECK(keys_exact(j, "$", "id,holder_kind,holder_id,package_id,version,created_ms,released_ms,state,fenced,released_reason,installed"));
    bbf_free(j);
    CHECK(bbf_approval_grant(s, sc, cid, 2, "owner", apr, &e) == BBF_OK && bbf_approval_check(s, sc, apr, &e) == BBF_OK);
    CHECK(bbf_content_ref_add(s, sc, cid, 2, "asset", aid, 1, ref, &e) == BBF_OK);
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    bbf_store *s, *s2;
    bbf_scope sc;
    char ws[37], br[37], cid[37], aid[37], pin[37], p[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX], st[16], *j;
    int64_t rev = 0, rev2 = 0;
    int count = -1, code;
    intptr_t ch;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "hold")) return child_hold(stg_arg(argc, argv, 2));
    if (argc == 3 && !strcmp(argv[1], "restore")) return child_restore(stg_arg(argc, argv, 2));
    bbf_platform_init(&e);
    stg_env_init(&v, "ext");
    CHECK(stg_bind_registry(&v, NULL, 0) == BBF_OK);   /* DEC-011: pins need the bound registry (fail closed otherwise) */
    CHECK(bbf_store_create_workspace(&v.cfg, "ext \xd8\xaa\xd8\xb3\xd8\xaa", ws, &e) == BBF_OK);
    bb_stg_join(p, sizeof p, v.root, "wsid.txt");
    CHECK(stg_write_text(p, ws) == BBF_OK);
    s = bbf_store_open(&v.cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return CHECK_DONE("test_storage_ext");
    CHECK(bbf_brand_create(s, "B", "fa", br, &e) == BBF_OK);
    stg_scope(s, br, &sc);
    CHECK(bbf_content_create(s, &sc, "\xdb\x8c\xda\xa9", cid, &rev, &e) == BBF_OK);

    /* handle configuration */
    CHECK(!strcmp(bbf_store_id(s), ws) && stg_contains(bbf_store_db_path(s), "workspace.db"));
    CHECK(bbf_store_set_busy_timeout(s, 60001) == BBF_E_ARG && bbf_store_set_busy_timeout(s, 2500) == BBF_OK);
    CHECK(bbf_store_tx_depth(s) == 0 && bbf_tx_begin(s, &e) == BBF_OK && bbf_store_tx_depth(s) == 1 && bbf_tx_commit(s, &e) == BBF_OK);
    {
        char ic[64];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK && !strcmp(ic, "ok"));
    }
    j = bbf_store_list_workspaces_json(&v.cfg, &e);
    CHECK(keys_exact(j, "$", "id,name,schema,state"));
    bbf_free(j);

    json_shapes(s, &sc, cid, v.root);

    /* ---- asset path policy (F-18.2) */
    {
        long long n0 = stg_sql_int(s, "SELECT count(*) FROM asset"), e0 = stg_sql_int(s, "SELECT count(*) FROM asset_event");
        static const char *const bad[] = { "\\\\server\\share\\clip.mp4", "//server/share/clip.mp4", "\\\\?\\C:\\x\\clip.mp4",
                                           "\\\\.\\PhysicalDrive0", "\\??\\C:\\x\\clip.mp4", NULL };
        int i;
        for (i = 0; bad[i]; i++) {
            aid[0] = 'x';
            code = bbf_asset_register(s, &sc, NULL, "video", bad[i], aid, &e);
            CHECK(code == BBF_E_FORBIDDEN && aid[0] == 0);
            if (code != BBF_E_FORBIDDEN) printf("  register %s -> %s\n", bad[i], bbf_status_name(code));
        }
        CHECK(stg_sql_int(s, "SELECT count(*) FROM asset") == n0 && stg_sql_int(s, "SELECT count(*) FROM asset_event") == e0);
        bb_stg_join(p, sizeof p, v.root, "a2.bin");
        CHECK(stg_write_text(p, "two") == BBF_OK && bbf_asset_register(s, &sc, NULL, "image", p, aid, &e) == BBF_OK);
        CHECK(bbf_asset_relink(s, &sc, aid, "\\\\server\\share\\a2.bin", 1, &e) == BBF_E_FORBIDDEN);
        /* a recorded path that is no longer local is refused at use: no stat, no hash, no status change, no event */
        e0 = stg_sql_int(s, "SELECT count(*) FROM asset_event");
        CHECK(stg_sql_exec(s, "UPDATE asset SET path='//server/share/a2.bin' WHERE kind='image'") == SQLITE_OK);
        CHECK(bbf_asset_check(s, &sc, aid, 0, st, &e) == BBF_E_FORBIDDEN && bbf_asset_check(s, &sc, aid, 1, st, &e) == BBF_E_FORBIDDEN);
        j = stg_sql_text(s, "SELECT status FROM asset WHERE kind='image'");
        CHECK(j && !strcmp(j, "ok"));
        bbf_free(j);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM asset_event") == e0);
        printf("asset_path_policy=checked\n");
    }

    /* ---- pin identity (F-13 / F-18.4) */
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.2.3+build.5", pin, &e) == BBF_E_ARG && pin[0] == 0);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "v1.2.3", pin, &e) == BBF_E_ARG);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "01.2.3", pin, &e) == BBF_E_ARG);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.2", pin, &e) == BBF_E_ARG);
    CHECK(bbf_pin_add(s, &sc, "brand", br, "pkg.a", "1.2.3-rc.1", pin, &e) == BBF_OK);
    CHECK(bbf_store_package_referenced(&v.cfg, "pkg.a", "1.2.3-rc.1", &count, &e) == BBF_OK && count == 1);
    CHECK(bbf_store_package_referenced(&v.cfg, "pkg.a", "1.2.3", &count, &e) == BBF_OK && count == 0);   /* not precedence-equal */
    CHECK(bbf_store_package_referenced(&v.cfg, "pkg.a", "1.2.3-RC.1", &count, &e) == BBF_OK && count == 0);   /* byte-exact */
    count = 5;
    CHECK(bbf_store_package_referenced(&v.cfg, "pkg.a", "1.2.3-rc.1+b", &count, &e) == BBF_E_ARG && count == 0);   /* never "0 refs" */

    /* ---- exclusion (F-18.3): in-process */
    bb_stg_join(bk, sizeof bk, v.backups, "ext-backup.db");
    CHECK(bbf_store_backup(s, bk, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc, cid, 2, "{\"title\":\"after-backup\"}", &rev2, &e) == BBF_OK);
    CHECK(bbf_store_restore(&v.cfg, ws, bk, &e) == BBF_E_BUSY);
    CHECK(bbf_store_downgrade(&v.cfg, ws, 1, &e) == BBF_E_BUSY);
    s2 = bbf_store_open(&v.cfg, ws, &e);                       /* shared + shared: two handles are fine */
    CHECK(s2 != NULL);
    bbf_store_close(s2);
    bbf_store_close(s);
    {
        bb_stg_lock lk;
        char dir[BB_STG_PATH_MAX];
        bb_stg_ws_dir(&v.cfg, ws, dir, sizeof dir);
        CHECK(bb_stg_lock_acquire(dir, 1, &lk) == BBF_OK);           /* as a restore would hold it */
        s2 = bbf_store_open(&v.cfg, ws, &e);
        CHECK(s2 == NULL && e.code == BBF_E_BUSY);
        bb_stg_lock_release(&lk);
    }

    /* ---- exclusion: another process holds a handle; then it is killed (OS releases the lock) */
    bb_stg_join(p, sizeof p, v.root, "held");
    ch = stg_spawn(g_self, "hold", v.root);
    CHECK(ch != -1 && stg_wait_file(p, 30000));
    CHECK(bbf_store_restore(&v.cfg, ws, bk, &e) == BBF_E_BUSY);
    CHECK(bbf_store_downgrade(&v.cfg, ws, 1, &e) == BBF_E_BUSY);
    stg_kill(ch);
    s = bbf_store_open(&v.cfg, ws, &e);
    j = s ? bbf_content_get_json(s, &sc, cid, &e) : NULL;
    CHECK(j && stg_contains(j, "after-backup"));                  /* refusals changed nothing */
    bbf_free(j);
    bbf_store_close(s);

    /* ---- restore killed after staging: old database intact, staged file swept, lock released; then a real restore */
    code = stg_child(g_self, "restore", v.root, "storage.restore.staged");
    CHECK_EQ_INT(code, 77);
    s = bbf_store_open(&v.cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) printf("open after killed restore: %s: %s\n", bbf_status_name(e.code), e.message);
    j = s ? bbf_content_get_json(s, &sc, cid, &e) : NULL;
    CHECK(j && stg_contains(j, "after-backup"));
    bbf_free(j);
    CHECK(s && stg_contains(bbf_store_open_report(s), "interrupted temporary"));
    {
        char staged[BB_STG_PATH_MAX + 16];
        snprintf(staged, sizeof staged, "%s.restoring", s ? bbf_store_db_path(s) : "");
        CHECK(bb_stg_exists(staged) == 0);
    }
    bbf_store_close(s);
    CHECK(stg_child(g_self, "restore", v.root, NULL) == 0);
    s = bbf_store_open(&v.cfg, ws, &e);
    j = s ? bbf_content_get_json(s, &sc, cid, &e) : NULL;
    CHECK(j && !stg_contains(j, "after-backup"));                 /* the backup's content */
    bbf_free(j);
    bbf_store_close(s);
    printf("cross_process_lock=checked\n");

    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_ext");
}
