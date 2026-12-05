/* Strict, bounded JSON reader/writer for untrusted scene specs (C99).
 * RFC 8259 subset: no comments, no trailing commas, UTF-8 validated, duplicate keys rejected.
 * Every resource is capped (input bytes, nesting depth, node count, string length). */
#ifndef BB3D_JSON_H
#define BB3D_JSON_H
#include <stddef.h>
#include <stdio.h>

typedef enum { BJ_NULL, BJ_BOOL, BJ_NUM, BJ_STR, BJ_ARR, BJ_OBJ } bj_type;

typedef struct bj_node {
    bj_type type;
    int count;            /* children for ARR/OBJ */
    int first;            /* index of first child in the doc's node array, -1 if none */
    int next;             /* next sibling index, -1 if none */
    const char *key;      /* member key (objects), NUL-terminated, owned by the doc */
    const char *str;      /* string value, NUL-terminated, owned by the doc */
    double num;
    int boolean;
    int line;             /* 1-based source line, for error messages */
} bj_node;

typedef struct {
    size_t max_bytes;     /* default 1 MiB */
    int max_depth;        /* default 32 */
    int max_nodes;        /* default 65536 */
    int max_string;       /* default 4096 bytes */
} bj_limits;

typedef struct bj_doc {
    bj_node *nodes; int n_nodes, cap_nodes;
    char *strings; size_t n_strings, cap_strings;
    char error[256];
} bj_doc;

void bj_default_limits(bj_limits *l);
/* Returns 0 on success; on failure doc->error holds "line N: message". */
int bj_parse(bj_doc *doc, const char *text, size_t len, const bj_limits *lim);
void bj_free(bj_doc *doc);
const bj_node *bj_root(const bj_doc *doc);
const bj_node *bj_at(const bj_doc *doc, int index);
const bj_node *bj_get(const bj_doc *doc, const bj_node *obj, const char *key);
const bj_node *bj_child(const bj_doc *doc, const bj_node *arr, int i);

/* Deterministic writer (fixed float formatting, 2-space indentation). */
typedef struct {
    char *buf; size_t len, cap;
    int depth; int need_comma[64]; int failed;
} bj_writer;
void bjw_init(bj_writer *w);
void bjw_free(bj_writer *w);
void bjw_obj_begin(bj_writer *w, const char *key);
void bjw_obj_end(bj_writer *w);
void bjw_arr_begin(bj_writer *w, const char *key);
void bjw_arr_end(bj_writer *w);
void bjw_str(bj_writer *w, const char *key, const char *v);
void bjw_num(bj_writer *w, const char *key, double v);
void bjw_int(bj_writer *w, const char *key, long long v);
void bjw_bool(bj_writer *w, const char *key, int v);
void bjw_vec3(bj_writer *w, const char *key, const float v[3]);
void bjw_raw(bj_writer *w, const char *s);
#endif
