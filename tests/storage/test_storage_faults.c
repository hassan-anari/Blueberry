/* TB-006 / C3 failure paths: disk full through a fault-injecting SQLite VFS (controlled; never fills a real disk),
 * bounded busy wait, cancellation, concurrent mutations from several threads/handles, process killed with an un-checkpointed
 * WAL, temporary-file cleanup, multiple handles + shutdown. Final durable state is inspected after each scenario. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#endif

static const char *g_self;

/* ---------------------------------------------------------------- fault VFS: forwards to the default VFS; while armed,
 * every write reports SQLITE_FULL (what the OS VFS reports on ENOSPC / ERROR_DISK_FULL) */
static volatile int g_full;
typedef struct ffile { sqlite3_file base; sqlite3_file *real; } ffile;
static sqlite3_vfs g_fvfs, *g_real;
static sqlite3_io_methods g_fio;
#define R(f) (((ffile *)(f))->real)
static int f_close(sqlite3_file *f) { int rc = R(f)->pMethods ? R(f)->pMethods->xClose(R(f)) : SQLITE_OK; sqlite3_free(R(f)); return rc; }
static int f_read(sqlite3_file *f, void *b, int n, sqlite3_int64 o) { return R(f)->pMethods->xRead(R(f), b, n, o); }
static int f_write(sqlite3_file *f, const void *b, int n, sqlite3_int64 o) { return g_full ? SQLITE_FULL : R(f)->pMethods->xWrite(R(f), b, n, o); }
static int f_trunc(sqlite3_file *f, sqlite3_int64 n) { return R(f)->pMethods->xTruncate(R(f), n); }
static int f_sync(sqlite3_file *f, int fl) { return g_full ? SQLITE_FULL : R(f)->pMethods->xSync(R(f), fl); }
static int f_size(sqlite3_file *f, sqlite3_int64 *n) { return R(f)->pMethods->xFileSize(R(f), n); }
static int f_lock(sqlite3_file *f, int l) { return R(f)->pMethods->xLock(R(f), l); }
static int f_unlock(sqlite3_file *f, int l) { return R(f)->pMethods->xUnlock(R(f), l); }
static int f_rlock(sqlite3_file *f, int *o) { return R(f)->pMethods->xCheckReservedLock(R(f), o); }
static int f_fctl(sqlite3_file *f, int op, void *a) { return R(f)->pMethods->xFileControl(R(f), op, a); }
static int f_sector(sqlite3_file *f) { return R(f)->pMethods->xSectorSize(R(f)); }
static int f_dev(sqlite3_file *f) { return R(f)->pMethods->xDeviceCharacteristics(R(f)); }
static int f_shmmap(sqlite3_file *f, int i, int sz, int e, void volatile **p) { return R(f)->pMethods->xShmMap(R(f), i, sz, e, p); }
static int f_shmlock(sqlite3_file *f, int o, int n, int fl) { return R(f)->pMethods->xShmLock(R(f), o, n, fl); }
static void f_shmbar(sqlite3_file *f) { R(f)->pMethods->xShmBarrier(R(f)); }
static int f_shmunmap(sqlite3_file *f, int d) { return R(f)->pMethods->xShmUnmap(R(f), d); }
static int f_fetch(sqlite3_file *f, sqlite3_int64 o, int n, void **p) { *p = 0; (void)f; (void)o; (void)n; return SQLITE_OK; }
static int f_unfetch(sqlite3_file *f, sqlite3_int64 o, void *p) { (void)f; (void)o; (void)p; return SQLITE_OK; }
static int f_open(sqlite3_vfs *v, sqlite3_filename name, sqlite3_file *f, int flags, int *out) {
    ffile *ff = (ffile *)f;
    int rc;
    (void)v;
    ff->real = (sqlite3_file *)sqlite3_malloc(g_real->szOsFile);
    if (!ff->real) return SQLITE_NOMEM;
    memset(ff->real, 0, (size_t)g_real->szOsFile);
    rc = g_real->xOpen(g_real, name, ff->real, flags, out);
    ff->base.pMethods = ff->real->pMethods ? &g_fio : NULL;
    if (!ff->base.pMethods) sqlite3_free(ff->real);
    return rc;
}
static int f_delete(sqlite3_vfs *v, const char *n, int s) { (void)v; return g_real->xDelete(g_real, n, s); }
static int f_access(sqlite3_vfs *v, const char *n, int fl, int *o) { (void)v; return g_real->xAccess(g_real, n, fl, o); }
static int f_full(sqlite3_vfs *v, const char *n, int c, char *o) { (void)v; return g_real->xFullPathname(g_real, n, c, o); }
static int f_rand(sqlite3_vfs *v, int n, char *o) { (void)v; return g_real->xRandomness(g_real, n, o); }
static int f_sleep(sqlite3_vfs *v, int us) { (void)v; return g_real->xSleep(g_real, us); }
static int f_time(sqlite3_vfs *v, double *t) { (void)v; return g_real->xCurrentTime(g_real, t); }
static int f_err(sqlite3_vfs *v, int n, char *o) { (void)v; return g_real->xGetLastError(g_real, n, o); }
static int f_time64(sqlite3_vfs *v, sqlite3_int64 *t) { (void)v; return g_real->xCurrentTimeInt64(g_real, t); }
static void register_fault_vfs(void) {
    sqlite3_initialize();
    g_real = sqlite3_vfs_find(NULL);
    memset(&g_fvfs, 0, sizeof g_fvfs);
    g_fvfs.iVersion = 2;
    g_fvfs.szOsFile = (int)sizeof(ffile);
    g_fvfs.mxPathname = g_real->mxPathname;
    g_fvfs.zName = "bbfault";
    g_fvfs.xOpen = f_open; g_fvfs.xDelete = f_delete; g_fvfs.xAccess = f_access; g_fvfs.xFullPathname = f_full;
    g_fvfs.xRandomness = f_rand; g_fvfs.xSleep = f_sleep; g_fvfs.xCurrentTime = f_time; g_fvfs.xGetLastError = f_err;
    g_fvfs.xCurrentTimeInt64 = f_time64;
    memset(&g_fio, 0, sizeof g_fio);
    g_fio.iVersion = 3;
    g_fio.xClose = f_close; g_fio.xRead = f_read; g_fio.xWrite = f_write; g_fio.xTruncate = f_trunc; g_fio.xSync = f_sync;
    g_fio.xFileSize = f_size; g_fio.xLock = f_lock; g_fio.xUnlock = f_unlock; g_fio.xCheckReservedLock = f_rlock;
    g_fio.xFileControl = f_fctl; g_fio.xSectorSize = f_sector; g_fio.xDeviceCharacteristics = f_dev;
    g_fio.xShmMap = f_shmmap; g_fio.xShmLock = f_shmlock; g_fio.xShmBarrier = f_shmbar; g_fio.xShmUnmap = f_shmunmap;
    g_fio.xFetch = f_fetch; g_fio.xUnfetch = f_unfetch;
    sqlite3_vfs_register(&g_fvfs, 0);
}

static bbf_store *mk(stg_env *v, const char *name, char ws[37], char brand[37], bbf_scope *sc) {
    bbf_error e;
    bbf_store *s;
    CHECK(bbf_store_create_workspace(&v->cfg, name, ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) return NULL;
    CHECK(bbf_brand_create(s, "B", "fa", brand, &e) == BBF_OK);
    stg_scope(s, brand, sc);
    return s;
}

static void test_disk_full(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], c[37], op[37];
    int64_t rev, nr;
    bbf_store *s;
    bbf_scope sc;
    register_fault_vfs();
    s = mk(v, "full", ws, brand, &sc);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_content_create(s, &sc, "before", c, &rev, &e) == BBF_OK);
    bbf_store_close(s);
    bb_stg_test_set_vfs("bbfault");
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) { bb_stg_test_set_vfs(NULL); return; }
    g_full = 1;
    CHECK(bbf_content_create(s, &sc, "lost", op, &rev, &e) == BBF_E_DISK_FULL);
    CHECK(bbf_content_update_synced(s, &sc, c, 1, "{\"title\":\"lost\"}", "metadata.update", &nr, op, &e) == BBF_E_DISK_FULL);
    CHECK(bbf_store_tx_depth(s) == 0);
    g_full = 0;
    CHECK(bbf_content_create(s, &sc, "after", op, &rev, &e) == BBF_OK);                  /* recovers once space returns */
    bbf_store_close(s);
    bb_stg_test_set_vfs(NULL);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    {
        char ic[32];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_item"), 2);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='lost'"), 0);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT rev FROM content_item WHERE title='before'"), 1);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM pending_operation"), 0);
    bbf_store_close(s);
}

static void test_busy_cancel(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], c[37];
    int64_t rev;
    bbf_store *s1, *s2;
    bbf_scope sc;
    double t0, dt;
    volatile int cancel = 0;
    s1 = mk(v, "busy", ws, brand, &sc);
    if (!s1) { CHECK(0); return; }
    s2 = bbf_store_open(&v->cfg, ws, &e);
    if (!s2) { CHECK(0); return; }
    CHECK(bbf_store_set_busy_timeout(s2, 250) == BBF_OK);
    CHECK(bbf_store_set_busy_timeout(s2, -1) == BBF_E_ARG);
    CHECK(bbf_tx_begin(s1, &e) == BBF_OK);                                                /* holds the write lock */
    t0 = stg_now();
    CHECK(bbf_content_create(s2, &sc, "waits", c, &rev, &e) == BBF_E_BUSY);
    dt = stg_now() - t0;
    printf("MEASURE busy_wait_s=%.3f (timeout 0.250)\n", dt);
    CHECK(dt >= 0.2 && dt < 3.0);                                                         /* bounded, no spin forever */
    CHECK(stg_sql_int(s2, "SELECT count(*) FROM content_item") == 0);                     /* readers are not blocked */
    CHECK(bbf_tx_commit(s1, &e) == BBF_OK);
    CHECK(bbf_content_create(s2, &sc, "now", c, &rev, &e) == BBF_OK);
    /* cancellation: before work starts, and inside a running statement (progress handler) */
    CHECK(bbf_store_set_cancel(s2, &cancel) == BBF_OK);
    cancel = 1;
    CHECK(bbf_content_create(s2, &sc, "cancelled", c, &rev, &e) == BBF_CANCELLED);
    CHECK(stg_sql_int(s2, "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<5000000) SELECT count(*) FROM n") == -1);
    CHECK((sqlite3_errcode((sqlite3 *)bb_stg_test_sqlite(s2)) & 0xff) == SQLITE_INTERRUPT);
    cancel = 0;
    CHECK(bbf_store_set_cancel(s2, NULL) == BBF_OK);
    CHECK(stg_sql_int(s1, "SELECT count(*) FROM content_item") == 1);
    bbf_store_close(s2);
    bbf_store_close(s1);
}

/* ---------------------------------------------------------------- concurrency: N threads, own handle each */
#define NT 4
#define NITEMS 60
#define NUPD 40
typedef struct worker { stg_env *v; char ws[37], brand[37], shared[37]; int ok_updates, conflicts, errors; } worker;
static void work(worker *w) {
    bbf_error e;
    bbf_scope sc;
    bbf_store *s = bbf_store_open(&w->v->cfg, w->ws, &e);
    int i;
    if (!s) { w->errors++; return; }
    if (bbf_scope_for(s, w->brand, &sc, &e)) { w->errors++; bbf_store_close(s); return; }
    for (i = 0; i < NITEMS; i++) {
        char c[37];
        int64_t r;
        if (bbf_content_create(s, &sc, "w", c, &r, &e)) w->errors++;
    }
    for (i = 0; i < NUPD; i++) {
        int tries;
        for (tries = 0; tries < 200; tries++) {
            char *j = bbf_content_get_json(s, &sc, w->shared, &e), *p;
            int64_t base = 0, nr;
            int rc;
            if (!j) { w->errors++; break; }
            p = strstr(j, "\"rev\":");
            if (p) base = (int64_t)strtoll(p + 6, NULL, 10);
            bbf_free(j);
            rc = bbf_content_update(s, &sc, w->shared, base, "{\"status\":\"in_progress\"}", &nr, &e);
            if (rc == BBF_OK) { w->ok_updates++; break; }
            if (rc == BBF_E_CONFLICT || rc == BBF_E_BUSY) { w->conflicts++; continue; }
            w->errors++;
            break;
        }
    }
    bbf_store_close(s);
}
#if defined(_WIN32)
static DWORD WINAPI thr(LPVOID p) { work((worker *)p); return 0; }
#else
static void *thr(void *p) { work((worker *)p); return NULL; }
#endif
static void test_concurrency(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], shared[37];
    int64_t rev;
    bbf_store *s;
    bbf_scope sc;
    worker w[NT];
    int i, total = 0, errors = 0;
    double t0;
    s = mk(v, "concurrent", ws, brand, &sc);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_content_create(s, &sc, "shared", shared, &rev, &e) == BBF_OK);
    bbf_store_close(s);
    t0 = stg_now();
    {
#if defined(_WIN32)
        HANDLE h[NT];
#else
        pthread_t h[NT];
#endif
        for (i = 0; i < NT; i++) {
            memset(&w[i], 0, sizeof w[i]);
            w[i].v = v;
            memcpy(w[i].ws, ws, 37); memcpy(w[i].brand, brand, 37); memcpy(w[i].shared, shared, 37);
#if defined(_WIN32)
            h[i] = CreateThread(NULL, 0, thr, &w[i], 0, NULL);
#else
            pthread_create(&h[i], NULL, thr, &w[i]);
#endif
        }
        for (i = 0; i < NT; i++) {
#if defined(_WIN32)
            WaitForSingleObject(h[i], INFINITE);
            CloseHandle(h[i]);
#else
            pthread_join(h[i], NULL);
#endif
        }
    }
    for (i = 0; i < NT; i++) { total += w[i].ok_updates; errors += w[i].errors; }
    printf("MEASURE concurrency threads=%d creates=%d updates=%d retries=%d wall_s=%.3f\n", NT, NT * NITEMS, total,
           w[0].conflicts + w[1].conflicts + w[2].conflicts + w[3].conflicts, stg_now() - t0);
    CHECK_EQ_INT(errors, 0);
    CHECK_EQ_INT(total, NT * NUPD);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    {
        char sql[200], ic[32];
        CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_item"), NT * NITEMS + 1);
        snprintf(sql, sizeof sql, "SELECT rev FROM content_item WHERE id='%s'", shared);
        CHECK_EQ_INT(stg_sql_int(s, sql), 1 + NT * NUPD);                                  /* no lost update */
        snprintf(sql, sizeof sql, "SELECT count(*) FROM content_revision WHERE content_id='%s'", shared);
        CHECK_EQ_INT(stg_sql_int(s, sql), 1 + NT * NUPD);                                  /* exact chain */
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    bbf_store_close(s);
}

static void test_wal_recovery_and_temp(stg_env *v) {
    bbf_error e;
    char ws[37], brand[37], p[BB_STG_PATH_MAX], d[BB_STG_PATH_MAX], wal[BB_STG_PATH_MAX + 8];
    bbf_store *s, *s2;
    bbf_scope sc;
    uint64_t walsz = 0;
    s = mk(v, "wal", ws, brand, &sc);
    if (!s) { CHECK(0); return; }
    bbf_store_close(s);
    bb_stg_join(p, sizeof p, v->root, "fx.txt");
    {
        char line[100];
        snprintf(line, sizeof line, "%s %s", ws, brand);
        stg_write_text(p, line);
    }
    CHECK_EQ_INT(stg_child(g_self, "walwrite", v->root, "test.exit_without_close"), 77);
    bb_stg_ws_dir(&v->cfg, ws, d, sizeof d);
    bb_stg_join(p, sizeof p, d, BB_STG_DB_NAME);
    snprintf(wal, sizeof wal, "%s-wal", p);
    CHECK(bb_stg_stat(wal, &walsz, NULL) == BBF_OK && walsz > 0);                         /* committed data only in WAL */
    /* stray temporaries from interrupted writes in every storage-owned directory */
    {
        char t1[BB_STG_PATH_MAX], t2[BB_STG_PATH_MAX], t3[BB_STG_PATH_MAX], bd[BB_STG_PATH_MAX];
        char live[BB_STG_PATH_MAX + 48], legacy[BB_STG_PATH_MAX];
        /* F-34: orphans of the shared atomic writer ("<t>.<pid>-<n>.tmp" of a process that no longer exists) */
        bb_stg_join(t1, sizeof t1, d, "x.json.7ffffff0-1.tmp");
        bb_stg_join(bd, sizeof bd, v->backups, ws);
        bb_stg_mkdirs(bd);
        bb_stg_join(t2, sizeof t2, bd, "y.db.7ffffff0-2.tmp");
        bb_stg_join(t3, sizeof t3, v->temp, "z.bin.7ffffff0-3.tmp");
        stg_write_text(t1, "partial"); stg_write_text(t2, "partial"); stg_write_text(t3, "partial");
        snprintf(live, sizeof live, "%s/w.json.%lx-1.tmp", v->temp, bb_stg_self_pid());   /* a live writer: kept */
        bb_stg_join(legacy, sizeof legacy, d, "x.bbtmp");                                   /* unknown writer, fresh: kept */
        stg_write_text(live, "partial"); stg_write_text(legacy, "partial");
        s = bbf_store_open(&v->cfg, ws, &e);
        CHECK(s != NULL);
        if (!s) return;
        CHECK(bb_stg_exists(t1) == 0 && bb_stg_exists(t2) == 0 && bb_stg_exists(t3) == 0);
        CHECK(bb_stg_exists(live) == 1 && bb_stg_exists(legacy) == 1);
        CHECK(stg_contains(bbf_store_open_report(s), "removed 3 interrupted temporary file(s)"));
        bb_stg_remove(live); bb_stg_remove(legacy);
    }
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM content_item"), 25);
    {
        char ic[32];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    /* a second handle in the same process; closing in any order is clean */
    s2 = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s2 != NULL && stg_sql_int(s2, "SELECT count(*) FROM content_item") == 25);
    bbf_store_close(s);
    CHECK(s2 && stg_sql_int(s2, "SELECT count(*) FROM content_item") == 25);
    bbf_store_close(s2);
}

static int child_walwrite(const char *root) {
    stg_env w;
    char p[BB_STG_PATH_MAX], *txt = NULL, ws[37], brand[37], c[37];
    size_t n;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    int64_t r;
    int i;
    if (!root) return 9;                                   /* command line not readable as UTF-16 */
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "fx.txt");
    if (bb_stg_read_file(p, &txt, &n, 200) || sscanf(txt, "%36s %36s", ws, brand) != 2) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);
    if (!s || bbf_scope_for(s, brand, &sc, &e)) return 3;
    for (i = 0; i < 25; i++) if (bbf_content_create(s, &sc, "in wal", c, &r, &e)) return 4;
    bbf_crash_point("test.exit_without_close");            /* no close, no checkpoint */
    bbf_store_close(s);
    return 0;
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && !strcmp(argv[1], "walwrite")) return child_walwrite(stg_arg(argc, argv, 2));
    stg_env_init(&v, "faults");
    test_disk_full(&v);
    test_busy_cancel(&v);
    test_concurrency(&v);
    test_wal_recovery_and_temp(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_faults");
}
