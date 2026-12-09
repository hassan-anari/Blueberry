/* TB-006 measurements (reported, not tuned): data footprint of an empty and a populated workspace, open time, open with
 * crash recovery (un-checkpointed WAL + in-flight operations). Bounds are generous sanity limits, not performance
 * targets; the printed MEASURE lines are the evidence. Reproduce: ctest -R test_storage_measure -V */
#include "stg_test_util.h"
#include "bbf_check.h"
#include <string.h>

static const char *g_self;
#define N_ITEMS 1000

static uint64_t dir_bytes(const char *dbp) {
    uint64_t a = 0, b = 0, c = 0;
    char p[BB_STG_PATH_MAX + 8];
    bb_stg_stat(dbp, &a, NULL);
    snprintf(p, sizeof p, "%s-wal", dbp); bb_stg_stat(p, &b, NULL);
    snprintf(p, sizeof p, "%s-shm", dbp); bb_stg_stat(p, &c, NULL);
    return a + b + c;
}

static int child(const char *root) {   /* leaves 200 in-flight ops and an un-checkpointed WAL, then dies */
    stg_env w;
    char p[BB_STG_PATH_MAX], *txt = NULL, ws[37], brand[37];
    size_t n;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    int i;
    if (!root) return 9;                                   /* command line not readable as UTF-16 */
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "fx.txt");
    if (bb_stg_read_file(p, &txt, &n, 200) || sscanf(txt, "%36s %36s", ws, brand) != 2) { fprintf(stderr, "child: cannot read fixture %s\n", p); return 2; }
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);
    if (!s || bbf_scope_for(s, brand, &sc, &e)) return 3;
    for (i = 0; i < 200; i++) {
        bbf_outbox_op o;
        BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
        if (bbf_outbox_claim(s, &sc, 0, &o, &e)) return 4;
    }
    bbf_crash_point("test.measure.crash");
    return 0;
}

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    char ws[37], brand[37], dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX], op[37];
    bbf_store *s;
    bbf_scope sc;
    double t0, t_create, t_fill, t_open = 0, t_recover;
    int i;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(stg_arg(argc, argv, 2));
    stg_env_init(&v, "measure");
    printf("MEASURE platform=%s sqlite=%s\n", bbf_platform_tag(), sqlite3_libversion());

    t0 = stg_now();
    CHECK(bbf_store_create_workspace(&v.cfg, "measure", ws, &e) == BBF_OK);
    t_create = stg_now() - t0;
    bb_stg_ws_dir(&v.cfg, ws, dir, sizeof dir);
    bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME);
    printf("MEASURE empty_workspace_bytes=%llu create_s=%.4f\n", (unsigned long long)dir_bytes(dbp), t_create);

    s = bbf_store_open(&v.cfg, ws, &e);
    if (!s) { CHECK(0); return CHECK_DONE("test_storage_measure"); }
    CHECK(bbf_brand_create(s, "B", "fa", brand, &e) == BBF_OK);
    stg_scope(s, brand, &sc);
    t0 = stg_now();
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    for (i = 0; i < N_ITEMS; i++) {
        char c[37];
        int64_t r;
        if (bbf_content_create(s, &sc, "\xd9\x85\xd8\xad\xd8\xaa\xd9\x88\xd8\xa7 item title of typical length", c, &r, &e) ||
            bbf_content_update_synced(s, &sc, c, 1, "{\"status\":\"in_progress\"}", "metadata.update", &r, op, &e)) {
            CHECK(0);
            break;
        }
    }
    CHECK(bbf_tx_commit(s, &e) == BBF_OK);
    t_fill = stg_now() - t0;
    bbf_store_close(s);
    printf("MEASURE populated items=%d revisions=%d ops=%d bytes=%llu fill_s=%.3f\n", N_ITEMS, 2 * N_ITEMS, N_ITEMS,
           (unsigned long long)dir_bytes(dbp), t_fill);

    for (i = 0; i < 5; i++) {
        t0 = stg_now();
        s = bbf_store_open(&v.cfg, ws, &e);
        t_open += stg_now() - t0;
        CHECK(s != NULL);
        bbf_store_close(s);
    }
    printf("MEASURE open_avg_s=%.4f (5 opens, quick_check + schema verify + recovery scan)\n", t_open / 5);
    CHECK(t_open / 5 < 5.0);

    {
        char p[BB_STG_PATH_MAX], line[100];
        bb_stg_join(p, sizeof p, v.root, "fx.txt");
        snprintf(line, sizeof line, "%s %s", ws, brand);
        stg_write_text(p, line);
    }
    CHECK_EQ_INT(stg_child(g_self, "crash", v.root, "test.measure.crash"), 77);
    printf("MEASURE after_crash_bytes=%llu (db+wal+shm)\n", (unsigned long long)dir_bytes(dbp));
    t0 = stg_now();
    s = bbf_store_open(&v.cfg, ws, &e);
    t_recover = stg_now() - t0;
    CHECK(s != NULL);
    if (s) {
        CHECK(stg_contains(bbf_store_open_report(s), "200 in-flight operation(s) marked unknown"));
        CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE state='unknown'"), 200);
        bbf_store_close(s);
    }
    printf("MEASURE open_with_recovery_s=%.4f\n", t_recover);
    CHECK(t_recover < 10.0);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_measure");
}
