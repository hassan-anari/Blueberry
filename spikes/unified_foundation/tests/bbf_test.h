/* tiny test harness shared by the synthetic suite and the real-engine integration suite */
#ifndef BBF_TEST_H
#define BBF_TEST_H
#include "bbf/bbf_app.h"
#include <stdio.h>

typedef struct bbf_tctx {
    const char *fixtures;      /* make_fixtures.py output */
    const char *work;          /* scratch dir */
    const char *exe;           /* this executable (child processes for crash tests) */
    char base_url[128];        /* fixture HTTP source */
    FILE *json;                /* evidence (JSON lines) */
    int pass, fail, notrun;
    char cur[96];
    int cur_fail;
    char msg[2048];
} bbf_tctx;

void t_begin(bbf_tctx *t, const char *name);
void t_check(bbf_tctx *t, int ok, const char *fmt, ...);
void t_end(bbf_tctx *t, const char *cls, const char *detail_fmt, ...);   /* cls: synthetic | real | not_run */
void t_notrun(bbf_tctx *t, const char *name, const char *why);
int t_failed_now(bbf_tctx *t);
/* runs this executable with args and BBF_CRASH_AT=<point>; returns the exit code */
int t_child(bbf_tctx *t, const char *crash_point, const char *const *args);
void t_fresh_dir(const char *dir);
int t_copy_trust(bbf_tctx *t);

int bbf_run_synthetic(bbf_tctx *t);
int bbf_run_e2e(bbf_tctx *t, const char *media_dir, int phase);
int bbf_child_main(int argc, char **argv);
#endif
