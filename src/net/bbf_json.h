/* Minimal strict JSON reader for the API client (internal, not public ABI). Owner: A-CORE. PH03-CR-001.
 * RFC 8259 grammar, UTF-8 validated (no overlong forms, no surrogates, escapes decoded and paired), control characters
 * refused, nesting bounded, input bounded by the caller. Duplicate object member names are refused (no "first or last
 * wins" ambiguity on security-relevant members). Values keep their raw span so a reader can re-emit an object minus
 * selected members byte-for-byte (entity data is kept verbatim, SPEC §1). No dependency: the stub configuration builds it. */
#ifndef BBF_JSON_H
#define BBF_JSON_H
#include "bbf/bbf_core.h"

enum { BJ_NULL = 1, BJ_FALSE, BJ_TRUE, BJ_NUM, BJ_STR, BJ_ARR, BJ_OBJ };

typedef struct bj_val {
    int type;
    const char *raw;              /* the value's bytes in the input */
    size_t rawlen;
    const char *s;                /* BJ_STR: decoded UTF-8 (NUL-terminated, owned by the doc); BJ_NUM: raw text */
    size_t n;
    const char *key;              /* member name (decoded) when inside an object */
    size_t keylen;
    const char *member_raw;       /* object member: from the opening quote of the name to the end of the value */
    size_t member_rawlen;
    struct bj_val *child, *next;
} bj_val;

typedef struct bj_doc bj_doc;
/* NULL on failure (err set: BBF_E_FORMAT) */
bj_doc *bj_parse(const char *buf, size_t len, int max_depth, bbf_error *err);
void bj_free(bj_doc *d);
const bj_val *bj_root(const bj_doc *d);
const bj_val *bj_get(const bj_val *obj, const char *key);       /* NULL when absent or obj is not an object */
int bj_is(const bj_val *v, int type);
/* 1 and *out when v is an integer literal (no fraction/exponent) within int64 */
int bj_int(const bj_val *v, int64_t *out);
/* the string value or NULL */
const char *bj_str(const bj_val *v);
/* 1 when s is well-formed UTF-8 (no overlong, no surrogates, <= U+10FFFF) */
int bj_utf8_valid(const char *s, size_t n);
/* JSON string escape of s into out (cap incl. NUL), quotes included; 0 when it does not fit */
int bj_escape(char *out, size_t cap, const char *s);
/* full-match of a simple anchored pattern used by the contract: lowercase canonical UUID */
int bj_is_uuid(const char *s);
#endif
