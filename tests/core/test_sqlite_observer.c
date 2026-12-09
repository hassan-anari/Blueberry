/* PH03-A04 (A-CORE) A04-R1 / QA-D-2 root-cause regression: an observer of an SQLite file set (bbf_sqlite_peek, the
 * N-13 diagnosis) must never make a live peer's write fail.
 *
 * Mechanism under test (SQLite os_win.c winOpen): a read-write CreateFile that fails is NOT retried when the file
 * exists - winAccess(READ) reports it readable, the loop breaks and the file is reopened READ-ONLY; the connection's
 * next write then fails SQLITE_READONLY ("attempt to write a readonly database"). Two ways an observer causes that
 * failed CreateFile on Windows:
 *   M1 a held handle that does not share WRITE (formerly BBF_FILE_READ in the diagnosis' file_contains) on packages.db
 *      or -wal -> ERROR_SHARING_VIOLATION for the peer's read-write open;
 *   M2 (possible, OS dependent) a held handle WITH delete sharing (the 64ac9ed observer) on -wal/-shm while the last connection closes: SQLite's
 *      DeleteFile succeeds but leaves the name DELETE-PENDING until the observer closes; the next peer's CreateFile of
 *      that name fails ERROR_ACCESS_DENIED.
 * Negative controls reproduce M1/M2 with handles opened like the old code; the fixed observer
 * (bbf__file_open_observer: FILE_SHARE_READ|WRITE, never DELETE) and bbf__path_size (no handle) must never cause a
 * failed peer write. POSIX has no mandatory sharing: every case must succeed there. */
#include "bbf/bbf_core.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "../../src/platform/bbf_platform_internal.h"
#include "../contract/bbf_check.h"
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

static char base[900], db[1000], wal[1000], shm[1000];

static sqlite3 *conn(void) {
    sqlite3 *d = NULL;
    if (sqlite3_open_v2(db, &d, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) != SQLITE_OK) { sqlite3_close(d); return NULL; }
    sqlite3_extended_result_codes(d, 1);
    sqlite3_busy_timeout(d, 2000);
    return d;
}
/* one write on a NEW connection (what a peer's bbf_pkgreg_open + commit does); returns the SQLite result */
static int peer_write(int keep_open, sqlite3 **out) {
    sqlite3 *d = conn();
    int rc;
    if (!d) return SQLITE_CANTOPEN;
    rc = sqlite3_exec(d, "INSERT INTO t(v) VALUES(randomblob(64))", NULL, NULL, NULL);
    if (keep_open && out) *out = d; else sqlite3_close(d);
    return rc;
}
static const char *rcname(int rc) { return rc == SQLITE_OK ? "OK" : sqlite3_errstr(rc); }
#if defined(_WIN32)
static int is_readonly(int rc) { return (rc & 0xff) == SQLITE_READONLY || (rc & 0xff) == SQLITE_CANTOPEN; }
#endif

#if defined(_WIN32)
static HANDLE raw_open(const char *p, DWORD share) {   /* how the OLD code opened: for the negative controls only */
    wchar_t *w = bbf__wpath(p);
    HANDLE h;
    if (!w) return INVALID_HANDLE_VALUE;
    h = CreateFileW(w, GENERIC_READ, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    return h;
}
#endif

static void fresh(void) {
    sqlite3 *d;
    bbf_remove(db); bbf_remove(wal); bbf_remove(shm);
    d = conn();
    CHECK(d != NULL);
    if (!d) return;
    CHECK(sqlite3_exec(d, "PRAGMA journal_mode=WAL; CREATE TABLE IF NOT EXISTS t(v BLOB); INSERT INTO t(v) VALUES(1);", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(d);
}

int main(void) {
    sqlite3 *holder = NULL, *p2 = NULL;
    bbf_file *f = NULL, *g = NULL;
    bbf_error e;
    uint64_t sz = 0;
    int rc, i, bad = 0;
    snprintf(base, sizeof base, "%s/sqlite-observer-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
    bbf_rmtree(base);
    CHECK_EQ_INT(bbf_mkdirs(base), BBF_OK);
    snprintf(db, sizeof db, "%s/packages.db", base);
    snprintf(wal, sizeof wal, "%s/packages.db-wal", base);
    snprintf(shm, sizeof shm, "%s/packages.db-shm", base);
    fresh();

    /* bbf__path_size: no handle; absent = 0; a directory is refused */
    CHECK_EQ_INT(bbf__path_size(db, &sz), 1);
    CHECK(sz > 0);
    CHECK_EQ_INT(bbf__path_size(shm, &sz), 0);   /* no connection open: SQLite removed it */
    CHECK(bbf__path_size(base, &sz) < 0);

    /* a live connection keeps -wal/-shm present (the registry while a peer holds a handle) */
    holder = conn();
    CHECK(holder != NULL && sqlite3_exec(holder, "INSERT INTO t(v) VALUES(2)", NULL, NULL, NULL) == SQLITE_OK);
    CHECK(bbf_exists(wal) && bbf_exists(shm));

    /* FIXED M1: the observer open on packages.db and -wal while peers open and write */
    CHECK_EQ_INT(bbf__file_open_observer(db, &f, &e), BBF_OK);
    CHECK_EQ_INT(bbf__file_open_observer(wal, &g, &e), BBF_OK);
    for (i = 0; i < 20; i++) { rc = peer_write(0, NULL); if (rc != SQLITE_OK) { bad++; printf("observer M1 write %d -> %s\n", i, rcname(rc)); } }
    bbf_file_close(f); f = NULL;
    bbf_file_close(g); g = NULL;
    CHECK_EQ_INT(bad, 0);
    printf("observer M1 writes=20 failed=%d\n", bad);

    sqlite3_close(holder);   /* last connection: SQLite checkpoints and deletes -wal and -shm */
    holder = NULL;

    /* With a live connection a share-read-only open cannot even be made (it would deny the writer's access), so M1 needs
     * the window in which no connection holds packages.db: the observer opens, then a peer opens and writes. */
#if defined(_WIN32)
    {   /* NEGATIVE CONTROL M1: a share-read-only handle on packages.db (the old diagnosis file_contains) */
        HANDLE h = raw_open(db, FILE_SHARE_READ);
        CHECK(h != INVALID_HANDLE_VALUE);
        rc = peer_write(0, NULL);
        CloseHandle(h);
        printf("negative_control M1 share_read_only_on_db peer_write=%s (%d)\n", rcname(rc), rc);
        CHECK(is_readonly(rc));   /* the mechanism: SQLite fell back to a read-only open instead of retrying */
    }
#endif
    {   /* FIXED M1 in the same window: observer handles on packages.db (and -wal when present), then a peer writes */
        int b2 = 0;
        CHECK_EQ_INT(bbf__file_open_observer(db, &f, &e), BBF_OK);
        for (i = 0; i < 20; i++) { rc = peer_write(0, NULL); if (rc != SQLITE_OK) { b2++; printf("observer M1 idle write %d -> %s\n", i, rcname(rc)); } }
        bbf_file_close(f); f = NULL;
        CHECK_EQ_INT(b2, 0);
        printf("observer M1 idle writes=20 failed=%d\n", b2);
    }

#if defined(_WIN32)
    {   /* NEGATIVE CONTROL M2: delete sharing (the 64ac9ed observer) on -wal/-shm across the LAST close */
        HANDLE hw, hs;
        fresh();
        holder = conn();
        CHECK(holder != NULL && sqlite3_exec(holder, "INSERT INTO t(v) VALUES(3)", NULL, NULL, NULL) == SQLITE_OK);
        hw = raw_open(wal, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        hs = raw_open(shm, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        CHECK(hw != INVALID_HANDLE_VALUE && hs != INVALID_HANDLE_VALUE);
        sqlite3_close(holder);   /* DeleteFile succeeds -> names delete-pending while hw/hs are open */
        holder = NULL;
        rc = peer_write(1, &p2);
        printf("negative_control M2 delete_pending peer_write=%s (%d)\n", rcname(rc), rc);
        CloseHandle(hw); CloseHandle(hs);
        sqlite3_close(p2); p2 = NULL;
        /* evidence only, not asserted: with POSIX delete semantics (DeleteFileW on NTFS, Windows 10 1809+ / Server
         * 2019+) the name is removed at once and this does NOT reproduce; on older Windows or other file systems the
         * name stays delete-pending. The fixed observer avoids the question by never sharing DELETE. */
        printf("negative_control M2 %s\n", is_readonly(rc) ? "reproduced" : "not_reproduced (POSIX delete semantics)");
    }
#endif
    {   /* FIXED M2: the observer (no delete sharing) held across the last close, then a new peer writes */
        fresh();
        holder = conn();
        CHECK(holder != NULL && sqlite3_exec(holder, "INSERT INTO t(v) VALUES(4)", NULL, NULL, NULL) == SQLITE_OK);
        CHECK_EQ_INT(bbf__file_open_observer(wal, &g, &e), BBF_OK);
        CHECK_EQ_INT(bbf__path_size(shm, &sz), 1);
        sqlite3_close(holder);   /* delete of -wal fails while held (sharing violation): SQLite keeps it, benign */
        holder = NULL;
        rc = peer_write(1, &p2);
        bbf_file_close(g); g = NULL;
        printf("observer M2 peer_write=%s (%d)\n", rcname(rc), rc);
        CHECK_EQ_INT(rc, SQLITE_OK);
        if (p2) CHECK(sqlite3_exec(p2, "INSERT INTO t(v) VALUES(5)", NULL, NULL, NULL) == SQLITE_OK);
        sqlite3_close(p2); p2 = NULL;
        {
            sqlite3 *d = conn();
            sqlite3_stmt *st = NULL;
            int ok = d && sqlite3_prepare_v2(d, "PRAGMA integrity_check", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW &&
                     !strcmp((const char *)sqlite3_column_text(st, 0), "ok");
            sqlite3_finalize(st);
            sqlite3_close(d);
            CHECK(ok);
        }
    }

    /* interleaved: observer opens/closes on db and -wal in a tight loop while connections open, write and close */
    {
        int fails = 0, n;
        fresh();
        for (n = 0; n < 200; n++) {
            sqlite3 *d = conn();
            if (bbf__file_open_observer(wal, &g, &e) == BBF_OK) { bbf_file_close(g); g = NULL; }
            if (bbf__file_open_observer(db, &f, &e) == BBF_OK) { bbf_file_close(f); f = NULL; }
            bbf__path_size(shm, &sz);
            rc = d ? sqlite3_exec(d, "INSERT INTO t(v) VALUES(randomblob(32))", NULL, NULL, NULL) : SQLITE_CANTOPEN;
            if (rc != SQLITE_OK) { fails++; printf("interleaved %d -> %s\n", n, rcname(rc)); }
            sqlite3_close(d);
        }
        CHECK_EQ_INT(fails, 0);
        printf("observer_interleaved=checked cycles=200 failed=%d\n", fails);
    }
    printf("sqlite_observer=checked\n");
    bbf_rmtree(base);
    return CHECK_DONE("test_sqlite_observer");
}
