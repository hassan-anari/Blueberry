/* C-STORAGE private JSON reader and RFC 8785 (JCS) canonicaliser (Phase 03, contracts/v1 SPEC §2 "Revisions").
 *
 * Why storage has its own: entity data is hashed (sha256 = SHA-256 of the JCS form of `data`) and must be kept
 * verbatim (SPEC §1 "Entity data is kept verbatim"), so storage needs an exact canonical form without re-serialising
 * the stored document. SQLite JSON1 neither sorts keys by UTF-16 code units nor formats numbers as ECMAScript does.
 * The parser is strict RFC 8259 / I-JSON: UTF-8 validated (no lone surrogates), duplicate member names rejected,
 * bounded depth and size. Numbers: an integer literal is written as its exact decimal digits (as Python int in
 * tools/contracts/contractlib.py canonical()); any other number is an IEEE double written with ECMAScript
 * Number::toString (shortest round trip). Non-finite values are rejected. Not part of the shared contract. */
#ifndef BB_STG_JSON_H
#define BB_STG_JSON_H
#include <stddef.h>
#include <stdint.h>

#define BB_JSON_MAX_DEPTH 64
#define BB_JSON_MAX_BYTES (4u * 1024u * 1024u)

typedef enum bb_json_type { BB_JNULL = 0, BB_JFALSE, BB_JTRUE, BB_JNUM, BB_JSTR, BB_JARR, BB_JOBJ } bb_json_type;

typedef struct bb_json {
    bb_json_type t;
    char *s;               /* JSTR: decoded UTF-8 (NUL-terminated, may contain no NUL: \u0000 is rejected) */
    size_t slen;
    char *num;             /* JNUM: the literal as written */
    int is_int;            /* JNUM: integer literal (no fraction, no exponent) */
    size_t n, cap;         /* JARR/JOBJ children */
    char **keys;           /* JOBJ: decoded member names (n entries) */
    size_t *klen;
    struct bb_json **v;
    size_t off, len;       /* byte span of this value in the parsed text (verbatim copies of items) */
} bb_json;

/* NULL on error; err (may be NULL) receives a short reason */
bb_json *bb_json_parse(const char *text, size_t len, char *err, size_t errcap);
void bb_json_free(bb_json *j);
const bb_json *bb_json_get(const bb_json *obj, const char *key);    /* NULL when absent or not an object */
const char *bb_json_get_str(const bb_json *obj, const char *key);   /* string member, else NULL */
int bb_json_get_int(const bb_json *obj, const char *key, int64_t *out);   /* 1 when an integer member in int64 range */
int bb_json_is(const bb_json *obj, const char *key, bb_json_type t);    /* member present with that type */
/* owned canonical (JCS) serialisation (bbf_free); NULL on OOM */
char *bb_json_canonical(const bb_json *j);
/* JCS SHA-256 of a JSON text (lowercase hex). BBF_OK, or BBF_E_FORMAT for invalid input. "null" hashes JCS null. */
int bb_jcs_sha256(const char *text, char out[65]);
/* 1 when the two nodes have identical canonical forms */
int bb_json_equal(const bb_json *a, const bb_json *b);

#define BB_JCS_NULL_SHA256 "74234e98afe7498fb5daf1f36ac2d78acc339464f950703b8c019892f982b90b"

#endif
