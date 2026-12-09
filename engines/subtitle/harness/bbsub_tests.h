/* subtitle@1 regression suite and engineering measurements (I-SUBTITLE, PH06-I01). */
#ifndef BBSUB_TESTS_H
#define BBSUB_TESTS_H
#include "bbsub_host.h"
#include "cJSON.h"
#include <stdio.h>

typedef struct bbsub_env {
    char module[1024];      /* bb_subtitle.dll */
    char packages[1024];    /* packages root: font.base/1.0.0/fonts, bb.tpl.core/1.0.0/templates */
    char contracts[1024];   /* contracts/v1/fixtures/native */
    char fixtures[1024];    /* make_fixtures.py output */
    char out[1024];         /* evidence directory */
    char golden[1024];      /* optional golden frame hashes (json) */
    char fonts[1024];       /* packages/font.base/1.0.0/fonts */
    char templates[1024];   /* packages/bb.tpl.core/1.0.0/templates */
} bbsub_env;

typedef struct bbsub_suite {
    cJSON *tests;           /* [{id,name,result,detail,ms}] */
    int pass, fail, not_run;
    cJSON *metrics;         /* free-form measurements */
    cJSON *frames;          /* frame name -> sha256 (pixel buffer) */
} bbsub_suite;

void bbsub_rec(bbsub_suite *s, const char *id, const char *name, int result /* 1 pass 0 fail -1 not run */, double ms, const char *fmt, ...);
int bbsub_selftest(const bbsub_env *e);                      /* writes out/results.json; 0 = all pass */
int bbsub_bench(const bbsub_env *e, int cycles);             /* writes out/bench.json */
int bbsub_timing(const bbsub_env *e, bbsub_suite *s);        /* TB-015 rendering-side harness (bbsub_timing.c) */
int bbsub_visual(const bbsub_env *e, bbsub_suite *s);        /* representative frames + contact sheets */

/* helpers shared with bbsub_timing.c */
cJSON *bbsub_load_json(const char *path);
char *bbsub_print(const cJSON *j);
char *bbsub_envelope(const char *op, cJSON *input /* consumed */, int deadline_ms);
cJSON *bbsub_compose(bbsub_host *h, const bbsub_env *e, const char *transcript_name, const char *style_json_or_null, int *status);
void bbsub_hash_hex(const void *data, size_t len, char hex[65]);
cJSON *bbsub_builtin_ref(void);
int bbsub_pinprobe(const char *module, const char *packages, const char *out, const char *karaoke_sha);   /* StyleRef selecting the built-in static template */
#endif
