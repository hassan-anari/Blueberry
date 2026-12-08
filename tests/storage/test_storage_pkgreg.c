/* Package-registry persistence for D (bb_storage_pkgreg.h, storage-private proposal CR-C-05, REQ D-03):
 * new database migration, empty document, optimistic revision (CAS), JSON-object validation, journal put/list/retire,
 * atomic document + journal retire, crash between the two writes (child killed at storage.pkgreg.commit.after_doc:
 * neither change is visible after reopen), legacy registry.json import (files untouched), refusal while D's file journal
 * holds entries, newer schema refused, corrupt file refused (never reset). Child: "commit <root>". */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_storage_pkgreg.h"
#include <string.h>

static int child_commit(const char *root) {
    bbf_error e;
    char dir[BB_STG_PATH_MAX];
    int64_t nr = 0;
    bb_pkgreg *r;
    if (!root) return 9;
    bb_stg_join(dir, sizeof dir, root, "packages");
    r = bb_pkgreg_open(dir, &e);
    if (!r) return 3;
    /* crash point fires between the document write and the journal retire, inside the transaction */
    bb_pkgreg_commit(r, "{\"packages\":{\"a\":{\"active\":\"2.0.0\"}}}", 1, "tx-1", &nr, &e);
    bb_pkgreg_close(r);
    return 0;
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    char dir[BB_STG_PATH_MAX], p[BB_STG_PATH_MAX], *j, *self;
    int64_t rev = -1, nr = 0;
    bb_pkgreg *r;
    self = (char *)(stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0]);
    if (argc == 3 && !strcmp(argv[1], "commit")) return child_commit(stg_arg(argc, argv, 2));
    stg_env_init(&v, "pkgreg");
    bb_stg_join(dir, sizeof dir, v.root, "packages");

    CHECK(bb_pkgreg_open(NULL, &e) == NULL && e.code == BBF_E_ARG);
    r = bb_pkgreg_open(dir, &e);
    CHECK(r != NULL);
    if (!r) return CHECK_DONE("test_storage_pkgreg");
    CHECK(bb_pkgreg_schema_version(r) == 1 && stg_contains(bb_pkgreg_open_report(r), "0 -> 1"));
    j = bb_pkgreg_get_json(r, &rev, &e);
    CHECK(j && !strcmp(j, "{}") && rev == 0);
    bbf_free(j);
    CHECK(bb_pkgreg_put_json(r, "[1,2]", 0, &nr, &e) == BBF_E_FORMAT);
    CHECK(bb_pkgreg_put_json(r, "{not json", 0, &nr, &e) == BBF_E_FORMAT);
    CHECK(bb_pkgreg_put_json(r, "{\"packages\":{\"a\":{\"active\":\"1.0.0\"}},\"name\":\"\xd8\xaa\xd8\xb3\xd8\xaa\"}", 0, &nr, &e) == BBF_OK && nr == 1);
    CHECK(bb_pkgreg_put_json(r, "{\"packages\":{}}", 0, &nr, &e) == BBF_E_CONFLICT && nr == 0);   /* stale rev */
    j = bb_pkgreg_get_json(r, &rev, &e);
    CHECK(j && rev == 1 && stg_contains(j, "\"1.0.0\"") && stg_contains(j, "\xd8\xaa\xd8\xb3\xd8\xaa"));
    bbf_free(j);
    /* journal */
    CHECK(bb_pkgreg_journal_put(r, "bad id!", "{}", &e) == BBF_E_ARG);
    CHECK(bb_pkgreg_journal_put(r, "tx-1", "\"x\"", &e) == BBF_E_FORMAT);
    CHECK(bb_pkgreg_journal_put(r, "tx-1", "{\"state\":\"staged\"}", &e) == BBF_OK);
    CHECK(bb_pkgreg_journal_put(r, "tx-2", "{\"state\":\"begin\"}", &e) == BBF_OK);
    CHECK(bb_pkgreg_journal_put(r, "tx-1", "{\"state\":\"moving\"}", &e) == BBF_OK);   /* replace keeps first-put order */
    j = bb_pkgreg_journal_list_json(r, &e);
    CHECK(j && stg_contains(j, "[{\"txid\":\"tx-1\",\"entry\":{\"state\":\"moving\"}") && stg_contains(j, "tx-2"));
    bbf_free(j);
    CHECK(bb_pkgreg_journal_retire(r, "tx-2", &e) == BBF_OK && bb_pkgreg_journal_retire(r, "tx-2", &e) == BBF_E_NOT_FOUND);
    /* commit with a missing journal entry: nothing changes (atomic) */
    CHECK(bb_pkgreg_commit(r, "{\"packages\":{\"z\":{}}}", 1, "tx-9", &nr, &e) == BBF_E_NOT_FOUND && nr == 0);
    j = bb_pkgreg_get_json(r, &rev, &e);
    CHECK(rev == 1 && j && !stg_contains(j, "\"z\""));
    bbf_free(j);
    bb_pkgreg_close(r);

    /* crash between document and journal retire: after reopen the document is rev 1 and tx-1 is still journaled */
    CHECK_EQ_INT(stg_child(self, "commit", v.root, "storage.pkgreg.commit.after_doc"), 77);
    r = bb_pkgreg_open(dir, &e);
    CHECK(r != NULL);
    j = r ? bb_pkgreg_get_json(r, &rev, &e) : NULL;
    CHECK(rev == 1 && j && stg_contains(j, "\"1.0.0\""));
    bbf_free(j);
    j = r ? bb_pkgreg_journal_list_json(r, &e) : NULL;
    CHECK(j && stg_contains(j, "tx-1"));
    bbf_free(j);
    bb_pkgreg_close(r);
    /* the same commit without a crash: both applied together */
    CHECK(stg_child(self, "commit", v.root, NULL) == 0);
    r = bb_pkgreg_open(dir, &e);
    j = r ? bb_pkgreg_get_json(r, &rev, &e) : NULL;
    CHECK(rev == 2 && j && stg_contains(j, "\"2.0.0\""));
    bbf_free(j);
    j = r ? bb_pkgreg_journal_list_json(r, &e) : NULL;
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);
    bb_pkgreg_close(r);

    /* newer schema from a future build: refused, never downgraded */
    {
        sqlite3 *db = NULL;
        bb_stg_join(p, sizeof p, dir, "packages.db");
        CHECK(bb_stg_sqlite_open(p, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK && sqlite3_exec(db, "PRAGMA user_version=9", NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_close(db);
        CHECK(bb_pkgreg_open(dir, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    }

    /* legacy import: registry.json adopted (rev 1), files untouched; a pending file journal refuses the migration */
    {
        char d2[BB_STG_PATH_MAX], reg[BB_STG_PATH_MAX], jn[BB_STG_PATH_MAX], *now;
        size_t n;
        static const char legacy[] = "{\"schema\":1,\"catalog_serial\":7,\"packages\":{\"fonts.vazirmatn\":{\"active\":\"33.3.0\"}},\"pins\":[]}";
        bb_stg_join(d2, sizeof d2, v.root, "legacy packages");
        bb_stg_mkdirs(d2);
        bb_stg_join(reg, sizeof reg, d2, "registry.json");
        bb_stg_join(jn, sizeof jn, d2, "journal.json");
        CHECK(stg_write_text(reg, legacy) == BBF_OK);
        CHECK(stg_write_text(jn, "{\"entries\":[{\"txid\":\"t\",\"state\":\"moving\"}]}") == BBF_OK);
        CHECK(bb_pkgreg_open(d2, &e) == NULL && e.code == BBF_E_STATE);
        CHECK(stg_write_text(jn, "{\"entries\":[]}") == BBF_OK);
        r = bb_pkgreg_open(d2, &e);
        CHECK(r != NULL && stg_contains(bb_pkgreg_open_report(r), "imported registry.json"));
        j = r ? bb_pkgreg_get_json(r, &rev, &e) : NULL;
        CHECK(rev == 1 && j && stg_contains(j, "33.3.0") && stg_contains(j, "\"catalog_serial\":7"));
        bbf_free(j);
        bb_pkgreg_close(r);
        CHECK(bb_stg_read_file(reg, &now, &n, 0) == BBF_OK && !strcmp(now, legacy));
        bbf_free(now);
        r = bb_pkgreg_open(d2, &e);                               /* second open: no re-import */
        CHECK(r && !stg_contains(bb_pkgreg_open_report(r), "imported"));
        bb_pkgreg_close(r);
    }

    /* corrupt database: refused with BBF_E_FORMAT, the file is never reset */
    {
        char d3[BB_STG_PATH_MAX], db3[BB_STG_PATH_MAX], *before = NULL, *after = NULL;
        size_t n1 = 0, n2 = 0;
        bb_stg_join(d3, sizeof d3, v.root, "corrupt");
        bb_stg_mkdirs(d3);
        bb_stg_join(db3, sizeof db3, d3, "packages.db");
        CHECK(stg_write_text(db3, "SQLite format 3\0garbage that is not a database") == BBF_OK);
        bb_stg_read_file(db3, &before, &n1, 0);
        r = bb_pkgreg_open(d3, &e);
        CHECK(r == NULL && (e.code == BBF_E_FORMAT || e.code == BBF_E_DB));
        bb_stg_read_file(db3, &after, &n2, 0);
        CHECK(before && after && n1 == n2 && !memcmp(before, after, n1));
        bbf_free(before); bbf_free(after);
    }
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_pkgreg");
}
