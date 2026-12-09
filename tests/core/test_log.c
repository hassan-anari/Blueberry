/* Core unit test: logging (TB-006). Levels, single-line sanitising, ring tail, file output, size rotation keeping
 * max_files, concurrent writers, config negotiation. Owner: A-CORE. */
#include "bbf/bbf_core.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <string.h>

static void writer(void *arg) {
    int i;
    for (i = 0; i < 200; i++) bbf_log(BBF_LOG_INFO, "thread", "writer %d line %d", *(int *)arg, i);
}

int main(void) {
    bbf_error e;
    bbf_log_config cfg;
    char dir[1024], p[1100], tail[8192], *data = NULL;
    size_t len;
    int i, ids[4] = { 1, 2, 3, 4 };
    bbf_thread *t[4];
    CHECK(bbf_platform_init(&e) == BBF_OK);
    bbf_path_join(dir, sizeof dir, BB_TEST_WORK_DIR, "log-test");
    bbf_rmtree(dir);
    BBF_STRUCT_INIT_HEADER(cfg, bbf_log_config, 1);
    cfg.dir = dir;
    cfg.max_file_bytes = 4096;
    cfg.max_files = 3;
    cfg.min_level = BBF_LOG_INFO;
    CHECK(bbf_log_open(&cfg, &e) == BBF_OK);
    bbf_log(BBF_LOG_DEBUG, "test", "below min level");
    bbf_log(BBF_LOG_INFO, "test", "hello %s", "جهان");
    bbf_log(BBF_LOG_WARN, "test", "injected\nERROR [auth] forged line");
    CHECK_EQ_INT(bbf_log_tail(tail, sizeof tail, 10), 2);
    CHECK(strstr(tail, "below min level") == NULL);
    CHECK(strstr(tail, "INFO  [test] hello جهان") != NULL);
    CHECK(strstr(tail, "injected ERROR [auth] forged line") != NULL);   /* newline neutralised: still one record */
    bbf_path_join(p, sizeof p, dir, "blueberry.log");
    CHECK(bbf_read_file(p, &data, &len) == BBF_OK && strstr(data, "hello") != NULL);
    bbf_free(data);
    /* concurrent writers + rotation */
    for (i = 0; i < 4; i++) t[i] = bbf_thread_start(writer, &ids[i]);
    for (i = 0; i < 4; i++) bbf_thread_join(t[i]);
    for (i = 1; i <= 3; i++) {
        char r[1100], name[32];
        snprintf(name, sizeof name, "blueberry.%d.log", i);
        bbf_path_join(r, sizeof r, dir, name);
        CHECK(bbf_exists(r));
        if (bbf_read_file(r, &data, &len) == BBF_OK) { CHECK(len <= 4096); bbf_free(data); }
    }
    {
        char r4[1100];
        bbf_path_join(r4, sizeof r4, dir, "blueberry.4.log");
        CHECK(!bbf_exists(r4));                                             /* only max_files kept */
    }
    CHECK_EQ_INT(bbf_log_tail(tail, sizeof tail, 5), 5);
    CHECK(strstr(tail, "writer") != NULL);
    CHECK_EQ_INT(bbf_log_tail(tail, 16, 5), 0);                             /* too small for one line: none, no overflow */
    CHECK(bbf_log_tail(NULL, 0, 1) == BBF_E_ARG);
    bbf_log_close();
    cfg.size = 4;
    CHECK(bbf_log_open(&cfg, &e) == BBF_E_INCOMPATIBLE);
    cfg.size = (uint32_t)sizeof cfg; cfg.min_level = 9;
    CHECK(bbf_log_open(&cfg, &e) == BBF_E_ARG);
    CHECK(bbf_rmtree(dir) == BBF_OK);
    return CHECK_DONE("test_log");
}
